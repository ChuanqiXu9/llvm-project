//===-- TUSnapshot.cpp - TU Snapshot for Module Rebuild Query --*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// This file turns a successful TU build into a queryable snapshot. The core
// job is not JSON I/O itself, but normalizing the different ways a TU can touch
// module-provided entities into a stable set of named-module-unit dependencies.
// Query mode later compares those recorded identities / impacts against current
// BMIs to decide whether the TU must be rebuilt.
// 
//===----------------------------------------------------------------------===//

#include "clang/Frontend/TUSnapshot.h"
#include "clang/AST/ASTConcept.h"
#include "clang/AST/ASTConsumer.h"
#include "clang/AST/ASTContext.h"
#include "clang/AST/ASTMutationListener.h"
#include "clang/AST/Decl.h"
#include "clang/AST/DeclGroup.h"
#include "clang/AST/DeclTemplate.h"
#include "clang/AST/Expr.h"
#include "clang/AST/PrettyPrinter.h"
#include "clang/AST/RecursiveASTVisitor.h"
#include "clang/AST/Type.h"
#include "clang/AST/TypeLoc.h"
#include "clang/Basic/FileManager.h"
#include "clang/Basic/Module.h"
#include "clang/Lex/Preprocessor.h"
#include "clang/Serialization/ASTReader.h"
#include "clang/Serialization/DeclImpact.h"
#include "llvm/ADT/DenseSet.h"
#include "llvm/ADT/STLExtras.h"
#include "llvm/ADT/SmallPtrSet.h"
#include "llvm/ADT/StringExtras.h"
#include "llvm/ADT/StringSet.h"
#include "llvm/ADT/StringSwitch.h"
#include "llvm/Support/BLAKE3.h"
#include "llvm/Support/Endian.h"
#include "llvm/Support/Error.h"
#include "llvm/Support/ErrorOr.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/IOSandbox.h"
#include "llvm/Support/JSON.h"
#include "llvm/Support/MemoryBuffer.h"
#include "llvm/Support/Path.h"
#include "llvm/Support/SaveAndRestore.h"
#include "llvm/Support/TimeProfiler.h"
#include <algorithm>
#include <map>

using namespace clang;

namespace {

llvm::Expected<uint64_t> parseHexUint64(llvm::json::Value *Value,
                                        StringRef FieldName) {
  std::optional<StringRef> Str = Value ? Value->getAsString() : std::nullopt;
  if (!Str)
    return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                   "expected string field '%s'",
                                   FieldName.str().c_str());

  uint64_t Result = 0;
  if (Str->getAsInteger(0, Result))
    return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                   "invalid hex field '%s': %s",
                                   FieldName.str().c_str(), Str->str().c_str());
  return Result;
}

llvm::Expected<StringRef> getRequiredString(llvm::json::Object *Obj,
                                            StringRef FieldName) {
  std::optional<StringRef> Str = Obj ? Obj->getString(FieldName) : std::nullopt;
  if (!Str)
    return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                   "missing string field '%s'",
                                   FieldName.str().c_str());
  return *Str;
}

static std::string buildDeclDisplayName(const Decl *D) {
  // Query diagnostics only have the persisted snapshot when an identity lookup
  // fails, so display_name needs to stand on its own as a human-readable hint.
  // Functions keep their parameter types, and vars keep their declared type, so
  // "decl-missing" reasons remain understandable after identity churn.
  if (const auto *FD = dyn_cast_or_null<FunctionDecl>(D)) {
    std::string Result;
    llvm::raw_string_ostream OS(Result);
    FD->printQualifiedName(OS);
    OS << '(';

    PrintingPolicy Policy(FD->getASTContext().getLangOpts());
    bool First = true;
    for (const ParmVarDecl *Param : FD->parameters()) {
      if (!First)
        OS << ", ";
      Param->getType().print(OS, Policy);
      First = false;
    }
    if (FD->isVariadic()) {
      if (!First)
        OS << ", ";
      OS << "...";
    }

    OS << ')';
    OS.flush();
    if (!Result.empty())
      return Result;
  }

  if (const auto *VD = dyn_cast_or_null<VarDecl>(D)) {
    std::string Result;
    llvm::raw_string_ostream OS(Result);
    PrintingPolicy Policy(VD->getASTContext().getLangOpts());
    VD->getType().print(OS, Policy);
    OS << ' ';
    VD->printQualifiedName(OS);
    OS.flush();
    if (!Result.empty())
      return Result;
  }

  const auto *ND = dyn_cast_or_null<NamedDecl>(D);
  if (!ND)
    return {};

  std::string Result;
  llvm::raw_string_ostream OS(Result);
  ND->printQualifiedName(OS);
  OS.flush();
  if (!Result.empty())
    return Result;

  return ND->getNameAsString();
}

static StringRef toString(TUSnapshot::DeclDepSource Source) {
  switch (Source) {
  case TUSnapshot::DeclDepSource::AST:
    return "ast";
  case TUSnapshot::DeclDepSource::Sema:
    return "sema";
  case TUSnapshot::DeclDepSource::CodeGen:
    return "codegen";
  }

  llvm_unreachable("unexpected decl dep source");
}

static std::optional<TUSnapshot::DeclDepSource>
parseDeclDepSource(StringRef Source) {
  return llvm::StringSwitch<std::optional<TUSnapshot::DeclDepSource>>(Source)
      .Case("ast", TUSnapshot::DeclDepSource::AST)
      .Case("sema", TUSnapshot::DeclDepSource::Sema)
      .Case("codegen", TUSnapshot::DeclDepSource::CodeGen)
      .Default(std::nullopt);
}

static unsigned declDepSourceStrength(TUSnapshot::DeclDepSource Source) {
  // sortAndDedup() keeps one dep per (ModuleUnit, Identity, Kind). This
  // ranking says which subsystem produced the most actionable reason when the
  // same dependency was seen multiple times.
  switch (Source) {
  case TUSnapshot::DeclDepSource::AST:
    return 1;
  case TUSnapshot::DeclDepSource::Sema:
    return 2;
  case TUSnapshot::DeclDepSource::CodeGen:
    return 3;
  }

  llvm_unreachable("unexpected decl dep source");
}

static void
collectImportedModuleUnits(Module *RootModuleUnit,
                           llvm::SmallPtrSetImpl<Module *> &Visited,
                           llvm::SmallVectorImpl<Module *> &ModuleUnits) {
  // Snapshots record the transitive closure of imported named module units.
  // Query mode then knows exactly which module units must be resolvable without
  // trying to infer that set again from Decl / Macro dependencies.
  if (!RootModuleUnit || !Visited.insert(RootModuleUnit).second)
    return;

  if (RootModuleUnit->isNamedModule())
    ModuleUnits.push_back(RootModuleUnit);

  for (Module *ImportedModuleUnit : RootModuleUnit->Imports)
    collectImportedModuleUnits(ImportedModuleUnit, Visited, ModuleUnits);
  // Sema records export-import edges in Exports instead of Imports.
  for (const auto &Export : RootModuleUnit->Exports)
    collectImportedModuleUnits(Export.first, Visited, ModuleUnits);
}

static const NamedDecl *resolveTUSnapshotNamedDeclDependencyTarget(
    const NamedDecl *ND) {
  // Snapshot keys must point at the AST-file declaration whose DeclIdentity /
  // DeclImpact table entry will be queried later. References inside the current
  // TU can name local wrappers such as enum constants, fields, or instantiated
  // template members, so normalize them back to the canonical module-provided
  // declaration before we ask ASTReader for stored hashes.
  const auto *Canonical =
      dyn_cast_or_null<NamedDecl>(ND ? ND->getCanonicalDecl() : nullptr);
  if (!Canonical)
    return nullptr;

  if (const auto *ECD = dyn_cast<EnumConstantDecl>(Canonical)) {
    const auto *Enum = dyn_cast<EnumDecl>(ECD->getDeclContext());
    if (!Enum)
      return nullptr;
    Canonical = dyn_cast_or_null<NamedDecl>(Enum->getCanonicalDecl());
    if (!Canonical)
      return nullptr;
  }

  if (const auto *FD = dyn_cast<FieldDecl>(Canonical)) {
    const auto *Record = dyn_cast<RecordDecl>(FD->getDeclContext());
    if (!Record)
      return nullptr;
    Canonical = dyn_cast_or_null<NamedDecl>(Record->getCanonicalDecl());
    if (!Canonical)
      return nullptr;
  }

  if (const auto *IFD = dyn_cast<IndirectFieldDecl>(Canonical)) {
    const auto *Record = dyn_cast<RecordDecl>(IFD->getDeclContext());
    if (!Record)
      return nullptr;
    Canonical = dyn_cast_or_null<NamedDecl>(Record->getCanonicalDecl());
    if (!Canonical)
      return nullptr;
  }

  if (const auto *TD = dyn_cast<TagDecl>(Canonical)) {
    if (const auto *Def = TD->getDefinition()) {
      // The canonical declaration may only be a forward declaration in an
      // imported partition. Dependencies on the definition belong to the
      // partition that actually defines it, or to this TU if it is local.
      Canonical = Def;
    }
  }

  // An imported variable-specialization or static-member cache can predate
  // initializer instantiation.
  // The consumer emits that definition from its pattern, so track the pattern
  // even when the cached declaration already has a BMI identity.
  if (const auto *VD = dyn_cast<VarDecl>(Canonical))
    if (VD->getTemplateSpecializationKind() != TSK_ExplicitSpecialization) {
      if (isa<VarTemplateSpecializationDecl>(VD) &&
          !isa<VarTemplatePartialSpecializationDecl>(VD))
        if (const auto *Pattern = VD->getTemplateInstantiationPattern();
            Pattern && Pattern != VD)
          return resolveTUSnapshotNamedDeclDependencyTarget(Pattern);
      if (const auto *Pattern = VD->getInstantiatedFromStaticDataMember())
        return resolveTUSnapshotNamedDeclDependencyTarget(Pattern);
    }

  if (cast<Decl>(Canonical)->isFromASTFile())
    return Canonical;

  if (const auto *RD = dyn_cast<CXXRecordDecl>(Canonical)) {
    if (const auto *Pattern =
            serialization::getClassImpactInstantiationPattern(RD)) {
      // An imported forward followed by a definition in this consumer must
      // keep that local definition, rather than depend on the old forward.
      if (Pattern->getCanonicalDecl()->isFromASTFile())
        return resolveTUSnapshotNamedDeclDependencyTarget(Pattern);
      // A selected partial's canonical declaration may be a local header
      // copy. Keep that selection and find its imported redeclaration rather
      // than falling through to the (possibly undefined) primary template.
      if (const auto *Imported = serialization::getImportedRecordDecl(Pattern))
        return Imported;
      return Pattern;
    }

    if (const auto *CTSD = dyn_cast<ClassTemplateSpecializationDecl>(RD)) {
      if (CTSD->getSpecializationKind() != TSK_ExplicitSpecialization)
        if (const auto *SpecializedTemplate = CTSD->getSpecializedTemplate()) {
          if (const auto *TemplatedDecl =
                  SpecializedTemplate->getTemplatedDecl()) {
            const auto *TemplatedCanonical =
                dyn_cast_or_null<NamedDecl>(TemplatedDecl->getCanonicalDecl());
            if (TemplatedCanonical &&
                cast<Decl>(TemplatedCanonical)->isFromASTFile())
              return resolveTUSnapshotNamedDeclDependencyTarget(TemplatedDecl);
          }
        }
    }
  }

  if (const auto *FD = dyn_cast<FunctionDecl>(Canonical)) {
    if (const auto *Pattern = FD->getTemplateInstantiationPattern()) {
      const auto *PatternCanonical =
          dyn_cast_or_null<NamedDecl>(Pattern->getCanonicalDecl());
      if (PatternCanonical && cast<Decl>(PatternCanonical)->isFromASTFile())
        return PatternCanonical;
    }

    if (const auto *From = FD->getInstantiatedFromMemberFunction()) {
      const auto *FromCanonical =
          dyn_cast_or_null<NamedDecl>(From->getCanonicalDecl());
      if (FromCanonical && cast<Decl>(FromCanonical)->isFromASTFile())
        return FromCanonical;
    }
  }

  const auto *VD = dyn_cast<VarDecl>(Canonical);
  if (!VD)
    return Canonical;

  if (const auto *Pattern = VD->getTemplateInstantiationPattern()) {
    const auto *PatternCanonical =
        dyn_cast_or_null<NamedDecl>(Pattern->getCanonicalDecl());
    if (PatternCanonical && cast<Decl>(PatternCanonical)->isFromASTFile())
      return PatternCanonical;
  }

  if (const auto *From = VD->getInstantiatedFromStaticDataMember()) {
    const auto *FromCanonical =
        dyn_cast_or_null<NamedDecl>(From->getCanonicalDecl());
    if (FromCanonical && cast<Decl>(FromCanonical)->isFromASTFile())
      return FromCanonical;
  }

  return Canonical;
}

static void recordTUSnapshotDeclDependencyImpl(TUSnapshotCollector &,
                                               const Decl *, uint64_t, uint64_t,
                                               StringRef,
                                               TUSnapshot::DeclDepSource);

// Definitions and their canonical forward declarations can be serialized in
// different partitions. Prefer the definition key; the canonical alias is
// useful when that provider stored only the first declaration's key.
static std::optional<uint64_t>
getClassObservationDeclIdentity(const NamedDecl *Target, ASTReader &Reader) {
  auto Identity = Reader.getStoredDeclHash(Target);
  auto *MF = Reader.getOwningModuleFile(Target);
  if (!Identity || !MF)
    return Identity;
  auto HasSummary = [&](uint64_t ID) {
    return Reader.lookupDeclImpact(
        *MF, serialization::getClassObservationIdentity(ID, "class_property"));
  };
  if (HasSummary(*Identity))
    return Identity;
  auto Canonical = Reader.getStoredDeclHash(Target->getCanonicalDecl());
  return Canonical && HasSummary(*Canonical) ? Canonical : Identity;
}

// An imported implicit specialization can be only an incomplete cache entry.
// Sema may complete that same Decl in the consumer, but its provider has no
// definition summary to replay. In that case observe the template pattern;
// never manufacture a cycle merely because the cached entry was incomplete.
static const NamedDecl *resolveClassObservationTarget(const TagDecl *Tag,
                                                      ASTReader &Reader) {
  const auto *Target = resolveTUSnapshotNamedDeclDependencyTarget(Tag);
  const auto *RD = dyn_cast_or_null<CXXRecordDecl>(Target);
  if (!RD)
    return Target;
  // Header/BMI merging can make the canonical declaration and definition
  // local. Prefer a provider alias with a published definition summary. A
  // genuinely consumer-defined class with only an imported forward has no
  // such summary and remains local.
  auto HasSummary = [&](const CXXRecordDecl *D) {
    if (!D->isFromASTFile())
      return false;
    auto Identity = getClassObservationDeclIdentity(D, Reader);
    auto *MF = Reader.getOwningModuleFile(D);
    return Identity && MF &&
           Reader.lookupDeclImpact(*MF,
                                   serialization::getClassObservationIdentity(
                                       *Identity, "class_property"));
  };
  if (HasSummary(RD))
    return RD;
  for (const auto *Redecl : RD->redecls())
    if (HasSummary(cast<CXXRecordDecl>(Redecl)))
      return Redecl;
  if (const auto *Pattern =
          serialization::getClassImpactInstantiationPattern(RD))
    if (Pattern->getCanonicalDecl() != RD->getCanonicalDecl())
      return resolveClassObservationTarget(Pattern, Reader);
  // An uninstantiated use (e.g. a pointer to tuple<T>) has no
  // getInstantiatedFrom() yet. The primary is the available pattern.
  // Selection dependencies separately guard new partials and explicit
  // specializations. Never substitute the primary for an explicit forward.
  if (const auto *Spec = dyn_cast<ClassTemplateSpecializationDecl>(RD);
      Spec && Spec->getSpecializationKind() == TSK_Undeclared &&
      !Spec->getDefinition())
    return resolveClassObservationTarget(
        Spec->getSpecializedTemplate()->getTemplatedDecl(), Reader);
  if (const auto *Def = RD->getDefinition(); Def && !Def->isFromASTFile())
    return Def;
  return Target;
}

