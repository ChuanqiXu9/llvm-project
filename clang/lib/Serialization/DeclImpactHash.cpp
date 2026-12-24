//===- DeclImpactHash.cpp - DeclImpact / MacroImpact Computation ----------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// This file computes the semantic "impact" hashes stored in BMIs for rebuild
// queries. DeclIdentity answers "which declaration is this?"; DeclImpact is the
// companion answer to "did the consumer-visible meaning of that declaration
// change enough that importing TUs must rebuild?".
//
// The implementation therefore prefers structural hashing for decl kinds where
// we can explain the semantic boundary precisely, and falls back to DeclInfo
// hash only when we do not yet have a bespoke impact model.
//
//===----------------------------------------------------------------------===//

#include "clang/AST/ASTContext.h"
#include "clang/AST/Attr.h"
#include "clang/AST/DeclCXX.h"
#include "clang/AST/DeclFriend.h"
#include "clang/AST/DeclTemplate.h"
#include "clang/AST/Expr.h"
#include "clang/AST/ExprConcepts.h"
#include "clang/AST/ODRHash.h"
#include "clang/AST/RecordLayout.h"
#include "clang/AST/RecursiveASTVisitor.h"
#include "clang/Lex/MacroImpact.h"
#include "clang/Lex/Preprocessor.h"
#include "clang/Serialization/ASTReader.h"
#include "clang/Serialization/ASTWriter.h"
#include "clang/Serialization/DeclImpact.h"
#include "clang/Serialization/ModuleFile.h"
#include "llvm/ADT/FoldingSet.h"
#include "llvm/ADT/ScopeExit.h"
#include "llvm/ADT/SmallPtrSet.h"
#include "llvm/Support/SaveAndRestore.h"

using namespace clang;

std::string
clang::serialization::getFunctionLookupScope(const DeclContext *DC) {
  if (!DC)
    return "*";
  if (const auto *Named = dyn_cast<NamedDecl>(DC->getRedeclContext())) {
    // Diagnostic printing may omit an inline namespace depending on the
    // current lookup state. Impact scopes must retain it on both sides of a
    // query, including when two inline namespaces contain the same name.
    PrintingPolicy Policy(Named->getASTContext().getLangOpts());
    // preferred_name is diagnostic sugar and is omitted from named-module
    // BMIs. It must not affect scopes, including nested template arguments.
    Policy.UsePreferredNames = false;
    Policy.SuppressInlineNamespace =
        llvm::to_underlying(PrintingPolicy::SuppressInlineNamespaceMode::None);
    std::string Scope;
    llvm::raw_string_ostream OS(Scope);
    Named->printQualifiedName(OS, Policy);
    return Scope;
  }
  return "";
}

const RecordDecl *
clang::serialization::getImportedRecordDecl(const RecordDecl *D) {
  if (const auto *Def = D->getDefinition(); Def && Def->isFromASTFile())
    return Def;
  for (const auto *Redecl = D->getMostRecentDecl(); Redecl;
       Redecl = Redecl->getPreviousDecl())
    if (Redecl->isFromASTFile())
      return Redecl;
  return nullptr;
}

const CXXRecordDecl *clang::serialization::getClassImpactInstantiationPattern(
    const CXXRecordDecl *D) {
  if (const auto *Pattern = D->getTemplateInstantiationPattern())
    return Pattern;
  // The record underlying Outer<int>::Inner<U> is a template declaration,
  // not a ClassTemplateSpecializationDecl. Its origin is on the template.
  if (const auto *Template = D->getDescribedClassTemplate())
    if (!Template->isMemberSpecialization())
      if (const auto *From = Template->getInstantiatedFromMemberTemplate())
        return From->getTemplatedDecl();
  if (const auto *Partial = dyn_cast<ClassTemplatePartialSpecializationDecl>(D))
    if (!Partial->isMemberSpecialization())
      return Partial->getInstantiatedFromMember();
  return nullptr;
}

uint64_t clang::serialization::getTypeCategoryImpact(const TagDecl *D) {
  llvm::FoldingSetNodeID ID;
  // class and struct have the same category; enum scopedness is independently
  // observable even when no definition is needed.
  ID.AddBoolean(D->isUnion());
  ID.AddBoolean(D->isEnum());
  ID.AddBoolean(D->isInterface());
  const auto *Enum = dyn_cast<EnumDecl>(D);
  ID.AddBoolean(Enum && Enum->isScoped());
  return ID.computeStableHash64();
}

const FunctionDecl *clang::serialization::getImportedFunctionLookupDecl(
    const FunctionDecl *D, const DeclContext *Scope) {
  const FunctionDecl *Imported = nullptr;
  if (Scope)
    Scope = Scope->getRedeclContext()->getPrimaryContext();
  for (const auto *Redecl = D->getMostRecentDecl(); Redecl;
       Redecl = Redecl->getPreviousDecl())
    if (Redecl->isFromASTFile() &&
        (!Scope || Scope->InEnclosingNamespaceSetOf(
                       Redecl->getDeclContext()->getRedeclContext())))
      Imported = Redecl;
  return Imported;
}

