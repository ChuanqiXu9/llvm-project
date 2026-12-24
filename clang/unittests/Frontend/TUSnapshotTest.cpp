//===- unittests/Frontend/TUSnapshotTest.cpp - TU snapshot tests
//-------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "clang/Frontend/TUSnapshot.h"
#include "clang/Basic/FileManager.h"
#include "clang/Basic/LangOptions.h"
#include "clang/Serialization/DeclImpact.h"
#include "llvm/ADT/STLExtras.h"
#include "llvm/ADT/StringExtras.h"
#include "llvm/Support/BLAKE3.h"
#include "llvm/Support/Endian.h"
#include "llvm/Support/EndianStream.h"
#include "llvm/Support/VirtualFileSystem.h"
#include "gtest/gtest.h"

using namespace clang;

namespace {
using Source = TUSnapshot::DeclDepSource;

std::string toJSON(const TUSnapshot &Snapshot) {
  std::string Result;
  llvm::raw_string_ostream OS(Result);
  Snapshot.writeJSON(OS);
  return Result;
}

std::string toBitstream(const TUSnapshot &Snapshot, StringRef Path = {}) {
  std::string Result;
  llvm::raw_string_ostream OS(Result);
  Snapshot.writeBitstream(OS, Path);
  return Result;
}

TUSnapshot binaryFixture() {
  TUSnapshot S;
  S.TUPath = "/tmp/snapshot/use.cpp";
  S.SerializedASTs.push_back(
      {"/tmp/snapshot/out.pcm", std::string(64, 'A'), 80, 128});
  S.addModuleUnit("A");
  S.addModuleUnit("B");
  S.Modules.back().NoExportedMacros = true;
  S.addDeclDep(42, UINT64_MAX - 1, "var", "A", "a variable", Source::CodeGen);
  serialization::FunctionLookup L;
  L.Name = "pick";
  L.Scope = {"N", "Inner"};
  L.Qualified = L.DirectOnly = true;
  S.addDeclDep(L.identity(), 52, "overload_name", "", "N::Inner::pick");
  S.DeclDeps.back().Lookup = L;
  L = {};
  L.Name = "friend_fn";
  L.ADL = true;
  L.RecordModule = "A";
  L.RecordIdentity = 125;
  S.addDeclDep(L.identity(), 55, "overload_name", "", "friend_fn");
  S.DeclDeps.back().Lookup = L;
  L = {};
  L.Name = "c_function";
  L.BindingModule = "B";
  L.BindingIdentity = 126;
  S.addDeclDep(L.identity(), 56, "overload_name", "", "c_function");
  S.DeclDeps.back().Lookup = L;
  serialization::MemberLookup M;
  M.RecordModule = "A";
  M.RecordIdentity = 125;
  M.Name = "member";
  M.LookupKind = 3;
  S.addDeclDep(M.identity(), 53, "member_lookup", "A", "member");
  S.DeclDeps.back().MemberLookup = M;
  SmallVector<uint64_t, 4> Impacts{123, 456};
  S.addDeclDep(43, serialization::combineTemplateSelectionImpacts(Impacts),
               "template_selection", "");
  for (auto Kind :
       {MacroDependencyKind::Expansion, MacroDependencyKind::Definition,
        MacroDependencyKind::Numeric})
    S.addMacroDep("VALUE", 999, "A", Kind);
  S.MacroModules = {"B", "A"};
  S.MacroScopes.push_back({2, {0}});
  S.MacroAbsences.push_back({"ABSENT", 0, MacroDependencyKind::Numeric});
  S.sortAndDedup();
  TUSnapshot::LookupInputProof P;
  P.Version = 3;
  P.Signatures = std::string(64, 'B');
  P.Modules.push_back({std::string(64, 'C'), {1}, {1}});
  P.Modules.push_back({std::string(64, 'D'), {}, {}});
  P.Scopes.push_back({0, 1});
  for (unsigned I = 0; I < S.DeclDeps.size(); ++I) {
    const auto &D = S.DeclDeps[I];
    if (D.Kind == "template_selection")
      P.Selections.push_back({I, {{0, 123}, {1, 456}}});
    if (D.Lookup)
      P.Observations.push_back({I, D.Lookup->Name, 0, {}});
  }
  S.LookupInputs = std::move(P);
  S.LookupInputs->Contents = S.binaryLookupInputBinding();
  return S;
}

TEST(TUSnapshot, BitstreamRoundTripAndProofBinding) {
  TUSnapshot S = binaryFixture();
  auto Bytes = toBitstream(S, "/tmp/snapshot/opaque.json");
  ASSERT_TRUE(StringRef(Bytes).starts_with("CTUS"));
  EXPECT_LT(Bytes.size(), toJSON(S).size());
  EXPECT_EQ(Bytes, toBitstream(S, "/tmp/snapshot/opaque.json"));
  auto Loaded = TUSnapshot::readBitstream(Bytes, "/tmp/snapshot/opaque.json");
  ASSERT_TRUE(bool(Loaded)) << llvm::toString(Loaded.takeError());
  EXPECT_EQ(toJSON(S), toJSON(*Loaded));
  EXPECT_EQ(S.LookupInputs->Contents, Loaded->binaryLookupInputBinding());
  Loaded->DeclDeps.front().Impact ^= 1;
  EXPECT_NE(S.LookupInputs->Contents, Loaded->binaryLookupInputBinding());
}

TEST(TUSnapshot, BitstreamRejectsTruncationCorruptionAndTrailingData) {
  auto Bytes = toBitstream(binaryFixture());
  auto Reject = [](StringRef B) {
    auto Loaded = TUSnapshot::readBitstream(B, "/tmp/snapshot/data");
    EXPECT_FALSE(bool(Loaded));
    if (!Loaded)
      llvm::consumeError(Loaded.takeError());
  };
  for (unsigned N = 0; N < Bytes.size(); ++N)
    Reject(StringRef(Bytes).take_front(N));
  Reject(Bytes + std::string(4, '\0'));
  auto Bad = Bytes;
  auto Pos = Bad.find("pick");
  ASSERT_NE(Pos, std::string::npos);
  Bad[Pos] ^= 1;
  Reject(Bad);
}

TEST(TUSnapshot, BitstreamChecksSemanticFieldsWithValidChecksum) {
  auto Reject = [](const TUSnapshot &S) {
    auto Loaded =
        TUSnapshot::readBitstream(toBitstream(S), "/tmp/snapshot/data");
    EXPECT_FALSE(bool(Loaded));
    if (!Loaded)
      llvm::consumeError(Loaded.takeError());
  };
  auto S = binaryFixture();
  S.MacroAbsences.front().Scope = 999;
  Reject(S);
  S = binaryFixture();
  S.MacroScopes.front().Excluded.push_back(999);
  Reject(S);
  S = binaryFixture();
  for (auto &D : S.DeclDeps)
    if (D.Lookup) {
      D.Identity ^= 1; // Lookup identity no longer matches recipe.
      break;
    }
  Reject(S);
  S = binaryFixture();
  S.Modules.back().ModuleUnitName = "A";
  Reject(S);
  S = binaryFixture();
  S.SerializedASTs.front().Size = 0;
  Reject(S);
  S = binaryFixture();
  S.LookupInputs->Scopes.front().push_back(999);
  auto Loaded = TUSnapshot::readBitstream(toBitstream(S), "/tmp/snapshot/data");
  ASSERT_TRUE(bool(Loaded)) << llvm::toString(Loaded.takeError());
  EXPECT_FALSE(Loaded->LookupInputs); // Unusable optional proof is not trusted.
}

TEST(TUSnapshot, SerializedReferenceBoundsAndSchema) {
  llvm::SmallVector<char, 0> Blob;
  llvm::raw_svector_ostream OS(Blob);
  llvm::support::endian::Writer LE(OS, llvm::endianness::little);
  LE.write<uint32_t>(1); // Schema.
  LE.write<uint32_t>(1); // Groups.
  LE.write<uint32_t>(1); // Module name length.
  OS << "M";
  LE.write<uint64_t>(1); // References.
  LE.write<uint64_t>(42);
  while (Blob.size() % 4)
    OS << '\0';

  auto Check = [&](StringRef Bytes, bool Valid) {
    auto FS = llvm::makeIntrusiveRefCnt<llvm::vfs::InMemoryFileSystem>();
    FS->addFile("/output.pcm", 0, llvm::MemoryBuffer::getMemBufferCopy(Bytes));
    FileManager Files(FileSystemOptions{}, FS);
    llvm::BLAKE3 Hash;
    Hash.update(Bytes);
    TUSnapshot Snapshot;
    Snapshot.SerializedASTs.push_back(
        {"/output.pcm", llvm::toHex(Hash.final()), 0, Bytes.size()});
    auto Result = Snapshot.visitSerializedDeclReferences(
        Files, [&](StringRef Provider, StringRef Hashes) {
          EXPECT_EQ(Provider, "M");
          EXPECT_EQ(Hashes.size(), 8u);
          EXPECT_EQ(llvm::support::endian::read64le(Hashes.data()), 42u);
          return true;
        });
    if (Valid) {
      ASSERT_TRUE(bool(Result));
      EXPECT_TRUE(*Result);
    } else {
      ASSERT_FALSE(bool(Result));
      llvm::consumeError(Result.takeError());
    }
  };
  StringRef Good(Blob.data(), Blob.size());
  Check(Good, true);
  // Every truncated field is rejected, even with a matching content digest.
  for (unsigned Size : {0, 4, 8, 12, 13, 20, 21, 28})
    Check(Good.take_front(Size), false);
  for (unsigned Offset : {0, 4, 8, 13, 31}) {
    auto Bad = Blob;
    Bad[Offset] = char(255); // Schema, group/name/hash counts, or padding.
    Check(StringRef(Bad.data(), Bad.size()), false);
  }
}

TEST(TUSnapshot, CanonicalDependenciesDoNotNeedCopying) {
  TUSnapshot Snapshot;
  Snapshot.addModuleUnit("A");
  Snapshot.addModuleUnit("B");
  for (unsigned I = 1; I <= 80; ++I)
    Snapshot.addDeclDep(I, I + 100, "var", "A", "value", Source::Sema);
  Snapshot.addMacroDep("FOO", 1, "A");
  Snapshot.addMacroDep("BAR", 2, "B");

  std::string Expected = toJSON(Snapshot);
  const auto *Storage = Snapshot.DeclDeps.data();
  Snapshot.sortAndDedup();
  EXPECT_EQ(Expected, toJSON(Snapshot));
  EXPECT_EQ(Storage, Snapshot.DeclDeps.data());
}

TEST(TUSnapshot, MergingDoesNotApplyCollectorFiltering) {
  TUSnapshot Input;
  Input.addModuleUnit("B");
  Input.addModuleUnit("A");
  Input.addModuleUnit("A");
  Input.addDeclDep(4, 40, "var", "A", "strong", Source::CodeGen);
  Input.addDeclDep(4, 30, "var", "A", "weaker", Source::Sema);
  Input.addDeclDep(1, 10, "record", "A", "Persisted");
  Input.addDeclDep(2, 20, "record", "A", "Weak", Source::AST);
  Input.addDeclDep(3, serialization::DeclImpactCycleSentinel, "record", "A",
                   "Cycle", Source::AST);
  Input.addDeclDep(5, 50, "function", "A", "merged", Source::AST);
  Input.addDeclDep(5, 50, "function", "A", "merged", Source::AST);
  Input.addDeclDep(6, serialization::DeclImpactCycleSentinel, "record", "A",
                   "TypeOnly", Source::AST);
  Input.addDeclDep(7, serialization::DeclImpactCycleSentinel, "record", "A",
                   "Covered", Source::AST);
  Input.addDeclDep(8, 80, "function", "A", "Covered::member()", Source::Sema);
  Input.addDeclDep(9, 90, "record", "A", "StrongRecord", Source::Sema);
  Input.addMacroDep("Z", 2, "B");
  Input.addMacroDep("A", 1, "A");
  Input.addMacroDep("A", 1, "A");

  for (bool Presorted : {false, true}) {
    SCOPED_TRACE(Presorted);
    TUSnapshot Snapshot = Input;
    if (Presorted) {
      llvm::sort(Snapshot.Modules);
      llvm::sort(Snapshot.DeclDeps);
      llvm::sort(Snapshot.MacroDeps);
    }
    Snapshot.sortAndDedup();
    ASSERT_EQ(2u, Snapshot.Modules.size());
    EXPECT_EQ("A", Snapshot.Modules[0].ModuleUnitName);
    EXPECT_EQ("B", Snapshot.Modules[1].ModuleUnitName);
    // Cycle diagnostics must survive even for type-only or covered AST uses.
    ASSERT_EQ(9u, Snapshot.DeclDeps.size());
    const uint64_t Identities[] = {1, 2, 3, 4, 5, 6, 7, 8, 9};
    for (unsigned I = 0; I != 9; ++I)
      EXPECT_EQ(Identities[I], Snapshot.DeclDeps[I].Identity);
    EXPECT_EQ(Source::Sema, Snapshot.DeclDeps[0].Source);
    EXPECT_EQ(serialization::DeclImpactCycleSentinel,
              Snapshot.DeclDeps[2].Impact);
    EXPECT_EQ(Source::CodeGen, Snapshot.DeclDeps[3].Source);
    EXPECT_EQ(40u, Snapshot.DeclDeps[3].Impact);
    EXPECT_EQ("strong", Snapshot.DeclDeps[3].DisplayName);
    ASSERT_EQ(2u, Snapshot.MacroDeps.size());
    EXPECT_EQ("A", Snapshot.MacroDeps[0].Identity);
    EXPECT_EQ("Z", Snapshot.MacroDeps[1].Identity);

    std::string Expected = toJSON(Snapshot);
    Snapshot.sortAndDedup();
    EXPECT_EQ(Expected, toJSON(Snapshot));
  }
}

TEST(TUSnapshot, LookupAndSelectedDeclarationRemainSeparate) {
  TUSnapshot Snapshot;
  Snapshot.addDeclDep(42, 100, "function", "A", "f", Source::CodeGen);
  Snapshot.addDeclDep(42, 200, "overload_set", "A", "f", Source::Sema);
  Snapshot.addDeclDep(42, 200, "overload_set", "A", "f", Source::Sema);
  Snapshot.sortAndDedup();
  ASSERT_EQ(2u, Snapshot.DeclDeps.size());
  EXPECT_EQ("function", Snapshot.DeclDeps[0].Kind);
  EXPECT_EQ(100u, Snapshot.DeclDeps[0].Impact);
  EXPECT_EQ("overload_set", Snapshot.DeclDeps[1].Kind);
  EXPECT_EQ(200u, Snapshot.DeclDeps[1].Impact);
  Snapshot.sortAndDedup();
  EXPECT_EQ(2u, Snapshot.DeclDeps.size());
}

TEST(TUSnapshot, DiscardsUnreferencedMacroScopes) {
  TUSnapshot Snapshot;
  Snapshot.MacroModules = {"A", "B", "C"};
  Snapshot.MacroScopes = {{0, {}}, {1, {}}, {2, {}}, {3, {}}};
  Snapshot.MacroAbsences = {{"X", 3, MacroDependencyKind::Expansion},
                            {"Y", 1, MacroDependencyKind::Definition},
                            {"Z", 3, MacroDependencyKind::Numeric}};
  Snapshot.sortAndDedup();
  ASSERT_EQ(2u, Snapshot.MacroScopes.size());
  EXPECT_EQ(1u, Snapshot.MacroScopes[0].ModuleCount);
  EXPECT_TRUE(Snapshot.MacroScopes[0].contains(0));
  EXPECT_FALSE(Snapshot.MacroScopes[0].contains(1));
  EXPECT_EQ(3u, Snapshot.MacroScopes[1].ModuleCount);
  EXPECT_TRUE(Snapshot.MacroScopes[1].contains(2));
  EXPECT_EQ(1u, Snapshot.MacroAbsences[0].Scope);
  EXPECT_EQ(0u, Snapshot.MacroAbsences[1].Scope);
  EXPECT_EQ(1u, Snapshot.MacroAbsences[2].Scope);
  std::string Expected = toJSON(Snapshot);
  Snapshot.sortAndDedup();
  EXPECT_EQ(Expected, toJSON(Snapshot));
  Snapshot.MacroAbsences.clear();
  Snapshot.sortAndDedup();
  EXPECT_TRUE(Snapshot.MacroScopes.empty());
}

TEST(TUSnapshot, MacroReadBeforeProviderRegistration) {
  TUSnapshotCollector Collector("test.cpp");
  LangOptions Lang;
  IdentifierTable Identifiers(Lang);
  auto *Name = &Identifiers.get("VALUE");
  Collector.recordImportedModuleUnitByName("A", /*ExportsMacros=*/true);
  Collector.recordMacroDependency(Name, 1, "B");
  Collector.recordMacroDependency(Name, 2, "C");
  llvm::StringSet<> Excluded;
  Excluded.insert("B");
  Collector.recordMacroAbsence(Name, MacroDependencyKind::Definition,
                               Collector.getMacroScope(Excluded));
  Collector.recordImportedModuleUnitByName("C", /*ExportsMacros=*/true);
  Collector.recordImportedModuleUnitByName("B", /*ExportsMacros=*/true);
  Collector.recordMacroDependency(Name, 1, "B");
  auto &Snapshot = Collector.getSnapshot();
  ASSERT_EQ(2u, Snapshot.MacroDeps.size());
  ASSERT_EQ(3u, Snapshot.MacroModules.size());
  EXPECT_EQ("C", Snapshot.MacroModules[1]);
  EXPECT_EQ("B", Snapshot.MacroModules[2]);
  Snapshot.sortAndDedup();
  ASSERT_EQ(1u, Snapshot.MacroScopes.size());
  EXPECT_EQ(1u, Snapshot.MacroScopes[0].ModuleCount);
  EXPECT_TRUE(Snapshot.MacroScopes[0].Excluded.empty());
  auto Loaded = TUSnapshot::readBitstream(toBitstream(Snapshot), "", nullptr);
  ASSERT_TRUE(bool(Loaded));
}

TEST(TUSnapshot, MacroScopeUnionAcrossKindsPreservesObservationTime) {
  TUSnapshotCollector Collector("test.cpp");
  LangOptions Lang;
  IdentifierTable Identifiers(Lang);
  auto *Name = &Identifiers.get("VALUE");
  Collector.recordImportedModuleUnitByName("A", /*ExportsMacros=*/true);
  Collector.recordImportedModuleUnitByName("B", /*ExportsMacros=*/true);
  llvm::StringSet<> Excluded;
  Excluded.insert("B");
  Collector.recordMacroAbsence(Name, MacroDependencyKind::Expansion,
                               Collector.getMacroScope(Excluded));
  Collector.recordImportedModuleUnitByName("C", /*ExportsMacros=*/true);
  Excluded.clear();
  Excluded.insert("A");
  Collector.recordMacroAbsence(Name, MacroDependencyKind::Definition,
                               Collector.getMacroScope(Excluded));
  Collector.recordMacroAbsence(Name, MacroDependencyKind::Numeric,
                               Collector.getMacroScope(Excluded));
  Collector.recordImportedModuleUnitByName("D", /*ExportsMacros=*/true);
  auto &Snapshot = Collector.getSnapshot();
  Snapshot.sortAndDedup();
  ASSERT_EQ(1u, Snapshot.MacroAbsences.size());
  const auto &Scope = Snapshot.MacroScopes[Snapshot.MacroAbsences[0].Scope];
  EXPECT_TRUE(Scope.contains(0));
  EXPECT_TRUE(Scope.contains(1));
  EXPECT_TRUE(Scope.contains(2));
  EXPECT_FALSE(Scope.contains(3));
}

TEST(TUSnapshot, DuplicateKeysRetainOriginalSortTieOrdering) {
  TUSnapshot Snapshot;
  // Duplicate keys are sorted, but are not eligible for the canonical fast
  // path: distinct payloads must retain the original normalization behavior.
  for (unsigned I = 0; I != 90; ++I) {
    Snapshot.addDeclDep(1, I, "var", "A");
    Snapshot.addMacroDep("FOO", I, "A");
  }
  auto ExpectedDecls = Snapshot.DeclDeps;
  auto ExpectedMacros = Snapshot.MacroDeps;
  llvm::sort(ExpectedDecls);
  llvm::sort(ExpectedMacros);
  Snapshot.sortAndDedup();
  ASSERT_EQ(1u, Snapshot.DeclDeps.size());
  ASSERT_EQ(1u, Snapshot.MacroDeps.size());
  EXPECT_EQ(ExpectedDecls.front().Impact, Snapshot.DeclDeps.front().Impact);
  EXPECT_EQ(ExpectedMacros.front().Impact, Snapshot.MacroDeps.front().Impact);
}
} // namespace
