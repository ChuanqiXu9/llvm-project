//===- DeclInfoHash.cpp - DeclInfo serialization helpers ------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// DeclInfoHash is used as a semantic lookup key for cross-module DeclInfo
// resolution. Its purpose is to preserve enough semantic identity for
// ASTReader to find the corresponding declaration in the target module; it is
// not intended to be a complete serialization of the declaration or a full ODR
// hash of its definition.
//
// In general, the hash only needs to capture the information that makes a
// declaration uniquely identifiable by meaning. For example, for a class
// declaration we usually only need its name together with the semantic context
// that owns it. We intentionally do not hash every member function or member
// variable, because in a valid C++ program a fully-qualified class name should
// identify a unique class declaration.
//
// The same principle applies to other declarations in this file: include the
// semantic properties that are necessary for lookup, and avoid spelling or
// source-location details that do not affect which declaration ASTReader should
// resolve to.
//
//===----------------------------------------------------------------------===//

#include "ASTCommon.h"
#include "clang/AST/ASTContext.h"
#include "clang/AST/Decl.h"
#include "clang/AST/DeclBase.h"
#include "clang/AST/DeclVisitor.h"
#include "clang/AST/DeclarationName.h"
#include "clang/AST/DynamicRecursiveASTVisitor.h"
#include "clang/AST/ExprConcepts.h"
#include "clang/AST/NestedNameSpecifier.h"
#include "clang/AST/ODRHash.h"
#include "clang/AST/TemplateBase.h"
#include "clang/AST/TemplateName.h"
#include "clang/AST/TypeLoc.h"
#include "clang/AST/TypeVisitor.h"
#include "clang/Basic/IdentifierTable.h"
#include "clang/Basic/Module.h"
#include "clang/Basic/SourceManager.h"
#include "clang/Serialization/ASTBitCodes.h"
#include "clang/Serialization/ASTReader.h"
#include "clang/Serialization/ASTWriter.h"
#include "clang/Serialization/DeclImpact.h"
#include "llvm/ADT/FoldingSet.h"
#include "llvm/ADT/STLExtras.h"
#include "llvm/ADT/ScopeExit.h"
#include "llvm/ADT/SmallPtrSet.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/Support/raw_ostream.h"

using namespace clang;
using namespace clang::serialization;

struct clang::DeclInfoConstraintCache {
  struct Replay {
    ODRHash Before, After;
    llvm::FoldingSetNodeID Data;
  };
  struct Profile {
    std::vector<Replay> Replays;
    SmallVector<const ConceptDecl *, 2> Concepts;
    bool CollectedConcepts = false;
    unsigned ProfileUses = 0;
  };
  llvm::DenseMap<const Expr *, std::unique_ptr<Profile>> Profiles;
  llvm::DenseMap<const ConceptDecl *, llvm::FoldingSetNodeID> ConceptContexts;
  unsigned ReplayCount = 0;

  Profile &get(const Expr *E) {
    auto &P = Profiles[E];
    if (!P)
      P = std::make_unique<Profile>();
    return *P;
  }
};

// Exclude simple arithmetic constraints without walking type/declaration
// machinery. Unknown syntax always falls back to the complete visitor.
static bool mayReferenceConcepts(const Expr *E) {
  SmallVector<const Stmt *, 8> Worklist{E};
  unsigned Visited = 0;
  while (!Worklist.empty()) {
    if (++Visited > 8)
      return true;
    const Stmt *S = Worklist.pop_back_val();
    if (!S)
      continue;
    if (isa<IntegerLiteral, CXXBoolLiteralExpr>(S))
      continue;
    if (const auto *Trait = dyn_cast<UnaryExprOrTypeTraitExpr>(S)) {
      if (Trait->isArgumentType()) {
        const Type *T = Trait->getArgumentType().getTypePtr();
        if (!isa<BuiltinType, TemplateTypeParmType>(T))
          return true;
        continue;
      }
    } else if (!isa<BinaryOperator, UnaryOperator, ParenExpr, ImplicitCastExpr>(
                   S))
      return true;
    llvm::append_range(Worklist, S->children());
  }
  return false;
}

// C<T> and namespace-qualified variants have exactly one concept reference
// when their written arguments contain no expressions or compound types.
// Check written arguments, since canonical types may hide such expressions.
static const ConceptDecl *getSimpleConstraintConcept(const Expr *E) {
  const auto *C = dyn_cast<ConceptSpecializationExpr>(E);
  if (!C)
    return nullptr;
  for (NestedNameSpecifier NNS =
           C->getNestedNameSpecifierLoc().getNestedNameSpecifier();
       NNS;) {
    auto Kind = NNS.getKind();
    if (Kind == NestedNameSpecifier::Kind::Namespace) {
      NNS = NNS.getAsNamespaceAndPrefix().Prefix;
      continue;
    }
    if (Kind == NestedNameSpecifier::Kind::Global)
      break;
    return nullptr;
  }
  if (const auto *Args = C->getTemplateArgsAsWritten())
    for (const auto &Arg : Args->arguments()) {
      if (Arg.getArgument().getKind() != TemplateArgument::Type)
        return nullptr;
      const TypeSourceInfo *TSI = Arg.getTypeSourceInfo();
      QualType T = TSI ? TSI->getType() : Arg.getArgument().getAsType();
      if (!isa<BuiltinType, TemplateTypeParmType>(T.getTypePtr()))
        return nullptr;
    }
  const auto *CD =
      dyn_cast_or_null<ConceptDecl>(C->getNamedConcept().getAsTemplateDecl());
  return CD ? CD->getCanonicalDecl() : nullptr;
}

static ArrayRef<const ConceptDecl *>
getConstraintConcepts(DeclInfoConstraintCache::Profile &P, const Expr *E) {
  if (!P.CollectedConcepts) {
    class Collector : public DynamicRecursiveASTVisitor {
      SmallVectorImpl<const ConceptDecl *> &Concepts;

    public:
      explicit Collector(SmallVectorImpl<const ConceptDecl *> &Concepts)
          : Concepts(Concepts) {}
      bool VisitConceptReference(ConceptReference *Reference) override {
        if (const auto *CD = dyn_cast_or_null<ConceptDecl>(
                Reference->getNamedConcept().getAsTemplateDecl()))
          Concepts.push_back(CD->getCanonicalDecl());
        return true;
      }
    };
    // Traverse written constraints, including nested/compound requirements,
    // without following a concept's definition or satisfaction.
    if (mayReferenceConcepts(E))
      Collector(P.Concepts).TraverseStmt(const_cast<Expr *>(E));
    P.CollectedConcepts = true;
  }
  return P.Concepts;
}

ArrayRef<const ConceptDecl *>
ASTWriter::profileDeclInfoConstraint(const Expr *E, llvm::FoldingSetNodeID &ID,
                                     ODRHash &Hasher) {
  if (!ConstraintProfiles)
    ConstraintProfiles = std::make_shared<DeclInfoConstraintCache>();
  auto &P = ConstraintProfiles->get(E);
  // Most standalone constraints are profiled only a few times. Copying whole
  // hasher states for them costs more time and memory than profiling again.
  // Admit only repeatedly used constraints (notably enclosing partials).
  if (P.ProfileUses < 32) {
    ++P.ProfileUses;
    E->ProcessODRHash(ID, Hasher);
    return getConstraintConcepts(P, E);
  }
  for (const auto &Replay : P.Replays)
    if (Hasher.hasSameState(Replay.Before)) {
      ID.AddNodeID(Replay.Data);
      Hasher = Replay.After;
      return getConstraintConcepts(P, E);
    }
  // A constraint can appear in many different surrounding profiles. Bound
  // storage per expression; unmatched states always use the original profiler.
  if (P.Replays.size() == 4 || ConstraintProfiles->ReplayCount == 1024) {
    E->ProcessODRHash(ID, Hasher);
    return getConstraintConcepts(P, E);
  }
  ODRHash Before = Hasher;
  llvm::FoldingSetNodeID Data;
  E->ProcessODRHash(Data, Hasher);
  ID.AddNodeID(Data);
  P.Replays.push_back({std::move(Before), Hasher, std::move(Data)});
  ++ConstraintProfiles->ReplayCount;
  return getConstraintConcepts(P, E);
}