namespace {

// Sema::DeclareGlobalAllocationFunction makes these exact signatures visible
// even when their declarations are only reachable through an imported module.
// Placement, nothrow and class-specific overloads do not get that treatment.
static bool hasImplicitGlobalAllocationSignature(const FunctionDecl *FD) {
  if (!FD->isOverloadedOperator() ||
      !FD->getDeclContext()->getRedeclContext()->isTranslationUnit() ||
      FD->getDescribedFunctionTemplate())
    return false;
  auto Op = FD->getOverloadedOperator();
  bool Delete = Op == OO_Delete || Op == OO_Array_Delete;
  if (!Delete && Op != OO_New && Op != OO_Array_New)
    return false;
  const auto *Proto = FD->getType()->getAs<FunctionProtoType>();
  if (!Proto || Proto->isVariadic() || !Proto->getNumParams())
    return false;
  const ASTContext &Ctx = FD->getASTContext();
  unsigned I = 1;
  if (Delete && Ctx.getLangOpts().SizedDeallocation &&
      I < Proto->getNumParams() &&
      Ctx.hasSameUnqualifiedType(Proto->getParamType(I), Ctx.getSizeType()))
    ++I;
  if (Ctx.getLangOpts().AlignedAllocation && I < Proto->getNumParams() &&
      Proto->getParamType(I)->isAlignValT())
    ++I;
  return I == Proto->getNumParams();
}

static const FunctionDecl *
getExplicitImportedFunctionDecl(const FunctionDecl *FD) {
  for (const auto *D = FD->getMostRecentDecl(); D; D = D->getPreviousDecl())
    if (D->isFromASTFile() && !D->isImplicit())
      return D;
  return nullptr;
}

// Canonical redeclarations can be chosen differently after lazy loading or
// header merging. An exported imported declaration keeps the entity visible
// even when another partition supplies a non-exported redeclaration.
static bool isImportedFunctionLookupVisible(
    const FunctionDecl *FD, const DeclContext *Scope = nullptr,
    llvm::function_ref<bool(const Decl *)> IsVisibleModule = {}) {
  if (hasImplicitGlobalAllocationSignature(FD)) {
    // Purely implicit declarations are fixed compiler inputs, not provider
    // overloads. Their lazy creation/promotion must not affect the fingerprint.
    // Explicit replacements still contribute their full imported interface.
    return getExplicitImportedFunctionDecl(FD) != nullptr;
  }
  if (Scope)
    Scope = Scope->getRedeclContext()->getPrimaryContext();
  return llvm::any_of(FD->redecls(), [&](const FunctionDecl *D) {
    return D->isFromASTFile() &&
           // A friend in a lazily loaded class specialization does not make
           // the namespace's ordinary declaration visible. Associated-class
           // ADL considers friends separately, without a namespace scope.
           (!Scope || !Scope->isFileContext() ||
            !D->getLexicalDeclContext()->isRecord()) &&
           (!Scope || Scope->InEnclosingNamespaceSetOf(
                          D->getDeclContext()->getRedeclContext())) &&
           (!D->isInvisibleOutsideTheOwningModule() ||
            D->isInExportDeclContext()) &&
           (!IsVisibleModule || IsVisibleModule(D));
  });
}

// DeclImpact intentionally models consumer-visible semantic changes more
// precisely than DeclIdentity. The helpers below try to build a structural hash
// for decl kinds where we can say "this declaration still has the same
// identity, but these semantics changed in a way that should rebuild users".
// When a decl kind does not have a dedicated structural model yet, the writer
// falls back to the existing DeclInfo hash so every tracked decl still gets a
// stable impact entry in the per-module table.

static bool isInClassTemplateSpecializationContext(const DeclContext *DC) {
  while (DC) {
    if (isa<ClassTemplateSpecializationDecl>(DC))
      return true;
    DC = DC->getParent();
  }
  return false;
}

static ODRHash makeDeclImpactHasher(const Decl *D) {
  assert(D && "Expected a declaration");
  const ASTContext &Context = D->getASTContext();
  ODRHash::ProfileMode Mode =
      Context.getLangOpts().ModuleRebuildIgnoreLineMacroImpact
          ? ODRHash::ProfileMode::NormalizeBuiltinLine
          : ODRHash::ProfileMode::Full;
  return ODRHash(Context, Mode, /*NormalizeTemplateParameters=*/true);
}

static void finalizeStructuralDeclImpactHash(const Decl *D, ODRHash &Hasher,
                                             uint64_t &Result) {
  llvm::FoldingSetNodeID ID;
  ID.AddInteger(D->getKind());
  ID.AddInteger(Hasher.CalculateHash64());
  Result = ID.computeStableHash64();
}

static const FunctionDecl *
getFunctionPatternForImpactHash(const FunctionDecl *FD) {
  if (!FD)
    return nullptr;
  if (const auto *Pattern = FD->getTemplateInstantiationPattern())
    return Pattern;
  return FD;
}

static bool hasBodyVisibleForImplicitInstantiation(const FunctionDecl *FD) {
  if (!FD)
    return false;

  // A function-template pattern supplies the body for its implicit
  // specializations. Likewise, a function declared in a dependent context can
  // become a member of an implicitly instantiated class specialization. These
  // bodies are consumer-visible even though a definition in a named-module
  // purview is not implicitly inline. A non-template friend has namespace
  // semantic scope, but is instantiated from its lexical class template.
  return FD->getDescribedFunctionTemplate() ||
         FD->getDeclContext()->isDependentContext() ||
         FD->getLexicalDeclContext()->isDependentContext() ||
         FD->getTemplateSpecializationKind() == TSK_ImplicitInstantiation;
}

static bool shouldIncludeFunctionBodyInImpactHash(const FunctionDecl *FD) {
  FD = getFunctionPatternForImpactHash(FD);
  return FD &&
         (FD->isInlineSpecified() || FD->isInlined() || FD->isConstexpr() ||
          FD->isConsteval() || hasBodyVisibleForImplicitInstantiation(FD));
}

static const Stmt *getFunctionBodyForImpactHash(const FunctionDecl *FD) {
  const FunctionDecl *Definition = nullptr;
  if (!FD || !FD->hasBody(Definition) || !Definition ||
      Definition->isLateTemplateParsed())
    return nullptr;

  if (!shouldIncludeFunctionBodyInImpactHash(Definition))
    return nullptr;

  return Definition->getBody();
}

static void addImpactHashBits(ODRHash &Hasher, uint64_t Value) {
  Hasher.AddInteger(Value);
}

// ODRHash::AddDecl hashes the declaration name and template arguments, not
// its enclosing scope. Lookup must distinguish equally spelled declarations
// in different namespaces/classes and named modules.
static void addLookupScopeImpact(ODRHash &Hasher, const Decl *D) {
  llvm::FoldingSetNodeID ID;
  ID.AddString(serialization::getFunctionLookupScope(D->getDeclContext()));
  // Global-module declarations can be merged from several header copies.
  // Their containing BMI is physical provenance, not semantic ownership.
  const Decl *Owner = D;
  if (const auto *RD = dyn_cast<CXXRecordDecl>(Owner)) {
    if (const auto *Pattern = RD->getTemplateInstantiationPattern())
      Owner = Pattern;
  } else if (const auto *FD = dyn_cast<FunctionDecl>(Owner)) {
    if (const auto *Pattern = FD->getTemplateInstantiationPattern())
      Owner = Pattern;
  } else if (const auto *VD = dyn_cast<VarDecl>(Owner)) {
    if (const auto *Pattern = VD->getTemplateInstantiationPattern())
      Owner = Pattern;
  } else if (const auto *ED = dyn_cast<EnumDecl>(Owner)) {
    if (const auto *Pattern = ED->getTemplateInstantiationPattern())
      Owner = Pattern;
  } else if (const auto *ParentRD =
                 dyn_cast<CXXRecordDecl>(Owner->getDeclContext())) {
    if (const auto *Pattern = ParentRD->getTemplateInstantiationPattern())
      Owner = Pattern;
  }
  if (const auto *M = Owner->getOwningModuleForLinkage())
    ID.AddString(M->getPrimaryModuleInterfaceName());
  addImpactHashBits(Hasher, ID.computeStableHash64());
}

static void addFriendshipImpact(ODRHash &Hasher, const CXXRecordDecl *RD) {
  for (const auto *Friend : RD->friends()) {
    Hasher.AddSubDecl(Friend);
    if (const auto *D = Friend->getFriendDecl()) {
      addLookupScopeImpact(Hasher, D);
      if (const auto *Template = dyn_cast<TemplateDecl>(D)) {
        Hasher.AddTemplateParameterList(Template->getTemplateParameters());
        D = Template->getTemplatedDecl();
      }
      if (const auto *Value = dyn_cast<ValueDecl>(D))
        Hasher.AddQualType(Value->getType());
    } else if (const auto *Info = Friend->getFriendType()) {
      if (const auto *Tag = Info->getType()->getAsTagDecl())
        addLookupScopeImpact(Hasher, Tag);
    }
  }
}

static void addLayoutAttributeImpact(ODRHash &Hasher, const Decl *D) {
  Hasher.AddBoolean(D->hasAttr<PackedAttr>());
  Hasher.AddBoolean(D->hasAttr<NoUniqueAddressAttr>());
  Hasher.AddBoolean(D->hasAttr<MSStructAttr>());
  const auto *MaxAlign = D->getAttr<MaxFieldAlignmentAttr>();
  Hasher.AddBoolean(MaxAlign);
  if (MaxAlign)
    addImpactHashBits(Hasher, MaxAlign->getAlignment());
  unsigned NumAlignments = 0;
  for (const auto *Align : D->specific_attrs<AlignedAttr>()) {
    ++NumAlignments;
    Hasher.AddBoolean(Align->isAlignmentDependent());
    if (!Align->isAlignmentDependent())
      addImpactHashBits(Hasher, Align->getAlignment(D->getASTContext()));
    Hasher.AddBoolean(Align->isAlignmentExpr());
    if (Align->isAlignmentExpr()) {
      const Expr *E = Align->getAlignmentExpr();
      Hasher.AddBoolean(E);
      if (E)
        Hasher.AddStmt(E);
    } else {
      Hasher.AddQualType(Align->getAlignmentType()->getType());
    }
  }
  addImpactHashBits(Hasher, NumAlignments);
}

static void addABIAndSemaAttributesImpact(ODRHash &Hasher, const Decl *D) {
  SmallVector<StringRef, 2> AbiTags;
  for (const auto *A : D->specific_attrs<AbiTagAttr>())
    for (StringRef Tag : A->tags())
      AbiTags.push_back(Tag);
  llvm::sort(AbiTags);
  addImpactHashBits(Hasher, AbiTags.size());
  for (StringRef Tag : AbiTags) {
    llvm::FoldingSetNodeID ID;
    ID.AddString(Tag);
    addImpactHashBits(Hasher, ID.computeStableHash64());
  }
  if (const auto *Asm = D->getAttr<AsmLabelAttr>()) {
    Hasher.AddBoolean(true);
    llvm::FoldingSetNodeID ID;
    ID.AddString(Asm->getLabel());
    addImpactHashBits(Hasher, ID.computeStableHash64());
  } else {
    Hasher.AddBoolean(false);
  }
  if (const auto *Vis = D->getAttr<VisibilityAttr>()) {
    Hasher.AddBoolean(true);
    addImpactHashBits(Hasher, static_cast<unsigned>(Vis->getVisibility()));
  } else {
    Hasher.AddBoolean(false);
  }
  if (const auto *Sec = D->getAttr<SectionAttr>()) {
    Hasher.AddBoolean(true);
    llvm::FoldingSetNodeID ID;
    ID.AddString(Sec->getName());
    addImpactHashBits(Hasher, ID.computeStableHash64());
  } else {
    Hasher.AddBoolean(false);
  }
  Hasher.AddBoolean(D->hasAttr<WeakAttr>());
  Hasher.AddBoolean(D->hasAttr<DLLImportAttr>());
  Hasher.AddBoolean(D->hasAttr<DLLExportAttr>());
  Hasher.AddBoolean(D->hasAttr<DeprecatedAttr>());
  Hasher.AddBoolean(D->hasAttr<UnavailableAttr>());
  Hasher.AddBoolean(D->hasAttr<WarnUnusedResultAttr>());
  if (const auto *FD = dyn_cast<FunctionDecl>(D)) {
    Hasher.AddBoolean(FD->hasAttr<AlwaysInlineAttr>());
    Hasher.AddBoolean(FD->hasAttr<NoInlineAttr>());
    Hasher.AddBoolean(FD->hasAttr<ConstAttr>());
    Hasher.AddBoolean(FD->hasAttr<PureAttr>());
    Hasher.AddBoolean(FD->hasAttr<ReturnsNonNullAttr>());
    Hasher.AddBoolean(FD->hasAttr<ErrorAttr>());
    unsigned NumEnableIf = 0;
    for (const auto *EI : FD->specific_attrs<EnableIfAttr>()) {
      ++NumEnableIf;
      Hasher.AddStmt(EI->getCond());
    }
    addImpactHashBits(Hasher, NumEnableIf);
    unsigned NumDiagIf = 0;
    for (const auto *DI : FD->specific_attrs<DiagnoseIfAttr>()) {
      ++NumDiagIf;
      addImpactHashBits(Hasher, static_cast<unsigned>(DI->getDefaultSeverity()));
      Hasher.AddStmt(DI->getCond());
    }
    addImpactHashBits(Hasher, NumDiagIf);
    for (const auto *Param : FD->parameters()) {
      Hasher.AddBoolean(Param->hasAttr<LifetimeBoundAttr>());
      Hasher.AddBoolean(Param->hasAttr<NoEscapeAttr>());
    }
  } else if (const auto *VD = dyn_cast<VarDecl>(D)) {
    addLayoutAttributeImpact(Hasher, VD);
    if (const auto *TLS = VD->getAttr<TLSModelAttr>()) {
      Hasher.AddBoolean(true);
      llvm::FoldingSetNodeID ID;
      ID.AddString(TLS->getModel());
      addImpactHashBits(Hasher, ID.computeStableHash64());
    } else {
      Hasher.AddBoolean(false);
    }
  }
}

static void addRecordLayoutImpact(ODRHash &Hasher, const RecordDecl *Record) {
  // ODRHash's record model omits alignment attributes and effective layout
  // facts. Dependent patterns have no layout yet; completed records do.
  // Dependent records still expose layout attributes on the pattern and its
  // fields, even though there is no instantiated layout to hash yet.
  addLayoutAttributeImpact(Hasher, Record);
  for (const auto *Field : Record->fields())
    addLayoutAttributeImpact(Hasher, Field);
  Hasher.AddBoolean(Record->isDependentContext());
  if (Record->isDependentContext())
    return;
  const ASTRecordLayout &Layout =
      Record->getASTContext().getASTRecordLayout(Record);
  addImpactHashBits(Hasher, Layout.getSize().getQuantity());
  addImpactHashBits(Hasher, Layout.getDataSize().getQuantity());
  addImpactHashBits(Hasher, Layout.getAlignment().getQuantity());
  addImpactHashBits(Hasher, Layout.getPreferredAlignment().getQuantity());
  for (unsigned I = 0; I != Layout.getFieldCount(); ++I)
    addImpactHashBits(Hasher, Layout.getFieldOffset(I));
  if (const auto *CXXRecord = dyn_cast<CXXRecordDecl>(Record)) {
    addImpactHashBits(Hasher, Layout.getNonVirtualSize().getQuantity());
    addImpactHashBits(Hasher, Layout.getNonVirtualAlignment().getQuantity());
    for (const auto &Base : CXXRecord->bases())
      if (!Base.isVirtual())
        addImpactHashBits(
            Hasher,
            Layout.getBaseClassOffset(Base.getType()->getAsCXXRecordDecl())
                .getQuantity());
    for (const auto &Base : CXXRecord->vbases())
      addImpactHashBits(
          Hasher,
          Layout.getVBaseClassOffset(Base.getType()->getAsCXXRecordDecl())
              .getQuantity());
  }
}

struct ReaderLookupImpacts;
static ASTReader &getTypeHashSource(ReaderLookupImpacts &P);
static ASTWriter &getTypeHashSource(ASTWriter &Writer) { return Writer; }

// The written type can name an unchanged alias whose underlying type changed.
// Include the canonical type and its DeclInfo discriminators in value interfaces.
template <class Provider>
static void addSemanticTypeImpact(Provider &P, ODRHash &Hasher, const Decl *D,
                                  QualType T) {
  // Dependent sugar can carry a substitution requirement that its canonical
  // type no longer spells (e.g. an alias template that discards an argument).
  // Equivalent dependent types can be canonical in one AST and sugared in
  // another (e.g. a replayed constructor's dependent exception specification).
  // Always profile the substitution recipe on both sides.
  if (T->isInstantiationDependentType())
    Hasher.AddQualType(T);
  addImpactHashBits(Hasher, serialization::getSemanticTypeHash(
                                getTypeHashSource(P), D, T));
}

template <class Provider>
static void
addFunctionSignatureImpact(Provider &P, ODRHash &Hasher, const FunctionDecl *FD,
                           bool ForLookup = false, bool ImportedOnly = false,
                           bool NormalizeDeducedReturn = false);

template <class ImpactProvider>
static bool addConstraintImpact(ImpactProvider &Writer, ODRHash &Hasher,
                                const Expr *Constraint);
template <class ImpactProvider>
static bool
addTemplateParameterListConstraintImpact(ImpactProvider &Writer,
                                         ODRHash &Hasher,
                                         const TemplateParameterList *Params);

static bool addLegacyRecordDefinitionImpact(ASTWriter &Writer, ODRHash &Hasher,
                                            const RecordDecl *Record,
                                            bool AsSubobject = false) {
  // ODRHash::AddCXXRecordDecl includes member function bodies. Complete-type
  // users need the member interface and layout, not unrelated implementations.
  // Build the member list explicitly, including specialization contexts which
  // ODRHash otherwise skips.
  Hasher.AddDecl(Record);
  if (!AsSubobject)
    Hasher.AddBoolean(Record->hasAttr<FinalAttr>());
  addImpactHashBits(Hasher, unsigned(Record->getTagKind()));
  SmallVector<const Decl *, 16> Members;
  for (const Decl *Member : Record->decls()) {
    if (!ODRHash::isSubDeclToBeProcessed(Member, Record))
      continue;
    const auto *Method = dyn_cast<CXXMethodDecl>(Member);
    if (const auto *Template = dyn_cast<FunctionTemplateDecl>(Member))
      Method = dyn_cast<CXXMethodDecl>(Template->getTemplatedDecl());
    // A field's ordinary member API does not affect its containing object.
    // Retain construction, destruction, assignment and virtual interfaces:
    // these can change implicit special members, traits and the ABI.
    if (AsSubobject && Method &&
        !isa<CXXConstructorDecl, CXXDestructorDecl>(Method) &&
        !Method->isVirtual() && Method->getOverloadedOperator() != OO_Equal)
      continue;
    Members.push_back(Member);
  }
  addImpactHashBits(Hasher, Members.size());
  for (const Decl *Member : Members) {
    const auto *Function = dyn_cast<FunctionDecl>(Member);
    if (const auto *Template = dyn_cast<FunctionTemplateDecl>(Member)) {
      Hasher.AddTemplateParameterList(Template->getTemplateParameters());
      Function = Template->getTemplatedDecl();
    }
    if (const auto *Value = dyn_cast<ValueDecl>(Member);
        isa<FieldDecl, VarDecl>(Member)) {
      // Initializer values belong to actual initialization/constant reads.
      // Keep the interface and initializer presence (which affects traits).
      Hasher.AddDecl(Value);
      addImpactHashBits(Hasher, Value->getKind());
      addSemanticTypeImpact(Writer, Hasher, Value, Value->getType());
      addImpactHashBits(Hasher, Value->getAccess());
      if (const auto *Field = dyn_cast<FieldDecl>(Value)) {
        Hasher.AddBoolean(Field->isMutable());
        Hasher.AddBoolean(Field->isBitField());
        if (Field->isBitField()) {
          const Expr *BW = Field->getBitWidth();
          Hasher.AddStmt(BW);
          if (BW && !BW->isValueDependent())
            addImpactHashBits(Hasher, Field->getBitWidthValue());
          else if (BW && !addConstraintImpact(Writer, Hasher, BW))
            return false;
        }
        Hasher.AddBoolean(Field->hasInClassInitializer());
      } else {
        const auto *Var = cast<VarDecl>(Value);
        Hasher.AddBoolean(Var->isConstexpr());
        Hasher.AddBoolean(Var->isInline());
        Hasher.AddBoolean(Var->hasInit());
        addImpactHashBits(Hasher, Var->getStorageClass());
        addImpactHashBits(Hasher, Var->getTLSKind());
      }
      continue;
    }
    if (!Function) {
      Hasher.AddSubDecl(Member);
      continue;
    }
    addFunctionSignatureImpact(Writer, Hasher, Function);
    addImpactHashBits(Hasher, Function->getAccess());
    SmallVector<AssociatedConstraint, 1> Constraints;
    Function->getAssociatedConstraints(Constraints);
    addImpactHashBits(Hasher, Constraints.size());
    for (const AssociatedConstraint &Constraint : Constraints)
      Hasher.AddStmt(Constraint.ConstraintExpr);
    for (const ParmVarDecl *Param : Function->parameters())
      Hasher.AddBoolean(Param->hasDefaultArg());
  }
  if (const auto *CXXRecord = dyn_cast<CXXRecordDecl>(Record)) {
    const auto *Template = CXXRecord->getDescribedClassTemplate();
    Hasher.AddBoolean(Template);
    if (Template)
      Hasher.AddTemplateParameterList(Template->getTemplateParameters());
    addImpactHashBits(Hasher, CXXRecord->getNumBases());
    for (const auto &Base : CXXRecord->bases()) {
      addSemanticTypeImpact(Writer, Hasher, CXXRecord, Base.getType());
      Hasher.AddBoolean(Base.isVirtual());
      addImpactHashBits(Hasher, Base.getAccessSpecifierAsWritten());
    }
  }
  // ODRHash's sub-declaration filter omits nested tags and class templates.
  // Their presence is observable by failed member lookup and requires checks.
  // Nested record definitions have their own dependencies: their layout must
  // not invalidate consumers that only use the enclosing record.
  for (const Decl *Member : Record->decls()) {
    if (Member->isImplicit())
      continue;
    if (const auto *Nested = dyn_cast<RecordDecl>(Member)) {
      Hasher.AddDecl(Nested);
      addImpactHashBits(Hasher, Nested->getAccess());
      Hasher.AddBoolean(Nested->getDefinition());
    } else if (const auto *Enum = dyn_cast<EnumDecl>(Member)) {
      Hasher.AddDecl(Enum);
      addImpactHashBits(Hasher, Enum->getAccess());
      Hasher.AddBoolean(Enum->isScoped());
      Hasher.AddBoolean(Enum->isFixed());
      Hasher.AddQualType(Enum->getIntegerType());
      const auto *Def = Enum->getDefinition();
      Hasher.AddBoolean(Def);
      // Unscoped enumerators participate in enclosing-class member lookup,
      // but their values belong to the enum's own impact dependency.
      if (Def && !Enum->isScoped())
        for (const auto *Enumerator : Def->enumerators())
          Hasher.AddDecl(Enumerator);
    } else if (const auto *Template = dyn_cast<ClassTemplateDecl>(Member)) {
      Hasher.AddDecl(Template);
      addImpactHashBits(Hasher, Template->getAccess());
      Hasher.AddTemplateParameterList(Template->getTemplateParameters());
      Hasher.AddBoolean(Template->getTemplatedDecl()->getDefinition());
      if (AsSubobject)
        continue;
      if (!addTemplateParameterListConstraintImpact(
              Writer, Hasher, Template->getTemplateParameters()))
        return false;
      SmallVector<AssociatedConstraint, 1> Constraints;
      Template->getAssociatedConstraints(Constraints);
      addImpactHashBits(Hasher, Constraints.size());
      for (const AssociatedConstraint &Constraint : Constraints)
        if (!addConstraintImpact(Writer, Hasher, Constraint.ConstraintExpr))
          return false;
    }
  }
  addRecordLayoutImpact(Hasher, Record);
  return true;
}

// The record impact is exclusively structural. In particular, neither a
// member count nor static variables, methods or nested tags belong here.
static bool addRecordDefinitionImpact(ASTWriter &Writer, ODRHash &Hasher,
                                      const RecordDecl *Record,
                                      bool AsSubobject = false) {
  Hasher.AddDecl(Record);
  addImpactHashBits(Hasher, unsigned(Record->getTagKind()));
  for (const FieldDecl *Field : Record->fields()) {
    Hasher.AddDecl(Field);
    addSemanticTypeImpact(Writer, Hasher, Field, Field->getType());
    Hasher.AddBoolean(Field->isMutable());
    Hasher.AddBoolean(Field->isBitField());
    if (Field->isBitField()) {
      const Expr *BW = Field->getBitWidth();
      Hasher.AddStmt(BW);
      if (BW && !BW->isValueDependent())
        addImpactHashBits(Hasher, Field->getBitWidthValue());
      else if (BW && !addConstraintImpact(Writer, Hasher, BW))
        return false;
    }
  }
  if (const auto *RD = dyn_cast<CXXRecordDecl>(Record))
    for (const auto &Base : RD->bases()) {
      addSemanticTypeImpact(Writer, Hasher, RD, Base.getType());
      Hasher.AddBoolean(Base.isVirtual());
    }
  addRecordLayoutImpact(Hasher, Record);
  return true;
}

static bool returnDeclImpactCycleSentinel(uint64_t &Result) {
  Result = serialization::DeclImpactCycleSentinel;
  return true;
}

static QualType getWrittenDeducedReturnType(const FunctionDecl *FD);

static const DeclRefExpr *getNullTestedMethod(const Expr *Address,
                                              const Expr *Null) {
  if (!isa<CXXNullPtrLiteralExpr>(Null->IgnoreParenImpCasts()))
    return nullptr;
  const auto *Op = dyn_cast<UnaryOperator>(Address->IgnoreParenImpCasts());
  if (!Op || Op->getOpcode() != UO_AddrOf ||
      !Op->getType()->isMemberFunctionPointerType())
    return nullptr;
  const auto *Ref = dyn_cast<DeclRefExpr>(Op->getSubExpr()->IgnoreParens());
  const auto *Method = Ref ? dyn_cast<CXXMethodDecl>(Ref->getDecl()) : nullptr;
  // Deducing a return type can instantiate the definition even without a call.
  if (!Method || !getWrittenDeducedReturnType(Method).isNull() ||
      Method->getDescribedFunctionTemplate() ||
      Method->getPrimaryTemplate() || Method->getTrailingRequiresClause())
    return nullptr;
  return Ref;
}

template <class ImpactProvider>
class ConstraintImpactVisitor
    : public RecursiveASTVisitor<ConstraintImpactVisitor<ImpactProvider>> {
  using Base = RecursiveASTVisitor<ConstraintImpactVisitor<ImpactProvider>>;
  ImpactProvider &Writer;
  ODRHash &Hasher;
  bool SawDeclImpactCycle = false;
  const DeclRefExpr *NullTestedMethod = nullptr;

  bool addDeclImpact(const Decl *D) {
    if (!D)
      return true;

    D = D->getCanonicalDecl();
    // Constraint expressions can remain textually unchanged while referenced
    // concepts evolve underneath them. Fold both the referenced decl identity
    // and its current impact so query mode sees semantic changes as impact
    // churn instead of looking like a stale-but-equal constraint spelling.
    Hasher.AddDecl(D);
    Hasher.AddBoolean(true);
    uint64_t Impact = Writer.getDeclImpactHash(D);
    if (serialization::isDeclImpactCycleSentinel(Impact)) {
      SawDeclImpactCycle = true;
      return false;
    }
    addImpactHashBits(Hasher, Impact);
    return true;
  }

public:
  ConstraintImpactVisitor(ImpactProvider &Writer, ODRHash &Hasher)
      : Writer(Writer), Hasher(Hasher) {}

  bool VisitConceptReference(ConceptReference *CR) {
    if (!CR)
      return true;
    const auto *Named = dyn_cast_or_null<ConceptDecl>(
        CR->getNamedConcept().getAsTemplateDecl());
    return addDeclImpact(CR->getFoundDecl()) &&
           (!Named || addDeclImpact(Named));
  }

  bool TraverseBinaryOperator(BinaryOperator *E,
                              typename Base::DataRecursionQueue *Queue = nullptr) {
    if (!E->isEqualityOp())
      return Base::TraverseBinaryOperator(E, Queue);
    const DeclRefExpr *Ref = getNullTestedMethod(E->getLHS(), E->getRHS());
    if (!Ref)
      Ref = getNullTestedMethod(E->getRHS(), E->getLHS());
    llvm::SaveAndRestore<const DeclRefExpr *> Saved(NullTestedMethod, Ref);
    return Base::TraverseBinaryOperator(E, nullptr);
  }

  bool VisitDeclRefExpr(DeclRefExpr *E) {
    const auto *D = E->getDecl();
    if (E == NullTestedMethod) {
      // Comparing a resolved member function pointer with nullptr observes its
      // declaration. Following its body back to the enclosing class ABI makes
      // a constructor constraint depend on itself. Continue traversing the
      // qualifier and template arguments, which can have their own inputs.
      const auto *Method = cast<CXXMethodDecl>(D);
      addLookupScopeImpact(Hasher, Method);
      addImpactHashBits(Hasher, E->getFoundDecl()->getAccess());
      addFunctionSignatureImpact(Writer, Hasher, Method);
      return true;
    }
    if (const auto *Enumerator = dyn_cast<EnumConstantDecl>(D))
      return addDeclImpact(cast<EnumDecl>(Enumerator->getDeclContext()));
    if (const auto *Var = dyn_cast<VarDecl>(D); Var && Var->hasGlobalStorage())
      return addDeclImpact(Var);
    if (isa<FunctionDecl>(D))
      return addDeclImpact(D);
    return true;
  }

  bool VisitOverloadExpr(OverloadExpr *E) {
    SmallVector<const Decl *, 4> Candidates;
    for (const NamedDecl *ND : E->decls()) {
      ND = ND->getUnderlyingDecl();
      if (const auto *FT = dyn_cast<FunctionTemplateDecl>(ND))
        ND = FT->getTemplatedDecl();
      if (isa<FunctionDecl>(ND))
        Candidates.push_back(ND->getCanonicalDecl());
    }
    for (const Decl *C : Candidates)
      if (!addDeclImpact(C))
        return false;
    return true;
  }

  bool VisitTypedefType(TypedefType *T) {
    if (const auto *TD = T->getDecl())
      addSemanticTypeImpact(Writer, Hasher, TD, QualType(T, 0));
    return true;
  }

  bool VisitTemplateSpecializationType(TemplateSpecializationType *T) {
    if (const auto *TD = T->getTemplateName().getAsTemplateDecl()) {
      if (const auto *Alias = dyn_cast<TypeAliasTemplateDecl>(TD)) {
        if (!addDeclImpact(Alias))
          return false;
      } else if (const auto *CTD = dyn_cast<ClassTemplateDecl>(TD);
                 CTD && T->isDependentType()) {
        if (!addDeclImpact(CTD))
          return false;
      }
    }
    return true;
  }

  bool VisitUnaryExprOrTypeTraitExpr(UnaryExprOrTypeTraitExpr *E) {
    if (E->isArgumentType()) {
      QualType T = E->getArgumentType();
      if (!T.isNull() && !T->isDependentType()) {
        if (T->isArrayType())
          T = QualType(T->getBaseElementTypeUnsafe(), 0);
        if (const auto *Tag = T->getAsTagDecl())
          if (!addDeclImpact(Tag))
            return false;
      }
    }
    return true;
  }

  bool sawDeclImpactCycle() const { return SawDeclImpactCycle; }
};

template <class ImpactProvider>
static bool addConstraintImpact(ImpactProvider &Writer, ODRHash &Hasher,
                                const Expr *Constraint) {
  if (!Constraint) {
    Hasher.AddBoolean(false);
    return true;
  }

  // Constraint spelling remains part of the impact hash, but we also fold in
  // the impact of referenced concepts so that semantic changes behind a stable
  // constraint expression surface as DeclImpact changes rather than identity
  // churn.
  Hasher.AddBoolean(true);
  Hasher.AddStmt(Constraint);

  ConstraintImpactVisitor<ImpactProvider> Visitor(Writer, Hasher);
  if (!Visitor.TraverseStmt(const_cast<Expr *>(Constraint)))
    return !Visitor.sawDeclImpactCycle();
  return true;
}

template <class ImpactProvider>
static bool addAssociatedConstraintImpact(ImpactProvider &Writer,
                                          ODRHash &Hasher,
                                          const FunctionDecl *FD) {
  llvm::SmallVector<AssociatedConstraint, 1> Constraints;
  FD->getAssociatedConstraints(Constraints);
  addImpactHashBits(Hasher, Constraints.size());
  for (const AssociatedConstraint &Constraint : Constraints)
    if (!addConstraintImpact(Writer, Hasher, Constraint.ConstraintExpr))
      return false;
  return true;
}

template <class ImpactProvider>
static bool addTemplateParameterConstraintImpact(ImpactProvider &Writer,
                                                 ODRHash &Hasher,
                                                 const NamedDecl *Param);

template <class ImpactProvider>
static bool
addTemplateParameterListConstraintImpact(ImpactProvider &Writer,
                                         ODRHash &Hasher,
                                         const TemplateParameterList *Params) {
  if (!Params) {
    addImpactHashBits(Hasher, 0);
    return true;
  }

  addImpactHashBits(Hasher, Params->size());
  for (const NamedDecl *Param : *Params)
    if (!addTemplateParameterConstraintImpact(Writer, Hasher, Param))
      return false;
  return true;
}

template <class ImpactProvider>
static bool addTemplateParameterConstraintImpact(ImpactProvider &Writer,
                                                 ODRHash &Hasher,
                                                 const NamedDecl *Param) {
  // Template parameter constraints are recorded with a tiny kind tag first so
  // the impact hash can distinguish type / non-type / template-template
  // parameters without needing a second serialized schema beside ODRHash.
  if (!Param) {
    addImpactHashBits(Hasher, 0);
    return true;
  }

  if (const auto *TTP = dyn_cast<TemplateTypeParmDecl>(Param)) {
    addImpactHashBits(Hasher, 1);
    llvm::SmallVector<AssociatedConstraint, 1> Constraints;
    TTP->getAssociatedConstraints(Constraints);
    addImpactHashBits(Hasher, Constraints.size());
    for (const AssociatedConstraint &Constraint : Constraints)
      if (!addConstraintImpact(Writer, Hasher, Constraint.ConstraintExpr))
        return false;
    return true;
  }

  if (const auto *NTTP = dyn_cast<NonTypeTemplateParmDecl>(Param)) {
    addImpactHashBits(Hasher, 2);
    llvm::SmallVector<AssociatedConstraint, 1> Constraints;
    NTTP->getAssociatedConstraints(Constraints);
    addImpactHashBits(Hasher, Constraints.size());
    for (const AssociatedConstraint &Constraint : Constraints)
      if (!addConstraintImpact(Writer, Hasher, Constraint.ConstraintExpr))
        return false;
    return true;
  }

  if (const auto *TTP = dyn_cast<TemplateTemplateParmDecl>(Param)) {
    addImpactHashBits(Hasher, 3);
    if (!addTemplateParameterListConstraintImpact(Writer, Hasher,
                                                  TTP->getTemplateParameters()))
      return false;
    if (TTP->isExpandedParameterPack()) {
      addImpactHashBits(Hasher, TTP->getNumExpansionTemplateParameters());
      for (unsigned I = 0, E = TTP->getNumExpansionTemplateParameters(); I != E;
           ++I)
        if (!addTemplateParameterListConstraintImpact(
                Writer, Hasher, TTP->getExpansionTemplateParameters(I)))
          return false;
    } else {
      addImpactHashBits(Hasher, 0);
    }
    return true;
  }

  addImpactHashBits(Hasher, 4);
  return true;
}

template <class ImpactProvider>
static bool addEffectiveTemplateDefaultArgsImpact(
    ImpactProvider &Writer, ODRHash &Hasher,
    const RedeclarableTemplateDecl *Template) {
  if (!Template)
    return true;
  const TemplateParameterList *Params =
      Template->getMostRecentDecl()->getTemplateParameters();
  if (!Params)
    return true;
  addImpactHashBits(Hasher, Params->size());
  for (const NamedDecl *Param : *Params) {
    if (const auto *TTP = dyn_cast<TemplateTypeParmDecl>(Param)) {
      Hasher.AddBoolean(TTP->hasDefaultArgument());
      if (TTP->hasDefaultArgument()) {
        const TemplateArgument &Arg = TTP->getDefaultArgument().getArgument();
        if (Arg.getKind() == TemplateArgument::Type)
          addSemanticTypeImpact(Writer, Hasher, TTP, Arg.getAsType());
        else
          Hasher.AddTemplateArgument(Arg);
      }
    } else if (const auto *NTTP = dyn_cast<NonTypeTemplateParmDecl>(Param)) {
      Hasher.AddBoolean(NTTP->hasDefaultArgument());
      if (NTTP->hasDefaultArgument()) {
        const TemplateArgumentLoc &Loc = NTTP->getDefaultArgument();
        if (const Expr *E = Loc.getSourceExpression()) {
          if (!addConstraintImpact(Writer, Hasher, E))
            return false;
        } else {
          Hasher.AddTemplateArgument(Loc.getArgument());
        }
      }
    } else if (const auto *TTTP = dyn_cast<TemplateTemplateParmDecl>(Param)) {
      Hasher.AddBoolean(TTTP->hasDefaultArgument());
      if (TTTP->hasDefaultArgument())
        Hasher.AddTemplateArgument(TTTP->getDefaultArgument().getArgument());
    }
  }
  return true;
}

static const FunctionDecl *getFunctionInterfaceDecl(const FunctionDecl *FD,
                                                    bool ImportedOnly) {
  if (ImportedOnly && hasImplicitGlobalAllocationSignature(FD))
    if (const auto *Explicit = getExplicitImportedFunctionDecl(FD))
      return Explicit;
  FD = FD->getMostRecentDecl();
  // The consumer can add a definition or default arguments to an imported
  // declaration. Those local additions are fixed by its source and do not
  // exist in the query AST; compare only the imported redeclarations.
  while (ImportedOnly && !FD->isFromASTFile() && FD->getPreviousDecl())
    FD = FD->getPreviousDecl();
  return FD;
}

static QualType getWrittenDeducedReturnType(const FunctionDecl *FD) {
  const auto *Pattern = getFunctionPatternForImpactHash(FD);
  if (const auto *Info = Pattern->getTypeSourceInfo()) {
    QualType Return = Info->getType()->castAs<FunctionType>()->getReturnType();
    if (Return->getContainedAutoType())
      return Return;
  }
  return {};
}

static FunctionProtoType::ExceptionSpecInfo
getWrittenExceptionSpec(const FunctionDecl *FD) {
  // Instantiation/evaluation updates FunctionDecl::getType(), including for
  // imported declarations. The pattern's written specification is the stable
  // recipe; retain the instance's parameter and return types separately.
  const auto *Pattern = getFunctionPatternForImpactHash(FD);
  if (const auto *Info = Pattern->getTypeSourceInfo())
    if (const auto *Proto = Info->getType()->getAs<FunctionProtoType>()) {
      auto Spec = Proto->getExceptionSpecInfo();
      if (Spec.Type != EST_Unevaluated && Spec.Type != EST_Uninstantiated)
        return Spec;
    }
  return {};
}

static bool hasImplicitExceptionSpec(const FunctionDecl *FD) {
  return (FD->isDefaulted() || isa<CXXDestructorDecl>(FD)) &&
         getWrittenExceptionSpec(FD).Type == EST_None;
}

template <class Provider>
static void addFunctionSignatureImpact(Provider &P, ODRHash &Hasher,
                                       const FunctionDecl *FD, bool ForLookup,
                                       bool ImportedOnly,
                                       bool NormalizeDeducedReturn) {
  // Hash semantic types directly: AddFunctionDecl also
  // hashes parameter names, and skips several specialization contexts.
  FD = getFunctionInterfaceDecl(FD, ImportedOnly);
  Hasher.AddDecl(FD);
  addImpactHashBits(Hasher, FD->getKind());
  QualType SignatureType = FD->getType();
  // Provider class summaries must retain resolved exception specifications:
  // a subobject's cached specialization may already have evaluated a constant
  // that the consumer will never evaluate again. Normalize only live/replayed
  // lookup, whose semantic inputs are recorded separately below.
  if (ForLookup && (ImportedOnly || NormalizeDeducedReturn))
    if (const auto *Proto = SignatureType->getAs<FunctionProtoType>()) {
      auto EPI = Proto->getExtProtoInfo();
      EPI.ExceptionSpec = getWrittenExceptionSpec(FD);
      SignatureType = FD->getASTContext().getFunctionType(
          Proto->getReturnType(), Proto->getParamTypes(), EPI);
      Hasher.AddBoolean(hasImplicitExceptionSpec(FD));
    }
  // Using an instantiated member can deduce its return type in the consumer,
  // while query only loads the declaration from the provider. Compare the
  // written placeholder on both sides; the deduction's definition is tracked
  // separately by addFunctionInterfaceImpact below.
  if (NormalizeDeducedReturn)
    if (QualType Return = getWrittenDeducedReturnType(FD); !Return.isNull())
      if (const auto *Proto = SignatureType->getAs<FunctionProtoType>())
        SignatureType = FD->getASTContext().getFunctionType(
            Return, Proto->getParamTypes(), Proto->getExtProtoInfo());
  // A failed requires-expression can depend only on the candidate set.
  // Include nested callback types and the contexts of its parameter types.
  addSemanticTypeImpact(P, Hasher, FD, SignatureType);
  if (const auto *Proto = SignatureType->getAs<FunctionProtoType>()) {
    Hasher.AddBoolean(Proto->isVariadic());
    addImpactHashBits(Hasher, Proto->getRefQualifier());
    addImpactHashBits(Hasher, Proto->getExceptionSpecType());
    Hasher.AddBoolean(Proto->getNoexceptExpr());
    if (const Expr *E = Proto->getNoexceptExpr())
      Hasher.AddStmt(E);
  }
  addImpactHashBits(Hasher, FD->getStorageClass());
  Hasher.AddBoolean(FD->isDeleted());
  Hasher.AddBoolean(FD->isExplicitlyDefaulted());
  Hasher.AddBoolean(FD->isVirtualAsWritten());
  if (const auto *Method = dyn_cast<CXXMethodDecl>(FD)) {
    Hasher.AddBoolean(Method->isExplicitObjectMemberFunction());
    Hasher.AddBoolean(Method->isVirtual());
  }
  Hasher.AddBoolean(FD->isPureVirtual());
  Hasher.AddBoolean(FD->hasAttr<FinalAttr>());
  Hasher.AddBoolean(FD->isConstexpr());
  Hasher.AddBoolean(FD->isConsteval());
  addABIAndSemaAttributesImpact(Hasher, FD);
  const ExplicitSpecifier Explicit = ExplicitSpecifier::getFromDecl(FD);
  Hasher.AddBoolean(Explicit.isSpecified());
  Hasher.AddBoolean(Explicit.isExplicit());
  Hasher.AddBoolean(Explicit.getExpr());
  if (const Expr *E = Explicit.getExpr())
    Hasher.AddStmt(E);
  addImpactHashBits(Hasher, FD->param_size());
}

template <class Provider>
static bool tryComputeTypeAliasTemplateDeclImpactHash(
    Provider &P, const TypeAliasTemplateDecl *D, uint64_t &Result);

// Substitution can fail inside an alias even when its result is always void.
// Follow the written arguments as well as each alias definition, including
// aliases in default template arguments. Visit shared definitions only once.
class CandidateAliasVisitor : public RecursiveASTVisitor<CandidateAliasVisitor> {
  llvm::SmallPtrSet<const TypeAliasTemplateDecl *, 8> Seen;

public:
  SmallVector<const TypeAliasTemplateDecl *, 4> Aliases;