static bool
recordTUSnapshotNamedDeclDependency(TUSnapshotCollector &Collector,
                                    ASTReader &Reader, const NamedDecl *ND,
                                    TUSnapshot::DeclDepSource Source) {
  const auto *DependencyTarget = Collector.resolveDependencyTarget(ND);
  // An imported, incomplete instance can be completed by this consumer. Its
  // stored identity alone does not describe layout: use the same provider
  // pattern fallback as class-property observations when no definition summary
  // was published for the instance.
  if (const auto *Record = dyn_cast_or_null<CXXRecordDecl>(DependencyTarget))
    DependencyTarget = resolveClassObservationTarget(Record, Reader);
  // A cached enum can be instantiated only after importing its forward
  // declaration. That BMI identity contains no enumerator values. Keep the
  // selected pattern as well as any already-published instantiated enum.
  if (const auto *Enum = dyn_cast_or_null<EnumDecl>(DependencyTarget))
    if (const auto *Pattern = Enum->getTemplateInstantiationPattern())
      recordTUSnapshotNamedDeclDependency(Collector, Reader, Pattern, Source);
  const auto *MetadataDecl =
      dyn_cast_or_null<NamedDecl>(ND ? ND->getCanonicalDecl() : nullptr);
  if (!DependencyTarget)
    return true;

  const Decl *TargetDecl = cast<Decl>(DependencyTarget);
  const Decl *MetadataSource = nullptr;
  if (TargetDecl->isFromASTFile())
    MetadataSource = TargetDecl;
  else if (const auto *Metadata = dyn_cast_or_null<Decl>(MetadataDecl);
           Metadata && Metadata->isFromASTFile())
    MetadataSource = Metadata;
  if (!MetadataSource)
    return true;

  Module *SemanticOwningModule =
      DependencyTarget->getTopLevelOwningNamedModule();
  if (!SemanticOwningModule && MetadataSource != TargetDecl)
    SemanticOwningModule = MetadataSource->getTopLevelOwningNamedModule();
  if (!SemanticOwningModule || !SemanticOwningModule->isNamedModule())
    return true;

  auto DeclIdentity = Reader.getStoredDeclHash(DependencyTarget);
  if (!DeclIdentity)
    return true;

  serialization::ModuleFile *MF = Reader.getOwningModuleFile(DependencyTarget);
  if (!MF && MetadataSource != TargetDecl)
    MF = Reader.getOwningModuleFile(MetadataSource);
  if (!MF)
    return true;

  // The DeclIdentity and DeclImpact pair below comes from MF's per-file tables,
  // so query mode must look it up in that same physical module unit. This can
  // differ from SemanticOwningModule: an implicit special member or template
  // instantiation may semantically belong to an imported module but first be
  // materialized and serialized by a downstream BMI.
  //
  // ModuleFile::ModuleName is also the resolvable top-level module-unit name for
  // declarations from a global module fragment (for example "std", not
  // "std.<global>").
  StringRef LookupModuleUnit = MF->ModuleName;
  if (LookupModuleUnit.empty())
    return true;
  Collector.recordImportedModuleUnitByName(LookupModuleUnit);

  // The DeclImpact table does not carry a dedicated entry for every decl
  // kind. Falling back to DeclIdentity keeps the snapshot usable and matches
  // query mode's contract that every recorded dependency still has a stable
  // impact value to compare, even when the model is coarse.
  uint64_t DeclImpact =
      Reader.lookupDeclImpact(*MF, *DeclIdentity).value_or(*DeclIdentity);
  recordTUSnapshotDeclDependencyImpl(Collector, DependencyTarget, *DeclIdentity,
                                     DeclImpact, LookupModuleUnit, Source);
  return true;
}

static void recordTUSnapshotDeclDependencyImpl(
    TUSnapshotCollector &Collector, const Decl *D, uint64_t Identity,
    uint64_t Impact, StringRef ModuleUnit, TUSnapshot::DeclDepSource Source) {
  StringRef Kind;
  if (isa<FunctionDecl>(D))
    Kind = "function";
  else if (isa<VarDecl>(D) || isa<VarTemplateDecl>(D))
    Kind = "var";
  else if (isa<ConceptDecl>(D))
    Kind = "concept";
  else if (isa<EnumDecl>(D))
    Kind = "enum";
  else if (isa<ClassTemplateDecl>(D))
    Kind = "class_template";
  else if (isa<TagDecl>(D))
    Kind = "class_layout";
  else if (isa<TypeAliasTemplateDecl>(D))
    Kind = "alias_template";
  else if (isa<TypedefNameDecl>(D))
    Kind = "type_alias";
  else if (isa<NamespaceAliasDecl>(D))
    Kind = "namespace_alias";
  else if (isa<UsingDecl>(D))
    Kind = "using";
  else
    Kind = "other";

  if (Kind == "other" ||
      (Kind == "class_layout" && Source == TUSnapshot::DeclDepSource::AST &&
       !serialization::isDeclImpactCycleSentinel(Impact)))
    return;

  std::string DisplayName = buildDeclDisplayName(D);
  Collector.getSnapshot().addDeclDep(Identity, Impact, Kind, ModuleUnit,
                                     DisplayName, Source);
}

class DeclDependencyVisitor
    : public RecursiveASTVisitor<DeclDependencyVisitor> {
  TUSnapshotCollector &Collector;
  TUSnapshot::DeclDepSource Source;
  const DeclContext *CurrentContext = nullptr;

  bool recordNamedDecl(const NamedDecl *ND,
                       bool UsesDefaultInitializer = false) {
    Collector.recordReferencedDecl(ND, Source, UsesDefaultInitializer);
    return true;
  }

  void recordUnqualifiedLookup(const FunctionDecl *FD, const NamedDecl *Found) {
    // Preserve contexts contributed by local using-declarations/directives;
    // the query AST contains imports, not the consumer's local declarations.
    if (!FD->getDeclContext()->getRedeclContext()->isFileContext()) {
      Collector.recordFunctionLookup(FD, FD->getDeclContext());
      return;
    }
    // A using-declaration performs qualified lookup at its target. Replaying
    // that target as ordinary lookup would add hidden using-directive matches.
    if (const auto *Shadow = dyn_cast<UsingShadowDecl>(Found)) {
      const DeclContext *TargetScope = FD->getDeclContext();
      if (const auto *Using = dyn_cast<UsingDecl>(Shadow->getIntroducer()))
        if (NestedNameSpecifier Qualifier = Using->getQualifier();
            Qualifier.getKind() == NestedNameSpecifier::Kind::Namespace) {
          TargetScope =
              Qualifier.getAsNamespaceAndPrefix().Namespace->getNamespace();
        }
      Collector.recordFunctionLookup(FD, TargetScope);
      Collector.recordNamedFunctionLookup(
          FD, Shadow->getIntroducer()->getDeclContext());
    } else {
      Collector.recordNamedFunctionLookup(FD, FD->getDeclContext());
    }
    const DeclContext *FoundContext =
        Found->getDeclContext()->getRedeclContext();
    for (auto *DC = CurrentContext; DC; DC = DC->getParent()) {
      if (!DC->isFileContext()) {
        // A block-scope using declaration can hide every namespace scope.
        // Its target namespace was recorded above; it has no query AST scope.
        if (DC->getRedeclContext() == FoundContext)
          break;
        continue;
      }
      Collector.recordNamedFunctionLookup(FD, DC);
      // Ordinary lookup stops at the first scope containing a declaration.
      // Outer scopes cannot add candidates once a nearer declaration hides
      // them. Hidden friends alone do not terminate ordinary lookup.
      if (llvm::any_of(DC->lookup(FD->getDeclName()), [](const NamedDecl *D) {
            return D->isInIdentifierNamespace(Decl::IDNS_Ordinary) &&
                   (!D->isInvisibleOutsideTheOwningModule() ||
                    D->isInExportDeclContext());
          }))
        break;
    }
  }

  void recordCalleeLookup(const FunctionDecl *FD, const NamedDecl *Found,
                          NestedNameSpecifier Qualifier) {
    if (!Qualifier)
      return recordUnqualifiedLookup(FD, Found);
    const DeclContext *Scope = nullptr;
    if (Qualifier.getKind() == NestedNameSpecifier::Kind::Namespace)
      Scope = Qualifier.getAsNamespaceAndPrefix().Namespace->getNamespace();
    else if (Qualifier.getKind() == NestedNameSpecifier::Kind::Global)
      Scope = FD->getASTContext().getTranslationUnitDecl();
    Collector.recordFunctionLookup(FD, Scope ? Scope : FD->getDeclContext());
  }

  bool recordTemplateNameDependency(TemplateName TN) {
    if (TN.isNull())
      return true;

    if (auto *USD = TN.getAsUsingShadowDecl()) {
      if (!recordNamedDecl(USD) || !recordNamedDecl(USD->getTargetDecl()))
        return false;
    }

    if (auto *TD = TN.getAsTemplateDecl())
      return recordNamedDecl(TD);

    return true;
  }

  bool recordNestedNameSpecifierDependency(NestedNameSpecifier NNS) {
    // A qualifier names a scope; lookup observes its members separately.
    llvm::SaveAndRestore<TUSnapshot::DeclDepSource> Naming(
        Source, TUSnapshot::DeclDepSource::AST);
    if (!NNS)
      return true;

    switch (NNS.getKind()) {
    case NestedNameSpecifier::Kind::Null:
    case NestedNameSpecifier::Kind::Global:
      return true;
    case NestedNameSpecifier::Kind::Namespace: {
      auto [NS, Prefix] = NNS.getAsNamespaceAndPrefix();
      return recordNestedNameSpecifierDependency(Prefix) && recordNamedDecl(NS);
    }
    case NestedNameSpecifier::Kind::Type:
      return recordTypeDependency(QualType(NNS.getAsType(), 0));
    case NestedNameSpecifier::Kind::MicrosoftSuper:
      return recordNamedDecl(NNS.getAsRecordDecl());
    }

    llvm_unreachable("unexpected nested name specifier kind");
  }

  bool recordTypeDependency(QualType QT) {
    // Type traversal is where many non-obvious module dependencies originate:
    // aliases, substituted template parameters, injected class names, and other
    // sugar can hide the actual external decl we need to snapshot. Walk through
    // those wrappers until we either hit the underlying referenced decl or a
    // leaf type that carries no further cross-module dependency information.
    const Type *T = QT.getTypePtrOrNull();
    if (!T)
      return true;

    if (const auto *PT = dyn_cast<ParenType>(T))
      return recordTypeDependency(PT->getInnerType());
    if (const auto *AT = dyn_cast<AdjustedType>(T))
      return recordTypeDependency(AT->getOriginalType()) &&
             recordTypeDependency(AT->getAdjustedType());
    if (const auto *AT = dyn_cast<AttributedType>(T))
      return recordTypeDependency(AT->getModifiedType()) &&
             recordTypeDependency(AT->getEquivalentType());
    if (const auto *MQT = dyn_cast<MacroQualifiedType>(T))
      return recordTypeDependency(MQT->getUnderlyingType());
    if (const auto *UT = dyn_cast<UsingType>(T))
      return recordNestedNameSpecifierDependency(UT->getQualifier()) &&
             recordNamedDecl(UT->getDecl()) &&
             recordNamedDecl(UT->getDecl()->getTargetDecl()) &&
             recordTypeDependency(UT->desugar());
    if (const auto *TT = dyn_cast<TagType>(T))
      return recordNestedNameSpecifierDependency(TT->getQualifier()) &&
             recordNamedDecl(TT->getDecl());
    if (const auto *ET = dyn_cast<EnumType>(T))
      return recordNamedDecl(ET->getDecl());
    if (const auto *TT = dyn_cast<TypedefType>(T))
      return recordNestedNameSpecifierDependency(TT->getQualifier()) &&
             recordNamedDecl(TT->getDecl());
    if (const auto *TOTT = dyn_cast<TypeOfType>(T))
      return recordTypeDependency(TOTT->getUnmodifiedType());
    if (const auto *DTT = dyn_cast<DecltypeType>(T))
      return recordTypeDependency(DTT->getUnderlyingType());
    if (const auto *UTT = dyn_cast<UnaryTransformType>(T))
      return recordTypeDependency(UTT->getBaseType()) &&
             recordTypeDependency(UTT->getUnderlyingType());
    if (const auto *TTPT = dyn_cast<TemplateTypeParmType>(T))
      return recordNamedDecl(TTPT->getDecl());
    if (const auto *STTPT = dyn_cast<SubstTemplateTypeParmType>(T))
      return recordNamedDecl(
                 dyn_cast_or_null<NamedDecl>(STTPT->getAssociatedDecl())) &&
             recordNamedDecl(STTPT->getReplacedParameter()) &&
             recordTypeDependency(STTPT->getReplacementType());
    if (const auto *AT = dyn_cast<AutoType>(T))
      return recordTemplateNameDependency(AT->getTypeConstraintConcept()) &&
             recordTypeDependency(AT->getDeducedType());
    if (const auto *DTST = dyn_cast<DeducedTemplateSpecializationType>(T))
      return recordTemplateNameDependency(DTST->getTemplateName()) &&
             recordTypeDependency(DTST->getDeducedType());
    if (const auto *TST = dyn_cast<TemplateSpecializationType>(T)) {
      return recordTemplateNameDependency(TST->getTemplateName()) &&
             recordTypeDependency(TST->isTypeAlias() ? TST->getAliasedType()
                                                     : QualType());
    }
    if (const auto *PIT = dyn_cast<PackIndexingType>(T))
      return recordTypeDependency(PIT->getPattern()) &&
             recordTypeDependency(PIT->hasSelectedType() ? PIT->getSelectedType()
                                                        : QualType());

    return true;
  }

public:
  DeclDependencyVisitor(TUSnapshotCollector &Collector,
                        TUSnapshot::DeclDepSource Source)
      : Collector(Collector), Source(Source) {}

  void recordCallLookup(CallExpr *Call, const DeclContext *Context) {
    CurrentContext = Collector.ActiveRequirement.lookupContext(Context);
    Expr *Callee = Call->getCallee()->IgnoreParenImpCasts();
    if (auto *Ref = dyn_cast<DeclRefExpr>(Callee))
      VisitDeclRefExpr(Ref);
    else if (auto *Member = dyn_cast<MemberExpr>(Callee))
      VisitMemberExpr(Member);
  }

  void recordFailedCallLookup(Expr *Callee, const DeclContext *Context) {
    CurrentContext = Collector.ActiveRequirement.lookupContext(Context);
    Callee = Callee->IgnoreParenImpCasts();
    if (auto *Ref = dyn_cast<DeclRefExpr>(Callee)) {
      if (auto *FD = dyn_cast<FunctionDecl>(Ref->getDecl()))
        recordCalleeLookup(FD, Ref->getFoundDecl(), Ref->getQualifier());
      return;
    }
    auto *Lookup = dyn_cast<UnresolvedLookupExpr>(Callee);
    if (!Lookup)
      return;
    for (const NamedDecl *Found : Lookup->decls()) {
      const NamedDecl *Target = Found->getUnderlyingDecl();
      if (const auto *FT = dyn_cast<FunctionTemplateDecl>(Target))
        Target = FT->getTemplatedDecl();
      if (const auto *FD = dyn_cast<FunctionDecl>(Target))
        recordCalleeLookup(FD, Found, Lookup->getQualifier());
    }
    // No ordinary candidate exists yet. A later export in a visible
    // namespace can make a previously ill-formed requirement well-formed.
    if (!Lookup->getQualifier() && Lookup->decls_begin() == Lookup->decls_end())
      for (auto *DC = CurrentContext; DC; DC = DC->getParent())
        if (DC->isFileContext())
          Collector.recordNamedFunctionLookup(Lookup->getName(), DC, false, false);
  }

  bool TraverseDecl(Decl *D) {
    if (!D || D->isFromASTFile())
      return true;
    llvm::SaveAndRestore<const DeclContext *> Saved(
        CurrentContext,
        dyn_cast<DeclContext>(D) ? cast<DeclContext>(D) : D->getDeclContext());
    return RecursiveASTVisitor::TraverseDecl(D);
  }

  bool recordCompleteTypeDependency(const TagDecl *D) {
    if (!D)
      return true;
    if (const TagDecl *Def = D->getDefinition())
      return recordNamedDecl(dyn_cast<NamedDecl>(Def));
    return recordNamedDecl(dyn_cast<NamedDecl>(D));
  }

  bool VisitTypeLoc(TypeLoc TL) { return recordTypeDependency(TL.getType()); }

  bool VisitImportDecl(ImportDecl *) {
    // Without preprocessing-time BMI loading, imports do not pass through
    // PPCallbacks::moduleImport. They still change visible lookup candidates.
    Collector.invalidateFunctionLookups();
    return true;
  }

  bool VisitUsingDecl(UsingDecl *D) {
    if (!recordNestedNameSpecifierDependency(D->getQualifier()))
      return false;
    for (UsingShadowDecl *Shadow : D->shadows()) {
      if (!recordNamedDecl(Shadow) || !recordNamedDecl(Shadow->getTargetDecl()))
        return false;
    }
    return true;
  }

  bool VisitUsingShadowDecl(UsingShadowDecl *D) {
    return recordNamedDecl(D) && recordNamedDecl(D->getTargetDecl()) &&
           recordNamedDecl(D->getIntroducer());
  }

  bool VisitTypeAliasDecl(TypeAliasDecl *D) {
    return recordTypeDependency(D->getUnderlyingType()) &&
           recordNamedDecl(D->getDescribedAliasTemplate());
  }

  bool VisitConceptReference(ConceptReference *CR) {
    if (!CR)
      return true;
    return recordNamedDecl(CR->getFoundDecl()) &&
           recordTemplateNameDependency(CR->getNamedConcept());
  }

  bool VisitTemplateDecl(TemplateDecl *D) {
    if (const auto *RTD = dyn_cast<RedeclarableTemplateDecl>(D))
      return recordNamedDecl(RTD->getInstantiatedFromMemberTemplate());
    return true;
  }

  bool VisitDeclRefExpr(DeclRefExpr *E) {
    if (const auto *Shadow = dyn_cast<UsingShadowDecl>(E->getFoundDecl()))
      recordNamedDecl(Shadow->getIntroducer());
    if (const auto *FD = dyn_cast<FunctionDecl>(E->getDecl()))
      recordCalleeLookup(FD, E->getFoundDecl(), E->getQualifier());
    return recordNestedNameSpecifierDependency(E->getQualifier()) &&
           recordNamedDecl(dyn_cast_or_null<NamedDecl>(E->getDecl()));
  }

  bool VisitMemberExpr(MemberExpr *E) {
    QualType Base = E->getBase()->getType();
    if (E->isArrow())
      Base = Base->getPointeeType();
    Collector.recordMemberLookup(Base->getAsCXXRecordDecl(),
                                 E->getMemberDecl()->getDeclName(), 0);
    if (const auto *FD = dyn_cast<FunctionDecl>(E->getMemberDecl()))
      Collector.recordFunctionLookup(FD, FD->getDeclContext());
    return recordNamedDecl(dyn_cast_or_null<NamedDecl>(E->getMemberDecl()));
  }

  bool VisitCallExpr(CallExpr *E) {
    return recordNamedDecl(E->getDirectCallee());
  }

  bool VisitCXXConstructExpr(CXXConstructExpr *E) {
    Collector.recordFunctionLookup(E->getConstructor(),
                                   E->getConstructor()->getDeclContext());
    return recordNamedDecl(E->getConstructor());
  }

  bool VisitCXXDefaultArgExpr(CXXDefaultArgExpr *E) {
    return recordNamedDecl(E->getParam(), true);
  }
};