namespace {
template <typename Source>
class DeclInfoHashVisitor : public ConstDeclVisitor<DeclInfoHashVisitor<Source>> {
  using Inherited = ConstDeclVisitor<DeclInfoHashVisitor<Source>>;
  llvm::FoldingSetNodeID ID;
  ODRHash Hasher;
  Source &Writer;
  Module *WritingModule;
  // PCM declaration keys retain their serialization context. Type impacts
  // compare the same C++ type across independently merged ASTs.
  bool ForTypeImpact;
  llvm::SmallPtrSet<const Type *, 8> TypesWithSemanticIdentity;

public:
  explicit DeclInfoHashVisitor(Source &W, Module *WritingModule,
                               bool ForTypeImpact = false,
                               const ASTContext *Ctx = nullptr)
      : Hasher(Ctx ? ODRHash(*Ctx,
                             Ctx->getLangOpts().ModuleRebuildIgnoreLineMacroImpact
                                 ? ODRHash::ProfileMode::NormalizeBuiltinLine
                                 : ODRHash::ProfileMode::Full,
                             /*NormalizeTemplateParameters=*/true)
                   : ODRHash()),
        Writer(W), WritingModule(WritingModule), ForTypeImpact(ForTypeImpact) {}

  uint64_t computeStableHash() {
    ID.AddInteger(Hasher.CalculateHash64());
    return ID.computeStableHash64();
  }

  uint64_t computeArgumentHash(const Decl *D, ArrayRef<TemplateArgument> Args) {
    const ASTContext &Ctx = D->getASTContext();
    auto Mode = Ctx.getLangOpts().ModuleRebuildIgnoreLineMacroImpact
                    ? ODRHash::ProfileMode::NormalizeBuiltinLine
                    : ODRHash::ProfileMode::Full;
    Hasher = ODRHash(Ctx, Mode, /*NormalizeTemplateParameters=*/true);
    ID.AddInteger(Args.size());
    for (const auto &Arg : Args)
      AddTemplateArgument(Arg);
    return computeStableHash();
  }

  llvm::FoldingSetNodeID buildConstraintConceptContext(const ConceptDecl *D) {
    AddConstraintConceptUncached(D);
    return std::move(ID);
  }

  void VisitFunctionDecl(const FunctionDecl *D) {
    VisitValueDecl(D);
    ID.AddInteger(D->getNumParams());
    ID.AddInteger(D->isVariadic());

    const FunctionTemplateDecl *FTD = getFunctionTemplateForIdentity(D);
    const FunctionDecl *ConstraintSource = FTD ? FTD->getTemplatedDecl() : D;
    llvm::SmallVector<AssociatedConstraint, 1> Constraints;
    ConstraintSource->getAssociatedConstraints(Constraints);
    ID.AddInteger(Constraints.size());
    for (const AssociatedConstraint &Constraint : Constraints)
      AddConstraint(Constraint.ConstraintExpr);

    if (const auto *MD = dyn_cast<CXXMethodDecl>(D)) {
      ID.AddInteger(MD->isConst());
      ID.AddInteger(MD->isVolatile());
      ID.AddInteger(MD->isStatic());
      ID.AddInteger(static_cast<unsigned>(MD->getRefQualifier()));
    }

    // The templated FunctionDecl is what many redeclaration links refer to,
    // rather than its surrounding FunctionTemplateDecl. Two function
    // templates can otherwise have the same function name and function type
    // while differing only in their template-head, for example libc++'s
    // SFINAE overloads of allocator_traits::
    // select_on_container_copy_construction. Keep those FunctionDecls distinct
    // without hashing default template arguments, which are not part of a
    // function template's identity.
    AddTemplateParameterListIdentity(FTD ? FTD->getTemplateParameters()
                                         : nullptr);

    ID.AddInteger(D->isThisDeclarationADefinition());

    // Important for ParmVarDecl and LocalVarDecl to find the corresponding
    // function.
    if (const Module *M = D->getOwningModule()) {
      // An externally visible GMF function denotes the same entity whichever
      // header copy supplies its template pattern. Its host module is not its
      // semantic identity. Keep the discriminator for named-module and
      // internal-linkage functions; parameters and locals separately retain
      // their writer-unit identity below.
      if (!M->isGlobalModule() || !D->isExternallyVisible())
        ID.AddString(M->getTopLevelModule()->Name);
    }

    AddImplicitInstantiationLocalRedeclIndex(D);
  }

  void VisitCXXMethodDecl(const CXXMethodDecl *D) {
    VisitFunctionDecl(D);
    ID.AddInteger(D->isExplicitObjectMemberFunction());
  }

  void VisitCXXConstructorDecl(const CXXConstructorDecl *D) {
    VisitCXXMethodDecl(D);
    ID.AddInteger(D->isExplicit());
    ID.AddInteger(D->isDefaultConstructor());
    ID.AddInteger(D->isCopyConstructor());
    ID.AddInteger(D->isMoveConstructor());
  }

  void VisitValueDecl(const ValueDecl *D) {
    VisitDecl(D);
    AddQualType(D->getType(), /*FunctionDeclaration=*/isa<FunctionDecl>(D));
  }

  void VisitVarDecl(const VarDecl *D) {
    VisitValueDecl(D);
    ID.AddInteger(D->isStaticLocal());
    if (D->isStaticLocal() && D->getLexicalDeclContext()->isFunctionOrMethod())
      ID.AddInteger(Writer.getAnonymousDeclarationNumber(D));
    ID.AddInteger(D->isStaticDataMember());
    ID.AddInteger(D->hasGlobalStorage());

    ID.AddInteger(D->isLocalVarDecl());
    // For local decl, it is important to find the corresponding function.
    if (D->isLocalVarDecl() && D->getOwningModule())
      ID.AddString(D->getOwningModule()->getTopLevelModule()->Name);

    // A function-local variable is not a stable API entity that can be
    // rebound across module units. In particular, the owning semantic module
    // of an implicitly instantiated declaration can be the module containing
    // the template, not the BMI that serialized this particular instantiation.
    // Use the writing module unit as the producer identity instead.
    if (D->isLocalVarDecl() && !isa<ParmVarDecl>(D)) {
      addWritingModuleUnitIdentity();
      if (!D->isStaticLocal() && !ForTypeImpact) {
        unsigned Occur = 0;
        for (const Decl *Sibling : D->getLexicalDeclContext()->noload_decls()) {
          if (Sibling == D)
            break;
          if (const auto *Other = dyn_cast<VarDecl>(Sibling);
              Other && Other->getDeclName() == D->getDeclName())
            ++Occur;
        }
        if (Occur > 0)
          ID.AddInteger(Occur);
      }
    }

    ID.AddInteger(D->isFileVarDecl());
    ID.AddInteger(D->isThisDeclarationADefinition());
    ID.AddInteger(D->getLanguageLinkage());
  }

  void VisitDecompositionDecl(const DecompositionDecl *D) {
    VisitVarDecl(D);
    ID.AddInteger(D->bindings().size());
    for (const BindingDecl *B : D->bindings())
      AddDeclarationNameIfNamed(B);
  }

  void VisitParmVarDecl(const ParmVarDecl *D) {
    VisitVarDecl(D);
    ID.AddInteger(D->getFunctionScopeIndex());
    ID.AddInteger(D->getFunctionScopeDepth());
    ID.AddInteger(D->isKNRPromoted());
    ID.AddInteger(D->isExplicitObjectParameter());
    if (D->getOriginalType() != D->getType())
      AddQualType(D->getOriginalType());

    // Important for ParmVarDecl and LocalVarDecl to find the corresponding
    // function.
    if (const Module *M = D->getOwningModule())
      ID.AddString(M->getTopLevelModule()->Name);

    // ParmVarDecl does not necessarily satisfy isLocalVarDecl(), so give it
    // the same producer-module-unit discriminator explicitly.
    addWritingModuleUnitIdentity();
  }

  void VisitFieldDecl(const FieldDecl *D) {
    VisitValueDecl(D);
    ID.AddInteger(D->isBitField());
    ID.AddInteger(D->isUnnamedBitField());
    if (D->isUnnamedBitField())
      ID.AddInteger(D->getFieldIndex());
    ID.AddInteger(D->isAnonymousStructOrUnion());
  }

  void VisitLinkageSpecDecl(const LinkageSpecDecl *D) {
    VisitDecl(D);
    ID.AddInteger(static_cast<unsigned>(D->getLanguage()));
  }

  void VisitLifetimeExtendedTemporaryDecl(
      const LifetimeExtendedTemporaryDecl *D) {
    VisitDecl(D);
    ID.AddInteger(D->getManglingNumber());
    if (const ValueDecl *Ext = D->getExtendingDecl())
      AddDecl(Ext);
  }

  void VisitEnumConstantDecl(const EnumConstantDecl *D) { VisitValueDecl(D); }

  void VisitTemplateParamObjectDecl(const TemplateParamObjectDecl *D) {
    VisitValueDecl(D);
    AddTemplateValue(D->getValue());
  }