  bool VisitTemplateSpecializationType(TemplateSpecializationType *T) {
    if (!T->isInstantiationDependentType())
      return true;
    auto *Alias = dyn_cast_or_null<TypeAliasTemplateDecl>(
        T->getTemplateName().getAsTemplateDecl());
    if (!Alias || !Seen.insert(Alias->getCanonicalDecl()).second)
      return true;
    Aliases.push_back(Alias);
    return TraverseDecl(Alias);
  }
};

template <class ImpactProvider>
static bool addFunctionInterfaceImpact(
    ImpactProvider &Writer, ODRHash &Hasher, const FunctionDecl *FD,
    bool ForLookup = false, bool ImportedOnly = false,
    bool ForBody = false) {
  FD = getFunctionInterfaceDecl(FD, ImportedOnly);
  // Live consumer/query lookup and deferred references in a template body
  // need the stable deduction recipe. Provider-only class summaries already
  // have a fixed AST; keep their operation interfaces independent of bodies.
  // In particular a conversion's body depends on its class ABI, so adding it
  // back into that class's property summary would manufacture a cycle.
  bool ReplayedLookup = ForLookup && (ImportedOnly || ForBody);
  addFunctionSignatureImpact(Writer, Hasher, FD, ForLookup, ImportedOnly,
                             ReplayedLookup);
  if (const Expr *ExplicitExpr = ExplicitSpecifier::getFromDecl(FD).getExpr())
    if (!addConstraintImpact(Writer, Hasher, ExplicitExpr))
      return false;
  const auto *Pattern = getFunctionPatternForImpactHash(FD);
  if (Pattern->isDependentContext()) {
    CandidateAliasVisitor Visitor;
    Visitor.TraverseType(Pattern->getType());
    if (const auto *Template = Pattern->getDescribedFunctionTemplate())
      for (NamedDecl *Param : *Template->getTemplateParameters())
        Visitor.TraverseDecl(Param);
    for (const auto *Alias : Visitor.Aliases) {
      uint64_t Impact;
      if (!tryComputeTypeAliasTemplateDeclImpactHash(Writer, Alias, Impact) ||
          serialization::isDeclImpactCycleSentinel(Impact))
        return false;
      addImpactHashBits(Hasher, Impact);
    }
  }
  if (ReplayedLookup) {
    // A stable recipe still needs its semantic inputs. Explicit noexcept can
    // read imported constants/functions; implicit special-member noexcept is
    // determined by the class's subobjects and operation interfaces. Provider
    // class summaries omit this back-edge to their own class.
    if (!addConstraintImpact(Writer, Hasher,
                             getWrittenExceptionSpec(FD).NoexceptExpr))
      return false;
    if (hasImplicitExceptionSpec(FD)) {
      // Defaulted comparisons can be non-member friends. Their exception
      // specification also observes ordinary comparison operators on fields,
      // which are intentionally absent from the special-member summary.
      bool Comparison =
          FD->isOverloadedOperator() && FD->getOverloadedOperator() != OO_Equal;
      auto AddClass = [&](const CXXRecordDecl *RD) {
        uint64_t Impact = Writer.getClassObservationImpactHash(
            RD, Comparison ? "legacy_record" : "class_property");
        if (serialization::isDeclImpactCycleSentinel(Impact))
          return false;
        addImpactHashBits(Hasher, Impact);
        return true;
      };
      if (const auto *Method = dyn_cast<CXXMethodDecl>(FD)) {
        if (!AddClass(Method->getParent()))
          return false;
      } else {
        for (const auto *Param : FD->parameters())
          if (const auto *RD =
                  Param->getType().getNonReferenceType()->getAsCXXRecordDecl())
            if (!AddClass(RD))
              return false;
      }
    }
  }
  if (ReplayedLookup && !getWrittenDeducedReturnType(FD).isNull()) {
    // Changing the body (or its semantic inputs) can change the deduced
    // return type even in decltype/requires, without an emitted call. Use the
    // provider's pattern impact rather than the consumer's instantiated body.
    const auto *Pattern =
        getFunctionPatternForImpactHash(FD)->getCanonicalDecl();
    uint64_t Impact = Writer.getDeclImpactHash(Pattern);
    if (serialization::isDeclImpactCycleSentinel(Impact))
      return false;
    addImpactHashBits(Hasher, Impact);
  }
  if (ForLookup)
    // Default argument availability affects viability; its value only matters
    // when a call actually consumes that argument.
    for (const ParmVarDecl *Param : FD->parameters())
      Hasher.AddBoolean(Param->hasDefaultArg());
  const auto *Template = FD->getDescribedFunctionTemplate();
  Hasher.AddBoolean(Template);
  if (Template) {
    Hasher.AddTemplateParameterList(Template->getTemplateParameters());
    if (!addTemplateParameterListConstraintImpact(
            Writer, Hasher, Template->getTemplateParameters()))
      return false;
    if (!addEffectiveTemplateDefaultArgsImpact(Writer, Hasher, Template))
      return false;

    // Reachable explicit specializations can replace an implicit
    // instantiation even when they are not exported. Include them in the
    // primary template's interface so private templates referenced by exported
    // bodies observe additions too. Unused specialization bodies and cached
    // implicit instantiations do not affect candidate selection.
    SmallVector<uint64_t, 4> SpecializationImpacts;
    for (const auto *Spec : Template->getSpecializationsForInterface()) {
      // A consumer definition can replace the imported specialization in the
      // specialization set. Recover its provider declaration before filtering.
      if (ImportedOnly)
        Spec = getFunctionInterfaceDecl(Spec, true);
      if (Spec->getTemplateSpecializationKind() != TSK_ExplicitSpecialization ||
          (ImportedOnly && !Spec->isFromASTFile()))
        continue;
      ODRHash SpecHasher = makeDeclImpactHasher(Spec);
      addFunctionSignatureImpact(Writer, SpecHasher, Spec, ForLookup,
                                 ImportedOnly);
      addImpactHashBits(SpecHasher,
                        serialization::getSpecializationArgumentHash(
                            getTypeHashSource(Writer), Spec));
      if (!addAssociatedConstraintImpact(Writer, SpecHasher, Spec))
        return false;
      SpecializationImpacts.push_back(SpecHasher.CalculateHash64());
    }
    llvm::sort(SpecializationImpacts);
    addImpactHashBits(Hasher, SpecializationImpacts.size());
    for (uint64_t Impact : SpecializationImpacts)
      addImpactHashBits(Hasher, Impact);
  }
  return addAssociatedConstraintImpact(Writer, Hasher, FD);
}

static bool hasMemberLookupDefinition(ReaderLookupImpacts &P,
                                      const TagDecl *Tag);

static bool hasMemberLookupDefinition(ASTWriter &, const TagDecl *Tag) {
  return Tag->getDefinition();
}

// This is a fingerprint of lookup inputs, not an implementation of C++
// lookup. Keeping the complete named base graph handles hiding, diamonds and
// using paths without pretending DeclContext::lookup performs Sema lookup.
// Changes may invalidate conservatively, but an unchanged fingerprint proves
// those inputs (including absence) unchanged in the same consumer context.
template <class Provider>
static uint64_t computeMemberLookupImpact(
    Provider &P, const CXXRecordDecl *Record, DeclarationName Name,
    bool ImportedOnly = false,
    bool ForBody = false) {
  llvm::SmallPtrSet<const CXXRecordDecl *, 16> Active;
  llvm::DenseMap<const CXXRecordDecl *, uint64_t> Memo;
  auto Visit = [&](auto &&Visit, const CXXRecordDecl *RD) -> uint64_t {
    RD = RD->getDefinition();
    if (!RD)
      return serialization::DeclImpactCycleSentinel;
    if (auto It = Memo.find(RD); It != Memo.end())
      return It->second;
    if (!Active.insert(RD).second)
      return serialization::DeclImpactCycleSentinel;
    llvm::scope_exit Pop([&] { Active.erase(RD); });
    ODRHash H = makeDeclImpactHasher(RD);
    H.AddDecl(RD);
    H.AddDeclarationName(Name);
    addLookupScopeImpact(H, RD);
    SmallVector<uint64_t, 8> Candidates;
    bool NeedsFriendship = false;
    for (const NamedDecl *D : RD->lookup(Name)) {
      if (D->isImplicit() && !isa<UsingShadowDecl, IndirectFieldDecl>(D))
        continue;
      if (D->getAccess() != AS_public)
        NeedsFriendship = true;
      // Out-of-line member definitions can be added in this consumer's
      // partition. Select the imported redeclaration before hashing both its
      // scope and interface, just as the query AST will see it.
      if (ImportedOnly) {
        if (const auto *Template = dyn_cast<FunctionTemplateDecl>(D))
          D = getFunctionInterfaceDecl(Template->getTemplatedDecl(), true)
                  ->getDescribedFunctionTemplate();
        else if (const auto *FD = dyn_cast<FunctionDecl>(D))
          D = getFunctionInterfaceDecl(FD, true);
        else if (const auto *VD = dyn_cast<VarDecl>(D)) {
          // ODR-use can instantiate a static member definition in this TU.
          // Its module ownership/access metadata need not be represented in
          // exactly the same way as the imported in-class declaration.
          VD = VD->getMostRecentDecl();
          while (!VD->isFromASTFile() && VD->getPreviousDecl())
            VD = VD->getPreviousDecl();
          D = VD;
        } else if (const auto *Tag = dyn_cast<TagDecl>(D)) {
          for (const auto *Redecl = Tag->getMostRecentDecl(); Redecl;
               Redecl = Redecl->getPreviousDecl())
            if (Redecl->isFromASTFile()) {
              D = Redecl;
              break;
            }
        }
      }
      ODRHash C = makeDeclImpactHasher(D);
      C.AddDecl(D);
      addLookupScopeImpact(C, D);
      addImpactHashBits(C, D->getKind());
      addImpactHashBits(C, D->getAccess());
      if (const auto *Shadow = dyn_cast<UsingShadowDecl>(D)) {
        D = Shadow->getTargetDecl();
        C.AddDecl(D);
        addLookupScopeImpact(C, D);
        addImpactHashBits(C, D->getAccess());
      }
      if (const auto *Template = dyn_cast<FunctionTemplateDecl>(D))
        D = Template->getTemplatedDecl();
      if (const auto *FD = dyn_cast<FunctionDecl>(D)) {
        if (!addFunctionInterfaceImpact(P, C, FD, true, ImportedOnly,
                                        ForBody))
          return serialization::DeclImpactCycleSentinel;
      } else if (const auto *Value = dyn_cast<ValueDecl>(D)) {
        // Instantiating a static member's out-of-line definition can replace
        // the in-class declaration in lookup. Their type sugar differs even
        // though the substituted semantic type and member interface agree.
        addSemanticTypeImpact(P, C, Value, Value->getType().getCanonicalType());
        if (const auto *VD = dyn_cast<VarDecl>(Value)) {
          C.AddBoolean(VD->isStaticDataMember());
          C.AddBoolean(VD->isConstexpr());
        }
        if (const auto *Field = dyn_cast<FieldDecl>(Value)) {
          C.AddBoolean(Field->isMutable());
          C.AddBoolean(Field->isBitField());
        } else if (const auto *IFD = dyn_cast<IndirectFieldDecl>(Value)) {
          if (const auto *Field = IFD->getAnonField()) {
            C.AddBoolean(Field->isMutable());
            C.AddBoolean(Field->isBitField());
          }
        }
      } else if (const auto *TD = dyn_cast<TypedefNameDecl>(D)) {
        addSemanticTypeImpact(P, C, TD, TD->getUnderlyingType());
      } else if (const auto *Tag = dyn_cast<TagDecl>(D)) {
        addImpactHashBits(C, serialization::getTypeCategoryImpact(Tag));
        // A nested class of a class template may only be completed by a use
        // in the consumer. Its pattern determines whether a definition is
        // available; the instance's current completion state is not an input
        // to member lookup. Explicit specializations keep their own definition.
        if (const auto *RD = dyn_cast<CXXRecordDecl>(Tag))
          if (const auto *Pattern = RD->getTemplateInstantiationPattern())
            Tag = Pattern;
        if (const auto *ED = dyn_cast<EnumDecl>(Tag))
          if (const auto *Pattern = ED->getTemplateInstantiationPattern())
            Tag = Pattern;
        // An implementation unit can complete an imported nested forward
        // declaration. Only provider definitions are available to query mode;
        // the unchanged consumer will supply its own definition again.
        C.AddBoolean(hasMemberLookupDefinition(P, Tag));
      } else if (const auto *Using = dyn_cast<UsingDecl>(D)) {
        C.AddNestedNameSpecifier(Using->getQualifier());
        C.AddBoolean(Using->hasTypename());
      } else {
        // Templates, unresolved using declarations and extension declarations
        // need their own replay recipes. Never turn failure into not_found.
        return serialization::DeclImpactCycleSentinel;
      }
      Candidates.push_back(C.CalculateHash64());
    }
    llvm::sort(Candidates);
    Candidates.erase(std::unique(Candidates.begin(), Candidates.end()),
                     Candidates.end());
    if (NeedsFriendship || Candidates.empty())
      addFriendshipImpact(H, RD);
    addImpactHashBits(H, Candidates.size());
    for (uint64_t C : Candidates)
      addImpactHashBits(H, C);
    addImpactHashBits(H, RD->getNumBases());
    for (const auto &Base : RD->bases()) {
      addSemanticTypeImpact(P, H, RD, Base.getType());
      H.AddBoolean(Base.isVirtual());
      addImpactHashBits(H, Base.getAccessSpecifier());
      const auto *B = Base.getType()->getAsCXXRecordDecl();
      if (!B)
        return serialization::DeclImpactCycleSentinel;
      uint64_t Impact = Visit(Visit, B);
      if (serialization::isDeclImpactCycleSentinel(Impact))
        return Impact;
      addImpactHashBits(H, Impact);
    }
    uint64_t Result = H.CalculateHash64();
    Memo[RD] = Result;
    return Result;
  };
  return Visit(Visit, Record);
}

static const VarDecl *getVarDeclForImpactHash(const VarDecl *VD);
static const VarTemplateDecl *getVarTemplateForImpactHash(const VarDecl *VD);
static bool shouldIncludeVarInitInImpactHash(const VarDecl *VD);

static bool addVariableInterfaceImpact(ASTWriter &Writer, ODRHash &Hasher,
                                       const VarDecl *VD) {
  Hasher.AddDeclarationName(VD->getDeclName());
  SmallVector<AssociatedConstraint, 1> Constraints;
  if (const auto *Template = getVarTemplateForImpactHash(VD))
    Template->getAssociatedConstraints(Constraints);
  addImpactHashBits(Hasher, Constraints.size());
  for (const AssociatedConstraint &Constraint : Constraints)
    if (!addConstraintImpact(Writer, Hasher, Constraint.ConstraintExpr))
      return false;
  addSemanticTypeImpact(Writer, Hasher, VD, VD->getType());
  Hasher.AddBoolean(VD->isInline());
  Hasher.AddBoolean(VD->isConstexpr());
  Hasher.AddBoolean(VD->hasConstantInitialization());
  Hasher.AddBoolean(VD->hasAttr<ConstInitAttr>());
  Hasher.AddBoolean(VD->isStaticLocal());
  Hasher.AddBoolean(VD->isStaticDataMember());
  Hasher.AddBoolean(VD->hasGlobalStorage());
  Hasher.AddBoolean(VD->hasExternalStorage());
  Hasher.AddBoolean(VD->getTLSKind() != VarDecl::TLS_None);
  Hasher.AddBoolean(VD->getTLSKind() == VarDecl::TLS_Dynamic);
  addABIAndSemaAttributesImpact(Hasher, VD);
  return true;
}

class ReferencedImpactVisitor
    : public RecursiveASTVisitor<ReferencedImpactVisitor> {
  ASTWriter &Writer;
  ODRHash &Hasher;
  llvm::SmallPtrSet<const Decl *, 16> Seen;
  SmallVectorImpl<const Decl *> *Dependencies;
  const ASTContext &Context;
  bool InterfaceOnly = false;
  bool PreserveDependentDefaultValues = false;
  llvm::SmallPtrSet<const Decl *, 16> SeenInterfaces;
  llvm::SmallPtrSet<const Decl *, 16> SeenSubobjects;

  bool addReference(const Decl *D) {
    D = D->getCanonicalDecl();
    if (!Seen.insert(D).second)
      return true;
    Hasher.AddDecl(D);
    if (Dependencies) {
      Dependencies->push_back(D);
      return true;
    }
    uint64_t Impact = Writer.getReferencedDeclImpactHash(D);
    if (serialization::isDeclImpactCycleSentinel(Impact))
      return false;
    addImpactHashBits(Hasher, Impact);
    return true;
  }

public:
  ReferencedImpactVisitor(ASTWriter &Writer, ODRHash &Hasher,
                          const ASTContext &Context,
                          SmallVectorImpl<const Decl *> *Dependencies = nullptr)
      : Writer(Writer), Hasher(Hasher), Dependencies(Dependencies),
        Context(Context) {}

  bool TraverseInitListExpr(InitListExpr *E,
                            DataRecursionQueue *Queue = nullptr) {
    // The syntactic form omits default member initializers. Walk the resolved
    // initializer, without visiting unrelated implicit declarations twice.
    if (!E->isSemanticForm() && E->getSemanticForm())
      E = E->getSemanticForm();
    return TraverseSynOrSemInitListExpr(E, Queue) &&
           (!E->hasArrayFiller() || TraverseStmt(E->getArrayFiller()));
  }

  bool addDecl(const Decl *D) {
    if (const auto *FD = dyn_cast_or_null<FunctionDecl>(D))
      return addFunction(FD);
    if (const auto *VD = dyn_cast_or_null<VarDecl>(D);
        VD && !isa<ParmVarDecl>(VD))
      return addVariable(VD);
    if (!D || !Seen.insert(D->getCanonicalDecl()).second)
      return true;
    Hasher.AddDecl(D->getCanonicalDecl());
    uint64_t Impact = Writer.getDeclImpactHash(D);
    if (serialization::isDeclImpactCycleSentinel(Impact))
      return false;
    addImpactHashBits(Hasher, Impact);
    return true;
  }

  bool addFunction(const FunctionDecl *FD) {
    if (InterfaceOnly)
      return !SeenInterfaces.insert(FD->getCanonicalDecl()).second ||
             addFunctionInterfaceImpact(Writer, Hasher, FD);
    return addReference(FD);
  }

  bool addFunctionDefinition(const FunctionDecl *FD) {
    if (!addFunctionInterfaceImpact(Writer, Hasher, FD))
      return false;

    const auto *Pattern = getFunctionPatternForImpactHash(FD);
    // Cache the stable pattern once, and separately follow the references
    // resolved by this use. Unused cached specializations do not affect it.
    if (Pattern != FD && !addReference(Pattern))
      return false;
    const Stmt *Body = getFunctionBodyForImpactHash(FD);
    Hasher.AddBoolean(Body);
    if (!Body)
      return true;
    if (Pattern == FD)
      Hasher.AddStmt(Body);

    if (const auto *Method = dyn_cast<CXXMethodDecl>(FD);
        Method && !Method->isStatic()) {
      uint64_t ABI = Writer.getClassObservationImpactHash(Method->getParent(),
                                                          "class_abi");
      if (serialization::isDeclImpactCycleSentinel(ABI))
        return false;
      addImpactHashBits(Hasher, ABI);
    }
    const FunctionDecl *Definition = nullptr;
    FD->hasBody(Definition);
    if (const auto *Ctor = dyn_cast_or_null<CXXConstructorDecl>(Definition)) {
      addImpactHashBits(Hasher, Ctor->getNumCtorInitializers());
      for (const CXXCtorInitializer *Init : Ctor->inits()) {
        Hasher.AddBoolean(Init->isAnyMemberInitializer());
        if (const FieldDecl *Member = Init->getAnyMember())
          Hasher.AddDecl(Member);
        else if (const auto *TSI = Init->getTypeSourceInfo())
          Hasher.AddQualType(TSI->getType());
        Hasher.AddStmt(Init->getInit());
        if (!TraverseStmt(Init->getInit()))
          return false;
      }
    }
    if (const auto *Destructor = dyn_cast<CXXDestructorDecl>(FD)) {
      // Member and base cleanup is not represented by statements in a
      // destructor body, including an implicitly defined/defaulted body.
      const auto *Record = Destructor->getParent();
      if (!Record->isUnion())
        for (const auto *Field : Record->fields())
          if (!addDestruction(Field->getType()))
            return false;
      for (const auto &Base : Record->bases())
        if (!addDestruction(Base.getType()))
          return false;
      for (const auto &Base : Record->vbases())
        if (!addDestruction(Base.getType()))
          return false;
    }
    return TraverseStmt(const_cast<Stmt *>(Body));
  }

  bool addDestruction(QualType T) {
    if (!T.isNull() && T.isDestructedType() == QualType::DK_cxx_destructor)
      if (const auto *Record =
              T->getBaseElementTypeUnsafe()->getAsCXXRecordDecl())
        if (const auto *Destructor = Record->getDestructor())
          return addFunction(Destructor);
    return true;
  }

  bool addVariable(const VarDecl *VD) {
    VD = getVarDeclForImpactHash(VD);
    if (InterfaceOnly)
      return !SeenInterfaces.insert(VD->getCanonicalDecl()).second ||
             addVariableInterfaceImpact(Writer, Hasher, VD);
    return addReference(VD);
  }

  bool addVariableDefinition(const VarDecl *VD) {
    VD = getVarDeclForImpactHash(VD);
    if (!addVariableInterfaceImpact(Writer, Hasher, VD))
      return false;
    bool HasInit = shouldIncludeVarInitInImpactHash(VD);
    Hasher.AddBoolean(HasInit);
    if (!HasInit)
      return true;
    Hasher.AddStmt(VD->getInit());
    return TraverseStmt(const_cast<Expr *>(VD->getInit()));
  }

  bool addType(QualType T) {
    if (T.isNull())
      return true;
    if (const auto *AT = T->getAsArrayTypeUnsafe())
      return addType(AT->getElementType());
    if (const auto *TT = T->getAs<TagType>())
      return addDecl(TT->getDecl());
    return true;
  }

  bool addSubobjectType(QualType T) {
    if (T.isNull())
      return true;
    if (const auto *AT = T->getAsArrayTypeUnsafe())
      return addSubobjectType(AT->getElementType());
    const auto *Record = T->getAsRecordDecl();
    if (!Record)
      return addType(T);
    if (!SeenSubobjects.insert(Record->getCanonicalDecl()).second)
      return true;
    Hasher.AddDecl(Record);
    uint64_t Impact = Writer.getSubobjectDeclImpactHash(Record);
    if (serialization::isDeclImpactCycleSentinel(Impact))
      return false;
    addImpactHashBits(Hasher, Impact);
    return true;
  }

  void addConversionInterface(QualType T) {
    if (!T.isNull() && T->isPointerType())
      T = T->getPointeeType();
    const auto *Record = T.isNull() ? nullptr : T->getAsCXXRecordDecl();
    if (!Record || !SeenInterfaces.insert(Record->getCanonicalDecl()).second)
      return;
    Hasher.AddDecl(Record);
    Record = Record->getDefinition();
    Hasher.AddBoolean(Record);
    if (!Record)
      return;
    // Unevaluated casts still observe inheritance and polymorphism, but do
    // not use subobject offsets or the sizes of unrelated data members.
    Hasher.AddBoolean(Record->isPolymorphic());
    addImpactHashBits(Hasher, Record->getNumBases());
    for (const auto &Base : Record->bases()) {
      Hasher.AddQualType(Base.getType());
      Hasher.AddBoolean(Base.isVirtual());
      addImpactHashBits(Hasher, Base.getAccessSpecifier());
      addConversionInterface(Base.getType());
    }
  }

  bool VisitDeclStmt(DeclStmt *S) {
    for (const Decl *D : S->decls()) {
      if (const auto *SA = dyn_cast<StaticAssertDecl>(D)) {
        Hasher.AddBoolean(SA->isFailed());
        if (const Expr *E = SA->getAssertExpr()) {
          Hasher.AddStmt(E);
          if (!TraverseStmt(const_cast<Expr *>(E)))
            return false;
        }
      } else if (const auto *TND = dyn_cast<TypedefNameDecl>(D)) {
        addSemanticTypeImpact(Writer, Hasher, TND, TND->getUnderlyingType());
      } else if (const auto *VD = dyn_cast<VarDecl>(D)) {
        addSemanticTypeImpact(Writer, Hasher, VD, VD->getType());
        Hasher.AddBoolean(VD->isConstexpr());
        Hasher.AddBoolean(VD->isStaticLocal());
        addImpactHashBits(Hasher, VD->getTLSKind());
        addABIAndSemaAttributesImpact(Hasher, VD);
      } else if (const auto *ED = dyn_cast<EnumDecl>(D)) {
        if (const auto *Def = ED->getDefinition()) {
          addSemanticTypeImpact(Writer, Hasher, Def, Def->getIntegerType());
          for (const auto *ECD : Def->enumerators()) {
            Hasher.AddDeclarationName(ECD->getDeclName());
            llvm::FoldingSetNodeID ID;
            ECD->getInitVal().Profile(ID);
            addImpactHashBits(Hasher, ID.computeStableHash64());
          }
        }
      }
    }
    return true;
  }

  bool VisitLambdaExpr(LambdaExpr *E) {
    const CXXRecordDecl *Lambda = E->getLambdaClass();
    if (!Lambda)
      return true;
    Hasher.AddBoolean(E->isGenericLambda());
    Hasher.AddBoolean(E->isMutable());
    for (const auto &Cap : Lambda->captures()) {
      addImpactHashBits(Hasher, Cap.getCaptureKind());
      if (Cap.capturesVariable())
        Hasher.AddDecl(Cap.getCapturedVar());
    }
    if (const CXXMethodDecl *CallOp = E->getCallOperator()) {
      addFunctionSignatureImpact(Writer, Hasher, CallOp);
      if (const auto *FT = CallOp->getDescribedFunctionTemplate())
        Hasher.AddTemplateParameterList(FT->getTemplateParameters());
    }
    if (const Stmt *Body = E->getBody())
      Hasher.AddStmt(Body);
    return true;
  }

  bool VisitDeclRefExpr(DeclRefExpr *E) {
    if (NestedNameSpecifier Q = E->getQualifier();
        Q.getKind() == NestedNameSpecifier::Kind::Type)
      if (const auto *T = Q.getAsType())
        if (!addMemberLookup(T->getAsCXXRecordDecl(),
                             E->getDecl()->getDeclName()))
          return false;
    const ValueDecl *D = E->getDecl();
    if (const auto *ECD = dyn_cast<EnumConstantDecl>(D))
      return addDecl(dyn_cast<EnumDecl>(ECD->getDeclContext()));
    if (isa<FieldDecl>(D))
      return addDecl(dyn_cast<RecordDecl>(D->getDeclContext()));
    if (const auto *VD = dyn_cast<VarDecl>(D))
      return !VD->hasGlobalStorage() || addDecl(VD);
    if (isa<FunctionDecl>(D))
      return addDecl(D);
    return true;
  }

  bool addMemberLookup(const CXXRecordDecl *RD, DeclarationName Name) {
    if (!RD)
      return true;
    uint64_t Impact = computeMemberLookupImpact(
        Writer, RD, Name, /*ImportedOnly=*/false, Dependencies != nullptr);
    if (serialization::isDeclImpactCycleSentinel(Impact)) {
      // Explicit legacy protection for recipes not yet representable.
      Impact = Writer.getClassObservationImpactHash(RD, "legacy_record");
      if (serialization::isDeclImpactCycleSentinel(Impact))
        return false;
    }
    addImpactHashBits(Hasher, Impact);
    return true;
  }

  bool VisitMemberExpr(MemberExpr *E) {
    QualType Base = E->getBase()->getType();
    if (E->isArrow())
      Base = Base->getPointeeType();
    if (!addMemberLookup(Base->getAsCXXRecordDecl(),
                         E->getMemberNameInfo().getName()))
      return false;
    if (isa<FieldDecl, IndirectFieldDecl>(E->getMemberDecl()) &&
        !addDecl(dyn_cast<RecordDecl>(E->getMemberDecl()->getDeclContext())))
      return false;
    return !isa<FunctionDecl, VarDecl>(E->getMemberDecl()) ||
           addDecl(E->getMemberDecl());
  }

  bool VisitOverloadExpr(OverloadExpr *E) {
    // Definition-time lookup inside a module template can see declarations
    // that are not visible to importers. Keep those candidates in the body
    // impact rather than polluting the importer's visible lookup tables.
    SmallVector<uint64_t, 4> Impacts;
    for (const NamedDecl *Candidate : E->decls()) {
      if (const auto *Shadow = dyn_cast<UsingShadowDecl>(Candidate))
        Candidate = Shadow->getTargetDecl();
      if (const auto *Template = dyn_cast<FunctionTemplateDecl>(Candidate))
        Candidate = Template->getTemplatedDecl();
      if (const auto *FD = dyn_cast<FunctionDecl>(Candidate)) {
        uint64_t Impact =
            Writer.getFunctionLookupImpactHash(FD, Dependencies != nullptr);
        if (serialization::isDeclImpactCycleSentinel(Impact))
          return false;
        Impacts.push_back(Impact);
      }
    }
    llvm::sort(Impacts);
    addImpactHashBits(Hasher, Impacts.size());
    for (uint64_t Impact : Impacts)
      addImpactHashBits(Hasher, Impact);
    return true;
  }

  bool VisitCallExpr(CallExpr *E) {
    if (!PreserveDependentDefaultValues)
      return true;
    const auto *Overloads =
        dyn_cast<OverloadExpr>(E->getCallee()->IgnoreParenImpCasts());
    if (!Overloads)
      return true;
    // Dependent calls have not built CXXDefaultArgExpr nodes yet. Until
    // overload resolution can choose a candidate, preserve defaults that any
    // candidate could supply to this call's exception calculation.
    for (const NamedDecl *Candidate : Overloads->decls()) {
      Candidate = Candidate->getUnderlyingDecl();
      const auto *FD = dyn_cast<FunctionDecl>(Candidate);
      if (const auto *FT = dyn_cast<FunctionTemplateDecl>(Candidate))
        FD = FT->getTemplatedDecl();
      if (!FD)
        continue;
      FD = FD->getMostRecentDecl();
      for (unsigned I = E->getNumArgs(); I < FD->getNumParams(); ++I) {
        const auto *Param = FD->getParamDecl(I);
        if (!Param->hasDefaultArg() || Param->hasUnparsedDefaultArg())
          continue;
        const Expr *Default = Param->hasUninstantiatedDefaultArg()
                                  ? Param->getUninstantiatedDefaultArg()
                                  : Param->getDefaultArg();
        Hasher.AddStmt(Default);
        if (!TraverseStmt(const_cast<Expr *>(Default)))
          return false;
      }
    }
    return true;
  }

  bool VisitCXXConstructExpr(CXXConstructExpr *E) {
    return addFunction(E->getConstructor());
  }

  bool VisitCXXBindTemporaryExpr(CXXBindTemporaryExpr *E) {
    return addFunction(E->getTemporary()->getDestructor());
  }

  bool TraverseTypeLoc(TypeLoc TL, bool TraverseQualifier = true) {
    // Array bounds and template arguments in a type are constant-evaluated
    // even inside an otherwise unevaluated/discarded expression.
    llvm::SaveAndRestore<bool> Saved(InterfaceOnly, false);
    return RecursiveASTVisitor::TraverseTypeLoc(TL, TraverseQualifier);
  }

  bool TraverseDecltypeTypeLoc(DecltypeTypeLoc TL,
                               bool TraverseQualifier = true) {
    llvm::SaveAndRestore<bool> Saved(InterfaceOnly, true);
    return RecursiveASTVisitor::TraverseDecltypeTypeLoc(TL, TraverseQualifier);
  }

  bool TraverseStaticAssertDecl(StaticAssertDecl *D) {
    llvm::SaveAndRestore<bool> Saved(InterfaceOnly, false);
    return RecursiveASTVisitor::TraverseStaticAssertDecl(D);
  }

  bool TraverseConstantExpr(ConstantExpr *E,
                            DataRecursionQueue *Queue = nullptr) {
    llvm::SaveAndRestore<bool> Saved(InterfaceOnly, false);
    return RecursiveASTVisitor::TraverseConstantExpr(E, nullptr);
  }

  bool TraverseTemplateArgumentLoc(const TemplateArgumentLoc &Arg) {
    llvm::SaveAndRestore<bool> Saved(InterfaceOnly, false);
    return RecursiveASTVisitor::TraverseTemplateArgumentLoc(Arg);
  }

  bool TraverseUnaryExprOrTypeTraitExpr(UnaryExprOrTypeTraitExpr *E,
                                        DataRecursionQueue *Queue = nullptr) {
    // Bounds in a type operand can be evaluated, even though an expression
    // operand of sizeof/alignof is not. Do not defer children past this scope.
    llvm::SaveAndRestore<bool> Saved(InterfaceOnly,
                                     InterfaceOnly || !E->isArgumentType());
    return RecursiveASTVisitor::TraverseUnaryExprOrTypeTraitExpr(E, nullptr);
  }

  bool TraverseCXXNoexceptExpr(CXXNoexceptExpr *E,
                               DataRecursionQueue *Queue = nullptr) {
    llvm::SaveAndRestore<bool> Saved(InterfaceOnly, true);
    // Default arguments can change throwability without changing any called
    // declaration (for example, replacing a literal with a new-expression).
    // Keep the evaluated result, and retain dependent defaults until their
    // exception behavior can be evaluated in an instantiation.
    Hasher.AddBoolean(E->isValueDependent());
    if (!E->isValueDependent())
      Hasher.AddBoolean(E->getValue());
    llvm::SaveAndRestore<bool> SavedDefaults(PreserveDependentDefaultValues,
                                             PreserveDependentDefaultValues ||
                                                 E->isValueDependent());
    return RecursiveASTVisitor::TraverseCXXNoexceptExpr(E, nullptr);
  }

  bool TraverseIfStmt(IfStmt *S, DataRecursionQueue *Queue = nullptr) {
    auto Selected = S->getNondiscardedCase(Context);
    if (!Selected)
      return RecursiveASTVisitor::TraverseIfStmt(S, Queue);
    if (!WalkUpFromIfStmt(S) || !TraverseStmt(S->getInit()) ||
        !TraverseStmt(S->getConditionVariableDeclStmt()) ||
        !TraverseStmt(S->getCond()))
      return false;
    for (Stmt *Branch : {S->getThen(), S->getElse()}) {
      llvm::SaveAndRestore<bool> Saved(InterfaceOnly,
                                       InterfaceOnly || Branch != *Selected);
      if (!TraverseStmt(Branch))
        return false;
    }
    return true;
  }

  bool TraverseUnaryOperator(UnaryOperator *E,
                             DataRecursionQueue *Queue = nullptr) {
    // &*p evaluates p, without using the pointee's definition or layout.
    if (E->getOpcode() == UO_AddrOf)
      if (auto *Deref =
              dyn_cast<UnaryOperator>(E->getSubExpr()->IgnoreParens()))
        if (Deref->getOpcode() == UO_Deref)
          return TraverseStmt(Deref->getSubExpr(), Queue);
    return RecursiveASTVisitor::TraverseUnaryOperator(E, Queue);
  }

  bool VisitCXXDefaultArgExpr(CXXDefaultArgExpr *E) {
    // An unevaluated call still checks the argument interface (for example,
    // its exception specification), but does not consume its value.
    if (!InterfaceOnly || PreserveDependentDefaultValues)
      Hasher.AddStmt(E->getExpr());
    return TraverseStmt(E->getExpr());
  }

  bool VisitCXXDefaultInitExpr(CXXDefaultInitExpr *E) {
    if (!InterfaceOnly || PreserveDependentDefaultValues)
      Hasher.AddStmt(E->getExpr());
    return TraverseStmt(E->getExpr());
  }

  // TypeLoc traversal also visits the pointee in R*: naming R does not use
  // its definition. Record complete-type uses at their semantic operations.
  bool VisitVarDecl(VarDecl *D) {
    if (!InterfaceOnly && !addType(D->getType()))
      return false;
    // Scope-exit destruction is implicit in the AST. Record it independently
    // of the record's interface, which deliberately excludes member bodies.
    return isa<ParmVarDecl>(D) || !D->hasLocalStorage() ||
           addDestruction(D->getType());
  }

  bool VisitRequiresExpr(RequiresExpr *E) {
    Hasher.AddBoolean(E->isValueDependent());
    if (!E->isValueDependent())
      Hasher.AddBoolean(E->isSatisfied());
    return true;
  }

  bool VisitTypeTraitExpr(TypeTraitExpr *E) {
    if (isTypeTraitIndependentOfDefinition(E->getTrait())) {
      // The declaration's category can change (e.g. class to union) without
      // changing its name. Preserve that result, but not unrelated layout.
      Hasher.AddBoolean(E->isValueDependent());
      if (!E->isValueDependent())
        Hasher.AddBoolean(E->getBoolValue());
      return true;
    }
    for (const auto *Arg : E->getArgs()) {
      QualType T = Arg->getType().getNonReferenceType();
      if (const auto *RD = T->getAsRecordDecl()) {
        uint64_t Impact =
            Writer.getClassObservationImpactHash(RD, "class_property");
        if (serialization::isDeclImpactCycleSentinel(Impact))
          return false;
        addImpactHashBits(Hasher, Impact);
      }
    }
    return true;
  }

  bool VisitCXXNewExpr(CXXNewExpr *E) {
    return (InterfaceOnly || addType(E->getAllocatedType())) &&
           (!E->getOperatorNew() || addFunction(E->getOperatorNew()));
  }

  bool VisitCXXDeleteExpr(CXXDeleteExpr *E) {
    QualType Destroyed = E->getDestroyedType();
    if (!InterfaceOnly && !addType(Destroyed))
      return false;
    if (!Destroyed.isNull())
      if (const auto *RD = Destroyed->getAsCXXRecordDecl())
        if (const auto *Destructor = RD->getDestructor())
          if (!addFunction(Destructor))
            return false;
    return !E->getOperatorDelete() || addFunction(E->getOperatorDelete());
  }

  bool VisitBinaryOperator(BinaryOperator *E) {
    // Builtin pointer arithmetic only consumes the pointee layout when it is
    // evaluated. Still traverse its operands to retain interface dependencies
    // and constant-evaluated subexpressions in otherwise unevaluated contexts.
    if (InterfaceOnly)
      return true;
    if (E->isAdditiveOp() || E->getOpcode() == BO_AddAssign ||
        E->getOpcode() == BO_SubAssign)
      return addType(E->getLHS()->getType()->getPointeeType()) &&
             addType(E->getRHS()->getType()->getPointeeType());
    return true;
  }

  bool VisitUnaryOperator(UnaryOperator *E) {
    return InterfaceOnly || !E->isIncrementDecrementOp() ||
           addType(E->getSubExpr()->getType()->getPointeeType());
  }

  bool VisitCastExpr(CastExpr *E) {
    switch (E->getCastKind()) {
    case CK_DerivedToBase:
    case CK_UncheckedDerivedToBase:
    case CK_BaseToDerived:
    case CK_Dynamic:
      if (InterfaceOnly) {
        addConversionInterface(E->getType());
        addConversionInterface(E->getSubExpr()->getType());
        return true;
      }
      return addType(E->getType()->getPointeeType()) &&
             addType(E->getSubExpr()->getType()->getPointeeType());
    default:
      return true;
    }
  }

  bool VisitCXXTypeidExpr(CXXTypeidExpr *E) {
    return !E->isTypeOperand() ||
           addType(E->getTypeOperandSourceInfo()->getType());
  }

  bool VisitOffsetOfExpr(OffsetOfExpr *E) {
    return addType(E->getTypeSourceInfo()->getType());
  }

  bool VisitExpr(Expr *E) { return InterfaceOnly || addType(E->getType()); }

  bool VisitUnaryExprOrTypeTraitExpr(UnaryExprOrTypeTraitExpr *E) {
    return addType(E->getTypeOfArgument());
  }
};

static bool addReferencedImpacts(ASTWriter &Writer, ODRHash &Hasher,
                                 const Stmt *S, const ASTContext &Context) {
  ReferencedImpactVisitor Visitor(Writer, Hasher, Context);
  return Visitor.TraverseStmt(const_cast<Stmt *>(S));
}

static bool addRecordImpact(ASTWriter &Writer, ODRHash &Hasher,
                            const RecordDecl *Definition,
                            bool AsSubobject = false) {
  if (!addRecordDefinitionImpact(Writer, Hasher, Definition, AsSubobject))
    return false;
  ReferencedImpactVisitor Types(Writer, Hasher, Definition->getASTContext());
  for (const auto *Field : Definition->fields())
    if (!Types.addSubobjectType(Field->getType()))
      return false;
  if (const auto *CXXDef = dyn_cast<CXXRecordDecl>(Definition))
    for (const auto &Base : CXXDef->bases())
      // Inherited lookup and special operations have independent summaries;
      // base subobjects contribute only their layout here.
      if (!Types.addSubobjectType(Base.getType()))
        return false;
  return true;
}

static const Decl *getDeclForImpactHash(const Decl *D) {
  if (const auto *FD = dyn_cast_or_null<FunctionDecl>(D)) {
    const FunctionDecl *Definition = nullptr;
    if (FD->hasBody(Definition) && Definition)
      return Definition;
  }
  return D;
}

static bool tryComputeTypedefLikeDeclImpactHash(ASTWriter &Writer,
                                                const TypedefNameDecl *D,
                                                uint64_t &Result) {
  if (!D)
    return false;

  D = D->getCanonicalDecl();

  ODRHash Hasher = makeDeclImpactHasher(D);
  // For typedef-like decls the consumer-visible semantics are almost entirely
  // the declared name plus the aliased underlying type. We intentionally do not
  // recurse into unrelated surrounding declarations here.
  Hasher.AddDeclarationName(D->getDeclName());
  if (const auto *TAD = dyn_cast<TypeAliasDecl>(D))
    if (const auto *TATD = TAD->getDescribedAliasTemplate())
      Hasher.AddTemplateParameterList(TATD->getTemplateParameters());
  addSemanticTypeImpact(Writer, Hasher, D, D->getUnderlyingType());
  Hasher.AddBoolean(D->isTransparentTag());

  finalizeStructuralDeclImpactHash(D, Hasher, Result);
  return true;
}

template <class Provider>
static bool tryComputeTypeAliasTemplateDeclImpactHash(
    Provider &Writer, const TypeAliasTemplateDecl *D, uint64_t &Result) {
  if (!D)
    return false;

  D = D->getCanonicalDecl();
  const auto *TemplatedDecl = D->getTemplatedDecl();
  const auto *Params = D->getTemplateParameters();
  if (!TemplatedDecl || !Params)
    return false;

  ODRHash Hasher = makeDeclImpactHasher(D);
  // Alias templates are impacted by both halves of the declaration: template
  // constraints decide when the alias is viable, and the underlying aliased
  // type decides what importing TUs actually see after substitution.
  Hasher.AddDeclarationName(D->getDeclName());
  Hasher.AddTemplateParameterList(Params);
  if (!addTemplateParameterListConstraintImpact(Writer, Hasher, Params))
    return returnDeclImpactCycleSentinel(Result);
  if (!addEffectiveTemplateDefaultArgsImpact(Writer, Hasher, D))
    return returnDeclImpactCycleSentinel(Result);
  llvm::SmallVector<AssociatedConstraint, 1> Constraints;
  D->getAssociatedConstraints(Constraints);
  addImpactHashBits(Hasher, Constraints.size());
  for (const AssociatedConstraint &Constraint : Constraints)
    if (!addConstraintImpact(Writer, Hasher, Constraint.ConstraintExpr))
      return returnDeclImpactCycleSentinel(Result);
  addSemanticTypeImpact(Writer, Hasher, TemplatedDecl,
                        TemplatedDecl->getUnderlyingType());
  Hasher.AddBoolean(TemplatedDecl->isTransparentTag());

  finalizeStructuralDeclImpactHash(D, Hasher, Result);
  return true;
}

static bool tryComputeUsingDeclImpactHash(const UsingDecl *D,
                                          uint64_t &Result) {
  if (!D)
    return false;

  D = D->getCanonicalDecl();

  ODRHash Hasher = makeDeclImpactHasher(D);
  // A using-decl's semantics are determined by its spelled name/qualifier and
  // the target decls it introduces into scope, not by the full surrounding
  // context structure.
  Hasher.AddDeclarationName(D->getDeclName());
  Hasher.AddBoolean(D->hasTypename());
  Hasher.AddBoolean(D->isAccessDeclaration());
  Hasher.AddBoolean(static_cast<bool>(D->getQualifier()));
  if (NestedNameSpecifier Qualifier = D->getQualifier())
    Hasher.AddNestedNameSpecifier(Qualifier);

  Hasher.AddBoolean(D->shadow_begin() != D->shadow_end());
  for (const auto *Shadow : D->shadows())
    Hasher.AddDecl(Shadow->getTargetDecl());

  finalizeStructuralDeclImpactHash(D, Hasher, Result);
  return true;
}

static bool tryComputeUnresolvedUsingTypenameDeclImpactHash(
    const UnresolvedUsingTypenameDecl *D, uint64_t &Result) {
  if (!D)
    return false;

  D = D->getCanonicalDecl();

  ODRHash Hasher = makeDeclImpactHasher(D);
  Hasher.AddDeclarationName(D->getDeclName());
  Hasher.AddBoolean(D->isPackExpansion());
  Hasher.AddBoolean(static_cast<bool>(D->getQualifier()));
  if (NestedNameSpecifier Qualifier = D->getQualifier())
    Hasher.AddNestedNameSpecifier(Qualifier);

  finalizeStructuralDeclImpactHash(D, Hasher, Result);
  return true;
}

static bool tryComputeNamespaceAliasDeclImpactHash(const NamespaceAliasDecl *D,
                                                   uint64_t &Result) {
  if (!D)
    return false;

  D = D->getCanonicalDecl();
  const auto *Aliased = D->getAliasedNamespace();
  if (!Aliased)
    return false;

  ODRHash Hasher = makeDeclImpactHasher(D);
  // Namespace aliases behave like a small redirection node: if the alias name,
  // qualifier, or nominated namespace changes, importing lookup can change.
  Hasher.AddDeclarationName(D->getDeclName());
  Hasher.AddBoolean(static_cast<bool>(D->getQualifier()));
  if (NestedNameSpecifier Qualifier = D->getQualifier())
    Hasher.AddNestedNameSpecifier(Qualifier);
  Hasher.AddDecl(Aliased);

  finalizeStructuralDeclImpactHash(D, Hasher, Result);
  return true;
}

static const VarDecl *getVarDeclForImpactHash(const VarDecl *VD) {
  if (!VD)
    return nullptr;

  const VarDecl *InitDecl = nullptr;
  if (VD->getAnyInitializer(InitDecl) && InitDecl)
    return InitDecl;

  if (const auto *Definition = VD->getDefinition())
    return Definition;

  // A cached specialization may contain only the in-class declaration. Its
  // initializer is instantiated in the consumer from the out-of-line pattern.
  if (VD->getTemplateSpecializationKind() != TSK_ExplicitSpecialization)
    if (const auto *Pattern = VD->getInstantiatedFromStaticDataMember())
      return getVarDeclForImpactHash(Pattern);

  return VD;
}

static const VarTemplateDecl *getVarTemplateForImpactHash(const VarDecl *VD) {
  if (!VD)
    return nullptr;

  if (const auto *VTSD = dyn_cast<VarTemplateSpecializationDecl>(VD))
    return VTSD->getSpecializedTemplate();

  return VD->getDescribedVarTemplate();
}

static bool shouldIncludeVarInitInImpactHash(const VarDecl *VD) {
  return VD && VD->hasInit() &&
         (VD->isConstexpr() ||
          (VD->getType().isConstQualified() && VD->hasConstantInitialization()) ||
          VD->isInline() || VD->getDescribedVarTemplate() != nullptr ||
          (VD->isStaticDataMember() &&
           VD->getDeclContext()->isDependentContext()));
}

static bool tryComputeVarDeclImpactHash(ASTWriter &Writer, const VarDecl *D,
                                        uint64_t &Result) {
  if (!D || isa<ParmVarDecl>(D))
    return false;

  // Imported users care about the variable definition or chosen initializer
  // that actually supplies the semantic value, not necessarily the first redecl
  // they happened to reference. Normalize to that representative decl before
  // hashing type, storage, constexpr-ness, and any consumer-visible init.
  const VarDecl *ImpactVD = getVarDeclForImpactHash(D);
  if (!ImpactVD)
    return false;
  // Static members of class templates need their own value impact now that
  // the enclosing record no longer carries unrelated initializer values.
  if (!ImpactVD->isStaticDataMember() &&
      (ImpactVD->getDeclContext()->isDependentContext() ||
       isInClassTemplateSpecializationContext(ImpactVD->getDeclContext())))
    return false;

  ODRHash Hasher = makeDeclImpactHasher(D);
  ReferencedImpactVisitor References(Writer, Hasher, D->getASTContext());
  if (!References.addVariable(ImpactVD))
    return returnDeclImpactCycleSentinel(Result);

  finalizeStructuralDeclImpactHash(D, Hasher, Result);
  return true;
}

static bool tryComputeConceptDeclImpactHash(ASTWriter &Writer,
                                            const ConceptDecl *D,
                                            uint64_t &Result) {
  if (!D)
    return false;

  D = D->getCanonicalDecl();

  ODRHash Hasher = makeDeclImpactHasher(D);
  // Concepts are pure constraint-bearing declarations, so their impact model is
  // intentionally constraint-centric: template parameters identify the
  // concept's interface, and the constraint expression defines its observable
  // semantics.
  Hasher.AddDeclarationName(D->getDeclName());
  addLookupScopeImpact(Hasher, D);
  Hasher.AddTemplateParameterList(D->getTemplateParameters());
  if (!addTemplateParameterListConstraintImpact(Writer, Hasher,
                                                D->getTemplateParameters()))
    return returnDeclImpactCycleSentinel(Result);
  Hasher.AddBoolean(D->isTypeConcept());
  if (!addConstraintImpact(Writer, Hasher, D->getConstraintExpr()))
    return returnDeclImpactCycleSentinel(Result);

  finalizeStructuralDeclImpactHash(D, Hasher, Result);
  return true;
}

static bool tryComputeVarTemplateDeclImpactHash(ASTWriter &Writer,
                                                const VarTemplateDecl *D,
                                                uint64_t &Result) {
  if (!D)
    return false;

  D = D->getCanonicalDecl();
  const auto *TemplatedDecl = D->getTemplatedDecl();
  const auto *Params = D->getTemplateParameters();
  if (!TemplatedDecl || !Params)
    return false;

  ODRHash Hasher = makeDeclImpactHasher(D);
  // Var templates combine variable semantics with template viability rules, so
  // the impact hash needs both the variable surface (type/init/constexpr-ness)
  // and the associated constraints that govern which specializations are
  // usable.
  Hasher.AddDeclarationName(D->getDeclName());
  Hasher.AddTemplateParameterList(Params);
  if (!addTemplateParameterListConstraintImpact(Writer, Hasher, Params))
    return returnDeclImpactCycleSentinel(Result);
  if (!addEffectiveTemplateDefaultArgsImpact(Writer, Hasher, D))
    return returnDeclImpactCycleSentinel(Result);
  llvm::SmallVector<AssociatedConstraint, 1> Constraints;
  D->getAssociatedConstraints(Constraints);
  addImpactHashBits(Hasher, Constraints.size());
  for (const AssociatedConstraint &Constraint : Constraints)
    if (!addConstraintImpact(Writer, Hasher, Constraint.ConstraintExpr))
      return returnDeclImpactCycleSentinel(Result);
  addSemanticTypeImpact(Writer, Hasher, TemplatedDecl, TemplatedDecl->getType());
  Hasher.AddBoolean(TemplatedDecl->isInline());
  Hasher.AddBoolean(TemplatedDecl->isConstexpr());
  Hasher.AddBoolean(TemplatedDecl->hasAttr<ConstInitAttr>());
  addImpactHashBits(Hasher, TemplatedDecl->getStorageClass());
  addImpactHashBits(Hasher, TemplatedDecl->getTLSKind());
  addABIAndSemaAttributesImpact(Hasher, TemplatedDecl);
  if (TemplatedDecl->hasInit()) {
    Hasher.AddStmt(TemplatedDecl->getInit());
    if (!addReferencedImpacts(Writer, Hasher, TemplatedDecl->getInit(),
                              D->getASTContext()))
      return returnDeclImpactCycleSentinel(Result);
  }

  finalizeStructuralDeclImpactHash(D, Hasher, Result);
  return true;
}

static bool tryComputeClassTemplateDeclImpactHash(ASTWriter &Writer,
                                                  const ClassTemplateDecl *D,
                                                  uint64_t &Result) {
  if (!D)
    return false;

  D = D->getCanonicalDecl();
  const auto *TemplatedDecl = D->getTemplatedDecl();
  const auto *Params = D->getTemplateParameters();
  if (!TemplatedDecl || !Params)
    return false;

  const auto *Def = TemplatedDecl->getDefinition();
  if (!Def || isInClassTemplateSpecializationContext(Def))
    return false;

  ODRHash Hasher = makeDeclImpactHasher(D);
  // Template selection and the structural pattern are independent of the
  // member-name observations collected for an actual use.
  Hasher.AddDeclarationName(D->getDeclName());
  Hasher.AddTemplateParameterList(Params);
  if (!addTemplateParameterListConstraintImpact(Writer, Hasher, Params))
    return returnDeclImpactCycleSentinel(Result);
  if (!addEffectiveTemplateDefaultArgsImpact(Writer, Hasher, D))
    return returnDeclImpactCycleSentinel(Result);
  llvm::SmallVector<AssociatedConstraint, 1> Constraints;
  D->getAssociatedConstraints(Constraints);
  addImpactHashBits(Hasher, Constraints.size());
  for (const AssociatedConstraint &Constraint : Constraints)
    if (!addConstraintImpact(Writer, Hasher, Constraint.ConstraintExpr))
      return returnDeclImpactCycleSentinel(Result);
  if (!addRecordDefinitionImpact(Writer, Hasher, Def))
    return returnDeclImpactCycleSentinel(Result);

  // Implicit instantiations are a cache of uses, not new lookup candidates.
  // Explicit and partial specializations can change which definition supplies
  // a use without changing the primary template at all.
  SmallVector<ClassTemplatePartialSpecializationDecl *, 4> Partials;
  D->getPartialSpecializations(Partials);
  SmallVector<const ClassTemplateSpecializationDecl *, 4> Candidates;
  Candidates.append(Partials.begin(), Partials.end());
  for (const auto *Spec : D->specializations())
    if (Spec->getSpecializationKind() == TSK_ExplicitSpecialization)
      Candidates.push_back(Spec);
  SmallVector<uint64_t, 4> CandidateImpacts;
  for (const auto *Spec : Candidates) {
    ODRHash CandidateHasher = makeDeclImpactHasher(Spec);
    addImpactHashBits(CandidateHasher,
                      serialization::getSpecializationArgumentHash(Writer, Spec));
    if (const auto *Partial =
            dyn_cast<ClassTemplatePartialSpecializationDecl>(Spec)) {
      CandidateHasher.AddTemplateParameterList(
          Partial->getTemplateParameters());
      if (!addTemplateParameterListConstraintImpact(
              Writer, CandidateHasher, Partial->getTemplateParameters()))
        return returnDeclImpactCycleSentinel(Result);
      SmallVector<AssociatedConstraint, 1> Constraints;
      Partial->getAssociatedConstraints(Constraints);
      for (const AssociatedConstraint &Constraint : Constraints)
        if (!addConstraintImpact(Writer, CandidateHasher,
                                 Constraint.ConstraintExpr))
          return returnDeclImpactCycleSentinel(Result);
    }
    // Selection depends on the arguments and constraints, not on an unused
    // specialization's definition. Complete-type uses separately depend on
    // the selected record (or partial-specialization pattern).
    CandidateImpacts.push_back(CandidateHasher.CalculateHash64());
  }
  llvm::sort(CandidateImpacts);
  addImpactHashBits(Hasher, CandidateImpacts.size());
  for (uint64_t Impact : CandidateImpacts)
    addImpactHashBits(Hasher, Impact);

  finalizeStructuralDeclImpactHash(D, Hasher, Result);
  return true;
}

static bool tryComputeStructuralDeclImpactHash(ASTWriter &Writer, const Decl *D,
                                               uint64_t &Result) {
  if (!D)
    return false;

  // Only a subset of decl kinds have a bespoke consumer-impact model today.
  // Returning false here is intentional: callers fall back to DeclInfo hash so
  // unsupported decl kinds still participate in rebuild queries without needing
  // a perfect structural impact model up front.
  ODRHash Hasher = makeDeclImpactHasher(D);

  if (const auto *FD = dyn_cast<FunctionDecl>(D)) {
    ReferencedImpactVisitor Functions(Writer, Hasher, D->getASTContext());
    if (!Functions.addFunction(FD))
      return returnDeclImpactCycleSentinel(Result);
  } else if (const auto *Field = dyn_cast<FieldDecl>(D)) {
    const Expr *Init = Field->getInClassInitializer();
    if (!Init)
      return false;
    Hasher.AddStmt(Init);
    if (!addReferencedImpacts(Writer, Hasher, Init, D->getASTContext()))
      return returnDeclImpactCycleSentinel(Result);
  } else if (const auto *RD = dyn_cast<RecordDecl>(D)) {
    const auto *Def = RD->getDefinition();
    if (!Def)
      return false;
    // Record impact is the structural/layout domain. Member lookup, type
    // properties and ABI observations have separate identities.
    if (!addRecordImpact(Writer, Hasher, Def))
      return returnDeclImpactCycleSentinel(Result);
  } else if (const auto *ED = dyn_cast<EnumDecl>(D)) {
    // An explicitly specialized member enum can have a canonical forward
    // declaration. Hash its definition, just as for a record definition.
    ED = ED->getDefinition();
    if (!ED)
      return false;
    Hasher.AddDeclarationName(ED->getDeclName());
    addLookupScopeImpact(Hasher, ED);
    Hasher.AddBoolean(ED->isScoped());
    Hasher.AddBoolean(ED->isFixed());
    addSemanticTypeImpact(Writer, Hasher, ED, ED->getIntegerType());
    Hasher.AddBoolean(ED->hasAttr<PackedAttr>());
    addABIAndSemaAttributesImpact(Hasher, ED);
    unsigned NumEnumerators = 0;
    for (const EnumConstantDecl *Enumerator : ED->enumerators()) {
      ++NumEnumerators;
      Hasher.AddDeclarationName(Enumerator->getDeclName());
      if (ED->isDependentContext()) {
        const Expr *Init = Enumerator->getInitExpr();
        Hasher.AddBoolean(Init != nullptr);
        if (Init) {
          Hasher.AddStmt(Init);
          if (!addConstraintImpact(Writer, Hasher, Init))
            return returnDeclImpactCycleSentinel(Result);
        }
      } else {
        llvm::FoldingSetNodeID ValID;
        Enumerator->getInitVal().Profile(ValID);
        addImpactHashBits(Hasher, ValID.computeStableHash64());
      }
      addABIAndSemaAttributesImpact(Hasher, Enumerator);
    }
    addImpactHashBits(Hasher, NumEnumerators);
  } else if (const auto *VD = dyn_cast<VarDecl>(D)) {
    return tryComputeVarDeclImpactHash(Writer, VD, Result);
  } else if (const auto *VTD = dyn_cast<VarTemplateDecl>(D)) {
    return tryComputeVarTemplateDeclImpactHash(Writer, VTD, Result);
  } else if (const auto *CTD = dyn_cast<ClassTemplateDecl>(D)) {
    return tryComputeClassTemplateDeclImpactHash(Writer, CTD, Result);
  } else if (const auto *CD = dyn_cast<ConceptDecl>(D)) {
    return tryComputeConceptDeclImpactHash(Writer, CD, Result);
  } else if (const auto *TND = dyn_cast<TypedefNameDecl>(D)) {
    return tryComputeTypedefLikeDeclImpactHash(Writer, TND, Result);
  } else if (const auto *TATD = dyn_cast<TypeAliasTemplateDecl>(D)) {
    return tryComputeTypeAliasTemplateDeclImpactHash(Writer, TATD, Result);
  } else if (const auto *UD = dyn_cast<UsingDecl>(D)) {
    return tryComputeUsingDeclImpactHash(UD, Result);
  } else if (const auto *UUTD = dyn_cast<UnresolvedUsingTypenameDecl>(D)) {
    return tryComputeUnresolvedUsingTypenameDeclImpactHash(UUTD, Result);
  } else if (const auto *NAD = dyn_cast<NamespaceAliasDecl>(D)) {
    return tryComputeNamespaceAliasDeclImpactHash(NAD, Result);
  } else {
    return false;
  }

  finalizeStructuralDeclImpactHash(D, Hasher, Result);
  return true;
}

} // namespace

