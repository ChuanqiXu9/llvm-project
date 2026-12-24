//===-- TUSnapshot.h - TU Snapshot for Module Rebuild Query ----*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// TUSnapshot is the sidecar format used by module rebuild query. After a TU
// finishes compiling, we record which named module units were imported and
// which cross-module Decl / Macro dependencies were actually observed, together
// with the identity and impact values needed by a later query-only invocation.
//
// This header defines that persisted data model plus the collector interface
// used by FrontendAction. TUSnapshot.cpp contains the normalization logic that
// turns AST references into stable cross-module dependencies.

#ifndef LLVM_CLANG_FRONTEND_TUSNAPSHOT_H
#define LLVM_CLANG_FRONTEND_TUSNAPSHOT_H

#include "clang/Basic/IdentifierTable.h"
#include "clang/Basic/Module.h"
#include "clang/Lex/MacroImpact.h"
#include "clang/Lex/PPCallbacks.h"
#include "clang/Serialization/DeclImpact.h"
#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/DenseSet.h"
#include "llvm/ADT/STLFunctionalExtras.h"
#include "llvm/ADT/SmallPtrSet.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/ADT/StringMap.h"
#include "llvm/ADT/StringRef.h"
#include "llvm/ADT/StringSet.h"
#include "llvm/Support/JSON.h"
#include "llvm/Support/raw_ostream.h"
#include <algorithm>
#include <cstdint>
#include <memory>

namespace clang {

class ASTConsumer;
class ASTReader;
class CompilerInstance;
class Decl;
class DeclContext;
class FunctionDecl;
class FileManager;
class IdentifierInfo;
class Module;
class NamedDecl;
class CallExpr;

struct TUSnapshot {
  static constexpr unsigned CurrentVersion = 2;

  // References live in a compact binary record in each generated PCM, not
  // as hundreds of thousands of JSON semantic dependencies. Paths are
  // relative to the snapshot when possible; Contents binds the entire PCM.
  struct SerializedAST {
    std::string Path;
    std::string Contents;
    uint64_t Offset;
    uint64_t Size;
  };
  SmallVector<SerializedAST, 1> SerializedASTs;

    // The same dependency can be discovered by multiple compiler subsystems.
    // Dedup prefers the strongest source so query diagnostics can explain the
    // rebuild reason in terms of the most direct observation we recorded.
    enum class DeclDepSource : uint8_t {
        // Collected while walking parsed AST structure.
        AST,
        // Collected from semantically resolved uses.
        Sema,
        // Collected from codegen-relevant uses that affect emitted IR.
        CodeGen,
    };

    struct ModuleUnitDep {
        // Logical named-module-unit name, for example `M` or `M:Part`.
        std::string ModuleUnitName;
        // No per-name observations were needed for this provider. If it starts
        // exporting macros, query must invalidate the snapshot conservatively.
        bool NoExportedMacros = false;

        explicit ModuleUnitDep(StringRef N) : ModuleUnitName(N.str()) {}
        explicit ModuleUnitDep(std::string N) : ModuleUnitName(std::move(N)) {}
        bool operator<(const ModuleUnitDep &Other) const {
            return ModuleUnitName < Other.ModuleUnitName;
        }
        bool operator==(const ModuleUnitDep &Other) const {
            return ModuleUnitName == Other.ModuleUnitName;
        }
    };

    struct DeclDep {
      // DeclIdentity recorded in the snapshot. Query mode uses it as the key
      // for the current module's DeclImpact table lookup. For overload_set,
      // it resolves an AST declaration whose context/name is looked up; for
      // overload_name it identifies the structured Lookup, not a declaration.
      uint64_t Identity;
      // DeclImpact observed when the snapshot was produced.
      uint64_t Impact;
      // Coarse schema-level decl category used in JSON and diagnostics.
      std::string Kind;
      // Logical name of the physical module unit whose DeclImpact table
      // supplied this identity / impact pair, for example `M` or `M:Part`.
      // Overload observations cover all snapshot modules. For overload_set
      // this names the anchor's owner; overload_name has no module owner.
      // This can differ from the declaration's semantic owning module for
      // implicit declarations and template instantiations.
      std::string ModuleUnit;
      // Human-readable description shown in query output. This needs to stay
      // useful even for `decl-missing`, where the current BMI no longer has a
      // decl we can pretty-print.
      std::string DisplayName;
      // Which compiler subsystem observed the dependency.
      DeclDepSource Source;
      // Present only for lookup observations with no imported anchor.
      std::optional<serialization::FunctionLookup> Lookup;
      std::optional<serialization::MemberLookup> MemberLookup;