  // APValue::Profile is suitable for scalar values, but contains AST pointers
  // for references, including those nested inside a class-valued argument.
  void AddTemplateValue(const APValue &V) {
    ID.AddInteger(V.getKind());
    switch (V.getKind()) {
    case APValue::Struct:
      for (unsigned I = 0; I != V.getStructNumBases(); ++I)
        AddTemplateValue(V.getStructBase(I));
      for (unsigned I = 0; I != V.getStructNumFields(); ++I)
        AddTemplateValue(V.getStructField(I));
      return;
    case APValue::Union:
      if (auto *F = V.getUnionField()) {
        ID.AddInteger(F->getFieldIndex() + 1);
        AddTemplateValue(V.getUnionValue());
      } else
        ID.AddInteger(0);
      return;
    case APValue::Array: {
      unsigned Size = V.getArraySize(), N = V.getArrayInitializedElts();
      ID.AddInteger(Size);
      if (!Size)
        return;
      const APValue &Last = V.hasArrayFiller() ? V.getArrayFiller()
                                               : V.getArrayInitializedElt(--N);
      // Explicit and implicit trailing fillers denote the same value. Use
      // process-local profiles only for equality within this AST.
      llvm::FoldingSetNodeID LastID;
      Last.Profile(LastID);
      while (N) {
        llvm::FoldingSetNodeID ElementID;
        V.getArrayInitializedElt(N - 1).Profile(ElementID);
        if (ElementID != LastID)
          break;
        --N;
      }
      ID.AddInteger(N);
      for (unsigned I = 0; I != N; ++I)
        AddTemplateValue(V.getArrayInitializedElt(I));
      AddTemplateValue(Last);
      return;
    }
    case APValue::LValue: {
      const auto &Base = V.getLValueBase();
      if (auto *D = Base.dyn_cast<const ValueDecl *>())
        AddTemplateValueDeclRef(cast<ValueDecl>(D->getCanonicalDecl()));
      else if (auto *E = Base.dyn_cast<const Expr *>())
        AddExpr(E);
      else if (auto TI = Base.dyn_cast<TypeInfoLValue>())
        AddQualType(QualType(TI.getType(), 0));
      ID.AddInteger(V.getLValueOffset().getQuantity());
      ID.AddBoolean(V.isNullPointer());
      ID.AddBoolean(V.isLValueOnePastTheEnd());
      ID.AddBoolean(V.hasLValuePath());
      if (V.hasLValuePath()) {
        QualType T = Base.getType();
        ID.AddInteger(V.getLValuePath().size());
        for (auto Entry : V.getLValuePath()) {
          if (const auto *AT = T->getAsArrayTypeUnsafe()) {
            ID.AddInteger(Entry.getAsArrayIndex());
            T = AT->getElementType();
          } else {
            auto Part = Entry.getAsBaseOrMember();
            const Decl *D = Part.getPointer();
            AddDecl(D->getCanonicalDecl());
            ID.AddBoolean(Part.getInt());
            if (auto *Field = dyn_cast<FieldDecl>(D))
              T = Field->getType();
            else
              T = D->getASTContext().getCanonicalTagType(cast<CXXRecordDecl>(D));
          }
        }
      }
      return;
    }
    case APValue::MemberPointer:
      if (const ValueDecl *Member = V.getMemberPointerDecl())
        AddTemplateValueDeclRef(Member);
      ID.AddBoolean(V.isMemberPointerToDerivedMember());
      ID.AddInteger(V.getMemberPointerPath().size());
      for (const auto *RD : V.getMemberPointerPath())
        AddDecl(RD->getCanonicalDecl());
      return;
    case APValue::Vector:
      ID.AddInteger(V.getVectorLength());
      for (unsigned I = 0; I != V.getVectorLength(); ++I)
        AddTemplateValue(V.getVectorElt(I));
      return;
    case APValue::AddrLabelDiff:
      AddDecl(V.getAddrLabelDiffLHS()->getLabel());
      AddDecl(V.getAddrLabelDiffRHS()->getLabel());
      return;
    default:
      V.Profile(ID);
      return;
    }
  }

  void VisitIndirectFieldDecl(const IndirectFieldDecl *D) {
    VisitValueDecl(D);
    ID.AddInteger(D->getChainingSize());
    for (auto It = D->chain_begin(); It != D->chain_end(); ++It)
      AddDecl(*It);
  }

  void VisitTypedefNameDecl(const TypedefNameDecl *D) {
    VisitDecl(D);
    ID.AddInteger(D->isTransparentTag());
  }

  void VisitTemplateTypeParmDecl(const TemplateTypeParmDecl *D) {
    VisitDecl(D);
    ID.AddInteger(D->getDepth());
    ID.AddInteger(D->getIndex());
    ID.AddInteger(D->isParameterPack());
    ID.AddInteger(D->isPackExpansion());
    UnsignedOrNone NumExpansions = D->getNumExpansionParameters();
    ID.AddInteger(NumExpansions.has_value());
    if (NumExpansions)
      ID.AddInteger(*NumExpansions);
    ID.AddInteger(D->wasDeclaredWithTypename());
    ID.AddInteger(D->hasTypeConstraint());

    llvm::SmallVector<AssociatedConstraint, 1> Constraints;
    D->getAssociatedConstraints(Constraints);
    ID.AddInteger(Constraints.size());
    for (const AssociatedConstraint &Constraint : Constraints)
      AddConstraint(Constraint.ConstraintExpr);
  }

  void VisitNonTypeTemplateParmDecl(const NonTypeTemplateParmDecl *D) {
    VisitValueDecl(D);
    ID.AddInteger(D->getDepth());
    ID.AddInteger(D->getIndex());
    ID.AddInteger(D->isParameterPack());
    ID.AddInteger(D->isPackExpansion());
    ID.AddInteger(D->isExpandedParameterPack());
    if (D->isExpandedParameterPack()) {
      ID.AddInteger(D->getNumExpansionTypes());
      for (unsigned I = 0, E = D->getNumExpansionTypes(); I != E; ++I)
        AddQualType(D->getExpansionType(I));
    }

    llvm::SmallVector<AssociatedConstraint, 1> Constraints;
    D->getAssociatedConstraints(Constraints);
    ID.AddInteger(Constraints.size());
    for (const AssociatedConstraint &Constraint : Constraints)
      AddConstraint(Constraint.ConstraintExpr);
  }

  void VisitTemplateTemplateParmDecl(const TemplateTemplateParmDecl *D) {
    VisitDecl(D);
    ID.AddInteger(D->getDepth());
    ID.AddInteger(D->getIndex());
    ID.AddInteger(D->wasDeclaredWithTypename());
    ID.AddInteger(D->isParameterPack());
    ID.AddInteger(D->isPackExpansion());
    ID.AddInteger(D->isExpandedParameterPack());
    AddTemplateParameterListSemantics(D->getTemplateParameters());
    if (D->isExpandedParameterPack()) {
      ID.AddInteger(D->getNumExpansionTemplateParameters());
      for (unsigned I = 0, E = D->getNumExpansionTemplateParameters(); I != E;
           ++I)
        AddTemplateParameterListSemantics(D->getExpansionTemplateParameters(I));
    }
  }

  void VisitUsingShadowDecl(const UsingShadowDecl *D) {
    VisitDecl(D);

    if (auto *Introducer = D->getIntroducer())
      AddDecl(Introducer);
    if (NamedDecl *Target = D->getTargetDecl())
      AddDecl(Target);
  }

  void VisitNamespaceAliasDecl(const NamespaceAliasDecl *D) {
    VisitDecl(D);
    AddNestedNameSpecifier(D->getQualifier());
    AddDecl(D->getAliasedNamespace());
  }

  void VisitUsingDecl(const UsingDecl *D) {
    VisitDecl(D);
    ID.AddInteger(D->isAccessDeclaration());
    ID.AddInteger(D->hasTypename());
    AddNestedNameSpecifier(D->getQualifier());
  }

  void VisitUsingEnumDecl(const UsingEnumDecl *D) {
    VisitDecl(D);
    AddNestedNameSpecifier(D->getQualifier());
    AddDecl(D->getEnumDecl());
  }

  void VisitUsingPackDecl(const UsingPackDecl *D) {
    VisitDecl(D);
    AddDecl(D->getInstantiatedFromUsingDecl());
    ID.AddInteger(D->expansions().size());
    for (NamedDecl *Expansion : D->expansions())
      AddDecl(Expansion);
  }

  void VisitUsingDirectiveDecl(const UsingDirectiveDecl *D) {
    VisitDecl(D);
    AddNestedNameSpecifier(D->getQualifier());
    AddDecl(D->getNominatedNamespace());
    AddDecl(dyn_cast_or_null<Decl>(D->getCommonAncestor()));
  }

  void VisitUnresolvedUsingValueDecl(const UnresolvedUsingValueDecl *D) {
    VisitValueDecl(D);
    ID.AddInteger(D->isAccessDeclaration());
    ID.AddInteger(D->isPackExpansion());
    AddNestedNameSpecifier(D->getQualifier());
  }