const RedeclarableTemplateDecl *
serialization::getSpecializationTemplate(const Decl *D) {
  if (const auto *C = dyn_cast<ClassTemplateSpecializationDecl>(D))
    return C->getSpecializedTemplate();
  if (const auto *V = dyn_cast<VarTemplateSpecializationDecl>(D))
    return V->getSpecializedTemplate();
  return nullptr;
}

uint64_t serialization::combineTemplateSelectionImpacts(
    SmallVectorImpl<uint64_t> &Impacts) {
  if (llvm::is_contained(Impacts, DeclImpactCycleSentinel))
    return DeclImpactCycleSentinel;
  llvm::sort(Impacts);
  Impacts.erase(std::unique(Impacts.begin(), Impacts.end()), Impacts.end());
  llvm::FoldingSetNodeID ID;
  ID.AddString("clang.module-rebuild.template-selection.impact");
  for (uint64_t Impact : Impacts)
    ID.AddInteger(Impact);
  return ID.computeStableHash64();
}

uint64_t serialization::computeTemplateSelectionImpact(ASTReader &Reader,
                                                       uint64_t Identity) {
  return TemplateSelectionImpactCache(Reader).compute(Identity);
}

uint64_t
serialization::TemplateSelectionImpactCache::compute(uint64_t Identity) {
  if (CheckedModules != Reader.getModuleManager().size()) {
    const uint64_t Schema = getTemplateSelectionSchemaIdentity();
    HasSchema = llvm::all_of(Reader.getModuleManager(), [&](auto &MF) {
      return Reader.lookupDeclImpact(MF, Schema) == 1;
    });
    CheckedModules = Reader.getModuleManager().size();
    Cache.clear();
  }
  // Old producers cannot prove absence of a specialization. Fail closed
  // until their BMIs have been rebuilt with the selection index.
  if (!HasSchema)
    return DeclImpactCycleSentinel;
  if (auto It = Cache.find(Identity); It != Cache.end())
    return It->second;
  SmallVector<uint64_t, 4> Impacts;
  for (auto &MF : Reader.getModuleManager()) {
    if (auto Impact = Reader.lookupDeclImpact(MF, Identity))
      Impacts.push_back(*Impact);
  }
  uint64_t Result = combineTemplateSelectionImpacts(Impacts);
  Cache[Identity] = Result;
  return Result;
}