static const NamedDecl *getImplicitTemplateInstantiationPattern(const Decl *D) {
  if (const auto *FD = dyn_cast_or_null<FunctionDecl>(D))
    if (FD->getTemplateSpecializationKind() == TSK_ImplicitInstantiation)
      return FD->getTemplateInstantiationPattern();

  if (const auto *VD = dyn_cast_or_null<VarDecl>(D))
    if (VD->getTemplateSpecializationKind() == TSK_ImplicitInstantiation)
      return VD->getTemplateInstantiationPattern();

  if (const auto *RD = dyn_cast_or_null<CXXRecordDecl>(D))
    if (RD->getTemplateSpecializationKind() == TSK_ImplicitInstantiation)
      return RD->getTemplateInstantiationPattern();

  return nullptr;
}

class TUSnapshotASTConsumer : public ASTConsumer, public ASTMutationListener {
  TUSnapshotCollector &Collector;
  ASTReader *Reader = nullptr;

public:
  explicit TUSnapshotASTConsumer(TUSnapshotCollector &Collector)
      : Collector(Collector) {}

  void Initialize(ASTContext &Context) override {
    if (Context.getExternalSource())
      Reader = static_cast<ASTReader *>(Context.getExternalSource());
  }

  ASTMutationListener *GetASTMutationListener() override { return this; }

  void AddedVisibleDecl(const DeclContext *DC, const Decl *D) override {
    if (!DC->getRedeclContext()->isFileContext())
      return;
    // A new directive can contribute any name through the using graph. Other
    // declarations only change lookup of their own name, including shadows
    // introduced by using-declarations and declarations in nominated scopes.
    if (const auto *ND = dyn_cast<NamedDecl>(D);
        ND && !isa<UsingDirectiveDecl>(ND))
      Collector.invalidateFunctionLookups(ND->getDeclName());
    else
      Collector.invalidateFunctionLookups();
  }

  void HandleInterestingDecl(DeclGroupRef) override {
    // ASTReader calls this while deserializing declarations that are interesting
    // to the primary consumer. Do not let the default implementation route those
    // imported declarations back through HandleTopLevelDecl: TUSnapshot must not
    // drive extra traversal or deserialization while Sema is resolving names.
  }

  void HandleImplicitImportDecl(ImportDecl *) override {
    // Imported module units are recorded explicitly when finalizing the
    // snapshot, but visibility changes must invalidate lookup expansions now.
    Collector.invalidateFunctionLookups();
  }

  bool HandleTopLevelDecl(DeclGroupRef DG) override {
    if (!Reader)
      return true;

    DeclDependencyVisitor Visitor(Collector, TUSnapshot::DeclDepSource::AST);
    for (Decl *D : DG) {
      if (const NamedDecl *Pattern = getImplicitTemplateInstantiationPattern(D)) {
        Collector.recordReferencedDecl(Pattern, TUSnapshot::DeclDepSource::AST);
        continue;
      }

      // Walk local declaration containers too: namespaces, linkage specs and
      // export blocks can contain the same dependencies as top-level code.
      if (!D->isFromASTFile())
        Visitor.TraverseDecl(D);
    }
    return true;
  }

  void HandleTagDeclRequiredDefinition(const TagDecl *D) override {
    // Completeness observations are already recorded at Sema::RequireCompleteType;
    // AST-source class_layout deps are intentionally dropped during normalization.
  }
};

} // namespace

TUSnapshotCollector::TUSnapshotCollector(StringRef TUPath) {
    Snapshot.TUPath = TUPath.str();
}

void TUSnapshotCollector::addPendingDeclCandidate(
    const Decl *D, TUSnapshot::DeclDepSource Source,
    bool UsesDefaultInitializer) {
  if (!D || DeclDependenciesFinalized)
    return;

  if (serialization::getSpecializationTemplate(D))
    TemplateSelections.insert(D);

  if (const auto *Field = dyn_cast<FieldDecl>(D);
      Field && UsesDefaultInitializer) {
    // Instantiated fields, like instantiated parameters below, use the BMI's
    // pattern identity. Unnamed fields have a dedicated instantiation map.
    while (!Field->isFromASTFile()) {
      if (const auto *Pattern =
              Field->getASTContext().getInstantiatedFromUnnamedFieldDecl(
                  const_cast<FieldDecl *>(Field))) {
        Field = Pattern;
        continue;
      }
      const auto *Record = dyn_cast<CXXRecordDecl>(Field->getParent());
      const auto *Pattern =
          Record ? Record->getTemplateInstantiationPattern() : nullptr;
      if (!Pattern || Pattern == Record)
        break;
      auto Found = Pattern->lookup(Field->getDeclName());
      auto It = llvm::find_if(
          Found, [](const NamedDecl *D) { return isa<FieldDecl>(D); });
      if (It == Found.end())
        break;
      Field = cast<FieldDecl>(*It);
    }
    D = Field;
  }
  if (!isa<ParmVarDecl>(D) && !(UsesDefaultInitializer && isa<FieldDecl>(D)))
    if (const auto *Target = resolveDependencyTarget(dyn_cast<NamedDecl>(D)))
      if (Target->isFromASTFile())
        D = Target->getCanonicalDecl();
  auto Inserted = PendingDeclCandidateIndices.insert(
      std::make_pair(D, PendingDeclCandidates.size()));
  if (Inserted.second) {
    PendingDeclCandidates.push_back(
        PendingDeclCandidate{D, Source, UsesDefaultInitializer});
    return;
  }

  PendingDeclCandidate &Candidate = PendingDeclCandidates[Inserted.first->second];
  if (declDepSourceStrength(Source) > declDepSourceStrength(Candidate.Source))
    Candidate.Source = Source;
  Candidate.UsesDefaultInitializer |= UsesDefaultInitializer;
}

void TUSnapshotCollector::recordMemberLookup(const CXXRecordDecl *D,
                                             DeclarationName Name,
                                             unsigned Kind) {
  if (!D || !Name || DeclDependenciesFinalized)
    return;
  // A consumer-local scope is fixed by the unchanged source. Its imported
  // bases are still semantic inputs, including when lookup found nothing.
  const auto *Target = resolveDependencyTarget(D);
  if (Target && (Target->getCanonicalDecl() != D->getCanonicalDecl() ||
                 !Target->isFromASTFile())) {
    // A template pattern cannot describe which types supplied dependent
    // bases in this instance. Preserve observations of the resolved bases
    // before falling back to the pattern's legacy guard.
    if (const auto *Def = D->getDefinition())
      for (const auto &Base : Def->bases())
        if (const auto *RD = Base.getType()->getAsCXXRecordDecl())
          recordMemberLookup(RD, Name, Kind);
    if (!Target->isFromASTFile())
      return;
  }
  // Keep the original class. Normalizing a selected member to its base would
  // lose a later declaration that hides it in this class.
  if (SeenMemberLookups.insert({D, Name.getAsOpaquePtr(), Kind}).second)
    MemberLookups.push_back({D, Name, Kind});
}