  void VisitUnresolvedUsingTypenameDecl(const UnresolvedUsingTypenameDecl *D) {
    VisitDecl(D);
    ID.AddInteger(D->isPackExpansion());
    AddNestedNameSpecifier(D->getQualifier());
  }

  void VisitFriendDecl(const FriendDecl *D) {
    VisitDecl(D);
    ID.AddInteger(D->isPackExpansion());
    if (NamedDecl *ND = D->getFriendDecl())
      AddDecl(ND);
    else if (TypeSourceInfo *TSI = D->getFriendType())
      AddQualType(TSI->getType());
  }

  void VisitFriendTemplateDecl(const FriendTemplateDecl *D) {
    VisitDecl(D);
    ArrayRef<TemplateParameterList *> TPLists = D->getTemplateParameterLists();
    ID.AddInteger(TPLists.size());
    for (const TemplateParameterList *TPL : TPLists)
      AddTemplateParameterListSemantics(TPL);

    if (TypeSourceInfo *TSI = D->getFriendType())
      AddQualType(TSI->getType());
    else
      AddDecl(D->getFriendDecl());
  }

  void VisitImportDecl(const ImportDecl *D) {
    VisitDecl(D);
    if (const Module *M = D->getImportedModule()) {
      ID.AddInteger(static_cast<unsigned>(M->Kind));
      addModuleName(M->getFullModuleName());
      if (M->isNamedModule())
        addModuleName(M->getPrimaryModuleInterfaceName());
    } else {
      ID.AddInteger(0);
    }
  }

  void VisitFunctionTemplateDecl(const FunctionTemplateDecl *D) {
    VisitDecl(D);
    AddDecl(D->getTemplatedDecl());
  }

  void VisitClassTemplateDecl(const ClassTemplateDecl *D) {
    VisitDecl(D);
    llvm::SmallVector<AssociatedConstraint, 2> Constraints;
    D->getAssociatedConstraints(Constraints);
    ID.AddInteger(Constraints.size());
    for (const AssociatedConstraint &Constraint : Constraints)
      AddConstraint(Constraint.ConstraintExpr);

    // A class template's primary declaration can be introduced as a forward
    // declaration in one module unit and defined in another.  Its templated
    // record includes definition-state bits, so hashing that record would give
    // the two redeclarations different DeclInfo identities.  Unlike function
    // templates, class templates cannot be overloaded by their pattern; the
    // declaration name, context, and constraints above are the stable identity
    // needed to merge their redeclaration chain. Do not pull template
    // parameters in through VisitDecl: each parameter's semantic context is
    // this template, which makes it a recursive and unnecessarily
    // declaration-state-sensitive lookup key.
  }

  void VisitVarTemplateDecl(const VarTemplateDecl *D) {
    VisitDecl(D);
    AddDecl(D->getTemplatedDecl());
  }

  void VisitTypeAliasTemplateDecl(const TypeAliasTemplateDecl *D) {
    VisitDecl(D);
    AddDecl(D->getTemplatedDecl());
  }

  void VisitConceptDecl(const ConceptDecl *D) {
    VisitDecl(D);
    ID.AddInteger(D->isTypeConcept());
  }

  void VisitDecl(const Decl *D) {
    AddDeclarationNameIfNamed(D);
    ID.AddInteger(D->getKind());
    AddContextInfo(D);
    ID.AddInteger(D->isImplicit());

    if (const auto *TD = dyn_cast<TemplateDecl>(D);
        TD && !isa<ClassTemplateDecl>(D)) {
      AddTemplateParameterListIdentity(TD->getTemplateParameters());
    }

    if (auto *TD = dyn_cast<TypeDecl>(D)) {
      if (auto *Tag = dyn_cast<TagDecl>(TD))
        AddType(Tag->getASTContext().getCanonicalTagType(Tag).getTypePtr());
      else
        AddType(TD->getTypeForDecl());
    }

    AddTemplateSpecializationArgs(D);

    if (const Module *M = D->getOwningModule(); M && M->isNamedModule()) {
      addModuleName(M->getPrimaryModuleInterfaceName());
    }

    Inherited::VisitDecl(D);
  }

  void VisitTagDecl(const TagDecl *D) {
    VisitDecl(D);
    // Anonymous tags introduced by a typedef have no DeclarationName of their
    // own, but the typedef name is their stable semantic identity. Without it,
    // unrelated declarations such as pthread_mutex_t and
    // pthread_barrierattr_t collapse to the same DeclInfo hash.
    if (const TypedefNameDecl *TD = D->getTypedefNameForAnonDecl())
      AddDeclarationNameIfNamed(TD);
    AddTagDiscriminator(D);
    ID.AddInteger(D->isThisDeclarationADefinition());
    ID.AddInteger(D->isCompleteDefinition());
    ID.AddInteger((unsigned)D->getTagKind());
  }

  void VisitEnumDecl(const EnumDecl *D) {
    VisitTagDecl(D);

    // Multiple anonymous enums can share the same semantic context and the
    // same underlying type. Use their enumerator names to distinguish them,
    // but deliberately exclude enumerator values: changing a value affects
    // the declaration's impact, not which anonymous enum it denotes. This is
    // also needed for instantiated member enums, whose
    // InstantiatedFromMemberEnum link is serialized through DeclInfo.
    if (!D->getDeclName() && !D->getTypedefNameForAnonDecl()) {
      unsigned NumEnumerators = 0;
      for (const EnumConstantDecl *Enumerator : D->enumerators()) {
        (void)Enumerator;
        ++NumEnumerators;
      }
      ID.AddInteger(NumEnumerators + 1);
      for (const EnumConstantDecl *Enumerator : D->enumerators())
        AddDeclarationNameIfNamed(Enumerator);
    } else {
      ID.AddInteger(0);
    }

    if (D->isFixed())
      AddQualType(D->getIntegerType());
    ID.AddInteger(D->isScoped());
    ID.AddInteger(D->isFixed());
  }

  void VisitRecordDecl(const RecordDecl *D) {
    VisitTagDecl(D);
    ID.AddInteger(D->isAnonymousStructOrUnion());
  }

  void VisitCXXRecordDecl(const CXXRecordDecl *D) {
    VisitRecordDecl(D);
    ID.AddInteger(D->isLambda());
    if (D->isLambda())
      if (const Decl *Ctx = D->getLambdaContextDecl(); Ctx && Ctx != D)
        AddDecl(Ctx);
  }

  void VisitNamespaceDecl(const NamespaceDecl *D) {
    VisitDecl(D);
    ID.AddInteger(D->isAnonymousNamespace());
    ID.AddInteger(D->isInline());
  }

  void AddQualType(QualType T, bool FunctionDeclaration = false) {
    Hasher.AddQualType(T);
    AddQualTypeSemanticIdentity(T, FunctionDeclaration);
  }
  void AddType(const Type *T) {
    if (T)
      Hasher.AddType(T);
    else
      ID.AddInteger(0);
  }

  void AddExpr(const Expr *E) {
    if (E)
      E->ProcessODRHash(ID, Hasher);
    else
      ID.AddInteger(0);
  }

  void AddNestedNameSpecifier(NestedNameSpecifier NNS) {
    if (!NNS) {
      ID.AddInteger(0);
      return;
    }

    ID.AddInteger(llvm::to_underlying(NNS.getKind()));
    switch (NNS.getKind()) {
    case NestedNameSpecifier::Kind::Null:
      break;
    case NestedNameSpecifier::Kind::Namespace: {
      auto [NS, Prefix] = NNS.getAsNamespaceAndPrefix();
      AddNestedNameSpecifier(Prefix);
      AddDecl(NS);
      break;
    }
    case NestedNameSpecifier::Kind::Type:
      AddQualType(QualType(NNS.getAsType(), 0));
      break;
    case NestedNameSpecifier::Kind::Global:
      break;
    case NestedNameSpecifier::Kind::MicrosoftSuper:
      AddDecl(NNS.getAsRecordDecl());
      break;
    }
  }

  void addModuleName(StringRef ModuleName) {
    if (!ModuleName.empty())
      ID.AddString(ModuleName);
  }

  void addWritingModuleUnitIdentity() {
    if (WritingModule && WritingModule->isNamedModule())
      // Top-level names already include the full C++ module/partition name.
      // Avoid rebuilding a string for every parameter and local declaration.
      addModuleName(WritingModule->Parent ? WritingModule->getFullModuleName()
                                          : StringRef(WritingModule->Name));
  }

private:
  const FunctionTemplateDecl *
  getFunctionTemplateForIdentity(const FunctionDecl *D) const {
    if (const FunctionTemplateDecl *FTD = D->getDescribedFunctionTemplate())
      return FTD;

    // An instantiated FunctionDecl no longer describes its
    // FunctionTemplateDecl, but its concrete signature and template arguments
    // are not enough to identify an overload. In particular, constrained
    // overloads can instantiate to the same signature while differing only in
    // the primary template's requires-clause.
    return D->getPrimaryTemplate();
  }