      DeclDep() : Identity(0), Impact(0), Source(DeclDepSource::Sema) {}
      DeclDep(uint64_t Id, uint64_t Imp, StringRef K, StringRef MU,
              StringRef DN = "", DeclDepSource S = DeclDepSource::Sema)
          : Identity(Id), Impact(Imp), Kind(K.str()), ModuleUnit(MU.str()),
            DisplayName(DN.str()), Source(S) {}
      bool operator<(const DeclDep &Other) const {
        if (ModuleUnit != Other.ModuleUnit)
          return ModuleUnit < Other.ModuleUnit;
        if (Identity != Other.Identity)
          return Identity < Other.Identity;
        return Kind < Other.Kind;
      }
        bool operator==(const DeclDep &Other) const {
          return Identity == Other.Identity && ModuleUnit == Other.ModuleUnit &&
                 Kind == Other.Kind;
        }
    };

    struct MacroDep {
        // MacroIdentity is just the macro name in this design.
        std::string Identity;
        // MacroImpact observed when the snapshot was produced.
        uint64_t Impact;
        // Logical module-unit name that supplied the exported macro state.
        std::string ModuleUnit;
        MacroDependencyKind Kind;

        MacroDep(StringRef Name, uint64_t Imp, StringRef MU,
                 MacroDependencyKind K = MacroDependencyKind::Expansion)
            : Identity(Name.str()), Impact(Imp), ModuleUnit(MU.str()), Kind(K) {
        }
        bool operator<(const MacroDep &Other) const {
            if (ModuleUnit != Other.ModuleUnit)
                return ModuleUnit < Other.ModuleUnit;
            if (Identity != Other.Identity)
              return Identity < Other.Identity;
            return Kind < Other.Kind;
        }
        bool operator==(const MacroDep &Other) const {
          return Identity == Other.Identity && ModuleUnit == Other.ModuleUnit &&
                 Kind == Other.Kind;
        }
    };

    struct MacroAbsence {
      std::string Identity;
      unsigned Scope;
      // All absent-name observations test definedness. Retain this field for
      // compatibility with snapshots that distinguished observation kinds.
      MacroDependencyKind Kind;
    };
    // Module IDs follow import observation order, independently of the sorted
    // Modules list. A scope is an import prefix minus a small set of providers.
    // This shares both successive import scopes and scopes differing by one
    // macro provider, without copying module names or materializing bitmaps.
    struct MacroScope {
      unsigned ModuleCount = 0;
      llvm::SmallVector<unsigned, 2> Excluded;
      bool contains(unsigned Module) const {
        return Module < ModuleCount &&
               !std::binary_search(Excluded.begin(), Excluded.end(), Module);
      }
    };
    std::vector<std::string> MacroModules;
    std::vector<MacroScope> MacroScopes;
    std::vector<MacroAbsence> MacroAbsences;

    // Optional lookup input evidence, bound to the normalized snapshot. V1
    // proves equality of the entire loaded PCM closure; V2 composes per-module
    // byte digests or trusted hints with selection contributions and scopes.
    // Embedded PCM signatures alone never establish equality.
    struct LookupInputProof {
      unsigned Version = 1;
      std::string Signatures;
      std::string Contents;
      struct ModuleInput {
        std::string Contents;
        SmallVector<unsigned, 4> Imports;
        SmallVector<unsigned, 4> ExportedImports;
      };
      struct Selection {
        unsigned Dependency;
        // Omitted providers have no entry, not an unknown contribution.
        SmallVector<std::pair<unsigned, uint64_t>, 2> Contributions;
      };
      struct Observation {
        unsigned Dependency;
        std::string Name;
        unsigned Scope;
        SmallVector<std::string, 4> Qualifiers;
      };
      SmallVector<ModuleInput, 4> Modules;
      SmallVector<Selection, 4> Selections;
      SmallVector<SmallVector<unsigned, 4>, 4> Scopes;
      SmallVector<Observation, 4> Observations;
    };
    std::optional<LookupInputProof> LookupInputs;

