//===- DeclImpact.h - Shared DeclImpact helpers -----------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_CLANG_SERIALIZATION_DECLIMPACT_H
#define LLVM_CLANG_SERIALIZATION_DECLIMPACT_H

#include "clang/AST/DeclarationName.h"
#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/FoldingSet.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/ADT/StringMap.h"
#include "llvm/ADT/StringRef.h"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace clang {
class DeclContext;
class ASTReader;
class ASTWriter;
class FunctionDecl;
class TagDecl;
class CXXRecordDecl;
class RecordDecl;
class Decl;
class RedeclarableTemplateDecl;
}

namespace clang::serialization {

class ModuleFile;

// Template selection observes the union of all providers, including a BMI
// that previously contributed no specialization. Explicit specializations
// are keyed by arguments so an unrelated specialization does not invalidate
// the consumer. Partial candidates and primary constraints use a separate key.
inline uint64_t
getTemplateSelectionIdentity(uint64_t TemplateIdentity,
                             std::optional<uint64_t> Arguments = std::nullopt) {
  llvm::FoldingSetNodeID ID;
  ID.AddString("clang.module-rebuild.template-selection");
  ID.AddInteger(TemplateIdentity);
  ID.AddBoolean(Arguments.has_value());
  if (Arguments)
    ID.AddInteger(*Arguments);
  return ID.computeStableHash64();
}
inline uint64_t getTemplateSelectionSchemaIdentity() {
  llvm::FoldingSetNodeID ID;
  ID.AddString("clang.module-rebuild.template-selection.schema.v4");
  return ID.computeStableHash64();
}
const RedeclarableTemplateDecl *getSpecializationTemplate(const Decl *D);
uint64_t getSpecializationArgumentHash(ASTReader &Reader, const Decl *D);
uint64_t getSpecializationArgumentHash(ASTWriter &Writer, const Decl *D);
uint64_t getSemanticTypeHash(ASTReader &Reader, const Decl *D, QualType T);
uint64_t getSemanticTypeHash(ASTWriter &Writer, const Decl *D, QualType T);

// A property query on an incomplete class observes the absence of a
// definition in the entire import closure. Use the same multi-provider
// selection index as for explicit specializations. The semantic type key is
// independent of which partition supplied the forward declaration.
inline uint64_t getRecordDefinitionIdentity(uint64_t TypeHash) {
  llvm::FoldingSetNodeID ID;
  ID.AddString("clang.module-rebuild.record-definition");
  ID.AddInteger(TypeHash);
  return ID.computeStableHash64();
}
inline uint64_t getRecordDefinitionSchemaIdentity() {
  llvm::FoldingSetNodeID ID;
  ID.AddString("clang.module-rebuild.record-definition.schema.v1");
  return ID.computeStableHash64();
}
uint64_t
combineTemplateSelectionImpacts(llvm::SmallVectorImpl<uint64_t> &Impacts);
uint64_t computeTemplateSelectionImpact(ASTReader &Reader, uint64_t Identity);

// The schema is a property of the loaded providers, shared by all observed
// template selections. Recheck it only when the module closure grows.
class TemplateSelectionImpactCache {
  ASTReader &Reader;
  unsigned CheckedModules = 0;
  bool HasSchema = true;
  llvm::DenseMap<uint64_t, uint64_t> Cache;

public:
  explicit TemplateSelectionImpactCache(ASTReader &Reader) : Reader(Reader) {}
  uint64_t compute(uint64_t Identity);
};

// Conservative lookup influence index. Unknown/opaque providers remain in
// every observation's scope; transparent providers can only add bindings for
// names they serialize. This proves irrelevance, rather than performing C++
// lookup. Structural and indirect effects deliberately retain AST replay.
inline uint64_t getLookupInfluenceIdentity(StringRef Name = {}) {
  llvm::FoldingSetNodeID ID;
  ID.AddString("clang.module-rebuild.lookup-influence.v1");
  ID.AddString(Name);
  return ID.computeStableHash64();
}
inline uint64_t getLookupInfluenceOperatorIdentity(unsigned Operator) {
  llvm::FoldingSetNodeID ID;
  ID.AddString("clang.module-rebuild.lookup-influence.op.v1");
  ID.AddInteger(Operator);
  return ID.computeStableHash64();
}
inline uint64_t getLookupInfluenceLiteralOperatorIdentity(StringRef Suffix) {
  llvm::FoldingSetNodeID ID;
  ID.AddString("clang.module-rebuild.lookup-influence.litop.v1");
  ID.AddString(Suffix);
  return ID.computeStableHash64();
}
inline constexpr uint64_t LookupInfluenceTransparent = 1;
inline constexpr uint64_t LookupInfluenceOpaque = 2;

// A structured lookup recipe. Namespace components are looked up individually;
// no qualified-name string is parsed. ADL uses separate namespace and
// associated-class recipes, and never follows using-directives.
struct FunctionLookup {
  std::string Name;
  unsigned Operator = 0;
  bool LiteralOperator = false;
  bool DeductionGuide = false;
  std::vector<std::string> Scope;
  bool ADL = false;
  bool Qualified = false;
  bool DirectOnly = false;
  // An ordinary lookup found consumer-local declarations. Using-directives
  // whose common ancestor lies outside this scope cannot add candidates.
  bool LocalHiding = false;
  // Hidden friends are looked up only in an associated class, identified by
  // its physical BMI owner and stored declaration identity. For DeductionGuide,
  // this identifies the deduced TemplateDecl instead.
  std::string RecordModule;
  uint64_t RecordIdentity = 0;
  // A fixed consumer-local C-linkage binding names one imported function,
  // independently of lookup in either declaration's namespace.
  std::string BindingModule;
  uint64_t BindingIdentity = 0;
  uint64_t identity() const;
};
std::optional<FunctionLookup> describeFunctionLookup(DeclarationName Name,
                                                     const DeclContext *Scope,
                                                     bool ADL = false,
                                                     bool Qualified = false);

// Hash the semantic inputs to a member lookup, including an empty result.
// Access checks use the unchanged consumer context; friendship, base paths,
// using declarations and candidate interfaces are inputs to this summary.
struct MemberLookup {
  std::string RecordModule;
  uint64_t RecordIdentity = 0;
  std::string Name;
  unsigned Operator = 0;
  unsigned LookupKind = 0;
  uint64_t identity() const;
};

class MemberLookupImpactCache {
  ASTReader &Reader;
  llvm::StringMap<ModuleFile *> ModuleFiles;
  llvm::DenseMap<uint64_t, uint64_t> Impacts;

public:
  explicit MemberLookupImpactCache(ASTReader &Reader) : Reader(Reader) {}
  uint64_t compute(const MemberLookup &Lookup);
};

// Separate domains keep old record protection out of the layout protocol.
inline uint64_t getClassObservationIdentity(uint64_t Identity,
                                            llvm::StringRef Kind) {
  llvm::FoldingSetNodeID ID;
  ID.AddString("clang.module-rebuild.class-observation");
  ID.AddString(Kind);
  ID.AddInteger(Identity);
  return ID.computeStableHash64();
}

// One cache per stable consumer AST, created after all imports are loaded.
class OverloadImpactCache {
  ASTReader &Reader;
  llvm::StringMap<ModuleFile *> ModuleFiles;
  llvm::DenseMap<const FunctionDecl *, std::optional<uint64_t>> Candidates;
  llvm::DenseMap<std::pair<const DeclContext *, DeclarationName>, uint64_t>
      OrdinaryLookups, QualifiedLookups, DirectLookups, LocalHidingLookups,
      ADLLookups;
  llvm::StringMap<bool> VisibleModules;
  bool FilterVisibleModules = false;
  bool isDeclInVisibleModule(const Decl *D) const;
  std::optional<uint64_t> candidate(const FunctionDecl *FD);
  uint64_t compute(const DeclContext *DC, DeclarationName Name, bool ADL,
                   bool Qualified, bool DirectOnly = false,
                   bool LocalHiding = false);

public:
  explicit OverloadImpactCache(ASTReader &Reader) : Reader(Reader) {}
  void setVisibleModules(llvm::ArrayRef<std::string> DirectImports);
  uint64_t compute(const FunctionDecl *Anchor);
  uint64_t compute(const FunctionLookup &Lookup);
};

inline constexpr uint64_t DeclImpactCycleSentinel = ~uint64_t{0};

inline constexpr bool isDeclImpactCycleSentinel(uint64_t Impact) {
  return Impact == DeclImpactCycleSentinel;
}

// Stable scope spelling for candidate signature hashing.
std::string getFunctionLookupScope(const DeclContext *DC);

// Header/BMI merging may leave the definition and canonical declaration local.
// Prefer an imported definition, otherwise an imported redeclaration.
const RecordDecl *getImportedRecordDecl(const RecordDecl *D);

// Includes member class templates whose templated record is not itself a
// specialization. Preserve selected partial and explicit specializations.
const CXXRecordDecl *getClassImpactInstantiationPattern(const CXXRecordDecl *D);

// Find the imported declaration that contributes a binding in Scope. A local
// C-linkage redeclaration can share an entity with a different namespace.
const FunctionDecl *getImportedFunctionLookupDecl(const FunctionDecl *D,
                                                 const DeclContext *Scope);

// Category observations need neither the complete record nor its layout.
uint64_t getTypeCategoryImpact(const TagDecl *D);
inline uint64_t getTypeCategoryIdentity(uint64_t DeclIdentity) {
  llvm::FoldingSetNodeID ID;
  ID.AddString("clang.module-rebuild.type-category");
  ID.AddInteger(DeclIdentity);
  return ID.computeStableHash64();
}

inline uint64_t getDefaultArgumentIdentity(uint64_t FunctionIdentity,
                                           unsigned ParameterIndex) {
  llvm::FoldingSetNodeID ID;
  ID.AddString("clang.module-rebuild.default-argument");
  ID.AddInteger(FunctionIdentity);
  ID.AddInteger(ParameterIndex);
  return ID.computeStableHash64();
}

} // namespace clang::serialization

#endif // LLVM_CLANG_SERIALIZATION_DECLIMPACT_H