  void AddDeclarationNameIfNamed(const Decl *D) {
    const auto *ND = dyn_cast<NamedDecl>(D);
    if (!ND)
      return;

    DeclarationName Name = ND->getDeclName();
    ID.AddInteger(Name.getNameKind());

    switch (Name.getNameKind()) {
    case DeclarationName::Identifier:
      if (const IdentifierInfo *II = Name.getAsIdentifierInfo())
        ID.AddString(II->getName());
      break;
    case DeclarationName::ObjCZeroArgSelector:
    case DeclarationName::ObjCOneArgSelector:
    case DeclarationName::ObjCMultiArgSelector: {
      Selector S = Name.getObjCSelector();
      if (!S.isNull()) {
        unsigned N = S.getNumArgs();
        ID.AddInteger(N);
        unsigned SlotsToCheck = N > 0 ? N : 1;
        for (unsigned i = 0; i < SlotsToCheck; ++i) {
          if (const IdentifierInfo *II = S.getIdentifierInfoForSlot(i))
            ID.AddString(II->getName());
        }
      }
      break;
    }
    case DeclarationName::CXXOperatorName:
      ID.AddInteger(Name.getCXXOverloadedOperator());
      break;
    case DeclarationName::CXXLiteralOperatorName:
      if (const IdentifierInfo *II = Name.getCXXLiteralIdentifier())
        ID.AddString(II->getName());
      break;
    case DeclarationName::CXXConstructorName:
    case DeclarationName::CXXDestructorName:
    case DeclarationName::CXXConversionFunctionName:
      AddQualType(Name.getCXXNameType());
      break;
    case DeclarationName::CXXDeductionGuideName:
      if (const TemplateDecl *TD = Name.getCXXDeductionGuideTemplate())
        AddDecl(TD);
      break;
    default:
      break;
    }
  }

  void AddContextInfo(const Decl *D) {
    const DeclContext *Ctx = D->getDeclContext();
    AddDeclContextSemanticIdentity(Ctx);

    // Most declarations are identified by their semantic context. Preserve a
    // distinct non-transparent lexical context where it carries additional
    // qualification, but do not pull the lexical declaration's full hash into
    // every declaration nested beneath it.
    const DeclContext *LexicalCtx = D->getLexicalDeclContext();
    bool HasDistinctLexicalContext = LexicalCtx && LexicalCtx != Ctx &&
                                     !isa<TranslationUnitDecl>(LexicalCtx) &&
                                     !LexicalCtx->isTransparentContext();
    ID.AddInteger(HasDistinctLexicalContext);
    if (HasDistinctLexicalContext)
      AddDeclContextSemanticIdentity(LexicalCtx);
  }

  void AddDecl(const Decl *D) {
    if (!D)
      return;

    // Avoid infinite recusing as these decl hashing algorithm may hash its sub
    // decls.
    if (isa<ExportDecl, LinkageSpecDecl>(D)) {
      ID.AddInteger(D->getKind());
      if (auto *LLD = dyn_cast<LinkageSpecDecl>(D)) {
        ID.AddInteger((unsigned)LLD->getLanguage());
      }
      // These decls are transparent decl, adding their parent as context.
      AddContextInfo(D);
      return;
    }

    uint64_t Hash = Writer.getDeclHashForDeclInfo(D);
    ID.AddInteger(Hash);
  }

  void AddClassTemplateSpecializationIdentity(
      const ClassTemplateSpecializationDecl *D) {
    const auto &Args = D->getTemplateArgs();
    ID.AddInteger(Args.size());
    for (const auto &Arg : Args.asArray())
      AddTemplateArgument(Arg);

    // Partial specializations can have identical argument patterns and differ
    // only in their template-head constraints. Keep both the records and the
    // semantic contexts of their members distinct, without hashing definitions
    // or recursively hashing the template parameter declarations.
    if (const auto *Partial =
            dyn_cast<ClassTemplatePartialSpecializationDecl>(D))
      AddTemplateParameterListIdentity(Partial->getTemplateParameters());
  }

  void AddTemplateSpecializationArgs(const Decl *D) {
    if (const auto *CTSD = dyn_cast<ClassTemplateSpecializationDecl>(D))
      AddClassTemplateSpecializationIdentity(CTSD);
    if (const auto *VTSD = dyn_cast<VarTemplateSpecializationDecl>(D)) {
      const auto &Args = VTSD->getTemplateArgs();
      ID.AddInteger(Args.size());
      for (const auto &Arg : Args.asArray()) {
        AddTemplateArgument(Arg);
      }
      if (const auto *Partial =
              dyn_cast<VarTemplatePartialSpecializationDecl>(D))
        AddTemplateParameterListIdentity(Partial->getTemplateParameters());
    }
    if (const auto *FD = dyn_cast<FunctionDecl>(D)) {
      if (const auto *SpecArgs = FD->getTemplateSpecializationArgs()) {
        ID.AddInteger(SpecArgs->size());
        for (const auto &Arg : SpecArgs->asArray()) {
          AddTemplateArgument(Arg);
        }
      }
    }
  }

  void AddTemplateArgument(TemplateArgument TA) {
    switch (TA.getKind()) {
    case TemplateArgument::Declaration:
      ID.AddInteger(TA.getKind());
      AddQualType(TA.getParamTypeForDecl().getCanonicalType());
      // The consumer can synthesize its own parameter object when it selects
      // a class-valued argument from an imported template.
      if (auto *Obj = dyn_cast<TemplateParamObjectDecl>(TA.getAsDecl()))
        AddTemplateValue(Obj->getValue());
      else
        AddTemplateValueDeclRef(TA.getAsDecl());
      return;
    case TemplateArgument::StructuralValue:
      ID.AddInteger(TA.getKind());
      AddQualType(TA.getStructuralValueType().getCanonicalType());
      AddTemplateValue(TA.getAsStructuralValue());
      return;
    case TemplateArgument::Pack:
      ID.AddInteger(TA.getKind());
      ID.AddInteger(TA.pack_size());
      for (const TemplateArgument &Element : TA.pack_elements())
        AddTemplateArgument(Element);
      return;
    default:
      break;
    }
    Hasher.AddTemplateArgument(TA);
    switch (TA.getKind()) {
    case TemplateArgument::Type:
      AddQualTypeSemanticIdentity(TA.getAsType());
      break;
    case TemplateArgument::Template:
    case TemplateArgument::TemplateExpansion:
      if (TemplateDecl *TD =
              TA.getAsTemplateOrTemplatePattern().getAsTemplateDecl())
        AddTemplateDeclRef(TD);
      break;
    case TemplateArgument::NullPtr:
      AddQualType(TA.getNullPtrType().getCanonicalType());
      break;
    case TemplateArgument::Integral:
      AddQualType(TA.getIntegralType().getCanonicalType());
      break;
    default:
      break;
    }
  }

  // A selection key names a C++ entity. The stored DeclInfo hash also
  // identifies which physical redeclaration to rebind in a particular BMI.
  void AddTemplateDeclRef(const NamedDecl *D) {
    if (!ForTypeImpact || !D->isExternallyVisible()) {
      AddDecl(D);
      return;
    }
    D = cast<NamedDecl>(D->getCanonicalDecl());
    ID.AddInteger(D->getKind());
    AddDeclarationNameIfNamed(D);
    const auto *FD = dyn_cast<FunctionDecl>(D);
    const auto *VD = dyn_cast<VarDecl>(D);
    bool ExternC = (FD && FD->isExternC()) || (VD && VD->isExternC());
    ID.AddBoolean(ExternC);
    if (ExternC)
      return;
    AddDeclContextSemanticIdentity(D->getDeclContext());
    if (const auto *M = D->getOwningModuleForLinkage())
      addModuleName(M->getPrimaryModuleInterfaceName());
    if (FD)
      AddFunctionDeclContextSemanticIdentity(FD);
    else
      AddTemplateSpecializationArgs(D);
  }

  void AddTemplateValueDeclRef(const ValueDecl *D) {
    const auto *VD = dyn_cast<VarDecl>(D);
    const auto *FD = dyn_cast<FunctionDecl>(D->getDeclContext());
    // The same inline function in two GMFs has one static local object.
    // DeclInfo keeps its physical copies separate for rebinding, whereas a
    // template argument denotes the address of the shared object.
    if (VD && VD->isStaticLocal() && FD && FD->isExternallyVisible() &&
        D->getLexicalDeclContext()->isFunctionOrMethod()) {
      ID.AddString("static-local-template-argument");
      AddDeclarationNameIfNamed(D);
      AddDeclContextSemanticIdentity(FD);
      ID.AddInteger(Writer.getAnonymousDeclarationNumber(D));
      return;
    }
    AddTemplateDeclRef(D);
  }