uint64_t ASTWriter::getTemplateSelectionCandidateImpact(const Decl *D) {
  ODRHash H = makeDeclImpactHasher(D);
  // Every selection also observes the primary key. An older snapshot using
  // different argument keys must invalidate even if both probes find no row.
  addImpactHashBits(H, serialization::getTemplateSelectionSchemaIdentity());
  const TemplateParameterList *Params;
  SmallVector<AssociatedConstraint, 1> Constraints;
  if (const auto *Partial =
          dyn_cast<ClassTemplatePartialSpecializationDecl>(D)) {
    Params = Partial->getTemplateParameters();
    Partial->getAssociatedConstraints(Constraints);
    addImpactHashBits(H, serialization::getSpecializationArgumentHash(*this, D));
  } else if (const auto *Partial =
                 dyn_cast<VarTemplatePartialSpecializationDecl>(D)) {
    Params = Partial->getTemplateParameters();
    Partial->getAssociatedConstraints(Constraints);
    addImpactHashBits(H, serialization::getSpecializationArgumentHash(*this, D));
  } else {
    const auto *Template = cast<RedeclarableTemplateDecl>(D);
    Params = Template->getTemplateParameters();
    Template->getAssociatedConstraints(Constraints);
  }
  H.AddTemplateParameterList(Params);
  if (!addTemplateParameterListConstraintImpact(*this, H, Params))
    return serialization::DeclImpactCycleSentinel;
  for (const AssociatedConstraint &Constraint : Constraints)
    if (!addConstraintImpact(*this, H, Constraint.ConstraintExpr))
      return serialization::DeclImpactCycleSentinel;
  uint64_t Result;
  finalizeStructuralDeclImpactHash(D, H, Result);
  return Result;
}