    // Snapshot schema version.
    unsigned Version = CurrentVersion;
    // TU path recorded for diagnostics only; query inputs are identified by
    // the build system, not by comparing paths across build trees.
    std::string TUPath;

    // Module units are stored by logical name rather than BMI path so the
    // snapshot remains reusable across different prebuilt-module layouts.
    llvm::SmallVector<ModuleUnitDep, 4> Modules;
    // Direct named-module imports of this TU (sorted, unique). Used to verify
    // re-export visibility (`export import` vs `import`) and transitive
    // reachability of MODULE_OFFSET_MAP entries when reusing serialized PCMs.
    llvm::SmallVector<std::string, 4> DirectImports;
    // Transitive named-module units that were visible (via `export import`
    // chains from DirectImports) at compile time, excluding DirectImports.
    llvm::SmallVector<std::string, 4> VisibleTransitiveImports;
    // Cross-module decl dependencies actually observed while compiling the TU.
    llvm::SmallVector<DeclDep, 64> DeclDeps;
    // Cross-module macro dependencies actually observed while compiling the TU.
    llvm::SmallVector<MacroDep, 16> MacroDeps;

    void addModuleUnit(StringRef ModuleUnitName);
    void addDeclDep(uint64_t Identity, uint64_t Impact, StringRef Kind,
                    StringRef ModuleUnit, StringRef DisplayName = "",
                    DeclDepSource Source = DeclDepSource::Sema);
    void
    addMacroDep(StringRef MacroName, uint64_t Impact, StringRef ModuleUnit,
                MacroDependencyKind Kind = MacroDependencyKind::Expansion) {
      MacroDeps.emplace_back(MacroName, Impact, ModuleUnit, Kind);
    }

    void sortAndDedup();

    void recordLookupInputs(ASTReader &Reader);
    bool hasMatchingLookupInputs(ASTReader &Reader) const;
    struct LookupInputComparison {
      // Indexed by normalized DeclDeps. A missing value requires replay.
      SmallVector<std::optional<uint64_t>, 16> Impacts;
      // Indexed by Modules, populated only after validating the proof binding
      // and provider closure. Equality also preserves serialized references
      // into that provider; changed providers still require membership checks.
      SmallVector<bool, 16> UnchangedModules;
    };
    LookupInputComparison compareLookupInputs(
        ASTReader &Reader,
        llvm::function_ref<bool(StringRef)> IsUnchanged,
        llvm::function_ref<std::string(StringRef, StringRef)> DigestProvider =
            {},
        bool TrustVerifiedBinding = false) const;
    // When loaded from a validated bitstream, preserve the verified V3 binding
    // digest so compareLookupInputs does not re-encode and re-hash the snapshot.
    std::string VerifiedBinaryBinding;
    llvm::Expected<bool> visitSerializedDeclReferences(
        FileManager &Files,
        llvm::function_ref<bool(StringRef, StringRef)> VisitGroup) const;
    void writeJSON(llvm::raw_ostream &OS, bool IncludeLookupInputs = true,
                   StringRef SnapshotPath = {}) const;
    void writeBitstream(llvm::raw_ostream &OS,
                        StringRef SnapshotPath = {}) const;
    static llvm::Expected<TUSnapshot> readBitstream(StringRef Bytes,
                                                   StringRef SnapshotPath,
                                                   FileManager *FM = nullptr);
    // V3 lookup proofs bind a canonical binary encoding in either file format.
    std::string binaryLookupInputBinding() const;
    static llvm::Expected<TUSnapshot> loadFromFile(StringRef Path,
                                                   FileManager *FM = nullptr);

    static std::string hexString(uint64_t Value);
};

class TUSnapshotCollector;

class TUSnapshotPPCallbacks : public PPCallbacks {
    TUSnapshotCollector &Collector;

public:
    TUSnapshotPPCallbacks(TUSnapshotCollector &C) : Collector(C) {}

    void moduleImport(SourceLocation ImportLoc, ModuleIdPath Path,
                      const Module *Imported) override;
};

class TUSnapshotCollector {
    struct PendingDeclCandidate {
        const Decl *D = nullptr;
        TUSnapshot::DeclDepSource Source = TUSnapshot::DeclDepSource::Sema;
        bool UsesDefaultInitializer = false;
    };