  void AddQualTypeSemanticIdentity(QualType T,
                                   bool FunctionDeclaration = false) {
    const Type *Ty = T.getTypePtrOrNull();
    if (!Ty || !TypesWithSemanticIdentity.insert(Ty).second)
      return;

    if (const auto *Tag = T->getAs<TagType>()) {
      // ODRHash records only the declaration name for a named type. A
      // DeclInfo key also needs its declaration context: otherwise types such
      // as arrow::RecordBatch and niagara::query::RecordBatch collide when
      // used as template arguments.
      AddTagDeclSemanticIdentity(Tag->getDecl());
    } else if (const auto *Pointer = dyn_cast<PointerType>(Ty)) {
      AddQualTypeSemanticIdentity(Pointer->getPointeeType());
    } else if (const auto *Reference = dyn_cast<ReferenceType>(Ty)) {
      AddQualTypeSemanticIdentity(Reference->getPointeeType());
    } else if (const auto *MemberPointer = dyn_cast<MemberPointerType>(Ty)) {
      if (NestedNameSpecifier Q = MemberPointer->getQualifier();
          Q.getKind() == NestedNameSpecifier::Kind::Type)
        AddQualTypeSemanticIdentity(QualType(Q.getAsType(), 0));
      AddQualTypeSemanticIdentity(MemberPointer->getPointeeType());
    } else if (const auto *Array = dyn_cast<ArrayType>(Ty)) {
      AddQualTypeSemanticIdentity(Array->getElementType());
    } else if (const auto *Matrix = dyn_cast<ConstantMatrixType>(Ty)) {
      AddQualType(Matrix->getElementType());
      ID.AddInteger(Matrix->getNumRows());
      ID.AddInteger(Matrix->getNumColumns());
    } else if (const auto *Matrix = dyn_cast<DependentSizedMatrixType>(Ty)) {
      AddQualType(Matrix->getElementType());
      AddExpr(Matrix->getRowExpr());
      AddExpr(Matrix->getColumnExpr());
    } else if (const auto *Atomic = Ty->getAs<AtomicType>()) {
      // ODRHash only records the Atomic type class.
      AddQualType(Atomic->getValueType());
    } else if (const auto *Bits = Ty->getAs<BitIntType>()) {
      ID.AddBoolean(Bits->isUnsigned());
      ID.AddInteger(Bits->getNumBits());
    } else if (const auto *Bits = Ty->getAs<DependentBitIntType>()) {
      ID.AddBoolean(Bits->isUnsigned());
      AddExpr(Bits->getNumBitsExpr());
    } else if (const auto *Paren = dyn_cast<ParenType>(Ty)) {
      // A function or member-function pointer typically has a parenthesized
      // pointee. Its noexcept and ref qualifiers distinguish overloads.
      AddQualTypeSemanticIdentity(Paren->getInnerType(), FunctionDeclaration);
    } else if (const auto *Spec = dyn_cast<TemplateSpecializationType>(Ty)) {
      // Dependent specializations have no TagDecl yet. In a partial such as
      // Trait<A::Array<T, N>>, the canonical template name can lose its
      // qualifier. Keep it distinct from Trait<B::Array<T, N>>.
      if (const auto *TD = Spec->getTemplateName().getAsTemplateDecl())
        AddDeclContextSemanticIdentity(TD->getDeclContext());
    } else if (const auto *Function = dyn_cast<FunctionType>(Ty)) {
      AddQualTypeSemanticIdentity(Function->getReturnType());
      if (const auto *Proto = dyn_cast<FunctionProtoType>(Function)) {
        // A nested function type can distinguish overloads and template
        // arguments. A function's own exception specification cannot
        // distinguish overloads and may be evaluated lazily.
        if (!FunctionDeclaration) {
          const auto *Canon =
              Proto->getCanonicalTypeInternal()->castAs<FunctionProtoType>();
          ID.AddBoolean(Canon->isVariadic());
          ID.AddInteger(Canon->getRefQualifier());
          ID.AddInteger(Canon->getExceptionSpecType());
          if (const Expr *E = Canon->getNoexceptExpr())
            AddExpr(E);
        }
        for (QualType Param : Proto->getParamTypes())
          AddQualTypeSemanticIdentity(Param);
      }
    }

    TypesWithSemanticIdentity.erase(Ty);
  }

  void AddTagDeclSemanticIdentity(const TagDecl *D) {
    D = D->getCanonicalDecl();
    ID.AddInteger(D->getKind());
    AddDeclarationNameIfNamed(D);
    if (const auto *TD = D->getTypedefNameForAnonDecl())
      AddDeclarationNameIfNamed(TD);
    else if (const auto *ED = dyn_cast<EnumDecl>(D);
             ED && !ED->getDeclName() && !ED->enumerators().empty())
      // An unnamed unscoped enum is denoted for linkage by its underlying
      // type and first enumerator. Its value is not part of its type identity.
      AddDeclarationNameIfNamed(*ED->enumerator_begin());
    AddDeclContextSemanticIdentity(D->getDeclContext());
    AddTagDiscriminator(D);

    if (const auto *CTSD = dyn_cast<ClassTemplateSpecializationDecl>(D))
      AddClassTemplateSpecializationIdentity(CTSD);

    if (const Module *M = getTagModuleForLinkage(D))
      addModuleName(M->getPrimaryModuleInterfaceName());
  }

  const Module *getTagModuleForLinkage(const TagDecl *D) {
    // An incomplete specialization in the query AST may only have been
    // instantiated in the consumer. Its attachment follows the template.
    const auto *Spec = dyn_cast<ClassTemplateSpecializationDecl>(D);
    if (ForTypeImpact && Spec)
      D = Spec->getSpecializedTemplate()->getTemplatedDecl()->getCanonicalDecl();
    else if (const auto *RD = dyn_cast<CXXRecordDecl>(D))
      if (const auto *Pattern = RD->getTemplateInstantiationPattern())
        D = Pattern;
    // A textual forward declaration can be canonical after merging an import.
    // Query sees only the imported redeclarations of that same type.
    if (ForTypeImpact && !D->isFromASTFile() && !D->getOwningModuleForLinkage())
      for (const TagDecl *R : D->redecls())
        if (R->isFromASTFile())
          return R->getOwningModuleForLinkage();
    return D->getOwningModuleForLinkage();
  }

  void AddDeclContextSemanticIdentity(const DeclContext *Ctx) {
    // Equivalent tag declarations can be read from different copies of a
    // header. Linkage specifications and export blocks do not scope a type.
    while (ForTypeImpact && isa_and_nonnull<LinkageSpecDecl, ExportDecl>(Ctx))
      Ctx = Ctx->getParent();
    if (!Ctx || isa<TranslationUnitDecl>(Ctx))
      return;

    const auto *D = cast<Decl>(Ctx);
    // Do not hash a record definition merely to qualify a type name: a member
    // may refer to that record recursively (for example, `Node *next`).
    // Context name/kind plus its enclosing context is the semantic information
    // needed here, while the ODR hash still supplies the type's own spelling.
    ID.AddInteger(D->getKind());
    AddDeclarationNameIfNamed(D);

    if (const auto *NS = dyn_cast<NamespaceDecl>(D))
      ID.AddInteger(NS->isAnonymousNamespace());

    if (const auto *TD = dyn_cast<TagDecl>(D)) {
      // Anonymous tags introduced by typedefs use the typedef name as their
      // semantic name.
      if (const TypedefNameDecl *Typedef = TD->getTypedefNameForAnonDecl())
        AddDeclarationNameIfNamed(Typedef);

      AddTagDiscriminator(TD);
    }

    if (const auto *CTSD = dyn_cast<ClassTemplateSpecializationDecl>(D))
      AddClassTemplateSpecializationIdentity(CTSD);

    if (const auto *FD = dyn_cast<FunctionDecl>(D))
      AddFunctionDeclContextSemanticIdentity(FD);

    if (const auto *BD = dyn_cast<BlockDecl>(D))
      ID.AddInteger(BD->getBlockManglingNumber());

    if (const auto *LSD = dyn_cast<LinkageSpecDecl>(D))
      ID.AddInteger(static_cast<unsigned>(LSD->getLanguage()));

    const Module *M = D->getOwningModule();
    if (ForTypeImpact) {
      // A namespace can be reopened by any module. Its physical owner does
      // not qualify the name of a type declared inside it.
      if (const auto *Tag = dyn_cast<TagDecl>(D))
        M = getTagModuleForLinkage(Tag);
      else
        M = D->getOwningModuleForLinkage();
    }
    if (M && M->isNamedModule())
      addModuleName(M->getPrimaryModuleInterfaceName());
    AddDeclContextSemanticIdentity(D->getDeclContext());
  }