// Tarjan's stack also holds nodes whose local hash is complete but whose
// component is still open. For every edge within a component (tree edges as
// well as back edges), hash the target's identity. Only edges leaving the
// component can use a completed impact. This makes the result independent of
// which declaration happened to be serialized first.
uint64_t ASTWriter::getOrComputeImpact(ImpactKey Key,
                                       llvm::function_ref<uint64_t()> Compute) {
  if (auto It = ImpactCache.find(Key); It != ImpactCache.end())
    return It->second;

  auto Identity = [&](ImpactKey K) {
    llvm::FoldingSetNodeID ID;
    ID.AddString("clang.module-rebuild.impact-edge");
    ID.AddInteger(static_cast<unsigned>(K.second));
    ID.AddInteger(getDeclHashForDeclInfo(K.first));
    return ID.computeStableHash64();
  };
  unsigned Index = ImpactStack.size();
  auto [It, Inserted] = PendingIndices.try_emplace(Key, Index);
  if (!Inserted) {
    auto &Parent = ImpactStack[CurrentImpact];
    Parent.LowLink = std::min(Parent.LowLink, It->second);
    return Identity(Key);
  }

  ImpactStack.push_back({Key, Index, 0});
  uint64_t Local;
  {
    llvm::SaveAndRestore<unsigned> Current(CurrentImpact, Index);
    Local = Compute();
  }
  // Compute may have reallocated both the stack and the index map.
  auto &Node = ImpactStack[Index];
  Node.Local = Local;
  if (Node.LowLink != Index) {
    auto &Parent = ImpactStack[CurrentImpact];
    Parent.LowLink = std::min(Parent.LowLink, Node.LowLink);
    return Identity(Key);
  }

  if (ImpactStack.size() == Index + 1) {
    PendingIndices.erase(Key);
    ImpactStack.pop_back();
    ImpactCache[Key] = Local;
    return Local;
  }

  // Bind each local hash (including all outgoing dependencies) to its
  // identity before sorting. Swapping two member definitions must be visible.
  SmallVector<uint64_t, 8> Members;
  bool Invalid = false;
  for (const auto &N : ArrayRef(ImpactStack).drop_front(Index)) {
    Invalid |= serialization::isDeclImpactCycleSentinel(N.Local);
    llvm::FoldingSetNodeID ID;
    ID.AddInteger(Identity(N.Key));
    ID.AddInteger(N.Local);
    Members.push_back(ID.computeStableHash64());
  }
  llvm::sort(Members);
  llvm::FoldingSetNodeID ID;
  ID.AddString("clang.module-rebuild.impact-component");
  for (uint64_t Member : Members)
    ID.AddInteger(Member);
  uint64_t Component = ID.computeStableHash64();
  while (ImpactStack.size() > Index) {
    auto K = ImpactStack.pop_back_val().Key;
    PendingIndices.erase(K);
    // A caller can switch between members of the same component.
    llvm::FoldingSetNodeID Member;
    Member.AddInteger(Identity(K));
    Member.AddInteger(Component);
    ImpactCache[K] = Invalid ? serialization::DeclImpactCycleSentinel
                             : Member.computeStableHash64();
  }
  return ImpactCache.lookup(Key);
}