    TUSnapshot Snapshot;
    llvm::SmallVector<PendingDeclCandidate, 64> PendingDeclCandidates;
    llvm::SmallPtrSet<const Decl *, 32> TemplateSelections;
    llvm::DenseMap<const Decl *, unsigned> PendingDeclCandidateIndices;
    llvm::SmallPtrSet<const TagDecl *, 16> TypeCategoryObservations;
    // A macro can be read before its provider's import callback. Deduplication
    // must not reserve a scope ID before the provider enters MacroModules.
    llvm::StringMap<unsigned> MacroDependencyModules;
    llvm::DenseSet<std::pair<const RecordDecl *, unsigned>> ClassObservations;
    struct PendingMemberLookup {
      const CXXRecordDecl *Record;
      DeclarationName Name;
      unsigned Kind;
    };
    llvm::SmallVector<PendingMemberLookup, 16> MemberLookups;
    llvm::DenseSet<std::tuple<const CXXRecordDecl *, void *, unsigned>>
        SeenMemberLookups;
    llvm::SmallPtrSet<const TemplateDecl *, 8> DeductionGuideLookups;
    llvm::StringMap<unsigned> ModuleNames;
    llvm::StringMap<unsigned> MacroModuleNames;
    llvm::SmallPtrSet<Module *, 16> VisitedImports;
    llvm::DenseMap<const NamedDecl *, const NamedDecl *> DependencyTargets;
    struct MacroObservation {
      unsigned Epoch;
      const MacroInfo *Info;
      const void *LocalDirective;
    };
    llvm::DenseMap<std::pair<const IdentifierInfo *, unsigned>,
                   MacroObservation>
        LastMacroObservations;
    llvm::DenseMap<const IdentifierInfo *, unsigned> LocalMacroOverrideCount;
    llvm::DenseSet<std::tuple<const IdentifierInfo *, unsigned, uint8_t>>
        SeenMacroDeps;
    llvm::StringMap<unsigned> MacroScopeIndices;
    llvm::DenseMap<const IdentifierInfo *, unsigned> MacroAbsenceIndices;
    llvm::DenseMap<std::pair<unsigned, unsigned>, unsigned> MacroScopeUnions;
    unsigned MacroEpoch = 0;
    unsigned CurrentFullMacroScopeEpoch = ~0u;
    unsigned CurrentFullMacroScope = 0;
    unsigned internMacroScope(TUSnapshot::MacroScope Scope);
    llvm::DenseSet<std::pair<const Decl *, DeclarationName>> ADLClassLookups;
    llvm::DenseSet<const FunctionDecl *> FunctionLookups;
    llvm::DenseSet<const FunctionDecl *> LocalFunctionBindings;
    llvm::DenseMap<uint64_t, serialization::FunctionLookup>
        NamedFunctionLookups;
    llvm::DenseSet<const FunctionDecl *> ObservedFunctionLookups;
    // Group expanded lookups by name so an unrelated declaration does
    // not discard them. Imports and using-directives invalidate all names.
    // The persisted recipes remain cumulative.
    llvm::DenseMap<DeclarationName, llvm::SmallPtrSet<const DeclContext *, 2>>
        ExpandedFunctionLookups, ExpandedQualifiedFunctionLookups;
    unsigned NumLookupScopeVisits = 0;
    bool DeclDependenciesFinalized = false;
    bool LookupInputsRecorded = false;
    void addPendingDeclCandidate(const Decl *D,
                                 TUSnapshot::DeclDepSource Source,
                                 bool UsesDefaultInitializer);

  public:
    // A requires-expression's rebuilt body can belong to its use site.
    // Ordinary lookup still uses the lexical scope of the pattern.
    struct RequirementScope {
      const DeclContext *Body = nullptr;
      const DeclContext *Pattern = nullptr;
      const DeclContext *lookupContext(const DeclContext *Current) const {
        return Current == Body ? Pattern : Current;
      }
    };
    RequirementScope ActiveRequirement;