  void AddTagDiscriminator(const TagDecl *D) {
    if (const auto *RD = dyn_cast<CXXRecordDecl>(D); RD && RD->isLambda()) {
      const Decl *Ctx = RD->getLambdaContextDecl();
      ID.AddBoolean(Ctx != nullptr);
      // A closure in an initializer or a default argument can have an owner.
      // Hash its owner without following the owner's type back to the closure.
      if (const auto *Owner = dyn_cast_or_null<NamedDecl>(Ctx)) {
        if (auto *Param = dyn_cast<ParmVarDecl>(Owner))
          ID.AddInteger(Param->getFunctionScopeIndex());
        else
          AddDeclarationNameIfNamed(Owner);
        AddTemplateSpecializationArgs(Owner);
      }
      ID.AddInteger(RD->getLambdaIndexInContext());
    }
    // Compound statements are scopes, but not DeclContexts. The PCM reader
    // already uses this lexical number to tell local tags apart when merging
    // functions. It also exists for internal functions without ABI mangling
    // numbers and survives omission of the lexical list from a reduced BMI.
    const TagDecl *Canonical = D->getCanonicalDecl();
    if (Canonical->getLexicalDeclContext()->isFunctionOrMethod()) {
      ID.AddString("local-tag-number");
      if (serialization::needsAnonymousDeclarationNumber(Canonical)) {
        ID.AddInteger(Writer.getAnonymousDeclarationNumber(Canonical));
      } else {
        unsigned Index = 0;
        for (const Decl *LexicalD :
             Canonical->getLexicalDeclContext()->noload_decls()) {
          if (const auto *TD = dyn_cast<TagDecl>(LexicalD)) {
            if (TD->getCanonicalDecl() == Canonical)
              break;
            ++Index;
          }
        }
        ID.AddInteger(Index);
      }
      return;
    }
    // An anonymous union (or struct extension) injects its field names into
    // the enclosing scope. Its implicit object has no declarator name.
    if (const auto *RD = dyn_cast<RecordDecl>(D);
        RD && RD->isAnonymousStructOrUnion()) {
      if (const FieldDecl *Field = RD->findFirstNamedDataMember()) {
        ID.AddString("anonymous-record-member");
        AddDeclarationNameIfNamed(Field);
      } else if (Canonical->getLexicalDeclContext()->isRecord()) {
        // Even an object with only unnamed bit-fields contributes to layout.
        ID.AddString("anonymous-member-number");
        ID.AddInteger(Writer.getAnonymousDeclarationNumber(Canonical));
      }
      return;
    }

    // An unnamed tag embedded in a declarator is denoted by the declarator,
    // not by a tag or typedef name. For example, the two inner records below
    // must not give their identically named fields the same DeclInfo key:
    //
    //   union U {
    //     struct { int data; } plain;
    //     struct { int data; } compressed;
    //   };
    //
    // Source locations would distinguish the records, but are intentionally
    // excluded from stable identity. Use all declarator names that directly
    // denote the tag instead. Sort them so reordering a multi-declarator does
    // not perturb the identity.
    if (D->getDeclName() || D->getTypedefNameForAnonDecl() ||
        !D->isEmbeddedInDeclarator() || D->isFreeStanding())
      return;

    llvm::SmallVector<std::pair<unsigned, StringRef>, 2> Declarators;
    for (const Decl *Candidate : D->getDeclContext()->noload_decls()) {
      const TypeSourceInfo *TSI = nullptr;
      if (const auto *DD = dyn_cast<DeclaratorDecl>(Candidate))
        TSI = DD->getTypeSourceInfo();
      else if (const auto *TD = dyn_cast<TypedefNameDecl>(Candidate))
        TSI = TD->getTypeSourceInfo();
      if (!TSI)
        continue;
      // Follow the written declarator (*p, a[N], etc.) to the tag. A later
      // use through auto, decltype or a typedef does not introduce this tag.
      for (TypeLoc TL = TSI->getTypeLoc(); TL; TL = TL.getNextTypeLoc()) {
        auto Tag = TL.getAs<TagTypeLoc>();
        if (Tag && Tag.getDecl()->getCanonicalDecl() == Canonical) {
          StringRef CandName;
          if (const auto *ND = dyn_cast<NamedDecl>(Candidate))
            if (const auto *II = ND->getIdentifier())
              CandName = II->getName();
          Declarators.emplace_back(
              static_cast<unsigned>(Candidate->getKind()), CandName);
          break;
        }
      }
    }

    llvm::sort(Declarators);
    ID.AddString("embedded-tag-declarators");
    ID.AddInteger(Declarators.size());
    for (const auto &[Kind, Name] : Declarators) {
      ID.AddInteger(Kind);
      ID.AddString(Name);
    }
  }

  void AddFunctionDeclContextSemanticIdentity(const FunctionDecl *D) {
    // A function is a DeclContext for its parameters and local declarations.
    // Use its overload identity rather than its complete DeclInfo hash: body
    // contents and unrelated mutable semantic state must not be inherited by
    // every declaration in the function.
    ID.AddInteger(D->getNumParams());
    for (const ParmVarDecl *Param : D->parameters()) {
      QualType T = Param->getType();
      if (ForTypeImpact)
        T = D->getASTContext().getCanonicalParamType(T);
      AddQualType(T);
    }
    ID.AddInteger(D->isVariadic());

    const FunctionTemplateDecl *FTD = getFunctionTemplateForIdentity(D);
    if (FTD) {
      AddTemplateParameterListIdentity(FTD->getTemplateParameters());
      // A dependent return type participates in a function template's
      // signature, unlike the return type of an ordinary function.
      AddQualType(FTD->getTemplatedDecl()->getReturnType());
    } else {
      ID.AddInteger(0);
    }

    llvm::SmallVector<AssociatedConstraint, 1> Constraints;
    const FunctionDecl *ConstraintSource = FTD ? FTD->getTemplatedDecl() : D;
    ConstraintSource->getAssociatedConstraints(Constraints);
    ID.AddInteger(Constraints.size());
    for (const AssociatedConstraint &Constraint : Constraints)
      AddConstraint(Constraint.ConstraintExpr);

    if (const auto *MD = dyn_cast<CXXMethodDecl>(D)) {
      ID.AddInteger(MD->isConst());
      ID.AddInteger(MD->isVolatile());
      ID.AddInteger(static_cast<unsigned>(MD->getRefQualifier()));
      ID.AddInteger(MD->isExplicitObjectMemberFunction());
    }

    AddTemplateSpecializationArgs(D);

    if (ForTypeImpact)
      return;

    // A declaration and its definition own distinct ParmVarDecls. Preserve
    // that physical distinction without inheriting any other definition state.
    ID.AddInteger(D->isThisDeclarationADefinition());

    AddImplicitInstantiationLocalRedeclIndex(D);
  }

  void AddImplicitInstantiationLocalRedeclIndex(const FunctionDecl *D) {
    if (D->isFromASTFile())
      return;
    bool ImplicitInst =
        D->getTemplateSpecializationKind() == TSK_ImplicitInstantiation;
    if (!ImplicitInst && D->isThisDeclarationADefinition())
      return;
    unsigned IndexOfLocalRedecls = 0;
    bool MeetD = false;
    for (const FunctionDecl *RD = D->getMostRecentDecl(); RD;
         RD = RD->getPreviousDecl()) {
      if (RD->isFromASTFile())
        continue;
      if (!ImplicitInst && RD->isThisDeclarationADefinition())
        continue;
      if (RD == D) {
        MeetD = true;
        continue;
      }
      if (MeetD)
        ++IndexOfLocalRedecls;
    }
    if (ImplicitInst || IndexOfLocalRedecls > 0)
      ID.AddInteger(IndexOfLocalRedecls);
  }

  void AddTemplateParameterListIdentity(const TemplateParameterList *Params) {
    if (!Params) {
      ID.AddInteger(0);
      return;
    }

    ID.AddInteger(Params->size() + 1);
    for (const NamedDecl *Param : *Params) {
      ID.AddInteger(Param->getKind());
      if (const auto *TTP = dyn_cast<TemplateTypeParmDecl>(Param)) {
        ID.AddInteger(TTP->getDepth());
        ID.AddInteger(TTP->getIndex());
        ID.AddInteger(TTP->isParameterPack());
      } else if (const auto *NTTP = dyn_cast<NonTypeTemplateParmDecl>(Param)) {
        ID.AddInteger(NTTP->getDepth());
        ID.AddInteger(NTTP->getIndex());
        ID.AddInteger(NTTP->isParameterPack());
        AddQualType(NTTP->getType());
      } else if (const auto *TTP = dyn_cast<TemplateTemplateParmDecl>(Param)) {
        ID.AddInteger(TTP->getDepth());
        ID.AddInteger(TTP->getIndex());
        ID.AddInteger(TTP->isParameterPack());
        AddTemplateParameterListIdentity(TTP->getTemplateParameters());
      }
    }

    AddTemplateParameterListConstraints(Params);
  }