void TUSnapshotCollector::finalizeDeclDependencies(ASTReader &Reader) {
  if (DeclDependenciesFinalized)
    return;
  DeclDependenciesFinalized = true;
  llvm::TimeTraceScope TimeScope("Collect snapshot decl dependencies");

  // Expansion hashes include provider-side pragma flags (e.g. clang
  // deprecated). The consumer's IdentifierInfo is shared by all copies of
  // the name and need not carry those flags. Use the same provider table
  // as query replay. Definedness and simple numeric reads keep their
  // narrower observation, and missing entries retain the observed hash.
  if (!Snapshot.MacroDeps.empty()) {
    llvm::StringMap<serialization::ModuleFile *> Providers;
    for (auto &MF : Reader.getModuleManager())
      if (MF.StandardCXXModule)
        Providers.try_emplace(MF.ModuleName, &MF);
    for (auto &Dep : Snapshot.MacroDeps) {
      if (!Dep.Impact || Dep.Kind == MacroDependencyKind::Definition ||
          (Dep.Kind == MacroDependencyKind::Numeric && Dep.Impact == 1))
        continue;
      if (auto *MF = Providers.lookup(Dep.ModuleUnit))
        if (auto Impact = Reader.lookupMacroImpact(*MF, Dep.Identity))
          if (*Impact)
            Dep.Impact = *Impact;
    }
  }

  for (const auto &[D, Kind] : ClassObservations)
    TemplateSelections.insert(D);
  for (const auto *D : TypeCategoryObservations)
    TemplateSelections.insert(D);
  for (const auto &Lookup : MemberLookups)
    TemplateSelections.insert(Lookup.Record);
  for (const auto &[Record, Name] : ADLClassLookups)
    TemplateSelections.insert(Record);
  llvm::SmallPtrSet<const Decl *, 32> SelectedTemplates;
  for (const Decl *D : TemplateSelections) {
    if (isa<ClassTemplatePartialSpecializationDecl,
            VarTemplatePartialSpecializationDecl>(D))
      continue;
    if (const auto *Template = serialization::getSpecializationTemplate(D))
      for (const auto *Redecl : Template->redecls()) {
        if (!Redecl->isFromASTFile())
          continue;
        auto *MF = Reader.getOwningModuleFile(Redecl);
        if (MF && MF->StandardCXXModule && Reader.getStoredDeclHash(Redecl))
          SelectedTemplates.insert(Template->getCanonicalDecl());
        break;
      }
  }

  llvm::DenseSet<uint64_t> SeenSelections;
  serialization::TemplateSelectionImpactCache SelectionImpacts(Reader);
  bool ObservesIncompleteRecord = false;
  for (const auto &[Tag, Observation] : ClassObservations) {
    const auto *Target = resolveClassObservationTarget(Tag, Reader);
    if (!Target || !Target->isFromASTFile())
      continue;
    auto Identity = getClassObservationDeclIdentity(Target, Reader);
    auto *MF = Reader.getOwningModuleFile(Target);
    if (!MF || !MF->StandardCXXModule || MF->ModuleName.empty())
      continue;
    recordImportedModuleUnitByName(MF->ModuleName);
    if (!Identity) {
      Snapshot.addDeclDep(0, serialization::DeclImpactCycleSentinel,
                          "legacy_record", MF->ModuleName,
                          buildDeclDisplayName(Target),
                          TUSnapshot::DeclDepSource::Sema);
      continue;
    }
    StringRef Kind = Observation == 0   ? "class_property"
                     : Observation == 1 ? "class_abi"
                                        : "legacy_record";
    uint64_t Key = serialization::getClassObservationIdentity(*Identity, Kind);
    auto Impact = Reader.lookupDeclImpact(*MF, Key);
    // Pointer traits and RTTI (e.g. typeid(T *)) can observe an incomplete
    // pointee. There is no property or ABI summary in this case. Retain the
    // declaration's category and guard completion even in a different
    // partition. A published but conflicting summary must still fail closed.
    const auto *RD = dyn_cast<RecordDecl>(Target);
    if (!Impact && (Observation == 0 || Observation == 1) && RD &&
        RD->getIdentifier() && !RD->getDefinition()) {
      ObservesIncompleteRecord = true;
      TypeCategoryObservations.insert(RD);
      uint64_t TypeHash = serialization::getSemanticTypeHash(
          Reader, RD, RD->getASTContext().getCanonicalTagType(RD));
      uint64_t Definition = serialization::getRecordDefinitionIdentity(TypeHash);
      if (SeenSelections.insert(Definition).second)
        Snapshot.addDeclDep(Definition, SelectionImpacts.compute(Definition),
                            "template_selection", "", buildDeclDisplayName(RD),
                            TUSnapshot::DeclDepSource::Sema);
      continue;
    }
    Snapshot.addDeclDep(
        Key, Impact.value_or(serialization::DeclImpactCycleSentinel), Kind,
        MF->ModuleName, buildDeclDisplayName(Target),
        TUSnapshot::DeclDepSource::Sema);
    recordImportedModuleUnitByName(MF->ModuleName);
  }

  // Absence is meaningful only in a producer that indexes definitions.
  // Guard the capability once per provider, independently of the template
  // selection schema so ordinary selections can still use older BMIs.
  if (ObservesIncompleteRecord) {
    uint64_t Schema = serialization::getRecordDefinitionSchemaIdentity();
    for (auto &MF : Reader.getModuleManager()) {
      if (!MF.StandardCXXModule || MF.ModuleName.empty())
        continue;
      recordImportedModuleUnitByName(MF.ModuleName);
      Snapshot.addDeclDep(
          Schema, Reader.lookupDeclImpact(MF, Schema).value_or(
                      serialization::DeclImpactCycleSentinel),
          "class_property", MF.ModuleName, "record definition index",
          TUSnapshot::DeclDepSource::Sema);
    }
  }

  serialization::MemberLookupImpactCache MemberImpacts(Reader);
  llvm::DenseSet<uint64_t> SeenMembers;
  llvm::DenseSet<
      std::pair<const CXXRecordDecl *, std::pair<DeclarationName, unsigned>>>
      SeenPending;
  for (size_t I = 0; I != MemberLookups.size(); ++I) {
    // Copy before appending: a class that was still being defined when Sema
    // observed it can now resolve to a local definition instead of its
    // imported forward declaration. Its imported bases remain observations.
    auto Pending = MemberLookups[I];
    if (!SeenPending.insert({Pending.Record, {Pending.Name, Pending.Kind}})
             .second)
      continue;
    const auto *Target = resolveClassObservationTarget(Pending.Record, Reader);
    if (Target &&
        (!Target->isFromASTFile() ||
         Target->getCanonicalDecl() != Pending.Record->getCanonicalDecl()))
      if (const auto *Def = Pending.Record->getDefinition())
        for (const auto &Base : Def->bases())
          if (const auto *RD = Base.getType()->getAsCXXRecordDecl())
            MemberLookups.push_back({RD, Pending.Name, Pending.Kind});
    if (!Target || !Target->isFromASTFile())
      continue;
    auto Identity = Reader.getStoredDeclHash(Target);
    auto *MF = Reader.getOwningModuleFile(Target);
    if (!MF || !MF->StandardCXXModule || MF->ModuleName.empty())
      continue;
    recordImportedModuleUnitByName(MF->ModuleName);
    if (!Identity) {
      Snapshot.addDeclDep(0, serialization::DeclImpactCycleSentinel,
                          "legacy_record", MF->ModuleName,
                          buildDeclDisplayName(Target),
                          TUSnapshot::DeclDepSource::Sema);
      continue;
    }
    auto SummaryIdentity = getClassObservationDeclIdentity(Target, Reader);
    serialization::MemberLookup L;
    L.RecordIdentity = *Identity;
    L.RecordModule = MF->ModuleName;
    L.LookupKind = Pending.Kind;
    if (Pending.Name.isIdentifier())
      L.Name = Pending.Name.getAsIdentifierInfo()->getName().str();
    else if (Pending.Name.getNameKind() == DeclarationName::CXXOperatorName)
      L.Operator = Pending.Name.getCXXOverloadedOperator();
    if (Pending.Name.getNameKind() == DeclarationName::CXXConstructorName ||
        Pending.Name.getNameKind() == DeclarationName::CXXDestructorName ||
        Pending.Name.getNameKind() ==
            DeclarationName::CXXConversionFunctionName) {
      uint64_t Key = serialization::getClassObservationIdentity(
          SummaryIdentity.value_or(*Identity), "class_property");
      Snapshot.addDeclDep(Key,
                          Reader.lookupDeclImpact(*MF, Key).value_or(
                              serialization::DeclImpactCycleSentinel),
                          "class_property", MF->ModuleName,
                          buildDeclDisplayName(Target),
                          TUSnapshot::DeclDepSource::Sema);
      recordImportedModuleUnitByName(MF->ModuleName);
      continue;
    }
    // Unsupported names and consumer-created instances use a separate legacy
    // protection domain. They never turn an incomplete recipe into absence.
    bool Legacy =
        (L.Name.empty() && !L.Operator) ||
        Target->getCanonicalDecl() != Pending.Record->getCanonicalDecl();
    uint64_t Impact = Legacy ? serialization::DeclImpactCycleSentinel
                             : MemberImpacts.compute(L);
    if (serialization::isDeclImpactCycleSentinel(Impact)) {
      uint64_t Key = serialization::getClassObservationIdentity(
          SummaryIdentity.value_or(*Identity), "legacy_record");
      Snapshot.addDeclDep(Key,
                          Reader.lookupDeclImpact(*MF, Key).value_or(
                              serialization::DeclImpactCycleSentinel),
                          "legacy_record", MF->ModuleName,
                          buildDeclDisplayName(Target),
                          TUSnapshot::DeclDepSource::Sema);
      continue;
    }
    if (!SeenMembers.insert(L.identity()).second)
      continue;
    recordImportedModuleUnitByName(MF->ModuleName);
    Snapshot.addDeclDep(L.identity(), Impact, "member_lookup", MF->ModuleName,
                        buildDeclDisplayName(Target) +
                            "::" + Pending.Name.getAsString(),
                        TUSnapshot::DeclDepSource::Sema);
    Snapshot.DeclDeps.back().MemberLookup = std::move(L);
  }

  for (const auto *Tag : TypeCategoryObservations) {
    const auto *Target = resolveDependencyTarget(Tag);
    if (!Target || !Target->isFromASTFile())
      continue;
    auto Identity = Reader.getStoredDeclHash(Target);
    auto *MF = Reader.getOwningModuleFile(Target);
    if (!Identity || !MF || !MF->StandardCXXModule || MF->ModuleName.empty())
      continue;
    uint64_t Key = serialization::getTypeCategoryIdentity(*Identity);
    if (auto Impact = Reader.lookupDeclImpact(*MF, Key)) {
      recordImportedModuleUnitByName(MF->ModuleName);
      Snapshot.addDeclDep(Key, *Impact, "type_category", MF->ModuleName,
                          buildDeclDisplayName(Target),
                          TUSnapshot::DeclDepSource::Sema);
    } else {
      // Older providers have no category table entry. Retain their full
      // declaration dependency rather than silently dropping the observation.
      recordTUSnapshotNamedDeclDependency(*this, Reader, Target,
                                          TUSnapshot::DeclDepSource::Sema);
    }
  }

  for (const PendingDeclCandidate &Candidate : PendingDeclCandidates) {
    // A template name in the spelling of an observed specialization is not
    // a use of every explicit specialization. Selection guards cover its
    // primary/partial constraints and the actual arguments; the selected
    // record supplies the independently recorded layout/member observations.
    if (Candidate.Source == TUSnapshot::DeclDepSource::AST &&
        isa<ClassTemplateDecl>(Candidate.D) &&
        SelectedTemplates.contains(Candidate.D->getCanonicalDecl()))
      continue;
    if (const auto *Field = dyn_cast<FieldDecl>(Candidate.D);
        Field && Candidate.UsesDefaultInitializer && Field->isFromASTFile()) {
      auto Identity = Reader.getStoredDeclHash(Field);
      auto *MF = Reader.getOwningModuleFile(Field);
      if (Identity && MF && MF->StandardCXXModule && !MF->ModuleName.empty())
        if (auto Impact = Reader.lookupDeclImpact(*MF, *Identity)) {
          recordImportedModuleUnitByName(MF->ModuleName);
          Snapshot.addDeclDep(*Identity, *Impact, "member_initializer",
                              MF->ModuleName, buildDeclDisplayName(Field),
                              Candidate.Source);
        }
      continue;
    }
    if (const auto *Param = dyn_cast<ParmVarDecl>(Candidate.D)) {
      if (!Candidate.UsesDefaultInitializer)
        continue;
      const auto *FD = dyn_cast<FunctionDecl>(Param->getDeclContext());
      // Instantiated parameters belong to a consumer-created function (or a
      // specialization cached in a BMI). The default-argument table is keyed
      // by the imported template pattern, not by that specialization.
      if (FD)
        if (const auto *Pattern = FD->getTemplateInstantiationPattern())
          FD = Pattern;
      if (!FD || !FD->isFromASTFile())
        continue;
      auto Identity = Reader.getStoredDeclHash(FD->getCanonicalDecl());
      if (!Identity)
        continue;
      unsigned ParamIdx = Param->getFunctionScopeIndex();
      uint64_t Key =
          serialization::getDefaultArgumentIdentity(*Identity, ParamIdx);
      // A default argument may be added by a redeclaration in another module
      // unit (e.g. primary interface adding a default arg to a partition decl).
      // Search imported redeclarations from most-recent to canonical.
      serialization::ModuleFile *FoundMF = nullptr;
      std::optional<uint64_t> FoundImpact;
      for (const FunctionDecl *Redecl = FD->getMostRecentDecl(); Redecl;
           Redecl = Redecl->getPreviousDecl()) {
        if (!Redecl->isFromASTFile())
          continue;
        auto *MF = Reader.getOwningModuleFile(Redecl);
        if (!MF)
          continue;
        if (auto Impact = Reader.lookupDeclImpact(*MF, Key)) {
          FoundMF = MF;
          FoundImpact = Impact;
          if (ParamIdx < Redecl->getNumParams() &&
              Redecl->getParamDecl(ParamIdx)->hasDefaultArg())
            break;
        }
      }
      if (FoundMF && FoundImpact) {
        recordImportedModuleUnitByName(FoundMF->ModuleName);
        Snapshot.addDeclDep(Key, *FoundImpact, "default_argument",
                            FoundMF->ModuleName, buildDeclDisplayName(FD),
                            Candidate.Source);
      }
      continue;
    }
    recordTUSnapshotNamedDeclDependency(
        *this, Reader, dyn_cast_or_null<NamedDecl>(Candidate.D),
        Candidate.Source);
  }

  for (const PendingDeclCandidate &Candidate : PendingDeclCandidates)
    if (const auto *FD = dyn_cast_or_null<FunctionDecl>(
            resolveDependencyTarget(dyn_cast_or_null<NamedDecl>(Candidate.D))))
      if (FD->isFromASTFile() &&
          !ObservedFunctionLookups.contains(FD->getCanonicalDecl()))
        recordFunctionLookup(FD, nullptr);

  // One observation per actual lookup context/name, independent of the number
  // of imported modules. Use an imported declaration as an AST lookup anchor.
  // Precompute stored hashes so sorting anchors avoids O(N log N) lookups.
  SmallVector<std::pair<uint64_t, const FunctionDecl *>, 16> Anchors;
  Anchors.reserve(FunctionLookups.size());
  for (const FunctionDecl *FD : FunctionLookups)
    Anchors.emplace_back(Reader.getStoredDeclHash(FD).value_or(~uint64_t{0}),
                         FD);
  llvm::sort(Anchors, [](const auto &L, const auto &R) {
    return L.first < R.first;
  });
  llvm::DenseSet<std::pair<const DeclContext *, void *>> SeenLookups;
  serialization::OverloadImpactCache Impacts(Reader);
  if (!Snapshot.DirectImports.empty()) {
    // Record transitive modules visible via `export import` chains at compile
    // time so query mode detects `export import B;` -> `import B;` even when
    // the consumer has no overload dependencies on B (e.g. only var/type deps).
    llvm::StringMap<const serialization::ModuleFile *> ByName;
    for (const auto &MF : Reader.getModuleManager())
      if (MF.StandardCXXModule && !MF.ModuleName.empty())
        ByName.try_emplace(MF.ModuleName, &MF);
    llvm::StringSet<> DirectSet;
    SmallVector<StringRef, 8> Worklist;
    for (const auto &D : Snapshot.DirectImports) {
      DirectSet.insert(D);
      Worklist.push_back(D);
    }
    llvm::StringSet<> Seen;
    while (!Worklist.empty()) {
      StringRef Name = Worklist.pop_back_val();
      if (!Seen.insert(Name).second)
        continue;
      if (!DirectSet.contains(Name) &&
          !llvm::is_contained(Snapshot.VisibleTransitiveImports, Name))
        Snapshot.VisibleTransitiveImports.push_back(Name.str());
      if (const auto *MF = ByName.lookup(Name))
        for (const auto &Exp : MF->ExportedNamedModuleImports)
          Worklist.push_back(Exp);
    }
    Impacts.setVisibleModules(Snapshot.DirectImports);
  }
  for (const auto &[StoredHash, FD] : Anchors) {
    std::optional<uint64_t> Identity =
        StoredHash == ~uint64_t{0} ? Reader.getStoredDeclHash(FD)
                                   : std::optional<uint64_t>(StoredHash);
    auto *MF = FD->isFromASTFile() ? Reader.getOwningModuleFile(FD) : nullptr;
    if ((!Identity || !MF) && Snapshot.Modules.empty())
      continue;
    auto Key = std::make_pair(
        FD->getDeclContext()->getRedeclContext()->getPrimaryContext(),
        FD->getDeclName().getAsOpaquePtr());
    if (!SeenLookups.insert(Key).second)
      continue;
    if (!Identity || !MF) {
      recordNamedFunctionLookup(FD, FD->getDeclContext(), false, true);
      continue;
    }
    recordImportedModuleUnitByName(MF->ModuleName);
    Snapshot.addDeclDep(*Identity, Impacts.compute(FD), "overload_set",
                        MF->ModuleName, buildDeclDisplayName(FD),
                        TUSnapshot::DeclDepSource::Sema);
  }

  for (const auto &[Record, Name] : ADLClassLookups) {
    const auto *RD = cast<CXXRecordDecl>(Record);
    TemplateSelections.insert(RD);
    // A BMI can cache an incomplete specialization which Sema completes only
    // in this consumer. Replay the selected definition's friend declarations,
    // not the cache's completion state. In particular, retain a selected
    // partial or explicit specialization instead of assuming the primary.
    while (const auto *Pattern =
               serialization::getClassImpactInstantiationPattern(RD)) {
      RD = Pattern;
    }
    const auto *Target = resolveDependencyTarget(RD);
    if (!Target || !Target->isFromASTFile())
      continue;
    auto Identity = Reader.getStoredDeclHash(Target);
    auto *MF = Reader.getOwningModuleFile(Target);
    if (!Identity || !MF)
      continue;
    auto Lookup = serialization::describeFunctionLookup(
        Name, Reader.getContext().getTranslationUnitDecl(), true);
    if (!Lookup)
      continue;
    Lookup->RecordIdentity = *Identity;
    Lookup->RecordModule = MF->ModuleName;
    recordImportedModuleUnitByName(MF->ModuleName);
    NamedFunctionLookups.try_emplace(Lookup->identity(), std::move(*Lookup));
  }

  for (const FunctionDecl *FD : LocalFunctionBindings) {
    const auto *Imported =
        serialization::getImportedFunctionLookupDecl(FD, nullptr);
    if (!Imported)
      continue;
    auto Identity = Reader.getStoredDeclHash(Imported);
    auto *MF = Reader.getOwningModuleFile(Imported);
    if (!Identity || !MF)
      continue;
    auto Lookup = serialization::describeFunctionLookup(
        FD->getDeclName(), Reader.getContext().getTranslationUnitDecl());
    if (!Lookup)
      continue;
    Lookup->BindingModule = MF->ModuleName;
    Lookup->BindingIdentity = *Identity;
    recordImportedModuleUnitByName(MF->ModuleName);
    NamedFunctionLookups.try_emplace(Lookup->identity(), std::move(*Lookup));
  }

  for (const TemplateDecl *TD : DeductionGuideLookups) {
    const auto *Target = resolveDependencyTarget(TD);
    if (!Target || !Target->isFromASTFile())
      continue;
    auto Identity = Reader.getStoredDeclHash(Target);
    auto *MF = Reader.getOwningModuleFile(Target);
    if (!Identity || !MF)
      continue;
    serialization::FunctionLookup Lookup;
    Lookup.DeductionGuide = true;
    Lookup.Qualified = true;
    Lookup.DirectOnly = true;
    Lookup.RecordIdentity = *Identity;
    Lookup.RecordModule = MF->ModuleName;
    if (const auto *II = Target->getIdentifier())
      Lookup.Name = II->getName().str();
    recordImportedModuleUnitByName(MF->ModuleName);
    NamedFunctionLookups.try_emplace(Lookup.identity(), std::move(Lookup));
  }

  if (!Snapshot.Modules.empty())
    for (const auto &[Identity, Lookup] : NamedFunctionLookups) {
      Snapshot.addDeclDep(Identity, Impacts.compute(Lookup), "overload_name",
                          "", Lookup.Name, TUSnapshot::DeclDepSource::Sema);
      Snapshot.DeclDeps.back().Lookup = Lookup;
    }

  for (const Decl *D : TemplateSelections) {
    const auto *Template = serialization::getSpecializationTemplate(D);
    if (!Template || isa<ClassTemplatePartialSpecializationDecl,
                         VarTemplatePartialSpecializationDecl>(D))
      continue;
    const RedeclarableTemplateDecl *Imported = nullptr;
    for (const auto *Redecl : Template->redecls())
      if (Redecl->isFromASTFile()) {
        Imported = Redecl;
        break;
      }
    if (!Imported)
      continue;
    auto Identity = Reader.getStoredDeclHash(Imported);
    auto *MF = Reader.getOwningModuleFile(Imported);
    if (!Identity || !MF || !MF->StandardCXXModule)
      continue;
    recordImportedModuleUnitByName(MF->ModuleName);
    for (uint64_t Key :
         {serialization::getTemplateSelectionIdentity(*Identity),
          serialization::getTemplateSelectionIdentity(
              *Identity, serialization::getSpecializationArgumentHash(Reader, D))})
      if (SeenSelections.insert(Key).second)
        Snapshot.addDeclDep(
            Key, SelectionImpacts.compute(Key), "template_selection", "",
            buildDeclDisplayName(Template), TUSnapshot::DeclDepSource::Sema);
  }

  PendingDeclCandidates.clear();
  PendingDeclCandidateIndices.clear();
}

const NamedDecl *
TUSnapshotCollector::resolveDependencyTarget(const NamedDecl *D) {
  if (!D)
    return nullptr;
  auto [It, Inserted] = DependencyTargets.try_emplace(D);
  if (Inserted)
    It->second = resolveTUSnapshotNamedDeclDependencyTarget(D);
  return It->second;
}

void TUSnapshotCollector::recordNamedFunctionLookup(const FunctionDecl *D,
                                                    const DeclContext *Scope,
                                                    bool ADL, bool Qualified) {
  const auto *Target =
      dyn_cast_or_null<FunctionDecl>(resolveDependencyTarget(D));
  if (!Target || !Scope)
    return;
  ObservedFunctionLookups.insert(D->getCanonicalDecl());
  ObservedFunctionLookups.insert(Target->getCanonicalDecl());
  recordNamedFunctionLookup(Target->getDeclName(), Scope, ADL, Qualified);
}

void TUSnapshotCollector::recordNamedFunctionLookup(DeclarationName Name,
                                                    const DeclContext *Scope,
                                                    bool ADL, bool Qualified) {
  // Export and linkage declarations are transparent for lookup. Normalize
  // before choosing a path so they share ordinary hiding rules and recipes
  // with the enclosing namespace rather than expanding local directives twice.
  Scope = Scope->getRedeclContext()->getPrimaryContext();
  auto RecordLocalBindings = [&](const DeclContext *DC) {
    for (const NamedDecl *Found : DC->lookup(Name))
      if (const auto *FD = dyn_cast<FunctionDecl>(Found);
          FD && !FD->isFromASTFile() && FD->isExternC() &&
          !serialization::getImportedFunctionLookupDecl(FD, DC))
        LocalFunctionBindings.insert(FD->getCanonicalDecl());
  };
  if (!ADL && !Qualified && Scope->isFileContext()) {
    if (auto It = ExpandedFunctionLookups.find(Name);
        It != ExpandedFunctionLookups.end() && It->second.contains(Scope))
      return;
    bool FoundOrdinary = false, FoundLocal = false;
    for (const NamedDecl *Found : Scope->lookup(Name))
      if (Found->isInIdentifierNamespace(Decl::IDNS_Ordinary)) {
        FoundOrdinary = true;
        FoundLocal |= !Found->isFromASTFile();
      }
    if (auto Lookup = serialization::describeFunctionLookup(
            Name, Scope)) {
      Lookup->LocalHiding = FoundLocal;
      NamedFunctionLookups.try_emplace(Lookup->identity(), std::move(*Lookup));
    }

    // The query AST can replay imported directives, but not local ones.
    // Expand local paths into direct observations at the original lookup
    // scope's common-ancestor boundary. Replaying each nominated namespace
    // as a fresh ordinary lookup would apply the wrong hiding rules.
    auto RecordDirect = [&](const DeclContext *DC) {
      if (auto Lookup =
              serialization::describeFunctionLookup(Name, DC, false, true)) {
        Lookup->DirectOnly = true;
        NamedFunctionLookups.try_emplace(Lookup->identity(),
                                         std::move(*Lookup));
      }
    };
    SmallVector<std::pair<const DeclContext *, bool>, 4> Worklist{
        {Scope, false}};
    llvm::SmallPtrSet<const DeclContext *, 8> Seen[2];
    while (!Worklist.empty()) {
      auto [DC, LocalPath] = Worklist.pop_back_val();
      DC = DC->getPrimaryContext();
      if (!Seen[LocalPath].insert(DC).second)
        continue;
      ++NumLookupScopeVisits;
      bool Participates = !FoundOrdinary || Scope->Encloses(DC);
      if (Participates) {
        RecordLocalBindings(DC);
        if (LocalPath)
          RecordDirect(DC);
        for (const NamedDecl *Found : DC->lookup(Name))
          if (const auto *Shadow = dyn_cast<UsingShadowDecl>(Found))
            if (!Shadow->isFromASTFile())
              RecordDirect(Shadow->getTargetDecl()->getDeclContext());
      }
      // Hidden namespaces can contain transitive directives back into this
      // scope. Traverse those directives without recording hidden candidates.
      for (const auto *Using : DC->using_directives())
        Worklist.push_back({Using->getNominatedNamespace(),
                            LocalPath || !Using->isFromASTFile()});
    }
    // Lookup may materialize imported declarations and invalidate the cache.
    // Only cache this expansion once all of its lookups have completed.
    ExpandedFunctionLookups[Name].insert(Scope);
    return;
  }
  if (Qualified)
    if (auto It = ExpandedQualifiedFunctionLookups.find(Name);
        It != ExpandedQualifiedFunctionLookups.end() &&
        It->second.contains(Scope))
      return;
  SmallVector<const DeclContext *, 4> Worklist{Scope};
  llvm::SmallPtrSet<const DeclContext *, 8> Seen;
  while (!Worklist.empty()) {
    const DeclContext *DC = Worklist.pop_back_val()->getRedeclContext();
    if (!Seen.insert(DC).second)
      continue;
    ++NumLookupScopeVisits;
    RecordLocalBindings(DC);
    bool FoundOrdinary = false, FoundLocal = false;
    for (const NamedDecl *D : DC->lookup(Name))
      if (D->isInIdentifierNamespace(Decl::IDNS_Ordinary)) {
        FoundOrdinary = true;
        FoundLocal |= !D->isFromASTFile();
      }
    if (auto Lookup = serialization::describeFunctionLookup(
            Name, DC, ADL, Qualified)) {
      // Local declarations do not exist in the query AST. Preserve their
      // shadowing of using-directives independently of imported candidates.
      Lookup->DirectOnly = Qualified && FoundLocal;
      NamedFunctionLookups.try_emplace(Lookup->identity(), std::move(*Lookup));
    }
    if (!ADL && DC->isFileContext()) {
      if (!(Qualified && FoundOrdinary))
        for (const auto *Using : DC->using_directives())
          if (!Using->isFromASTFile())
            Worklist.push_back(Using->getNominatedNamespace());
      for (const auto *Found : DC->lookup(Name))
        if (const auto *Shadow = dyn_cast<UsingShadowDecl>(Found))
          if (!Shadow->isFromASTFile())
            Worklist.push_back(Shadow->getTargetDecl()->getDeclContext());
    }
  }
  // As with ordinary lookup, cache only after imported lookup has finished
  // materializing declarations and firing visibility invalidations.
  if (Qualified)
    ExpandedQualifiedFunctionLookups[Name].insert(Scope);
}