uint64_t ASTWriter::getDeclImpactHash(const Decl *D) {
  D = getDeclForImpactHash(D);
  if (!D)
    return 0;
  D = D->getCanonicalDecl();
  return getOrComputeImpact({D, ImpactKind::Declaration}, [&] {
    uint64_t Impact = 0;
    if (tryComputeStructuralDeclImpactHash(*this, D, Impact))
      return Impact;
    return getDeclHashForDeclInfo(D);
  });
}

uint64_t ASTWriter::getClassObservationImpactHash(const RecordDecl *Record,
                                                  StringRef Kind) {
  Record = cast<RecordDecl>(Record->getCanonicalDecl());
  ImpactKind K = Kind == "legacy_record" ? ImpactKind::Legacy
                 : Kind == "class_abi"   ? ImpactKind::ABI
                                         : ImpactKind::Property;
  return getOrComputeImpact({Record, K}, [&] {
    return computeClassObservationImpact(Record, Kind);
  });
}

uint64_t ASTWriter::computeClassObservationImpact(const RecordDecl *Record,
                                                  StringRef Kind) {
  const auto *Def = Record->getDefinition();
  if (!Def)
    return serialization::DeclImpactCycleSentinel;
  ODRHash Hasher = makeDeclImpactHasher(Def);
  if (Kind == "class_abi") {
    uint64_t Layout = getDeclImpactHash(Record);
    if (serialization::isDeclImpactCycleSentinel(Layout))
      return Layout;
    addImpactHashBits(Hasher, Layout);
    Hasher.AddDecl(Def);
    if (const auto *RD = dyn_cast<CXXRecordDecl>(Def)) {
      Hasher.AddBoolean(RD->hasAttr<FinalAttr>());
      Hasher.AddBoolean(RD->isPolymorphic());
      Hasher.AddBoolean(RD->isAbstract());
      Hasher.AddBoolean(RD->hasTrivialDefaultConstructor());
      Hasher.AddBoolean(RD->hasTrivialCopyConstructor());
      Hasher.AddBoolean(RD->hasTrivialMoveConstructor());
      Hasher.AddBoolean(RD->hasTrivialCopyAssignment());
      Hasher.AddBoolean(RD->hasTrivialMoveAssignment());
      Hasher.AddBoolean(RD->hasTrivialDestructor());
      Hasher.AddBoolean(RD->hasAttr<TrivialABIAttr>());
      Hasher.AddBoolean(RD->canPassInRegisters());
      Hasher.AddBoolean(RD->isParamDestroyedInCallee());
      Hasher.AddBoolean(RD->hasTrivialCopyConstructorForCall());
      Hasher.AddBoolean(RD->hasTrivialMoveConstructorForCall());
      Hasher.AddBoolean(RD->hasTrivialDestructorForCall());
      // Virtual declaration order determines vtable slots and member-pointer
      // ABI; ordinary non-virtual constructors/friends/access do not.
      for (const auto *Method : RD->methods()) {
        if (Method->isImplicit() || !Method->isVirtual())
          continue;
        if (!addFunctionInterfaceImpact(*this, Hasher, Method, true))
          return serialization::DeclImpactCycleSentinel;
      }
      for (const auto &Base : RD->bases()) {
        addSemanticTypeImpact(*this, Hasher, RD, Base.getType());
        Hasher.AddBoolean(Base.isVirtual());
      }
    }
  } else if (Kind == "legacy_record") {
    if (!addLegacyRecordDefinitionImpact(*this, Hasher, Def))
      return serialization::DeclImpactCycleSentinel;
    if (const auto *RD = dyn_cast<CXXRecordDecl>(Def)) {
      addFriendshipImpact(Hasher, RD);
      for (const Decl *Member : RD->decls()) {
        if (const auto *Using = dyn_cast<UsingDecl>(Member))
          Hasher.AddNestedNameSpecifier(Using->getQualifier());
        const auto *Function = dyn_cast<FunctionDecl>(Member);
        if (const auto *Template = dyn_cast<FunctionTemplateDecl>(Member))
          Function = Template->getTemplatedDecl();
        if (Function && !Function->isImplicit() &&
            !addFunctionInterfaceImpact(*this, Hasher, Function, true))
          return serialization::DeclImpactCycleSentinel;
      }
    }
  } else {
    Hasher.AddDecl(Def);
    if (const auto *RD = dyn_cast<CXXRecordDecl>(Def)) {
      Hasher.AddBoolean(RD->hasAttr<FinalAttr>());
      Hasher.AddBoolean(RD->isEmpty());
      Hasher.AddBoolean(RD->isAggregate());
      Hasher.AddBoolean(RD->isPolymorphic());
      Hasher.AddBoolean(RD->isAbstract());
      Hasher.AddBoolean(RD->isStandardLayout());
      if (!RD->isDependentContext()) {
        QualType RT = RD->getASTContext().getCanonicalTagType(RD);
        Hasher.AddBoolean(RT.isTriviallyCopyableType(RD->getASTContext()));
        Hasher.AddBoolean(RD->canPassInRegisters());
        addImpactHashBits(Hasher, RT.isNonTrivialToPrimitiveDestructiveMove());
        Hasher.AddBoolean(RT.isDestructedType());
      }
      Hasher.AddBoolean(RD->hasUserDeclaredConstructor());
      Hasher.AddBoolean(RD->hasUserDeclaredDestructor());
      Hasher.AddBoolean(RD->hasTrivialDefaultConstructor());
      Hasher.AddBoolean(RD->hasTrivialCopyConstructor());
      Hasher.AddBoolean(RD->hasTrivialMoveConstructor());
      Hasher.AddBoolean(RD->hasTrivialCopyAssignment());
      Hasher.AddBoolean(RD->hasTrivialMoveAssignment());
      Hasher.AddBoolean(RD->hasTrivialDestructor());
      Hasher.AddBoolean(RD->hasAttr<TrivialABIAttr>());
      Hasher.AddBoolean(RD->canPassInRegisters());
      Hasher.AddBoolean(RD->isParamDestroyedInCallee());
      Hasher.AddBoolean(RD->hasTrivialCopyConstructorForCall());
      Hasher.AddBoolean(RD->hasTrivialMoveConstructorForCall());
      Hasher.AddBoolean(RD->hasTrivialDestructorForCall());
      // Operation candidates, independently of layout. Include template
      // constructors/conversions/assignments and inheriting using-decls.
      auto IsSpecialOrVirtual = [](const CXXMethodDecl *M) {
        return M &&
               (M->isVirtual() ||
                isa<CXXConstructorDecl, CXXDestructorDecl, CXXConversionDecl>(
                    M) ||
                M->getOverloadedOperator() == OO_Equal);
      };
      for (const Decl *Member : RD->decls()) {
        if (const auto *Method = dyn_cast<CXXMethodDecl>(Member)) {
          if (Method->isImplicit() || !IsSpecialOrVirtual(Method))
            continue;
          if (!addFunctionInterfaceImpact(*this, Hasher, Method, true))
            return serialization::DeclImpactCycleSentinel;
          addImpactHashBits(Hasher, Method->getAccess());
        } else if (const auto *FT = dyn_cast<FunctionTemplateDecl>(Member)) {
          const auto *Method = dyn_cast<CXXMethodDecl>(FT->getTemplatedDecl());
          if (!IsSpecialOrVirtual(Method))
            continue;
          if (!addFunctionInterfaceImpact(*this, Hasher, Method, true))
            return serialization::DeclImpactCycleSentinel;
          addImpactHashBits(Hasher, FT->getAccess());
        } else if (const auto *Shadow = dyn_cast<UsingShadowDecl>(Member)) {
          const NamedDecl *Target = Shadow->getTargetDecl();
          const auto *Method = dyn_cast<CXXMethodDecl>(Target);
          if (const auto *FT = dyn_cast<FunctionTemplateDecl>(Target))
            Method = dyn_cast<CXXMethodDecl>(FT->getTemplatedDecl());
          if (!IsSpecialOrVirtual(Method))
            continue;
          if (!addFunctionInterfaceImpact(*this, Hasher, Method, true))
            return serialization::DeclImpactCycleSentinel;
          addImpactHashBits(Hasher, Shadow->getAccess());
        }
      }
      addFriendshipImpact(Hasher, RD);
      for (const auto &Base : RD->bases()) {
        addSemanticTypeImpact(*this, Hasher, RD, Base.getType());
        Hasher.AddBoolean(Base.isVirtual());
        addImpactHashBits(Hasher, Base.getAccessSpecifier());
      }
    }
  }
  auto AddSubobject = [&](QualType T) {
    T = Def->getASTContext().getBaseElementType(T);
    if (const auto *RD = T->getAsRecordDecl()) {
      if (RD->getCanonicalDecl() == Def->getCanonicalDecl())
        return false;
      uint64_t Impact = getClassObservationImpactHash(RD, Kind);
      if (serialization::isDeclImpactCycleSentinel(Impact))
        return false;
      addImpactHashBits(Hasher, Impact);
    }
    return true;
  };
  for (const auto *Field : Def->fields()) {
    addSemanticTypeImpact(*this, Hasher, Field, Field->getType());
    if (Kind != "class_abi") {
      addImpactHashBits(Hasher, Field->getAccess());
      Hasher.AddBoolean(Field->hasInClassInitializer());
      Hasher.AddBoolean(Field->isBitField());
      if (Field->isBitField()) {
        const Expr *BW = Field->getBitWidth();
        if (BW && !BW->isValueDependent())
          addImpactHashBits(Hasher, Field->getBitWidthValue());
        else if (BW)
          Hasher.AddStmt(BW);
      }
    }
    if (!AddSubobject(Field->getType()))
      return serialization::DeclImpactCycleSentinel;
  }
  if (const auto *RD = dyn_cast<CXXRecordDecl>(Def))
    for (const auto &Base : RD->bases())
      if (!AddSubobject(Base.getType()))
        return serialization::DeclImpactCycleSentinel;
  return Hasher.CalculateHash64();
}

uint64_t ASTWriter::getSubobjectDeclImpactHash(const RecordDecl *Record) {
  Record = cast<RecordDecl>(Record->getCanonicalDecl());
  return getOrComputeImpact({Record, ImpactKind::Subobject}, [&] {
    const auto *Def = Record->getDefinition();
    if (!Def)
      return getDeclImpactHash(Record);
    ODRHash Hasher = makeDeclImpactHasher(Record);
    uint64_t Impact = serialization::DeclImpactCycleSentinel;
    if (addRecordImpact(*this, Hasher, Def, /*AsSubobject=*/true))
      finalizeStructuralDeclImpactHash(Record, Hasher, Impact);
    return Impact;
  });
}

uint64_t ASTWriter::getReferencedDeclImpactHash(const Decl *D) {
  D = D->getCanonicalDecl();
  return getOrComputeImpact({D, ImpactKind::Reference}, [&] {
    ODRHash Hasher = makeDeclImpactHasher(D);
    Hasher.AddDecl(D);
    addLookupScopeImpact(Hasher, D);
    if (const auto *FD = dyn_cast<FunctionDecl>(D))
      addImpactHashBits(Hasher, FD->getLanguageLinkage());
    else if (const auto *VD = dyn_cast<VarDecl>(D))
      addImpactHashBits(Hasher, VD->getLanguageLinkage());
    // Defer ordinary body references until after traversal so a long call
    // chain does not keep a recursive AST traversal on the stack per edge.
    SmallVector<const Decl *, 4> Dependencies;
    ReferencedImpactVisitor References(*this, Hasher, D->getASTContext(),
                                       &Dependencies);
    bool Valid = isa<FunctionDecl>(D)
                     ? References.addFunctionDefinition(cast<FunctionDecl>(D))
                     : References.addVariableDefinition(cast<VarDecl>(D));
    if (!Valid)
      return serialization::DeclImpactCycleSentinel;
    llvm::FoldingSetNodeID ID;
    ID.AddInteger(Hasher.CalculateHash64());
    for (const Decl *Dependency : Dependencies) {
      uint64_t Impact = getReferencedDeclImpactHash(Dependency);
      if (serialization::isDeclImpactCycleSentinel(Impact))
        return Impact;
      ID.AddInteger(Impact);
    }
    return ID.computeStableHash64();
  });
}

uint64_t ASTWriter::getFunctionLookupImpactHash(const FunctionDecl *D,
                                                bool ForBody) {
  D = D->getMostRecentDecl();
  auto Compute = [&] {
    ODRHash Hasher = makeDeclImpactHasher(D);
    if (!addFunctionInterfaceImpact(*this, Hasher, D, /*ForLookup=*/true,
                                    /*ImportedOnly=*/false, ForBody))
      return serialization::DeclImpactCycleSentinel;
    llvm::FoldingSetNodeID ID;
    ID.AddString(serialization::getFunctionLookupScope(D->getDeclContext()));
    ID.AddInteger(Hasher.CalculateHash64());
    return ID.computeStableHash64();
  };
  // Body lookup also observes deduction and exception specification inputs.
  // Do not share this cache with the interface-only mode.
  if (!WritingAST || !ForBody)
    return Compute();
  return getOrComputeImpact({D, ImpactKind::Lookup}, Compute);
}

namespace {
// Lookup runs after Sema in a normal compilation and without Sema in query.
// Resolve semantic inputs through provider tables in both cases, including
// cached class instances whose definition was only completed by the consumer.
struct ReaderLookupImpacts {
  ASTReader &Reader;

  uint64_t getDeclImpactHash(const Decl *D) {
    // A textual header before the import can own the canonical decl of a
    // function or template used in a candidate's constraint/noexcept. Query
    // replay sees only the imported chain. Starting at the local canonical
    // decl, redecls() visits the most recent redecl first and the earliest
    // imported redecl last, matching the provider key used during replay.
    if (!D->isFromASTFile())
      for (const Decl *Redecl : D->getCanonicalDecl()->redecls())
        if (Redecl->isFromASTFile())
          D = Redecl;
    auto Identity = Reader.getStoredDeclHash(D);
    auto *MF = D->isFromASTFile() ? Reader.getOwningModuleFile(D) : nullptr;
    if (!Identity || !MF)
      return serialization::DeclImpactCycleSentinel;
    return Reader.lookupDeclImpact(*MF, *Identity).value_or(*Identity);
  }