    void invalidateFunctionLookups() {
      ExpandedFunctionLookups.clear();
      ExpandedQualifiedFunctionLookups.clear();
    }
    void invalidateFunctionLookups(DeclarationName Name) {
      ExpandedFunctionLookups.erase(Name);
      ExpandedQualifiedFunctionLookups.erase(Name);
    }
    void printStats(llvm::raw_ostream &OS) const;
    const NamedDecl *resolveDependencyTarget(const NamedDecl *D);
    unsigned getMacroScope(const llvm::StringSet<> &Excluded,
                           unsigned LocalOverridePrefix = 0);
    unsigned getFullMacroScope();
    void recordLocalMacroDirective(const IdentifierInfo *II) {
      if (II)
        LocalMacroOverrideCount[II] = Snapshot.MacroModules.size();
    }
    unsigned getLocalMacroOverrideCount(const IdentifierInfo *II) const {
      return II ? LocalMacroOverrideCount.lookup(II) : 0;
    }
    bool beginMacroObservation(const IdentifierInfo *II,
                               MacroDependencyKind Kind, const MacroInfo *MI,
                               const void *LocalDirective);
    void recordMacroAbsence(const IdentifierInfo *II, MacroDependencyKind Kind,
                            unsigned Scope);

    TUSnapshotCollector(StringRef TUPath);

    TUSnapshot &getSnapshot() { return Snapshot; }
    const TUSnapshot &getSnapshot() const { return Snapshot; }

    void recordImportedModule(Module *M, bool IsDirect = true);
    void recordImportedModuleUnitByName(
        StringRef ModuleUnitName,
        std::optional<bool> ExportsMacros = std::nullopt);
    void recordDirectImportUnitByName(StringRef ModuleUnitName);
    bool hasMacroModules() const { return !Snapshot.MacroModules.empty(); }
    void recordDeductionGuideLookup(const TemplateDecl *TD) {
      if (TD && !DeclDependenciesFinalized)
        DeductionGuideLookups.insert(TD);
    }
    void recordReferencedDecl(
        const Decl *D,
        TUSnapshot::DeclDepSource Source = TUSnapshot::DeclDepSource::AST,
        bool UsesDefaultInitializer = false) {
      addPendingDeclCandidate(D, Source, UsesDefaultInitializer);
    }
    void recordTypeCategory(const TagDecl *D) {
      TypeCategoryObservations.insert(D);
    }
    // Completeness needed solely to look up a member does not observe layout.
    bool CompletingMemberLookup = false;
    void recordClassObservation(const RecordDecl *D, unsigned Kind) {
      ClassObservations.insert({D, Kind});
    }
    void recordMemberLookup(const CXXRecordDecl *D, DeclarationName Name,
                            unsigned Kind);
    void finalizeDeclDependencies(ASTReader &Reader);
    bool hasRecordedLookupInputs() const { return LookupInputsRecorded; }
    void markLookupInputsRecorded() { LookupInputsRecorded = true; }
    void recordFunctionLookup(const FunctionDecl *D, const DeclContext *Scope);
    void recordADLLookup(DeclarationName Name, const DeclContext *Scope);
    void recordADLClassLookup(DeclarationName Name, const Decl *Record) {
      ADLClassLookups.insert({Record, Name});
    }
    void recordCallLookup(CallExpr *Call, const DeclContext *Context);
    void recordFailedCallLookup(Expr *Callee, const DeclContext *Context);
    void recordNamedFunctionLookup(DeclarationName Name, const DeclContext *Scope,
                                   bool ADL, bool Qualified);
    void recordNamedFunctionLookup(const FunctionDecl *D,
                                   const DeclContext *Scope, bool ADL = false,
                                   bool Qualified = false);
    void recordMacroDependency(
        const IdentifierInfo *II, uint64_t Impact, StringRef ModuleUnit,
        MacroDependencyKind Kind = MacroDependencyKind::Expansion) {
      if (!II)
        return;
      auto It = MacroDependencyModules
                    .try_emplace(ModuleUnit, MacroDependencyModules.size())
                    .first;
      if (SeenMacroDeps
              .insert({II, It->second, static_cast<uint8_t>(Kind)})
              .second)
        Snapshot.addMacroDep(II->getName(), Impact, ModuleUnit, Kind);
    }

    void writeSnapshot(llvm::raw_ostream &OS, StringRef SnapshotPath = {},
                       bool JSON = false) {
      Snapshot.sortAndDedup();
      if (JSON)
        Snapshot.writeJSON(OS, true, SnapshotPath);
      else
        Snapshot.writeBitstream(OS, SnapshotPath);
    }
};

std::unique_ptr<ASTConsumer>
createTUSnapshotASTConsumer(TUSnapshotCollector &Collector);

} // namespace clang

#endif // LLVM_CLANG_FRONTEND_TUSNAPSHOT_H