void TUSnapshotCollector::recordFunctionLookup(const FunctionDecl *D,
                                               const DeclContext *Scope) {
  const auto *Target =
      dyn_cast_or_null<FunctionDecl>(resolveDependencyTarget(D));
  if (!Target)
    return;
  ObservedFunctionLookups.insert(D->getCanonicalDecl());
  ObservedFunctionLookups.insert(Target->getCanonicalDecl());
  if (!Scope ||
      (Scope->isFileContext() &&
       Scope->getPrimaryContext() !=
           Target->getDeclContext()->getRedeclContext()->getPrimaryContext())) {
    recordNamedFunctionLookup(Target, Scope ? Scope : Target->getDeclContext(),
                              false, Scope != nullptr);
    return;
  }
  if (!Target->isFromASTFile()) {
    if (Target->getDeclContext()->getRedeclContext()->isFileContext() &&
        !Target->isInAnonymousNamespace())
      recordNamedFunctionLookup(Target, Scope, false, true);
    return;
  }
  FunctionLookups.insert(Target->getCanonicalDecl());
  if (Scope->isFileContext()) {
    // The imported anchor is a direct declaration in this namespace, so a
    // qualified lookup cannot also use its using-directives.
    for (const auto *Found : Scope->lookup(Target->getDeclName()))
      if (const auto *Shadow = dyn_cast<UsingShadowDecl>(Found))
        if (!Shadow->isFromASTFile())
          recordNamedFunctionLookup(Target,
                                    Shadow->getTargetDecl()->getDeclContext());
  }
}

void TUSnapshotPPCallbacks::moduleImport(SourceLocation ImportLoc,
                                         ModuleIdPath Path,
                                         const Module *Imported) {
    if (Imported)
        Collector.recordImportedModule(const_cast<Module *>(Imported));
}

void TUSnapshot::addModuleUnit(StringRef ModuleUnitName) {
    Modules.push_back(ModuleUnitDep(ModuleUnitName));
}

void TUSnapshot::addDeclDep(uint64_t Identity, uint64_t Impact, StringRef Kind,
                            StringRef ModuleUnit, StringRef DisplayName,
                            DeclDepSource Source) {
  DeclDeps.push_back(
      DeclDep(Identity, Impact, Kind, ModuleUnit, DisplayName, Source));
}

void TUSnapshot::sortAndDedup() {
  // Canonicalize the persisted snapshot before writing it out:
  // 1. sort for deterministic JSON
  // 2. merge duplicate DeclDeps by keeping the strongest observation source
  // This keeps snapshots diff-friendly and lets query output report the most
  // meaningful reason for a rebuild.
  // Snapshots read back from disk are normally already sorted and deduplicated.
  // Keep the linear merge, but avoid sorting them again.
  // Duplicate keys still use the original sort, including its tie ordering.
  auto IsSortedAndUnique = [](const auto &Deps) {
    return std::adjacent_find(Deps.begin(), Deps.end(),
                              [](const auto &A, const auto &B) {
                                return !(A < B);
                              }) == Deps.end();
  };
  if (!IsSortedAndUnique(Modules))
    llvm::sort(Modules);
  for (size_t I = Modules.size(); I > 1; --I)
    if (Modules[I - 2] == Modules[I - 1])
      Modules[I - 2].NoExportedMacros |= Modules[I - 1].NoExportedMacros;
  Modules.erase(std::unique(Modules.begin(), Modules.end()), Modules.end());
  if (!IsSortedAndUnique(DirectImports))
    llvm::sort(DirectImports);
  DirectImports.erase(std::unique(DirectImports.begin(), DirectImports.end()),
                      DirectImports.end());
  if (!IsSortedAndUnique(VisibleTransitiveImports))
    llvm::sort(VisibleTransitiveImports);
  VisibleTransitiveImports.erase(
      std::unique(VisibleTransitiveImports.begin(),
                  VisibleTransitiveImports.end()),
      VisibleTransitiveImports.end());

  if (!IsSortedAndUnique(DeclDeps))
    llvm::sort(DeclDeps);
  if (!DeclDeps.empty()) {
    size_t WriteIdx = 0;
    for (size_t ReadIdx = 1; ReadIdx < DeclDeps.size(); ++ReadIdx) {
      if (!(DeclDeps[WriteIdx] == DeclDeps[ReadIdx])) {
        ++WriteIdx;
        if (WriteIdx != ReadIdx)
          DeclDeps[WriteIdx] = std::move(DeclDeps[ReadIdx]);
        continue;
      }

      uint64_t PrevImpact = DeclDeps[WriteIdx].Impact;
      uint64_t NextImpact = DeclDeps[ReadIdx].Impact;
      if (declDepSourceStrength(DeclDeps[ReadIdx].Source) >
          declDepSourceStrength(DeclDeps[WriteIdx].Source))
        DeclDeps[WriteIdx] = DeclDeps[ReadIdx];
      // Never discard a cycle sentinel when merging duplicate observations of
      // the same dependency key.
      if (serialization::isDeclImpactCycleSentinel(PrevImpact) ||
          serialization::isDeclImpactCycleSentinel(NextImpact))
        DeclDeps[WriteIdx].Impact = serialization::DeclImpactCycleSentinel;
    }
    DeclDeps.resize(WriteIdx + 1);
  }

  if (!IsSortedAndUnique(MacroDeps))
    llvm::sort(MacroDeps);
  MacroDeps.erase(std::unique(MacroDeps.begin(), MacroDeps.end()),
                  MacroDeps.end());

  // Merging observations can leave historical scopes unreferenced. Compact
  // them before serialization (and after loading older snapshots), retaining
  // the observation-time module sets of the live entries.
  SmallVector<unsigned, 16> ScopeIndices(MacroScopes.size(), ~0u);
  for (const auto &Dep : MacroAbsences)
    ScopeIndices[Dep.Scope] = 0;
  unsigned NumScopes = 0;
  for (unsigned I = 0; I != MacroScopes.size(); ++I) {
    if (ScopeIndices[I] == ~0u)
      continue;
    ScopeIndices[I] = NumScopes;
    if (I != NumScopes)
      MacroScopes[NumScopes] = std::move(MacroScopes[I]);
    ++NumScopes;
  }
  MacroScopes.resize(NumScopes);
  for (auto &Dep : MacroAbsences)
    Dep.Scope = ScopeIndices[Dep.Scope];
}

std::string TUSnapshot::hexString(uint64_t Value) {
    std::string Result;
    llvm::raw_string_ostream OS(Result);
    OS << llvm::format_hex(Value, 16, false);
    return Result;
}

namespace {
using LookupProof = TUSnapshot::LookupInputProof;

static void writeLookupProof(llvm::json::OStream &JOS, const LookupProof &P,
                             bool IncludeContents = true) {
  JOS.attribute("version", P.Version);
  JOS.attribute("signatures", P.Signatures);
  if (IncludeContents)
    JOS.attribute("contents", P.Contents);
  if (P.Version < 2)
    return;
  JOS.attributeArray("modules", [&] {
    for (const auto &M : P.Modules)
      JOS.object([&] {
        JOS.attribute("contents", M.Contents);
        JOS.attributeArray("imports", [&] {
          for (unsigned I : M.Imports)
            JOS.value(I);
        });
        if (!M.ExportedImports.empty())
          JOS.attributeArray("exported_imports", [&] {
            for (unsigned I : M.ExportedImports)
              JOS.value(I);
          });
      });
  });
  JOS.attributeArray("selections", [&] {
    for (const auto &S : P.Selections)
      JOS.object([&] {
        JOS.attribute("dependency", S.Dependency);
        JOS.attributeArray("contributions", [&] {
          for (const auto &Contribution : S.Contributions)
            JOS.array([&] {
              JOS.value(Contribution.first);
              JOS.value(TUSnapshot::hexString(Contribution.second));
            });
        });
      });
  });
  JOS.attributeArray("scopes", [&] {
    for (const auto &Scope : P.Scopes)
      JOS.array([&] {
        for (unsigned M : Scope)
          JOS.value(M);
      });
  });
  JOS.attributeArray("observations", [&] {
    for (const auto &O : P.Observations)
      JOS.object([&] {
        JOS.attribute("dependency", O.Dependency);
        JOS.attribute("name", O.Name);
        JOS.attribute("scope", O.Scope);
        JOS.attributeArray("qualifiers", [&] {
          for (const auto &Name : O.Qualifiers)
            JOS.value(Name);
        });
      });
  });
}

// Optimization metadata is optional. Invalid or older proofs never suppress
// the ordinary comparisons; normalize the main snapshot before validating IDs.
static std::optional<LookupProof>
readLookupProof(const llvm::json::Object &Object, const TUSnapshot &Snapshot) {
  auto Version = Object.getInteger("version");
  auto IsDigest = [](std::optional<StringRef> S) {
    return S && S->size() == 64 &&
           llvm::all_of(*S, [](char C) { return llvm::isHexDigit(C); });
  };
  auto Signatures = Object.getString("signatures");
  auto Contents = Object.getString("contents");
  if ((Version != 1 && Version != 2 && Version != 3) || !IsDigest(Signatures) ||
      !IsDigest(Contents))
    return std::nullopt;
  LookupProof P;
  P.Version = *Version;
  P.Signatures = Signatures->upper();
  P.Contents = Contents->upper();
  if (P.Version == 1)
    return P;
  const auto *Modules = Object.getArray("modules");
  const auto *Selections = Object.getArray("selections");
  const auto *Scopes = Object.getArray("scopes");
  const auto *Observations = Object.getArray("observations");
  if (!Modules || Modules->size() != Snapshot.Modules.size() || !Selections ||
      !Scopes || !Observations)
    return std::nullopt;
  auto ReadIDs = [&](const llvm::json::Array *Values,
                     SmallVectorImpl<unsigned> &IDs) {
    if (!Values)
      return false;
    for (const auto &V : *Values) {
      auto I = V.getAsInteger();
      if (!I || *I < 0 || uint64_t(*I) >= Modules->size() ||
          (!IDs.empty() && uint64_t(*I) <= IDs.back()))
        return false;
      IDs.push_back(*I);
    }
    return true;
  };
  for (const auto &Value : *Modules) {
    const auto *M = Value.getAsObject();
    if (!M || !IsDigest(M->getString("contents")))
      return std::nullopt;
    LookupProof::ModuleInput Input;
    Input.Contents = M->getString("contents")->upper();
    if (!ReadIDs(M->getArray("imports"), Input.Imports))
      return std::nullopt;
    if (const auto *Exported = M->getArray("exported_imports"))
      if (!ReadIDs(Exported, Input.ExportedImports))
        return std::nullopt;
    P.Modules.push_back(std::move(Input));
  }
  llvm::DenseSet<unsigned> Seen;
  auto ReadDependency = [&](const llvm::json::Object *O)
      -> std::optional<unsigned> {
    auto D = O ? O->getInteger("dependency") : std::nullopt;
    if (!D || *D < 0 || uint64_t(*D) >= Snapshot.DeclDeps.size() ||
        !Seen.insert(*D).second)
      return std::nullopt;
    return unsigned(*D);
  };
  for (const auto &Value : *Selections) {
    const auto *S = Value.getAsObject();
    auto D = ReadDependency(S);
    if (!D || Snapshot.DeclDeps[*D].Kind != "template_selection")
      return std::nullopt;
    const auto *Values = S->getArray("contributions");
    if (!Values)
      return std::nullopt;
    LookupProof::Selection Selection{*D, {}};
    SmallVector<uint64_t, 4> Impacts;
    for (const auto &Value : *Values) {
      const auto *Pair = Value.getAsArray();
      if (!Pair || Pair->size() != 2)
        return std::nullopt;
      auto M = (*Pair)[0].getAsInteger();
      auto Text = (*Pair)[1].getAsString();
      uint64_t Impact;
      if (!M || *M < 0 || uint64_t(*M) >= Modules->size() || !Text ||
          Text->getAsInteger(0, Impact) ||
          (!Selection.Contributions.empty() &&
           uint64_t(*M) <= Selection.Contributions.back().first))
        return std::nullopt;
      Selection.Contributions.emplace_back(*M, Impact);
      Impacts.push_back(Impact);
    }
    if (serialization::combineTemplateSelectionImpacts(Impacts) !=
        Snapshot.DeclDeps[*D].Impact)
      return std::nullopt;
    P.Selections.push_back(std::move(Selection));
  }
  for (const auto &Value : *Scopes) {
    SmallVector<unsigned, 4> Scope;
    if (!ReadIDs(Value.getAsArray(), Scope))
      return std::nullopt;
    P.Scopes.push_back(std::move(Scope));
  }
  for (const auto &Value : *Observations) {
    const auto *O = Value.getAsObject();
    auto D = ReadDependency(O);
    if (!D)
      return std::nullopt;
    StringRef Kind = Snapshot.DeclDeps[*D].Kind;
    auto Name = O->getString("name");
    auto Scope = O->getInteger("scope");
    if ((Kind != "overload_name" && Kind != "overload_set" &&
         Kind != "member_lookup") ||
        !Name || Name->empty() || !Scope || *Scope < 0 ||
        uint64_t(*Scope) >= P.Scopes.size())
      return std::nullopt;
    LookupProof::Observation Observation{*D, Name->str(), unsigned(*Scope), {}};
    const auto *Qualifiers = O->getArray("qualifiers");
    if (!Qualifiers)
      return std::nullopt;
    for (const auto &Value : *Qualifiers) {
      auto Name = Value.getAsString();
      if (!Name || Name->empty())
        return std::nullopt;
      Observation.Qualifiers.push_back(Name->str());
    }
    P.Observations.push_back(std::move(Observation));
  }
  return P;
}
} // namespace