  uint64_t getClassObservationImpactHash(const RecordDecl *RD, StringRef Kind) {
    // __va_list_tag is synthesized by ASTContext for the target ABI. Even
    // imported constructors can belong to this local builtin record. Its
    // fields are fixed by the compiler/target configuration, not a provider
    // BMI, and implicit member materialization must not enter the fingerprint.
    const Decl *VaListTag = RD->isImplicit() && RD->getLocation().isInvalid()
                                ? RD->getASTContext().getVaListTagDecl()
                                : nullptr;
    if (VaListTag && RD->getCanonicalDecl() == VaListTag->getCanonicalDecl()) {
      ODRHash H = makeDeclImpactHasher(RD);
      H.AddDecl(RD);
      for (const auto *Field : RD->fields())
        H.AddQualType(Field->getType().getCanonicalType());
      llvm::FoldingSetNodeID ID;
      ID.AddString("clang.module-rebuild.builtin-va-list");
      ID.AddString(Kind);
      ID.AddInteger(H.CalculateHash64());
      return ID.computeStableHash64();
    }
    auto Lookup = [&](const RecordDecl *Target) -> std::optional<uint64_t> {
      if (!Target || !Target->isFromASTFile())
        return std::nullopt;
      auto *MF = Reader.getOwningModuleFile(Target);
      if (!MF)
        return std::nullopt;
      for (const TagDecl *Key :
           {static_cast<const TagDecl *>(Target), Target->getCanonicalDecl()})
        if (auto ID = Reader.getStoredDeclHash(Key))
          if (auto Impact = Reader.lookupDeclImpact(
                  *MF, serialization::getClassObservationIdentity(*ID, Kind)))
            return *Impact;
      return std::nullopt;
    };
    SmallVector<uint64_t, 4> Impacts;
    if (auto Impact = Lookup(RD->getDefinition()))
      Impacts.push_back(*Impact);
    // The canonical declaration can come from a textual header. Imported
    // aliases still carry the provider summary, even if they are forwards.
    for (const auto *Redecl : RD->redecls())
      if (auto Impact = Lookup(cast<RecordDecl>(Redecl)))
        Impacts.push_back(*Impact);
    if (!Impacts.empty()) {
      // Several header copies can publish summaries of the same merged class
      // with different cached operation states. The local canonical/definition
      // choice must not select a different provider in compile and query.
      // Retain every imported summary so a change to any copy is observable;
      // deduplicate equal summaries and make their order irrelevant.
      if (llvm::is_contained(Impacts, serialization::DeclImpactCycleSentinel))
        return serialization::DeclImpactCycleSentinel;
      llvm::sort(Impacts);
      Impacts.erase(std::unique(Impacts.begin(), Impacts.end()), Impacts.end());
      if (Impacts.size() == 1)
        return Impacts.front();
      llvm::FoldingSetNodeID ID;
      ID.AddString("clang.module-rebuild.merged-class-observation");
      ID.AddString(Kind);
      ID.AddInteger(Impacts.size());
      for (uint64_t Impact : Impacts)
        ID.AddInteger(Impact);
      return ID.computeStableHash64();
    }
    if (const auto *CXX = dyn_cast<CXXRecordDecl>(RD))
      if (const auto *Pattern =
              serialization::getClassImpactInstantiationPattern(CXX))
        if (Pattern->getCanonicalDecl() != RD->getCanonicalDecl())
          return getClassObservationImpactHash(Pattern, Kind);
    return serialization::DeclImpactCycleSentinel;
  }
};

static ASTReader &getTypeHashSource(ReaderLookupImpacts &P) {
  return P.Reader;
}

static bool hasMemberLookupDefinition(ReaderLookupImpacts &P,
                                      const TagDecl *Tag) {
  for (const TagDecl *D : Tag->redecls()) {
    if (!D->isFromASTFile())
      continue;
    if (D->isCompleteDefinition())
      return true;
    if (!isa<RecordDecl>(D))
      continue;
    // Header merging can clear the imported definition bit in favor of a
    // textual definition. A published class summary still proves that the
    // provider supplied a definition. Its value (even a cycle sentinel) is
    // irrelevant here: member lookup observes only definition availability.
    auto *MF = P.Reader.getOwningModuleFile(D);
    if (!MF)
      continue;
    for (const TagDecl *Key : {D, D->getCanonicalDecl()})
      if (auto ID = P.Reader.getStoredDeclHash(Key))
        if (P.Reader.lookupDeclImpact(
                *MF, serialization::getClassObservationIdentity(
                         *ID, "class_property")))
          return true;
  }
  return false;
}

static std::optional<uint64_t>
getOverloadCandidateImpact(ASTReader &Reader, const FunctionDecl *FD) {
  // Visibility belongs to the lookup binding, not to this cached interface.
  // An exported using-declaration can expose a non-exported function, while
  // associated-class ADL and ordinary namespace lookup have different rules.
  // A textual header declaration may be canonical after merging with a BMI.
  // Find the imported redeclaration rather than discarding the whole entity.
  const FunctionDecl *Imported = nullptr;
  for (const auto *Redecl = FD->getMostRecentDecl(); Redecl;
       Redecl = Redecl->getPreviousDecl())
    if (Redecl->isFromASTFile())
      Imported = Redecl;
  if (!Imported)
    return std::nullopt;
  if (hasImplicitGlobalAllocationSignature(FD) &&
      !getExplicitImportedFunctionDecl(FD))
    return std::nullopt;
  FD = Imported;
  if (isTemplateInstantiation(FD->getTemplateSpecializationKind()))
    return std::nullopt;
  ReaderLookupImpacts Provider{Reader};

  ODRHash Hasher = makeDeclImpactHasher(FD);
  if (!addFunctionInterfaceImpact(Provider, Hasher, FD, /*ForLookup=*/true,
                                  /*ImportedOnly=*/true))
    return serialization::DeclImpactCycleSentinel;
  // A candidate moving between namespaces can change an unqualified or
  // using-directive lookup without changing its function type.
  llvm::FoldingSetNodeID ID;
  ID.AddString(serialization::getFunctionLookupScope(FD->getDeclContext()));
  ID.AddInteger(Hasher.CalculateHash64());
  return ID.computeStableHash64();
}

static uint64_t combineOverloadImpacts(SmallVectorImpl<uint64_t> &Impacts) {
  if (llvm::is_contained(Impacts, serialization::DeclImpactCycleSentinel))
    return serialization::DeclImpactCycleSentinel;
  llvm::sort(Impacts);
  llvm::FoldingSetNodeID ID;
  ID.AddString("clang.module-rebuild.overload-impact");
  ID.AddInteger(Impacts.size());
  for (uint64_t Impact : Impacts)
    ID.AddInteger(Impact);
  return ID.computeStableHash64();
}
} // namespace

uint64_t serialization::FunctionLookup::identity() const {
  llvm::FoldingSetNodeID ID;
  ID.AddString("clang.module-rebuild.structured-lookup");
  ID.AddString(Name);
  ID.AddInteger(Operator);
  ID.AddBoolean(LiteralOperator);
  if (DeductionGuide)
    ID.AddString("deduction-guide");
  ID.AddBoolean(ADL);
  if (Qualified)
    ID.AddString("qualified");
  if (DirectOnly)
    ID.AddString("direct-only");
  if (LocalHiding)
    ID.AddString("local-hiding");
  if (RecordIdentity) {
    ID.AddString(RecordModule);
    ID.AddInteger(RecordIdentity);
  }
  if (BindingIdentity) {
    ID.AddString("fixed-function-binding");
    ID.AddString(BindingModule);
    ID.AddInteger(BindingIdentity);
  }
  ID.AddInteger(Scope.size());
  for (const auto &Part : Scope)
    ID.AddString(Part);
  return ID.computeStableHash64();
}

std::optional<serialization::FunctionLookup>
serialization::describeFunctionLookup(DeclarationName Name,
                                      const DeclContext *Scope, bool ADL,
                                      bool Qualified) {
  FunctionLookup Result;
  Result.ADL = ADL;
  Result.Qualified = Qualified;
  if (Name.getNameKind() == DeclarationName::Identifier)
    Result.Name = Name.getAsIdentifierInfo()->getName().str();
  else if (Name.getNameKind() == DeclarationName::CXXOperatorName)
    Result.Operator = Name.getCXXOverloadedOperator();
  else if (Name.getNameKind() == DeclarationName::CXXLiteralOperatorName) {
    Result.Name = Name.getCXXLiteralIdentifier()->getName().str();
    Result.LiteralOperator = true;
  } else
    return std::nullopt;
  for (const DeclContext *DC = Scope; DC && !DC->isTranslationUnit();
       DC = DC->getParent()) {
    if (const auto *NS = dyn_cast<NamespaceDecl>(DC)) {
      if (NS->isAnonymousNamespace())
        return std::nullopt;
      Result.Scope.push_back(NS->getNameAsString());
    } else if (!DC->isTransparentContext())
      return std::nullopt;
  }
  std::reverse(Result.Scope.begin(), Result.Scope.end());
  return Result;
}

void serialization::OverloadImpactCache::setVisibleModules(
    llvm::ArrayRef<std::string> DirectImports) {
  VisibleModules.clear();
  FilterVisibleModules = true;
  if (ModuleFiles.empty())
    for (auto &MF : Reader.getModuleManager())
      ModuleFiles.try_emplace(MF.ModuleName, &MF);
  SmallVector<StringRef, 8> Worklist(DirectImports.begin(),
                                     DirectImports.end());
  while (!Worklist.empty()) {
    StringRef Name = Worklist.pop_back_val();
    if (!VisibleModules.try_emplace(Name, true).second)
      continue;
    if (auto *MF = ModuleFiles.lookup(Name))
      for (const std::string &Exported : MF->ExportedNamedModuleImports)
        Worklist.push_back(Exported);
  }
}

bool serialization::OverloadImpactCache::isDeclInVisibleModule(
    const Decl *D) const {
  if (!FilterVisibleModules || !D || !D->isFromASTFile())
    return true;
  auto *MF = Reader.getOwningModuleFile(D);
  if (!MF || !MF->StandardCXXModule)
    return true;
  return VisibleModules.contains(MF->ModuleName);
}

std::optional<uint64_t>
serialization::OverloadImpactCache::candidate(const FunctionDecl *FD) {
  FD = FD->getCanonicalDecl();
  auto [It, Inserted] = Candidates.try_emplace(FD);
  if (Inserted)
    It->second = getOverloadCandidateImpact(Reader, FD);
  return It->second;
}

uint64_t serialization::OverloadImpactCache::compute(const DeclContext *DC,
                                                     DeclarationName Name,
                                                     bool ADL, bool Qualified,
                                                     bool DirectOnly,
                                                     bool LocalHiding) {
  DC = DC->getPrimaryContext();
  auto Key = std::make_pair(DC, Name);
  auto &Cache = ADL           ? ADLLookups
                : DirectOnly  ? DirectLookups
                : Qualified   ? QualifiedLookups
                : LocalHiding ? LocalHidingLookups
                              : OrdinaryLookups;
  if (auto It = Cache.find(Key); It != Cache.end())
    return It->second;
  SmallVector<const DeclContext *, 8> Worklist{DC};
  llvm::SmallPtrSet<const DeclContext *, 8> SeenContexts;
  llvm::SmallPtrSet<const FunctionDecl *, 16> SeenFunctions;
  SmallVector<uint64_t, 8> Impacts;
  bool HidesOuterUsingDirectives = LocalHiding;
  auto Add = [&](const NamedDecl *D, bool VisibleBinding = false) {
    // Consumer-only using declarations are represented by separate recipes.
    // Their AST nodes do not exist when this snapshot is queried.
    if (isa<UsingShadowDecl>(D) && !D->isFromASTFile())
      return;
    D = D->getUnderlyingDecl();
    const auto *FD = dyn_cast<FunctionDecl>(D);
    if (const auto *FT = dyn_cast<FunctionTemplateDecl>(D))
      FD = FT->getTemplatedDecl();
    // Namespace lookup checks the actual binding below. The associated-class
    // ADL path still checks the friend, independently of namespace visibility.
    // Filter before deduplication: another binding may expose the same entity.
    if (FD && (VisibleBinding || isImportedFunctionLookupVisible(FD)) &&
        SeenFunctions.insert(FD->getCanonicalDecl()).second)
      if (auto Impact = candidate(FD))
        Impacts.push_back(*Impact);
  };
  while (!Worklist.empty()) {
    const DeclContext *Current = Worklist.pop_back_val()->getPrimaryContext();
    if (!SeenContexts.insert(Current).second)
      continue;
    if (const auto *RD = dyn_cast<CXXRecordDecl>(Current); ADL && RD) {
      if (const auto *Definition = RD->getDefinition()) {
        for (const FriendDecl *Friend : Definition->friends())
          if (const NamedDecl *D = Friend->getFriendDecl())
            if (D->getDeclName() == Name)
              // ADL finds friends of a reachable associated class even when
              // they are not visible to ordinary namespace lookup (including
              // friends declared in a global module fragment).
              Add(D, /*VisibleBinding=*/true);
        // Base classes contribute both their own friends and their enclosing
        // associated namespaces to ADL. Hash base semantic identities and
        // traverse transitive bases so base-list changes invalidate ADL.
        for (const auto &Base : Definition->bases()) {
          llvm::FoldingSetNodeID BaseID;
          BaseID.AddString("clang.module-rebuild.adl-base");
          BaseID.AddInteger(
              serialization::getSemanticTypeHash(Reader, Definition,
                                                 Base.getType()));
          Impacts.push_back(BaseID.computeStableHash64());
          if (const auto *BaseRD = Base.getType()->getAsCXXRecordDecl())
            Worklist.push_back(BaseRD);
        }
      }
      continue;
    }
    auto CheckVisible = [&](const Decl *DeclToCheck) {
      return ADL || isDeclInVisibleModule(DeclToCheck);
    };
    bool FoundOrdinary = false;
    for (const NamedDecl *D : Current->lookup(Name)) {
      // DeclContext::lookup also returns hidden friends. They participate only
      // through the associated-class recipes above, never ordinary lookup.
      const auto *Canonical =
          cast<NamedDecl>(D->getUnderlyingDecl()->getCanonicalDecl());
      unsigned Namespace = Current->isFileContext()
                               ? Decl::IDNS_Ordinary
                               : Decl::IDNS_Ordinary | Decl::IDNS_Member;
      if (!D->isInIdentifierNamespace(Namespace))
        continue;
      const auto *FD = dyn_cast<FunctionDecl>(Canonical);
      if (const auto *FT = dyn_cast<FunctionTemplateDecl>(Canonical))
        FD = FT->getTemplatedDecl();
      if (FD) {
        if (isa<UsingShadowDecl>(D)) {
          // Use the using-declaration's visibility or the target's namespace
          // declarations. A lazily loaded friend in a cached specialization
          // must not promote a hidden target through a using-declaration.
          bool ShadowVisible =
              (!D->isInvisibleOutsideTheOwningModule() ||
               D->isInExportDeclContext()) &&
              CheckVisible(D);
          if (!ShadowVisible &&
              !isImportedFunctionLookupVisible(FD, FD->getDeclContext(),
                                               CheckVisible))
            continue;
        } else if (!isImportedFunctionLookupVisible(FD, Current, CheckVisible))
          continue;
        // Local namespace bindings to an imported C-linkage function are
        // replayed separately. The imported entity alone does not make this
        // binding part of the provider's namespace lookup.
        if (!isa<UsingShadowDecl>(D) &&
            !getImportedFunctionLookupDecl(FD, Current))
          continue;
      } else if ((Canonical->isInvisibleOutsideTheOwningModule() &&
                  !Canonical->isInExportDeclContext()) ||
                 !CheckVisible(D))
        continue;
      FoundOrdinary = true;
      if (Qualified || !HidesOuterUsingDirectives || DC->Encloses(Current))
        Add(D, /*VisibleBinding=*/true);
    }
    if (Current == DC && FoundOrdinary)
      HidesOuterUsingDirectives = true;
    if (!ADL && !DirectOnly && !(Qualified && FoundOrdinary))
      for (const auto *Using : Current->using_directives())
        // Traverse even hidden namespaces: a transitive using-directive can
        // nominate an inner namespace whose candidates participate here.
        if (Using->isFromASTFile() && CheckVisible(Using))
          Worklist.push_back(Using->getNominatedNamespace());
  }
  uint64_t Impact = combineOverloadImpacts(Impacts);
  Cache[Key] = Impact;
  return Impact;
}

uint64_t
serialization::OverloadImpactCache::compute(const FunctionDecl *Anchor) {
  if (Anchor)
    return compute(Anchor->getDeclContext(), Anchor->getDeclName(), false,
                   true);
  SmallVector<uint64_t, 0> Empty;
  return combineOverloadImpacts(Empty);
}

uint64_t serialization::OverloadImpactCache::compute(const FunctionLookup &L) {
  ASTContext &Context = Reader.getContext();
  const DeclContext *DC = Context.getTranslationUnitDecl();
  if (L.RecordIdentity || L.BindingIdentity) {
    if (ModuleFiles.empty())
      for (auto &MF : Reader.getModuleManager())
        ModuleFiles.try_emplace(MF.ModuleName, &MF);
  }
  if (L.BindingIdentity) {
    auto *MF = ModuleFiles.lookup(L.BindingModule);
    const auto *FD = MF ? dyn_cast_or_null<FunctionDecl>(
                             Reader.lookupDeclByIdentity(*MF, L.BindingIdentity))
                       : nullptr;
    SmallVector<uint64_t, 1> Impacts;
    if (FD)
      if (auto Impact = candidate(FD))
        Impacts.push_back(*Impact);
    return combineOverloadImpacts(Impacts);
  }
  if (L.DeductionGuide) {
    auto *MF = ModuleFiles.lookup(L.RecordModule);
    auto *TD = MF ? dyn_cast_or_null<TemplateDecl>(
                        Reader.lookupDeclByIdentity(*MF, L.RecordIdentity))
                  : nullptr;
    if (!TD)
      return compute(nullptr);
    DeclarationName GuideName =
        Context.DeclarationNames.getCXXDeductionGuideName(TD);
    return compute(TD->getDeclContext(), GuideName, /*ADL=*/false,
                   /*Qualified=*/true, /*DirectOnly=*/true,
                   /*LocalHiding=*/false);
  }
  if (L.RecordIdentity) {
    auto *MF = ModuleFiles.lookup(L.RecordModule);
    const Decl *Record =
        MF ? Reader.lookupDeclByIdentity(*MF, L.RecordIdentity) : nullptr;
    const auto *RD = dyn_cast_or_null<CXXRecordDecl>(Record);
    if (!RD)
      return compute(nullptr);
    DC = RD;
  }
  for (const auto &Part : L.Scope) {
    const NamespaceDecl *Namespace = nullptr;
    for (const NamedDecl *D : DC->lookup(&Context.Idents.get(Part)))
      if ((Namespace = dyn_cast<NamespaceDecl>(D)))
        break;
    if (!Namespace)
      return compute(nullptr);
    DC = Namespace;
  }
  DeclarationName Name;
  if (L.Operator)
    Name = Context.DeclarationNames.getCXXOperatorName(
        static_cast<OverloadedOperatorKind>(L.Operator));
  else if (L.LiteralOperator)
    Name = Context.DeclarationNames.getCXXLiteralOperatorName(
        &Context.Idents.get(L.Name));
  else
    Name = &Context.Idents.get(L.Name);
  return compute(DC, Name, L.ADL, L.Qualified, L.DirectOnly, L.LocalHiding);
}

uint64_t ASTWriter::getDefaultArgumentImpactHash(const ParmVarDecl *D) {
  ODRHash Hasher = makeDeclImpactHasher(D);
  const Expr *Default = D->hasUninstantiatedDefaultArg()
                            ? D->getUninstantiatedDefaultArg()
                            : D->getDefaultArg();
  Hasher.AddStmt(Default);
  if (!addReferencedImpacts(*this, Hasher, Default, D->getASTContext()))
    return serialization::DeclImpactCycleSentinel;
  return Hasher.CalculateHash64();
}

uint64_t ASTWriter::getMacroImpactHash(const IdentifierInfo *II,
                                       MacroInfo *MI) {
  if (!PP)
    return 0;
  return computeMacroImpactHash(II, MI, *PP);
}

uint64_t serialization::MemberLookup::identity() const {
  llvm::FoldingSetNodeID ID;
  ID.AddString("clang.module-rebuild.member-lookup");
  ID.AddString(RecordModule);
  ID.AddInteger(RecordIdentity);
  ID.AddString(Name);
  ID.AddInteger(Operator);
  ID.AddInteger(LookupKind);
  return ID.computeStableHash64();
}

uint64_t
serialization::MemberLookupImpactCache::compute(const MemberLookup &L) {
  uint64_t Key = L.identity();
  auto It = Impacts.find(Key);
  if (It != Impacts.end())
    return It->second;
  if (ModuleFiles.empty())
    for (auto &MF : Reader.getModuleManager())
      ModuleFiles.try_emplace(MF.ModuleName, &MF);
  uint64_t Impact = DeclImpactCycleSentinel;
  ModuleFile *Owner = ModuleFiles.lookup(L.RecordModule);
  const auto *RD =
      Owner ? dyn_cast_or_null<CXXRecordDecl>(
                  Reader.lookupDeclByIdentity(*Owner, L.RecordIdentity))
            : nullptr;
  if (RD) {
    ReaderLookupImpacts P{Reader};
    DeclarationName Name =
        L.Operator ? Reader.getContext().DeclarationNames.getCXXOperatorName(
                         static_cast<OverloadedOperatorKind>(L.Operator))
                   : DeclarationName(&Reader.getContext().Idents.get(L.Name));
    Impact = computeMemberLookupImpact(P, RD, Name, /*ImportedOnly=*/true);
  }
  Impacts[Key] = Impact;
  return Impact;
}