  void AddTemplateParameters(const TemplateParameterList *Params) {
    if (!Params)
      return;
    Hasher.AddTemplateParameterList(Params);
    ID.AddInteger(Params->size());
    for (const NamedDecl *Param : *Params)
      AddDecl(Param);
    AddTemplateParameterListConstraints(Params);
  }

  void AddConstraint(const Expr *Constraint) {
    // A constraint's template parameters are identified by position, including
    // those inside sizeof/decltype. Preserve ordinary ODR spelling checks and
    // the surrounding DeclInfo profile's mode after this constraint is added.
    bool Normalize = Hasher.isNormalizingTemplateParameters();
    Hasher.setNormalizeTemplateParameters(true);
    llvm::scope_exit Restore(
        [&] { Hasher.setNormalizeTemplateParameters(Normalize); });
    if (const auto *D = getSimpleConstraintConcept(Constraint)) {
      Constraint->ProcessODRHash(ID, Hasher);
      AddConstraintConcept(D);
      return;
    }
    // Small arithmetic constraints cannot reference concepts and cost less
    // to profile directly than to allocate a cache entry. Larger/unknown
    // syntax retains the complete cached profiling and concept traversal.
    if (!mayReferenceConcepts(Constraint)) {
      Constraint->ProcessODRHash(ID, Hasher);
      return;
    }
    for (const auto *D :
         Writer.profileDeclInfoConstraint(Constraint, ID, Hasher))
      AddConstraintConcept(D);
  }

  void AddConstraintConcept(const ConceptDecl *D) {
    if (!Writer.appendDeclInfoConceptContext(D, ID))
      AddConstraintConceptUncached(D);
  }

  void AddConstraintConceptUncached(const ConceptDecl *D) {
    // Qualify resolved concept references without hashing their definitions
    // or depending on aliases used to spell their names.
    ID.AddString("constraint-concept-context");
    AddDeclarationNameIfNamed(D);
    AddDeclContextSemanticIdentity(D->getDeclContext());
    if (const Module *M = D->getOwningModule(); M && M->isNamedModule())
      addModuleName(M->getPrimaryModuleInterfaceName());
  }

  void AddTemplateParameterListConstraints(
      const TemplateParameterList *Params) {
    llvm::SmallVector<AssociatedConstraint, 2> Constraints;
    Params->getAssociatedConstraints(Constraints);
    ID.AddInteger(Constraints.size());
    for (const AssociatedConstraint &Constraint : Constraints)
      AddConstraint(Constraint.ConstraintExpr);
  }

  void AddTemplateParameterListSemantics(const TemplateParameterList *Params) {
    if (!Params) {
      ID.AddInteger(0);
      return;
    }

    AddTemplateParameters(Params);
  }
};

// The consumer usually reads the producer's identity. A TU can also introduce
// a declaration while forming a template argument, so allow local profiling.
struct SelectionReader {
  ASTReader &Reader;
  DeclInfoConstraintCache Constraints;
  explicit SelectionReader(ASTReader &Reader) : Reader(Reader) {}

  uint64_t getDeclHashForDeclInfo(const Decl *D) {
    if (auto Hash = Reader.getStoredDeclHash(D))
      return *Hash;
    DeclInfoHashVisitor<SelectionReader> Visitor(*this, nullptr);
    Visitor.Visit(D);
    return Visitor.computeStableHash();
  }

  unsigned getAnonymousDeclarationNumber(const NamedDecl *D) {
    if (D->isFromASTFile())
      return Reader.getImportedAnonymousDeclNumber(D);
    unsigned Result = 0;
    numberAnonymousDeclsWithin(D->getLexicalDeclContext(),
                               [&](const NamedDecl *ND, unsigned N) {
                                 if (D == ND)
                                   Result = N;
                               });
    return Result;
  }

  ArrayRef<const ConceptDecl *> profileDeclInfoConstraint(
      const Expr *E, llvm::FoldingSetNodeID &ID, ODRHash &Hasher) {
    E->ProcessODRHash(ID, Hasher);
    return getConstraintConcepts(Constraints.get(E), E);
  }

  bool appendDeclInfoConceptContext(const ConceptDecl *,
                                    llvm::FoldingSetNodeID &) {
    return false;
  }
};

template <typename Source>
uint64_t getArgumentHash(Source &S, const Decl *D) {
  DeclInfoHashVisitor<Source> Visitor(S, nullptr, /*ForTypeImpact=*/true);
  if (const auto *F = dyn_cast<FunctionDecl>(D))
    return Visitor.computeArgumentHash(
        D, F->getTemplateSpecializationArgs()->asArray());
  if (const auto *C = dyn_cast<ClassTemplateSpecializationDecl>(D))
    return Visitor.computeArgumentHash(D, C->getTemplateArgs().asArray());
  return Visitor.computeArgumentHash(
      D, cast<VarTemplateSpecializationDecl>(D)->getTemplateArgs().asArray());
}

} // namespace

uint64_t serialization::getSpecializationArgumentHash(ASTWriter &Writer,
                                                       const Decl *D) {
  return getArgumentHash(Writer, D);
}

uint64_t serialization::getSpecializationArgumentHash(ASTReader &Reader,
                                                      const Decl *D) {
  SelectionReader Source(Reader);
  return getArgumentHash(Source, D);
}

uint64_t serialization::getSemanticTypeHash(ASTWriter &Writer, const Decl *D,
                                            QualType T) {
  QualType Canon = T.getCanonicalType();
  auto &Cache = Writer.getSemanticTypeHashCache();
  if (!Canon.isNull())
    if (auto It = Cache.find(Canon.getAsOpaquePtr()); It != Cache.end())
      return It->second;
  DeclInfoHashVisitor<ASTWriter> Visitor(Writer, nullptr,
                                         /*ForTypeImpact=*/true);
  uint64_t Hash = Visitor.computeArgumentHash(D, TemplateArgument(Canon));
  if (!Canon.isNull())
    Cache[Canon.getAsOpaquePtr()] = Hash;
  return Hash;
}

uint64_t serialization::getSemanticTypeHash(ASTReader &Reader, const Decl *D,
                                            QualType T) {
  QualType Canon = T.getCanonicalType();
  auto &Cache = Reader.getSemanticTypeHashCache();
  if (!Canon.isNull())
    if (auto It = Cache.find(Canon.getAsOpaquePtr()); It != Cache.end())
      return It->second;
  SelectionReader Source(Reader);
  DeclInfoHashVisitor<SelectionReader> Visitor(Source, nullptr,
                                               /*ForTypeImpact=*/true);
  uint64_t Hash = Visitor.computeArgumentHash(D, TemplateArgument(Canon));
  if (!Canon.isNull())
    Cache[Canon.getAsOpaquePtr()] = Hash;
  return Hash;
}

bool ASTWriter::appendDeclInfoConceptContext(const ConceptDecl *D,
                                             llvm::FoldingSetNodeID &ID) {
  // Namespace names and module names only append to the external ID. Other
  // declaration contexts may change ODRHash state and cannot use this cache.
  for (const DeclContext *Ctx = D->getDeclContext(); Ctx;
       Ctx = Ctx->getParent())
    if (!isa<NamespaceDecl, TranslationUnitDecl>(Ctx))
      return false;
  if (!ConstraintProfiles)
    ConstraintProfiles = std::make_shared<DeclInfoConstraintCache>();
  auto [It, Inserted] = ConstraintProfiles->ConceptContexts.try_emplace(D);
  if (Inserted) {
    DeclInfoHashVisitor<ASTWriter> Visitor(*this, WritingModule);
    It->second = Visitor.buildConstraintConceptContext(D);
  }
  ID.AddNodeID(It->second);
  return true;
}

uint64_t ASTWriter::getDeclHashForDeclInfo(const Decl *D) {
  if (!D)
    return 0;

  auto It = DeclHashCache.find(D);
  if (It != DeclHashCache.end())
    return It->second;

  if (D->isFromASTFile() && D->getOwningModule() &&
      D->getOwningModule()->getTopLevelModule()->isNamedModule()) {
    assert(Chain);
    std::optional<uint64_t> StoredHash = Chain->getStoredDeclHash(D);
    assert(StoredHash);
    DeclHashCache[D] = *StoredHash;
    return *StoredHash;
  }

  DeclInfoHashVisitor<ASTWriter> Visitor(*this, WritingModule,
                                         /*ForTypeImpact=*/false,
                                         &D->getASTContext());
  Visitor.Visit(D);
  uint64_t Hash = Visitor.computeStableHash();

  DeclHashCache[D] = Hash;
  return Hash;
}