llvm::Expected<TUSnapshot> TUSnapshot::loadFromFile(StringRef Path,
                                                    FileManager *FM) {
  auto BypassSandbox = llvm::sys::sandbox::scopedDisable();
  llvm::ErrorOr<std::unique_ptr<llvm::MemoryBuffer>> BufferOrErr =
      FM ? FM->getBufferForFile(Path) : llvm::MemoryBuffer::getFile(Path);
    if (!BufferOrErr)
        return llvm::createStringError(BufferOrErr.getError(),
                                       "failed to read snapshot file '%s'",
                                       Path.str().c_str());

  if (BufferOrErr.get()->getBuffer().starts_with("CTUS"))
    return readBitstream(BufferOrErr.get()->getBuffer(), Path, FM);

  llvm::Expected<llvm::json::Value> Parsed =
      llvm::json::parse(BufferOrErr.get()->getBuffer());
  if (!Parsed) {
    // The caller only needs a stable user-facing error here. Consume the rich
    // parser error before returning our own summary so invalid snapshot input
    // does not trip LLVM's unchecked-error assertions.
    consumeError(Parsed.takeError());
    return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                   "failed to parse snapshot JSON");
  }

  auto *Root = Parsed->getAsObject();
    if (!Root)
        return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                       "snapshot root must be a JSON object");

    TUSnapshot Snapshot;
    if (auto Version = Root->getInteger("version");
        Version && *Version >= 0 && uint64_t(*Version) <= UINT_MAX)
      Snapshot.Version = static_cast<unsigned>(*Version);
    else
        return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                       "missing integer field 'version'");

    if (auto TU = Root->getString("tu"))
        Snapshot.TUPath = TU->str();

    if (Snapshot.Version == CurrentVersion) {
      auto *ASTs = Root->getArray("serialized_asts");
      if (!ASTs)
        return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                       "missing serialized AST manifest");
      for (const auto &Value : *ASTs) {
        const auto *Obj = Value.getAsObject();
        if (!Obj)
          return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                         "invalid serialized AST manifest");
        auto File = Obj->getString("path");
        auto Contents = Obj->getString("contents");
        auto Offset = Obj->getInteger("offset");
        auto Size = Obj->getInteger("size");
        if (!File || File->empty() || !Contents || Contents->size() != 64 ||
            !llvm::all_of(*Contents, llvm::isHexDigit) || !Offset ||
            *Offset < 0 || !Size || *Size < 8)
          return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                         "invalid serialized AST manifest");
        SmallString<256> Resolved(*File);
        if (llvm::sys::path::is_relative(Resolved)) {
          Resolved = llvm::sys::path::parent_path(Path);
          llvm::sys::path::append(Resolved, *File);
        }
        if (FM) {
          FM->makeAbsolutePath(Resolved);
        } else if (auto BypassSandbox = llvm::sys::sandbox::scopedDisable();
                   auto EC = llvm::sys::fs::make_absolute(Resolved))
          return llvm::errorCodeToError(EC);
        llvm::sys::path::remove_dots(Resolved, true);
        Snapshot.SerializedASTs.push_back({Resolved.str().str(),
                                           Contents->upper(), uint64_t(*Offset),
                                           uint64_t(*Size)});
      }
    }

    for (StringRef Field : {"modules", "decl_deps", "macro_deps"})
      if (!Root->getArray(Field))
        return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                       "missing or invalid dependency array");
    if (auto *Modules = Root->getArray("modules")) {
        for (auto &Node : *Modules) {
            auto *Obj = Node.getAsObject();
            if (!Obj)
                return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                               "module entry must be an object");
            llvm::Expected<StringRef> Name = getRequiredString(Obj, "name");
            if (!Name)
                return Name.takeError();
            if (Name->empty())
              return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                             "empty module name");
            Snapshot.addModuleUnit(*Name);
            if (auto *NoMacros = Obj->get("no_exported_macros")) {
              auto Value = NoMacros->getAsBoolean();
              if (!Value)
                return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                               "invalid macro export state");
              Snapshot.Modules.back().NoExportedMacros = *Value;
            }
        }
    }
    if (auto *Direct = Root->getArray("direct_imports")) {
      for (const auto &Node : *Direct) {
        auto Text = Node.getAsString();
        if (!Text || Text->empty())
          return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                         "invalid direct_imports entry");
        Snapshot.DirectImports.push_back(Text->str());
      }
    }
    if (auto *Visible = Root->getArray("visible_imports")) {
      for (const auto &Node : *Visible) {
        auto Text = Node.getAsString();
        if (!Text || Text->empty())
          return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                         "invalid visible_imports entry");
        Snapshot.VisibleTransitiveImports.push_back(Text->str());
      }
    }

    if (auto *DeclDeps = Root->getArray("decl_deps")) {
        for (auto &Node : *DeclDeps) {
            auto *Obj = Node.getAsObject();
            if (!Obj)
                return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                               "decl_dep entry must be an object");
            llvm::Expected<uint64_t> Identity =
                parseHexUint64(Obj->get("identity"), "identity");
            if (!Identity)
                return Identity.takeError();
            llvm::Expected<uint64_t> Impact =
                parseHexUint64(Obj->get("impact"), "impact");
            if (!Impact)
                return Impact.takeError();
            llvm::Expected<StringRef> Kind = getRequiredString(Obj, "kind");
            if (!Kind)
                return Kind.takeError();
            llvm::Expected<StringRef> ModuleUnit =
                getRequiredString(Obj, "module_unit");
            if (!ModuleUnit)
                return ModuleUnit.takeError();
            StringRef DisplayName = Obj->getString("display_name").value_or("");
            auto Source =
                parseDeclDepSource(Obj->getString("source").value_or(""));
            if (!Source)
              return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                             "missing or invalid decl source");
            if (!llvm::is_contained({"function",
                                     "var",
                                     "enum",
                                     "class_template",
                                     "record",
                                     "alias_template",
                                     "type_alias",
                                     "namespace_alias",
                                     "using",
                                     "default_argument",
                                     "member_initializer",
                                     "overload_set",
                                     "overload_name",
                                     "type_category",
                                     "class_layout",
                                     "class_property",
                                     "class_abi",
                                     "legacy_record",
                                     "member_lookup",
                                     "template_selection",
                                     "concept"},
                                    *Kind))
              return llvm::createStringError(
                  llvm::inconvertibleErrorCode(),
                  "unknown declaration dependency kind");
            Snapshot.addDeclDep(*Identity, *Impact, *Kind, *ModuleUnit,
                                DisplayName, *Source);
            if (*Kind == "template_selection" &&
                (!ModuleUnit->empty() || Snapshot.Modules.empty()))
              return llvm::createStringError(
                  llvm::inconvertibleErrorCode(),
                  "invalid template selection dependency");
            if (*Kind == "member_lookup") {
              auto *Lookup = Obj->getObject("member_lookup");
              if (!Lookup || Lookup->size() != 5 || ModuleUnit->empty())
                return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                               "invalid member lookup");
              auto ID = parseHexUint64(Lookup->get("record_identity"),
                                       "record_identity");
              if (!ID)
                return ID.takeError();
              auto Owner = Lookup->getString("record_module");
              auto Name = Lookup->getString("name");
              auto Operator = Lookup->getInteger("operator");
              auto Kind = Lookup->getInteger("lookup_kind");
              if (!*ID || !Owner || *Owner != *ModuleUnit || !Name ||
                  !Operator || *Operator < 0 ||
                  *Operator >= NUM_OVERLOADED_OPERATORS ||
                  (Name->empty() == (*Operator == 0)) || !Kind || *Kind < 0 ||
                  *Kind > 255 ||
                  !llvm::any_of(Snapshot.Modules, [&](const auto &M) {
                    return M.ModuleUnitName == *Owner;
                  }))
                return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                               "invalid member lookup recipe");
              serialization::MemberLookup L;
              L.RecordIdentity = *ID;
              L.RecordModule = Owner->str();
              L.Name = Name->str();
              L.Operator = *Operator;
              L.LookupKind = *Kind;
              if (L.identity() != *Identity)
                return llvm::createStringError(
                    llvm::inconvertibleErrorCode(),
                    "member lookup identity mismatch");
              Snapshot.DeclDeps.back().MemberLookup = std::move(L);
            } else if (Obj->get("member_lookup"))
              return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                             "unexpected member lookup recipe");
            else if (*Kind == "overload_name") {
              auto *Lookup = Obj->getObject("lookup");
              if (!Lookup || !ModuleUnit->empty() || Snapshot.Modules.empty())
                return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                               "invalid lookup dependency");
              auto Name = Lookup->getString("name");
              auto Operator = Lookup->getInteger("operator");
              auto Literal = Lookup->getBoolean("literal_operator");
              bool DeductionGuide =
                  Lookup->getBoolean("deduction_guide").value_or(false);
              auto ADL = Lookup->getBoolean("adl");
              auto *Scope = Lookup->getArray("scope");
              if (!Name || !Operator || *Operator < 0 ||
                  *Operator >= NUM_OVERLOADED_OPERATORS || !Literal || !ADL ||
                  !Scope || (Name->empty() && !*Operator && !DeductionGuide) ||
                  (*Operator && (*Literal || !Name->empty())))
                return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                               "invalid structured lookup");
              serialization::FunctionLookup L;
              L.Name = Name->str();
              L.Operator = *Operator;
              L.LiteralOperator = *Literal;
              L.DeductionGuide = DeductionGuide;
              L.ADL = *ADL;
              if (auto *Qualified = Lookup->get("qualified")) {
                auto Value = Qualified->getAsBoolean();
                if (!Value || (*Value && L.ADL))
                  return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                                 "invalid qualified lookup");
                L.Qualified = *Value;
              }
              if (auto *Direct = Lookup->get("direct_only")) {
                auto Value = Direct->getAsBoolean();
                if (!Value || (*Value && !L.Qualified))
                  return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                                 "invalid direct lookup");
                L.DirectOnly = *Value;
              }
              if (auto *LocalHiding = Lookup->get("local_hiding")) {
                auto Value = LocalHiding->getAsBoolean();
                if (!Value || (*Value && (L.Qualified || L.ADL)))
                  return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                                 "invalid local hiding lookup");
                L.LocalHiding = *Value;
              }
              if (Lookup->get("record_identity") ||
                  Lookup->get("record_module")) {
                auto ID = parseHexUint64(Lookup->get("record_identity"),
                                         "record_identity");
                if (!ID)
                  return ID.takeError();
                auto Module = Lookup->getString("record_module");
                if (!Module || !*ID || (!L.ADL && !L.DeductionGuide) ||
                    !Scope->empty() ||
                    !llvm::any_of(Snapshot.Modules, [&](const auto &M) {
                      return M.ModuleUnitName == *Module;
                    }))
                  return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                                 "invalid associated class");
                L.RecordIdentity = *ID;
                L.RecordModule = Module->str();
              }
              if (Lookup->get("binding_identity") ||
                  Lookup->get("binding_module")) {
                auto ID = parseHexUint64(Lookup->get("binding_identity"),
                                         "binding_identity");
                if (!ID)
                  return ID.takeError();
                auto Module = Lookup->getString("binding_module");
                if (!Module || !*ID || L.RecordIdentity || L.ADL ||
                    L.Qualified || L.LocalHiding || !Scope->empty() ||
                    !llvm::any_of(Snapshot.Modules, [&](const auto &M) {
                      return M.ModuleUnitName == *Module;
                    }))
                  return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                                 "invalid function binding");
                L.BindingIdentity = *ID;
                L.BindingModule = Module->str();
              }
              for (const auto &Part : *Scope) {
                auto Text = Part.getAsString();
                if (!Text || Text->empty())
                  return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                                 "invalid lookup scope");
                L.Scope.push_back(Text->str());
              }
              if (L.identity() != *Identity)
                return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                               "lookup identity mismatch");
              Snapshot.DeclDeps.back().Lookup = std::move(L);
            } else if (ModuleUnit->empty() && *Kind != "template_selection")
              return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                             "missing dependency module");
        }
    }

    if (auto *MacroDeps = Root->getArray("macro_deps")) {
        for (auto &Node : *MacroDeps) {
            auto *Obj = Node.getAsObject();
            if (!Obj)
                return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                               "macro_dep entry must be an object");
            llvm::Expected<StringRef> Identity =
                getRequiredString(Obj, "identity");
            if (!Identity)
                return Identity.takeError();
            llvm::Expected<uint64_t> Impact =
                parseHexUint64(Obj->get("impact"), "impact");
            if (!Impact)
                return Impact.takeError();
            llvm::Expected<StringRef> ModuleUnit =
                getRequiredString(Obj, "module_unit");
            if (!ModuleUnit)
                return ModuleUnit.takeError();
            if (Identity->empty() || ModuleUnit->empty() ||
                (Obj->get("kind") && !Obj->getString("kind")))
              return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                             "invalid macro dependency fields");
            StringRef KindName = Obj->getString("kind").value_or("expansion");
            MacroDependencyKind Kind = MacroDependencyKind::Expansion;
            if (KindName == "definition")
              Kind = MacroDependencyKind::Definition;
            else if (KindName == "numeric")
              Kind = MacroDependencyKind::Numeric;
            else if (KindName != "expansion")
              return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                             "unknown macro dependency kind");
            Snapshot.addMacroDep(*Identity, *Impact, *ModuleUnit, Kind);
        }
    }

    if (Root->get("macro_scopes") || Root->get("macro_absences")) {
      auto *Scopes = Root->getArray("macro_scopes");
      auto *Absences = Root->getArray("macro_absences");
      if (!Scopes || !Absences)
        return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                       "invalid macro absence arrays");
      llvm::StringSet<> Modules;
      for (const auto &M : Snapshot.Modules)
        Modules.insert(M.ModuleUnitName);
      llvm::StringMap<unsigned> ModuleIDs;
      if (auto *Names = Root->getArray("macro_modules")) {
        for (const auto &Name : *Names) {
          auto Text = Name.getAsString();
          if (!Text || !Modules.contains(*Text) ||
              !ModuleIDs.try_emplace(*Text, ModuleIDs.size()).second)
            return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                           "invalid macro module index");
          Snapshot.MacroModules.push_back(Text->str());
        }
      } else if (Root->get("macro_modules")) {
        return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                       "invalid macro module index");
      } else {
        // Accept the original explicit-name scopes. New snapshots always use
        // prefixes; legacy arbitrary subsets are represented as exclusions.
        for (const auto &M : Snapshot.Modules)
          if (ModuleIDs.try_emplace(M.ModuleUnitName, ModuleIDs.size()).second)
            Snapshot.MacroModules.push_back(M.ModuleUnitName);
      }
      for (const auto &Scope : *Scopes) {
        TUSnapshot::MacroScope Parsed;
        if (const auto *Names = Scope.getAsArray()) {
          llvm::DenseSet<unsigned> Included;
          for (const auto &Name : *Names) {
            auto Text = Name.getAsString();
            if (!Text || !ModuleIDs.contains(*Text))
              return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                             "unknown module in macro scope");
            unsigned ID = ModuleIDs.lookup(*Text);
            Included.insert(ID);
            Parsed.ModuleCount = std::max(Parsed.ModuleCount, ID + 1);
          }
          for (unsigned ID = 0; ID < Parsed.ModuleCount; ++ID)
            if (!Included.contains(ID))
              Parsed.Excluded.push_back(ID);
        } else if (const auto *Object = Scope.getAsObject()) {
          auto Count = Object->getInteger("module_count");
          auto *Excluded = Object->getArray("excluded");
          if (!Root->getArray("macro_modules") || !Count || *Count < 0 ||
              uint64_t(*Count) > Snapshot.MacroModules.size() || !Excluded)
            return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                           "invalid macro scope prefix");
          Parsed.ModuleCount = *Count;
          for (const auto &Value : *Excluded) {
            auto ID = Value.getAsInteger();
            if (!ID || *ID < 0 || uint64_t(*ID) >= Parsed.ModuleCount ||
                (!Parsed.Excluded.empty() &&
                 uint64_t(*ID) <= Parsed.Excluded.back()))
              return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                             "invalid macro scope exclusion");
            Parsed.Excluded.push_back(*ID);
          }
        } else {
          return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                         "invalid macro scope");
        }
        Snapshot.MacroScopes.push_back(std::move(Parsed));
      }
      for (const auto &Absence : *Absences) {
        auto *Object = Absence.getAsObject();
        if (!Object)
          return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                         "invalid macro absence");
        auto Name = Object->getString("identity");
        auto Scope = Object->getInteger("scope");
        auto Kind = Object->getString("kind");
        if (!Name || Name->empty() || !Scope || *Scope < 0 ||
            uint64_t(*Scope) >= Snapshot.MacroScopes.size() || !Kind ||
            (*Kind != "expansion" && *Kind != "definition" &&
             *Kind != "numeric"))
          return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                         "invalid macro absence fields");
        Snapshot.MacroAbsences.push_back(
            {Name->str(), unsigned(*Scope),
             *Kind == "definition" ? MacroDependencyKind::Definition
             : *Kind == "numeric"  ? MacroDependencyKind::Numeric
                                   : MacroDependencyKind::Expansion});
      }
    }

    Snapshot.sortAndDedup();
    if (auto *Proof = Root->getObject("lookup_inputs"))
      Snapshot.LookupInputs = readLookupProof(*Proof, Snapshot);
    return Snapshot;
}

namespace {
// Require the entire loaded closure, including providers not selected by any
// successful lookup. They can contribute new names, using directives, friends,
// specializations or declaration updates. PCH/header-module mixtures and
// ambiguous module names deliberately retain the full replay path.
static std::optional<SmallVector<serialization::ModuleFile *, 4>>
getLookupInputModules(const TUSnapshot &Snapshot, ASTReader &Reader,
                      bool ApplyCostHeuristic = true) {
  auto &Manager = Reader.getModuleManager();
  if (Snapshot.Modules.empty() || Manager.size() != Snapshot.Modules.size())
    return std::nullopt;
  llvm::StringMap<serialization::ModuleFile *> ByName;
  for (auto &MF : Manager)
    if (!MF.isModule() || !MF.StandardCXXModule || MF.ModuleName.empty() ||
        !MF.Buffer || !ByName.try_emplace(MF.ModuleName, &MF).second)
      return std::nullopt;
  SmallVector<serialization::ModuleFile *, 4> Files;
  uint64_t Bytes = 0;
  for (const auto &M : Snapshot.Modules) {
    auto *MF = ByName.lookup(M.ModuleUnitName);
    if (!MF)
      return std::nullopt;
    Files.push_back(MF);
    Bytes += MF->Buffer->getBufferSize();
  }
  // A few lookups may deserialize only a tiny part of a large closure. Avoid
  // hashing gigabytes for such sparse queries. This is only a cost heuristic;
  // rejecting a proof always retains the original complete replay.
  uint64_t Lookups = llvm::count_if(Snapshot.DeclDeps, [](const auto &D) {
    return D.Kind == "overload_set" || D.Kind == "overload_name" ||
           D.Kind == "member_lookup";
  });
  if (ApplyCostHeuristic && Bytes / (4 * 1024 * 1024) > Lookups)
    return std::nullopt;
  for (const auto &D : Snapshot.DeclDeps)
    if (serialization::isDeclImpactCycleSentinel(D.Impact) ||
        (D.Kind != "overload_name" && D.Kind != "template_selection" &&
         !ByName.contains(D.ModuleUnit)))
      return std::nullopt;
  return Files;
}

static std::string lookupInputSnapshot(const TUSnapshot &Snapshot) {
  // Binding the normalized snapshot prevents stale proofs from waiving an
  // edited recipe, impact, module list or sentinel. Do not hash the proof itself.
  std::string JSON;
  llvm::raw_string_ostream OS(JSON);
  Snapshot.writeJSON(OS, /*IncludeLookupInputs=*/false);
  return JSON;
}

static std::string lookupInputDigest(
    StringRef SnapshotJSON, ArrayRef<serialization::ModuleFile *> Files,
    bool Contents) {
  llvm::BLAKE3 Hash;
  Hash.update(Contents ? "clang.lookup-inputs.contents.v1"
                       : "clang.lookup-inputs.signatures.v1");
  if (Contents)
    Hash.update(SnapshotJSON);
  auto AddInteger = [&](uint64_t V) {
    uint8_t Bytes[8];
    llvm::support::endian::write64le(Bytes, V);
    Hash.update(ArrayRef(Bytes));
  };
  AddInteger(Files.size());
  for (const auto *MF : Files) {
    AddInteger(MF->ModuleName.size());
    Hash.update(MF->ModuleName);
    AddInteger(MF->Buffer->getBufferSize());
    Hash.update(MF->Signature);
    if (Contents)
      Hash.update(MF->Buffer->getBuffer());
  }
  return llvm::toHex(Hash.final());
}
} // namespace

static std::string lookupBufferDigest(StringRef Bytes) {
  llvm::BLAKE3 Hash;
  Hash.update(Bytes);
  return llvm::toHex(Hash.final());
}

static std::string lookupProofBinding(const TUSnapshot &Snapshot,
                                     const LookupProof &Proof) {
  std::string JSON = lookupInputSnapshot(Snapshot);
  llvm::raw_string_ostream OS(JSON);
  llvm::json::OStream JOS(OS);
  JOS.object([&] { writeLookupProof(JOS, Proof, /*IncludeContents=*/false); });
  return lookupBufferDigest(JSON);
}

static uint64_t getEncodedLookupInfluenceKey(StringRef Encoded) {
  if (Encoded.consume_front("\x01op:")) {
    unsigned Op = 0;
    if (!Encoded.getAsInteger(10, Op))
      return serialization::getLookupInfluenceOperatorIdentity(Op);
  } else if (Encoded.consume_front("\x01lit:")) {
    return serialization::getLookupInfluenceLiteralOperatorIdentity(Encoded);
  }
  return serialization::getLookupInfluenceIdentity(Encoded);
}

void TUSnapshot::recordLookupInputs(ASTReader &Reader) {
  llvm::TimeTraceScope TimeScope("Record snapshot lookup inputs");
  LookupInputs.reset();
  sortAndDedup();
  if (SerializedASTs.empty() &&
      !llvm::any_of(DeclDeps, [](const auto &D) {
        return D.Kind == "overload_set" || D.Kind == "overload_name" ||
               D.Kind == "member_lookup" || D.Kind == "template_selection";
      }))
    return;
  auto Files = getLookupInputModules(*this, Reader, /*ApplyCostHeuristic=*/false);
  if (!Files)
    return;
  LookupProof Proof;
  Proof.Version = 3;
  Proof.Signatures = lookupInputDigest({}, *Files, /*Contents=*/false);
  llvm::StringMap<unsigned> IDs;
  for (unsigned I = 0; I < Modules.size(); ++I)
    IDs.try_emplace(Modules[I].ModuleUnitName, I);
  SmallVector<bool, 16> Opaque;
  bool SelectionSchema = true;
  const uint64_t SelectionSchemaIdentity =
      serialization::getTemplateSelectionSchemaIdentity();
  for (auto *MF : *Files) {
    LookupProof::ModuleInput Input;
    Input.Contents = lookupBufferDigest(MF->Buffer->getBuffer());
    for (const auto &Name : MF->NamedModuleImports) {
      auto It = IDs.find(Name);
      if (It == IDs.end())
        return;
      Input.Imports.push_back(It->second);
    }
    llvm::sort(Input.Imports);
    Input.Imports.erase(llvm::unique(Input.Imports), Input.Imports.end());
    for (const auto &Name : MF->ExportedNamedModuleImports) {
      auto It = IDs.find(Name);
      if (It == IDs.end())
        return;
      Input.ExportedImports.push_back(It->second);
    }
    llvm::sort(Input.ExportedImports);
    Input.ExportedImports.erase(llvm::unique(Input.ExportedImports),
                                Input.ExportedImports.end());
    Proof.Modules.push_back(std::move(Input));
    Opaque.push_back(Reader.lookupDeclImpact(
                         *MF, serialization::getLookupInfluenceIdentity()) !=
                     serialization::LookupInfluenceTransparent);
    SelectionSchema &=
        Reader.lookupDeclImpact(*MF, SelectionSchemaIdentity) == 1;
  }
  if (SelectionSchema) {
    SmallVector<uint64_t, 16> SelectionIdentities;
    for (unsigned DI = 0; DI < DeclDeps.size(); ++DI)
      if (DeclDeps[DI].Kind == "template_selection") {
        SelectionIdentities.push_back(DeclDeps[DI].Identity);
        Proof.Selections.push_back({DI, {}});
      }
    // Keep each provider's impact table hot while checking all selections.
    // Providers are visited in snapshot order, preserving contribution order.
    for (unsigned I = 0; I < Files->size(); ++I)
      for (unsigned SI = 0; SI < SelectionIdentities.size(); ++SI)
        if (auto Impact =
                Reader.lookupDeclImpact(*(*Files)[I], SelectionIdentities[SI]))
          Proof.Selections[SI].Contributions.emplace_back(I, *Impact);
  }
  // Opaque providers and their imports affect every lookup name. Compute
  // their closure once, rather than walking the same import graph for each
  // observation (often thousands of names in a large consumer).
  SmallVector<bool, 16> AlwaysRelevant(Files->size(), false);
  SmallVector<unsigned, 16> OpaqueWorklist;
  for (unsigned I = 0; I < Files->size(); ++I)
    if (Opaque[I])
      OpaqueWorklist.push_back(I);
  while (!OpaqueWorklist.empty()) {
    unsigned I = OpaqueWorklist.pop_back_val();
    if (AlwaysRelevant[I])
      continue;
    AlwaysRelevant[I] = true;
    llvm::append_range(OpaqueWorklist, Proof.Modules[I].Imports);
  }
  bool AllAlwaysRelevant =
      llvm::all_of(AlwaysRelevant, [](bool B) { return B; });
  // If opaque providers cover the entire closure, every recorded name has
  // the same scope. Materialize it once, when the first observation is found.
  // Keeping it lazy preserves the empty scope table when there are no names.
  auto GetFullScope = [&]() {
    if (Proof.Scopes.empty()) {
      auto &Scope = Proof.Scopes.emplace_back();
      for (unsigned I = 0; I < Files->size(); ++I)
        Scope.push_back(I);
    }
    return 0u;
  };
  llvm::StringMap<unsigned> NameScopes;
  std::map<std::vector<unsigned>, unsigned> InternedScopes;
  for (unsigned DI = 0; DI < DeclDeps.size(); ++DI) {
    const auto &D = DeclDeps[DI];
    if (D.Kind == "template_selection" && SelectionSchema)
      continue;
    std::string Name;
    if (D.Lookup) {
      if (D.Lookup->DeductionGuide) {
        // Deduction guides require AST replay when changed modules are opaque.
      } else if (D.Lookup->Operator)
        Name = "\x01op:" + std::to_string(D.Lookup->Operator);
      else if (D.Lookup->LiteralOperator)
        Name = "\x01lit:" + D.Lookup->Name;
      else
        Name = D.Lookup->Name;
    } else if (D.MemberLookup) {
      if (D.MemberLookup->Operator)
        Name = "\x01op:" + std::to_string(D.MemberLookup->Operator);
      else
        Name = D.MemberLookup->Name;
    } else if (D.Kind == "overload_set") {
      auto It = IDs.find(D.ModuleUnit);
      if (It != IDs.end())
        if (const auto *FD = dyn_cast_or_null<FunctionDecl>(
                Reader.lookupDeclByIdentity(*(*Files)[It->second], D.Identity))) {
          DeclarationName DN = FD->getDeclName();
          if (const auto *II = FD->getIdentifier())
            Name = II->getName().str();
          else if (DN.getNameKind() == DeclarationName::CXXOperatorName)
            Name = "\x01op:" + std::to_string(DN.getCXXOverloadedOperator());
          else if (DN.getNameKind() == DeclarationName::CXXLiteralOperatorName)
            if (const auto *LitII = DN.getCXXLiteralIdentifier())
              Name = "\x01lit:" + LitII->getName().str();
        }
    }
    if (Name.empty())
      continue;
    SmallVector<std::string, 4> Qualifiers;
    if (D.Lookup)
      llvm::append_range(Qualifiers, D.Lookup->Scope);
    if (AllAlwaysRelevant) {
      Proof.Observations.push_back(
          {DI, std::move(Name), GetFullScope(), std::move(Qualifiers)});
      continue;
    }
    std::string ScopeKey = Name;
    for (const auto &Part : Qualifiers) {
      ScopeKey.push_back('\0');
      ScopeKey += Part;
    }
    auto HasName = [&](serialization::ModuleFile &MF, StringRef N) {
      return Reader.lookupDeclImpact(MF, getEncodedLookupInfluenceKey(N))
          .has_value();
    };
    auto [It, Inserted] = NameScopes.try_emplace(ScopeKey);
    if (Inserted) {
      SmallVector<bool, 16> Relevant = AlwaysRelevant;
      SmallVector<unsigned, 16> Worklist;
      for (unsigned I = 0; I < Files->size(); ++I)
        if (!Relevant[I] && (HasName(*(*Files)[I], Name) ||
                             llvm::any_of(Qualifiers, [&](StringRef Q) {
                               return HasName(*(*Files)[I], Q);
                             })))
          Worklist.push_back(I);
      // A byte-identical declaration can depend on a changed type, constraint
      // or constexpr function in an imported provider.
      while (!Worklist.empty()) {
        unsigned I = Worklist.pop_back_val();
        if (Relevant[I])
          continue;
        Relevant[I] = true;
        llvm::append_range(Worklist, Proof.Modules[I].Imports);
      }
      std::vector<unsigned> Scope;
      for (unsigned I = 0; I < Relevant.size(); ++I)
        if (Relevant[I])
          Scope.push_back(I);
      auto [SI, NewScope] = InternedScopes.try_emplace(Scope, Proof.Scopes.size());
      if (NewScope)
        Proof.Scopes.emplace_back(Scope.begin(), Scope.end());
      It->second = SI->second;
    }
    Proof.Observations.push_back(
        {DI, std::move(Name), It->second, std::move(Qualifiers)});
  }
  if (Reader.getModuleManager().size() != Files->size())
    return;
  LookupInputs = std::move(Proof);
  LookupInputs->Contents = binaryLookupInputBinding();
}

bool TUSnapshot::hasMatchingLookupInputs(ASTReader &Reader) const {
  if (!LookupInputs || LookupInputs->Version != 1)
    return false;
  auto Files = getLookupInputModules(*this, Reader);
  if (!Files)
    return false;
  if (lookupInputDigest({}, *Files, /*Contents=*/false) !=
      LookupInputs->Signatures)
    return false;
  std::string JSON = lookupInputSnapshot(*this);
  // Never trust an embedded signature alone: changed bytes with an unchanged
  // header must fall back too. This reads the same buffers used by ASTReader.
  return lookupInputDigest(JSON, *Files, /*Contents=*/true) ==
         LookupInputs->Contents;
}

// Check only conditions that make the byte proof unusable. Keep this separate
// from the per-module comparison so the common comparison loop stays small.
static LLVM_ATTRIBUTE_NOINLINE bool
canSkipLookupInputDigests(const TUSnapshot &Snapshot,
                          ArrayRef<serialization::ModuleFile *> Files,
                          llvm::function_ref<bool(StringRef)> IsUnchanged) {
  const auto &Proof = *Snapshot.LookupInputs;
  // When every observation depends on the entire module closure, any byte
  // change defeats all of these scope proofs. A different header signature
  // (or buffer size) establishes such a change without hashing every PCM.
  // Equality of signatures never establishes byte equality: that still uses
  // the content digests below. Return an unresolved proof, not a rebuild
  // decision, so semantic replay can still establish reuse.
  //
  // Keep the normal path for selections, serialized references and trusted
  // unchanged hints: each can use per-module equality independently of these
  // observations. The caller validates the binding of Signatures and Scopes
  // together with the snapshot before this negative-only shortcut is used.
  // Scopes are interned and their indices are validated on input.
  // Check each distinct scope once, rather than once per observation.
  if (!Snapshot.SerializedASTs.empty() || !Proof.Selections.empty() ||
      Proof.Observations.empty() ||
      !llvm::all_of(Proof.Scopes,
                    [&](const auto &Scope) {
                      return Scope.size() == Snapshot.Modules.size();
                    }) ||
      llvm::any_of(Files, [](const auto *MF) { return MF == nullptr; }) ||
      llvm::any_of(Snapshot.Modules, [&](const auto &M) {
        return IsUnchanged(M.ModuleUnitName);
      }))
    return false;
  llvm::TimeTraceScope Scope("Compare Snapshot Lookup Signatures");
  return lookupInputDigest({}, Files, /*Contents=*/false) != Proof.Signatures;
}

static bool
compareTemplateSelections(const TUSnapshot &Snapshot, ASTReader &Reader,
                          ArrayRef<serialization::ModuleFile *> Files,
                          llvm::function_ref<bool(StringRef)> IsUnchanged,
                          TUSnapshot::LookupInputComparison &Result) {
  const auto &Proof = *Snapshot.LookupInputs;
  // Serialized-reference consumers still need the per-module byte proofs.
  if (Proof.Selections.empty() || !Snapshot.SerializedASTs.empty())
    return false;

  // With lookup observations, a successful selection comparison cannot avoid
  // byte proofs anyway. If the cheap signatures match, prefer the original
  // comparison instead of paying for an additional table scan. This is only
  // a cost decision: matching signatures never establish byte equality.
  bool HasLookups = llvm::any_of(Snapshot.DeclDeps, [](const auto &D) {
    return D.Kind == "overload_set" || D.Kind == "overload_name" ||
           D.Kind == "member_lookup";
  });
  if (HasLookups &&
      llvm::all_of(Files, [](const auto *MF) { return MF != nullptr; }) &&
      lookupInputDigest({}, Files, /*Contents=*/false) == Proof.Signatures)
    return false;

  SmallVector<bool, 16> Hinted;
  SmallVector<unsigned, 16> ToProbe;
  uint64_t Bytes = 0;
  for (unsigned I = 0; I < Files.size(); ++I) {
    Hinted.push_back(IsUnchanged(Snapshot.Modules[I].ModuleUnitName));
    if (Hinted.back())
      continue;
    if (!Files[I])
      return false;
    Bytes += Files[I]->Buffer->getBufferSize();
    ToProbe.push_back(I);
  }
  // A probe includes the schema check and selection-table lookup/combination.
  // Budget one probe per 256 bytes that would otherwise be hashed. Mixed
  // queries may still need every byte proof after probing, so use a much
  // smaller speculative budget (one probe per 4096 bytes) for those queries.
  // This is a cost heuristic, not a semantic limit on selection count.
  // Divide first to avoid overflow for large snapshots.
  if (!ToProbe.empty() &&
      Proof.Selections.size() + 1 >
          Bytes / (HasLookups ? 4096 : 256) / ToProbe.size())
    return false;

  llvm::TimeTraceScope Scope("Compare Template Selections");
  const uint64_t Schema = serialization::getTemplateSelectionSchemaIdentity();
  if (llvm::any_of(ToProbe, [&](unsigned I) {
        return Reader.lookupDeclImpact(*Files[I], Schema) != 1;
      }))
    return false;

  SmallVector<uint64_t, 8> Results;
  for (const auto &S : Proof.Selections) {
    SmallVector<uint64_t, 4> Impacts;
    // Preserve both contributions and absence from providers covered by hints.
    for (auto [M, Impact] : S.Contributions)
      if (Hinted[M])
        Impacts.push_back(Impact);
    for (unsigned I : ToProbe)
      if (auto Impact = Reader.lookupDeclImpact(
              *Files[I], Snapshot.DeclDeps[S.Dependency].Identity))
        Impacts.push_back(*Impact);
    uint64_t Impact = serialization::combineTemplateSelectionImpacts(Impacts);
    if (serialization::isDeclImpactCycleSentinel(Impact))
      return false;
    Results.push_back(Impact);
  }
  // Do not publish partial results if any provider/index was unusable.
  for (unsigned I = 0; I < Proof.Selections.size(); ++I)
    Result.Impacts[Proof.Selections[I].Dependency] = Results[I];
  return true;
}

TUSnapshot::LookupInputComparison TUSnapshot::compareLookupInputs(
    ASTReader &Reader, llvm::function_ref<bool(StringRef)> IsUnchanged,
    llvm::function_ref<std::string(StringRef, StringRef)> DigestProvider,
    bool TrustVerifiedBinding) const {
  llvm::TimeTraceScope ComparisonScope("Compare Snapshot Lookup Inputs");
  LookupInputComparison Result;
  Result.Impacts.resize(DeclDeps.size());
  auto BindingMatches = [&]() {
    if (LookupInputs->Version == 3) {
      if (TrustVerifiedBinding && !VerifiedBinaryBinding.empty())
        return VerifiedBinaryBinding == LookupInputs->Contents;
      return binaryLookupInputBinding() == LookupInputs->Contents;
    }
    return lookupProofBinding(*this, *LookupInputs) == LookupInputs->Contents;
  };
  if (!LookupInputs ||
      (LookupInputs->Version != 2 && LookupInputs->Version != 3) ||
      LookupInputs->Modules.size() != Modules.size() || !BindingMatches())
    return Result;
  const auto &Proof = *LookupInputs;
  llvm::StringMap<unsigned> IDs;
  for (unsigned I = 0; I < Modules.size(); ++I)
    IDs.try_emplace(Modules[I].ModuleUnitName, I);
  SmallVector<serialization::ModuleFile *, 4> Files(Modules.size(), nullptr);
  uint64_t InputBytes = 0;
  for (auto &MF : Reader.getModuleManager()) {
    auto It = IDs.find(MF.ModuleName);
    // New imports, PCH mixtures or ambiguous providers invalidate the closed
    // world proof, including the recorded absence of lookup candidates.
    if (!MF.isModule() || !MF.StandardCXXModule || !MF.Buffer ||
        It == IDs.end() || Files[It->second])
      return Result;
    Files[It->second] = &MF;
    InputBytes += MF.Buffer->getBufferSize();
  }

  // Hashing small inputs is inexpensive. Avoid extra preflight work there;
  // this cost threshold affects only which complete comparison is used.
  if (InputBytes >= 4 * 1024 * 1024) {
    if (compareTemplateSelections(*this, Reader, Files, IsUnchanged, Result)) {
      bool Changed = llvm::any_of(Proof.Selections, [&](const auto &S) {
        return *Result.Impacts[S.Dependency] != DeclDeps[S.Dependency].Impact;
      });
      bool NeedsLookupProof = llvm::any_of(DeclDeps, [](const auto &D) {
        return D.Kind == "overload_set" || D.Kind == "overload_name" ||
               D.Kind == "member_lookup";
      });
      // A changed selection can decide a boolean query before hashing. Mixed
      // unchanged queries still need their lookup scopes' byte proofs/replay.
      if (Changed || !NeedsLookupProof)
        return Result;
    }

    if (canSkipLookupInputDigests(*this, Files, IsUnchanged))
      return Result;
  }

  SmallVector<bool, 16> Unchanged(Modules.size(), false);
  SmallVector<unsigned, 16> Changed;
  for (unsigned I = 0; I < Modules.size(); ++I) {
    Unchanged[I] = IsUnchanged(Modules[I].ModuleUnitName);
    if (Unchanged[I])
      continue;
    if (!Files[I])
      return Result;
    std::string Digest =
        DigestProvider
            ? DigestProvider(Files[I]->FileName, Files[I]->Buffer->getBuffer())
            : lookupBufferDigest(Files[I]->Buffer->getBuffer());
    Unchanged[I] = Digest == Proof.Modules[I].Contents;
    if (!Unchanged[I]) {
      SmallVector<unsigned, 4> Imports;
      for (const auto &Name : Files[I]->NamedModuleImports) {
        auto It = IDs.find(Name);
        if (It == IDs.end())
          return Result;
        Imports.push_back(It->second);
      }
      llvm::sort(Imports);
      Imports.erase(llvm::unique(Imports), Imports.end());
      if (Imports != Proof.Modules[I].Imports)
        return Result;
      SmallVector<unsigned, 4> ExportedImports;
      for (const auto &Name : Files[I]->ExportedNamedModuleImports) {
        auto It = IDs.find(Name);
        if (It == IDs.end())
          return Result;
        ExportedImports.push_back(It->second);
      }
      llvm::sort(ExportedImports);
      ExportedImports.erase(llvm::unique(ExportedImports),
                            ExportedImports.end());
      if (ExportedImports != Proof.Modules[I].ExportedImports)
        return Result;
      Changed.push_back(I);
    }
  }
  Result.UnchangedModules = Unchanged;
  if (Changed.empty()) {
    for (unsigned I = 0; I < DeclDeps.size(); ++I)
      if (!serialization::isDeclImpactCycleSentinel(DeclDeps[I].Impact))
        Result.Impacts[I] = DeclDeps[I].Impact;
    return Result;
  }

  // Preserve unchanged contributions (including absence), replacing only
  // changed ones. This step uses impact tables and does not need an AST.
  bool SelectionSchema = llvm::all_of(Changed, [&](unsigned I) {
    return Reader.lookupDeclImpact(
               *Files[I], serialization::getTemplateSelectionSchemaIdentity()) ==
           1;
  });
  for (const auto &S : Proof.Selections) {
    if (Result.Impacts[S.Dependency])
      continue;
    SmallVector<uint64_t, 4> Impacts;
    if (!SelectionSchema) {
      Result.Impacts[S.Dependency] = serialization::DeclImpactCycleSentinel;
      continue;
    }
    for (auto [M, Impact] : S.Contributions)
      if (Unchanged[M])
        Impacts.push_back(Impact);
    for (unsigned I : Changed)
      if (auto Impact =
              Reader.lookupDeclImpact(*Files[I], DeclDeps[S.Dependency].Identity))
        Impacts.push_back(*Impact);
    Result.Impacts[S.Dependency] =
        serialization::combineTemplateSelectionImpacts(Impacts);
  }

  // Every name observation requires all changed providers to have a complete
  // influence index. An opaque provider prevents proving any of them, even
  // when its old scope did not contain the observed name. Check this once for
  // the entire proof instead of probing the same provider for each recipe.
  // Selection contributions above and byte equality remain usable separately.
  if (Proof.Observations.empty() || llvm::any_of(Changed, [&](unsigned I) {
        return Reader.lookupDeclImpact(
                   *Files[I], serialization::getLookupInfluenceIdentity()) !=
               serialization::LookupInfluenceTransparent;
      }))
    return Result;

  SmallVector<bool, 16> ScopeUnchanged;
  for (const auto &Scope : Proof.Scopes)
    ScopeUnchanged.push_back(llvm::all_of(
        Scope, [&](unsigned I) { return Unchanged[I]; }));
  for (const auto &O : Proof.Observations) {
    if (!ScopeUnchanged[O.Scope])
      continue;
    // A formerly irrelevant module can add a candidate or an indirect effect.
    // Check the current index, not only the old observation's provider scope.
    if (llvm::all_of(Changed, [&](unsigned I) {
          return !Reader.lookupDeclImpact(*Files[I],
                                          getEncodedLookupInfluenceKey(O.Name)) &&
                 llvm::none_of(O.Qualifiers, [&](StringRef Q) {
                   return Reader.lookupDeclImpact(
                       *Files[I], serialization::getLookupInfluenceIdentity(Q))
                       .has_value();
                 });
        }))
      Result.Impacts[O.Dependency] = DeclDeps[O.Dependency].Impact;
  }
  return Result;
}

llvm::Expected<bool> TUSnapshot::visitSerializedDeclReferences(
    FileManager &Files,
    llvm::function_ref<bool(StringRef, StringRef)> VisitGroup) const {
  auto Invalid = [] {
    return llvm::createStringError(
        llvm::inconvertibleErrorCode(),
        "invalid serialized declaration requirements");
  };
  for (const auto &AST : SerializedASTs) {
    auto Buffer = Files.getBufferForFile(AST.Path);
    if (!Buffer)
      return llvm::errorCodeToError(Buffer.getError());
    StringRef Bytes = (*Buffer)->getBuffer();
    if (AST.Offset > Bytes.size() || AST.Size > Bytes.size() - AST.Offset)
      return Invalid();
    llvm::BLAKE3 Hash;
    Hash.update(Bytes);
    if (llvm::toHex(Hash.final()) != AST.Contents)
      return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                     "serialized AST content mismatch");
    Bytes = Bytes.substr(AST.Offset, AST.Size);
    if (Bytes.size() < 8 || llvm::support::endian::read32le(Bytes.data()) != 1)
      return Invalid();
    uint32_t Groups = llvm::support::endian::read32le(Bytes.data() + 4);
    Bytes = Bytes.drop_front(8);
    for (uint32_t I = 0; I != Groups; ++I) {
      if (Bytes.size() < 4)
        return Invalid();
      uint32_t NameSize = llvm::support::endian::read32le(Bytes.data());
      Bytes = Bytes.drop_front(4);
      if (!NameSize || NameSize > Bytes.size())
        return Invalid();
      StringRef Name = Bytes.take_front(NameSize);
      Bytes = Bytes.drop_front(NameSize);
      if (Bytes.size() < 8)
        return Invalid();
      uint64_t Count = llvm::support::endian::read64le(Bytes.data());
      Bytes = Bytes.drop_front(8);
      if (Count > Bytes.size() / 8)
        return Invalid();
      if (!VisitGroup(Name, Bytes.take_front(Count * 8)))
        return false;
      Bytes = Bytes.drop_front(Count * 8);
    }
    if (Bytes.size() > 3 || llvm::any_of(Bytes, [](char C) { return C != 0; }))
      return Invalid();
  }
  return true;
}

void TUSnapshot::writeJSON(llvm::raw_ostream &OS, bool IncludeLookupInputs,
                           StringRef SnapshotPath) const {
  // Dependencies use logical module names and string-typed identities. The
  // output artifact manifest additionally binds the serialized references to
  // the exact PCM that would be reused.
  llvm::json::OStream JOS(OS, 2);

  JOS.objectBegin();
  JOS.attribute("version", Version);
  JOS.attribute("tu", TUPath);
  JOS.attributeArray("serialized_asts", [&] {
    for (const auto &AST : SerializedASTs) {
      SmallString<256> Path(AST.Path);
      if (!SnapshotPath.empty()) {
        SmallString<256> Parent(SnapshotPath);
        auto BypassSandbox = llvm::sys::sandbox::scopedDisable();
        if (!llvm::sys::fs::make_absolute(Parent)) {
          llvm::sys::path::remove_filename(Parent);
          llvm::sys::path::remove_dots(Parent, true);
          llvm::sys::path::remove_dots(Path, true);
          // Usually the PCM and snapshot are siblings. Keep absolute paths
          // for outputs outside this directory rather than guessing a base.
          while (Parent.size() > 1 &&
                 llvm::sys::path::is_separator(Parent.back()))
            Parent.pop_back();
          StringRef Relative(Path);
          if (Relative.consume_front(Parent) && !Relative.empty() &&
              llvm::sys::path::is_separator(Relative.front()))
            Path = Relative.drop_front().str();
        }
      }
      JOS.object([&] {
        JOS.attribute("path", Path);
        JOS.attribute("contents", AST.Contents);
        JOS.attribute("offset", AST.Offset);
        JOS.attribute("size", AST.Size);
      });
    }
  });
    if (IncludeLookupInputs && LookupInputs)
      JOS.attributeObject("lookup_inputs", [&] {
        writeLookupProof(JOS, *LookupInputs);
      });

    JOS.attributeArray("modules", [&]() {
        for (const auto &M : Modules) {
            JOS.objectBegin();
            JOS.attribute("name", M.ModuleUnitName);
            if (M.NoExportedMacros)
              JOS.attribute("no_exported_macros", true);
            JOS.objectEnd();
        }
    });
    if (!DirectImports.empty())
      JOS.attributeArray("direct_imports", [&] {
        for (const auto &Name : DirectImports)
          JOS.value(Name);
      });
    if (!VisibleTransitiveImports.empty())
      JOS.attributeArray("visible_imports", [&] {
        for (const auto &Name : VisibleTransitiveImports)
          JOS.value(Name);
      });

    JOS.attributeArray("decl_deps", [&]() {
        for (const auto &D : DeclDeps) {
            JOS.objectBegin();
            JOS.attribute("identity", hexString(D.Identity));
            JOS.attribute("impact", hexString(D.Impact));
            JOS.attribute("kind", D.Kind);
            JOS.attribute("module_unit", D.ModuleUnit);
            JOS.attribute("source", toString(D.Source));
            if (D.MemberLookup) {
              const auto &L = *D.MemberLookup;
              JOS.attributeObject("member_lookup", [&] {
                JOS.attribute("record_identity", hexString(L.RecordIdentity));
                JOS.attribute("record_module", L.RecordModule);
                JOS.attribute("name", L.Name);
                JOS.attribute("operator", L.Operator);
                JOS.attribute("lookup_kind", L.LookupKind);
              });
            }
            if (D.Lookup) {
              const auto &L = *D.Lookup;
              JOS.attributeObject("lookup", [&] {
                JOS.attribute("name", L.Name);
                JOS.attribute("operator", L.Operator);
                JOS.attribute("literal_operator", L.LiteralOperator);
                if (L.DeductionGuide)
                  JOS.attribute("deduction_guide", true);
                JOS.attribute("adl", L.ADL);
                if (L.Qualified)
                  JOS.attribute("qualified", true);
                if (L.DirectOnly)
                  JOS.attribute("direct_only", true);
                if (L.LocalHiding)
                  JOS.attribute("local_hiding", true);
                if (L.RecordIdentity) {
                  JOS.attribute("record_identity", hexString(L.RecordIdentity));
                  JOS.attribute("record_module", L.RecordModule);
                }
                if (L.BindingIdentity) {
                  JOS.attribute("binding_identity", hexString(L.BindingIdentity));
                  JOS.attribute("binding_module", L.BindingModule);
                }
                JOS.attributeArray("scope", [&] {
                  for (const auto &Part : L.Scope)
                    JOS.value(Part);
                });
              });
            }
            if (!D.DisplayName.empty())
                JOS.attribute("display_name", D.DisplayName);
            JOS.objectEnd();
        }
    });

    JOS.attributeArray("macro_deps", [&]() {
        for (const auto &M : MacroDeps) {
            JOS.objectBegin();
            JOS.attribute("identity", M.Identity);
            JOS.attribute("impact", hexString(M.Impact));
            JOS.attribute("module_unit", M.ModuleUnit);
            if (M.Kind != MacroDependencyKind::Expansion)
              JOS.attribute("kind", M.Kind == MacroDependencyKind::Definition
                                        ? "definition"
                                        : "numeric");
            JOS.objectEnd();
        }
    });

    if (!MacroAbsences.empty()) {
      JOS.attributeArray("macro_modules", [&] {
        for (const auto &Name : MacroModules)
          JOS.value(Name);
      });
      JOS.attributeArray("macro_scopes", [&] {
        for (const auto &Scope : MacroScopes) {
          JOS.objectBegin();
          JOS.attribute("module_count", Scope.ModuleCount);
          JOS.attributeArray("excluded", [&] {
            for (unsigned ID : Scope.Excluded)
              JOS.value(ID);
          });
          JOS.objectEnd();
        }
      });
      JOS.attributeArray("macro_absences", [&] {
        for (const auto &Dep : MacroAbsences) {
          JOS.objectBegin();
          JOS.attribute("identity", Dep.Identity);
          JOS.attribute("scope", Dep.Scope);
          JOS.attribute(
              "kind", Dep.Kind == MacroDependencyKind::Definition ? "definition"
                      : Dep.Kind == MacroDependencyKind::Numeric  ? "numeric"
                                                                 : "expansion");
          JOS.objectEnd();
        }
      });
    }

    JOS.objectEnd();
    OS << "\n";
}

void TUSnapshotCollector::recordImportedModule(Module *M, bool IsDirect) {
  invalidateFunctionLookups();
  ++MacroEpoch;
  if (IsDirect && M) {
    Module *Top = M->getTopLevelModule();
    if (Top && Top->isNamedModuleUnit())
      recordDirectImportUnitByName(Top->getFullModuleName());
  }
  llvm::SmallVector<Module *, 8> ModuleUnits;
  collectImportedModuleUnits(M, VisitedImports, ModuleUnits);
  for (const Module *ModuleUnit : ModuleUnits)
    recordImportedModuleUnitByName(ModuleUnit->getFullModuleName(),
                                   ModuleUnit->isHeaderUnit());
}

void TUSnapshotCollector::recordDirectImportUnitByName(
    StringRef ModuleUnitName) {
  if (ModuleUnitName.empty())
    return;
  if (!llvm::is_contained(Snapshot.DirectImports, ModuleUnitName))
    Snapshot.DirectImports.push_back(ModuleUnitName.str());
}

void TUSnapshotCollector::recordImportedModuleUnitByName(
    StringRef ModuleUnitName, std::optional<bool> ExportsMacros) {
  if (ModuleUnitName.empty())
    return;
  auto [It, Inserted] =
      ModuleNames.try_emplace(ModuleUnitName, Snapshot.Modules.size());
  if (Inserted)
    Snapshot.addModuleUnit(ModuleUnitName);
  if (ExportsMacros)
    Snapshot.Modules[It->second].NoExportedMacros = !*ExportsMacros;
  // Export capability belongs to the provider. Consumers without the export
  // option can still read imported macros, including through non-exporting
  // bridges. Decl-only module registrations must not enlarge macro scopes.
  if (ExportsMacros.value_or(false) &&
      MacroModuleNames.try_emplace(ModuleUnitName, Snapshot.MacroModules.size())
          .second) {
    Snapshot.MacroModules.push_back(ModuleUnitName.str());
    ++MacroEpoch;
  }
}

std::unique_ptr<ASTConsumer>
clang::createTUSnapshotASTConsumer(TUSnapshotCollector &Collector) {
    return std::make_unique<TUSnapshotASTConsumer>(Collector);
}

void TUSnapshotCollector::recordADLLookup(DeclarationName Name,
                                          const DeclContext *Scope) {
  if (auto Lookup = serialization::describeFunctionLookup(Name, Scope, true))
    NamedFunctionLookups.try_emplace(Lookup->identity(), std::move(*Lookup));
}

void TUSnapshotCollector::recordCallLookup(CallExpr *Call,
                                           const DeclContext *Context) {
  DeclDependencyVisitor(*this, TUSnapshot::DeclDepSource::Sema)
      .recordCallLookup(Call, Context);
}

void TUSnapshotCollector::recordFailedCallLookup(Expr *Callee,
                                                 const DeclContext *Context) {
  DeclDependencyVisitor(*this, TUSnapshot::DeclDepSource::Sema)
      .recordFailedCallLookup(Callee, Context);
}

void TUSnapshotCollector::printStats(llvm::raw_ostream &OS) const {
  OS << "*** TU Snapshot Statistics:\n  " << NumLookupScopeVisits
     << " scope visits expanding function lookups\n";
}
