//===- TUSnapshotBitstream.cpp - Binary TU snapshots
//------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "clang/Frontend/TUSnapshot.h"
#include "clang/Basic/FileManager.h"
#include "llvm/ADT/StringExtras.h"
#include "llvm/ADT/StringSwitch.h"
#include "llvm/Bitstream/BitstreamReader.h"
#include "llvm/Bitstream/BitstreamWriter.h"
#include "llvm/Support/BLAKE3.h"
#include "llvm/Support/Endian.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/IOSandbox.h"
#include "llvm/Support/Path.h"
#include <array>

using namespace clang;

namespace {
// The bitstream envelope supplies framing and bounded blob reads. Inside the
// blobs, integers are fixed-width little endian: high-entropy hashes must not
// use variable-length integer encoding. No C++ object layout is persisted.
constexpr unsigned SnapshotBlock = llvm::bitc::FIRST_APPLICATION_BLOCKID;
constexpr unsigned EncodingVersion = 2;
enum Record { Version = 1, Strings, Core, Proof, Diagnostics, Checksum };
using Payloads = std::array<SmallVector<char, 0>, 4>;
constexpr llvm::StringLiteral Kinds[] = {"function",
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
                                         "concept"};

unsigned findKindIndex(StringRef Kind) {
  return llvm::StringSwitch<unsigned>(Kind)
      .Case("function", 0)
      .Case("var", 1)
      .Case("enum", 2)
      .Case("class_template", 3)
      .Case("record", 4)
      .Case("alias_template", 5)
      .Case("type_alias", 6)
      .Case("namespace_alias", 7)
      .Case("using", 8)
      .Case("default_argument", 9)
      .Case("member_initializer", 10)
      .Case("overload_set", 11)
      .Case("overload_name", 12)
      .Case("type_category", 13)
      .Case("class_layout", 14)
      .Case("class_property", 15)
      .Case("class_abi", 16)
      .Case("legacy_record", 17)
      .Case("member_lookup", 18)
      .Case("template_selection", 19)
      .Case("concept", 20)
      .Default(static_cast<unsigned>(std::size(Kinds)));
}

llvm::Error invalid() {
  return llvm::createStringError(llvm::inconvertibleErrorCode(),
                                 "invalid TU snapshot bitstream");
}

struct StringTable {
  llvm::StringMap<unsigned> IDs;
  SmallVector<StringRef, 0> Values;
  unsigned add(StringRef S) {
    auto [I, Inserted] = IDs.try_emplace(S, Values.size());
    if (Inserted)
      Values.push_back(I->first());
    return I->second;
  }
};

struct Encoder {
  SmallVectorImpl<char> &Bytes;
  StringTable &Strings;
  void u32(uint32_t V) {
    char B[4];
    llvm::support::endian::write32le(B, V);
    Bytes.append(B, B + 4);
  }
  void u64(uint64_t V) {
    char B[8];
    llvm::support::endian::write64le(B, V);
    Bytes.append(B, B + 8);
  }
  void text(StringRef S) { u32(Strings.add(S)); }
  void digest(StringRef Hex) {
    std::string Raw;
    bool Valid = llvm::tryGetFromHex(Hex, Raw) && Raw.size() == 32;
    assert(Valid && "snapshot digest must be a 256-bit hex string");
    (void)Valid;
    Bytes.append(Raw.begin(), Raw.end());
  }
  template <class Range> void ids(const Range &R) {
    u32(R.size());
    for (unsigned V : R)
      u32(V);
  }
  template <class Range> void texts(const Range &R) {
    u32(R.size());
    for (StringRef V : R)
      text(V);
  }
};

std::string storedPath(StringRef Path, StringRef SnapshotPath) {
  SmallString<256> P(Path);
  if (!SnapshotPath.empty()) {
    SmallString<256> Parent(SnapshotPath);
    auto BypassSandbox = llvm::sys::sandbox::scopedDisable();
    if (!llvm::sys::fs::make_absolute(Parent)) {
      llvm::sys::path::remove_filename(Parent);
      llvm::sys::path::remove_dots(Parent, true);
      llvm::sys::path::remove_dots(P, true);
      while (Parent.size() > 1 && llvm::sys::path::is_separator(Parent.back()))
        Parent.pop_back();
      StringRef Relative(P);
      if (Relative.consume_front(Parent) && !Relative.empty() &&
          llvm::sys::path::is_separator(Relative.front()))
        return Relative.drop_front().str();
    }
  }
  return P.str().str();
}

Payloads encode(const TUSnapshot &S, StringRef Path, bool ForBinding) {
  Payloads B;
  StringTable Table;
  Encoder E{B[1], Table};
  E.u32(S.Version);
  E.text(S.TUPath);
  E.u32(S.SerializedASTs.size());
  for (const auto &A : S.SerializedASTs) {
    // The snapshot and its PCM can move together after compilation. Bind
    // the validated contents and reference range independently of the path
    // used by visitSerializedDeclReferences to open the PCM.
    if (!ForBinding)
      E.text(storedPath(A.Path, Path));
    E.digest(A.Contents);
    E.u64(A.Offset);
    E.u64(A.Size);
  }
  E.u32(S.Modules.size());
  for (const auto &M : S.Modules) {
    E.text(M.ModuleUnitName);
    E.u32(M.NoExportedMacros);
  }
  E.texts(S.DirectImports);
  E.texts(S.VisibleTransitiveImports);
  E.u32(S.DeclDeps.size());
  for (const auto &D : S.DeclDeps) {
    E.u64(D.Identity);
    E.u64(D.Impact);
    E.u32(findKindIndex(D.Kind));
    E.text(D.ModuleUnit);
    E.u32(static_cast<unsigned>(D.Source));
    E.u32(D.Lookup.has_value());
    if (D.Lookup) {
      const auto &L = *D.Lookup;
      E.text(L.Name);
      E.u32(L.Operator);
      E.u32(L.LiteralOperator);
      E.u32(L.DeductionGuide);
      E.u32(L.ADL);
      E.u32(L.Qualified);
      E.u32(L.DirectOnly);
      E.u32(L.LocalHiding);
      E.u64(L.RecordIdentity);
      E.text(L.RecordModule);
      E.u64(L.BindingIdentity);
      E.text(L.BindingModule);
      E.texts(L.Scope);
    }
    E.u32(D.MemberLookup.has_value());
    if (D.MemberLookup) {
      const auto &L = *D.MemberLookup;
      E.u64(L.RecordIdentity);
      E.text(L.RecordModule);
      E.text(L.Name);
      E.u32(L.Operator);
      E.u32(L.LookupKind);
    }
  }
  E.u32(S.MacroDeps.size());
  for (const auto &M : S.MacroDeps) {
    E.text(M.Identity);
    E.u64(M.Impact);
    E.text(M.ModuleUnit);
    E.u32(static_cast<unsigned>(M.Kind));
  }
  // Match JSON normalization: unused historical absence scopes are omitted.
  E.u32(!S.MacroAbsences.empty());
  if (!S.MacroAbsences.empty()) {
    E.texts(S.MacroModules);
    E.u32(S.MacroScopes.size());
    for (const auto &Scope : S.MacroScopes) {
      E.u32(Scope.ModuleCount);
      E.ids(Scope.Excluded);
    }
    E.u32(S.MacroAbsences.size());
    for (const auto &A : S.MacroAbsences) {
      E.text(A.Identity);
      E.u32(A.Scope);
      E.u32(static_cast<unsigned>(A.Kind));
    }
  }
  Encoder P{B[2], Table};
  P.u32(S.LookupInputs.has_value());
  if (S.LookupInputs) {
    const auto &L = *S.LookupInputs;
    P.u32(L.Version);
    P.digest(L.Signatures);
    if (ForBinding)
      B[2].append(32, 0);
    else
      P.digest(L.Contents);
    if (L.Version >= 2) {
      P.u32(L.Modules.size());
      for (const auto &M : L.Modules) {
        P.digest(M.Contents);
        P.ids(M.Imports);
        P.ids(M.ExportedImports);
      }
      P.u32(L.Selections.size());
      for (const auto &Selection : L.Selections) {
        P.u32(Selection.Dependency);
        P.u32(Selection.Contributions.size());
        for (auto [Module, Impact] : Selection.Contributions) {
          P.u32(Module);
          P.u64(Impact);
        }
      }
      P.u32(L.Scopes.size());
      for (const auto &Scope : L.Scopes)
        P.ids(Scope);
      P.u32(L.Observations.size());
      for (const auto &O : L.Observations) {
        P.u32(O.Dependency);
        P.text(O.Name);
        P.u32(O.Scope);
        P.texts(O.Qualifiers);
      }
    }
  }
  Encoder D{B[3], Table};
  D.u32(S.DeclDeps.size());
  for (const auto &Dep : S.DeclDeps)
    D.text(Dep.DisplayName);
  Encoder T{B[0], Table};
  T.u32(Table.Values.size());
  for (StringRef V : Table.Values) {
    T.u32(V.size());
    B[0].append(V.begin(), V.end());
  }
  return B;
}

llvm::BLAKE3Result<> digest(ArrayRef<StringRef> Parts) {
  llvm::BLAKE3 H;
  H.update("clang.tu-snapshot.bitstream.v1");
  for (StringRef P : Parts) {
    uint8_t Length[8];
    llvm::support::endian::write64le(Length, P.size());
    H.update(ArrayRef(Length));
    H.update(P);
  }
  return H.final();
}

std::array<StringRef, 4> views(const Payloads &B) {
  return {
      StringRef(B[0].data(), B[0].size()), StringRef(B[1].data(), B[1].size()),
      StringRef(B[2].data(), B[2].size()), StringRef(B[3].data(), B[3].size())};
}

struct Decoder {
  StringRef Bytes;
  ArrayRef<StringRef> Strings;
  bool Good = true;
  StringRef take(size_t N) {
    if (N > Bytes.size()) {
      Good = false;
      return {};
    }
    StringRef V = Bytes.take_front(N);
    Bytes = Bytes.drop_front(N);
    return V;
  }
  uint32_t u32() {
    StringRef V = take(4);
    return V.empty() ? 0 : llvm::support::endian::read32le(V.data());
  }
  uint64_t u64() {
    StringRef V = take(8);
    return V.empty() ? 0 : llvm::support::endian::read64le(V.data());
  }
  bool flag() {
    unsigned V = u32();
    Good &= V <= 1;
    return V != 0;
  }
  unsigned count(unsigned MinBytes = 4) {
    unsigned N = u32();
    if (N > Bytes.size() / MinBytes) {
      Good = false;
      return 0;
    }
    return N;
  }
  std::string text() {
    unsigned ID = u32();
    if (ID >= Strings.size()) {
      Good = false;
      return {};
    }
    return Strings[ID].str();
  }
  std::string hash() { return llvm::toHex(take(32)); }
  template <class Range> void ids(Range &R) {
    for (unsigned N = count(); N; --N)
      R.push_back(u32());
  }
  template <class Range> void texts(Range &R) {
    for (unsigned N = count(); N; --N)
      R.push_back(text());
  }
  bool done() const { return Good && Bytes.empty(); }
};

bool sortedIDs(ArrayRef<unsigned> IDs, size_t Limit) {
  for (unsigned I = 0; I < IDs.size(); ++I)
    if (IDs[I] >= Limit || (I && IDs[I - 1] >= IDs[I]))
      return false;
  return true;
}

// Validate semantic relationships after decoding, before any indices are used
// by normalization or query. JSON performs the equivalent checks while parsing.
bool validate(const TUSnapshot &S) {
  llvm::StringSet<> Modules;
  for (const auto &M : S.Modules)
    if (M.ModuleUnitName.empty() || !Modules.insert(M.ModuleUnitName).second)
      return false;
  for (const auto &D : S.DeclDeps) {
    if (D.Lookup.has_value() != (D.Kind == "overload_name") ||
        D.MemberLookup.has_value() != (D.Kind == "member_lookup"))
      return false;
    if (D.Kind == "template_selection" || D.Kind == "overload_name") {
      if (!D.ModuleUnit.empty() || S.Modules.empty())
        return false;
    } else if (D.ModuleUnit.empty())
      return false;
    if (D.MemberLookup) {
      const auto &L = *D.MemberLookup;
      if (!L.RecordIdentity || L.RecordModule != D.ModuleUnit ||
          !Modules.contains(L.RecordModule) ||
          L.Operator >= NUM_OVERLOADED_OPERATORS || L.LookupKind > 255 ||
          (L.Name.empty() == (L.Operator == 0)) || L.identity() != D.Identity)
        return false;
    }
    if (D.Lookup) {
      const auto &L = *D.Lookup;
      if (L.Operator >= NUM_OVERLOADED_OPERATORS ||
          (L.Name.empty() && !L.Operator && !L.DeductionGuide) ||
          (L.Operator && (L.LiteralOperator || !L.Name.empty())) ||
          (L.Qualified && L.ADL) || (L.DirectOnly && !L.Qualified) ||
          (L.LocalHiding && (L.Qualified || L.ADL)) ||
          llvm::any_of(L.Scope, [](StringRef P) { return P.empty(); }) ||
          bool(L.RecordIdentity) != !L.RecordModule.empty() ||
          bool(L.BindingIdentity) != !L.BindingModule.empty() ||
          (L.RecordIdentity &&
           ((!L.ADL && !L.DeductionGuide) || !L.Scope.empty() ||
            !Modules.contains(L.RecordModule))) ||
          (L.DeductionGuide &&
           (!L.RecordIdentity || L.ADL || L.BindingIdentity)) ||
          (L.BindingIdentity &&
           (L.RecordIdentity || L.ADL || L.Qualified || L.LocalHiding ||
            !L.Scope.empty() || !Modules.contains(L.BindingModule))) ||
          L.identity() != D.Identity)
        return false;
    }
  }
  llvm::StringSet<> MacroModules;
  for (const auto &M : S.MacroModules)
    if (!Modules.contains(M) || !MacroModules.insert(M).second)
      return false;
  for (const auto &Scope : S.MacroScopes)
    if (Scope.ModuleCount > S.MacroModules.size() ||
        !sortedIDs(Scope.Excluded, Scope.ModuleCount))
      return false;
  for (const auto &A : S.MacroAbsences)
    if (A.Identity.empty() || A.Scope >= S.MacroScopes.size())
      return false;
  return true;
}

bool validateProof(const TUSnapshot &S) {
  if (!S.LookupInputs)
    return true;
  const auto &P = *S.LookupInputs;
  if (P.Version == 1)
    return true;
  if ((P.Version != 2 && P.Version != 3) ||
      P.Modules.size() != S.Modules.size())
    return false;
  for (const auto &M : P.Modules)
    if (!sortedIDs(M.Imports, S.Modules.size()) ||
        !sortedIDs(M.ExportedImports, S.Modules.size()))
      return false;
  llvm::DenseSet<unsigned> Seen;
  for (const auto &Selection : P.Selections) {
    if (Selection.Dependency >= S.DeclDeps.size() ||
        S.DeclDeps[Selection.Dependency].Kind != "template_selection" ||
        !Seen.insert(Selection.Dependency).second)
      return false;
    SmallVector<uint64_t, 4> Impacts;
    unsigned Previous = 0;
    for (auto [M, Impact] : Selection.Contributions) {
      if (M >= S.Modules.size() || (!Impacts.empty() && M <= Previous))
        return false;
      Previous = M;
      Impacts.push_back(Impact);
    }
    if (serialization::combineTemplateSelectionImpacts(Impacts) !=
        S.DeclDeps[Selection.Dependency].Impact)
      return false;
  }
  for (const auto &Scope : P.Scopes)
    if (!sortedIDs(Scope, S.Modules.size()))
      return false;
  for (const auto &O : P.Observations) {
    if (O.Dependency >= S.DeclDeps.size() || O.Scope >= P.Scopes.size() ||
        O.Name.empty() || !Seen.insert(O.Dependency).second ||
        llvm::any_of(O.Qualifiers, [](StringRef Q) { return Q.empty(); }))
      return false;
    StringRef K = S.DeclDeps[O.Dependency].Kind;
    if (K != "overload_name" && K != "overload_set" && K != "member_lookup")
      return false;
  }
  return true;
}
} // namespace

std::string TUSnapshot::binaryLookupInputBinding() const {
  return llvm::toHex(digest(views(encode(*this, {}, /*ForBinding=*/true))));
}

void TUSnapshot::writeBitstream(llvm::raw_ostream &OS,
                                StringRef SnapshotPath) const {
  auto Parts = encode(*this, SnapshotPath, /*ForBinding=*/false);
  auto V = views(Parts);
  auto Hash = digest(V);
  SmallVector<char, 0> Buffer;
  {
    llvm::BitstreamWriter W(Buffer);
    for (char C : StringRef("CTUS"))
      W.Emit(C, 8);
    W.EnterSubblock(SnapshotBlock, 3);
    W.EmitRecord(Record::Version, ArrayRef<unsigned>{EncodingVersion});
    auto A = std::make_shared<llvm::BitCodeAbbrev>();
    A->Add(llvm::BitCodeAbbrevOp(llvm::BitCodeAbbrevOp::Fixed, 8));
    A->Add(llvm::BitCodeAbbrevOp(llvm::BitCodeAbbrevOp::Blob));
    unsigned Abbrev = W.EmitAbbrev(std::move(A));
    for (unsigned I = 0; I < V.size(); ++I)
      W.EmitRecordWithBlob(Abbrev, ArrayRef<unsigned>{Record::Strings + I},
                           V[I]);
    W.EmitRecordWithBlob(
        Abbrev, ArrayRef<unsigned>{Record::Checksum},
        StringRef(reinterpret_cast<const char *>(Hash.data()), Hash.size()));
    W.ExitBlock();
  }
  OS.write(Buffer.data(), Buffer.size());
}

llvm::Expected<TUSnapshot> TUSnapshot::readBitstream(StringRef Bytes,
                                                     StringRef SnapshotPath,
                                                     FileManager *FM) {
  if (!Bytes.consume_front("CTUS") || Bytes.empty() || Bytes.size() % 4)
    return invalid();
  llvm::BitstreamCursor C(Bytes);
  auto Entry = C.advance();
  if (!Entry)
    return Entry.takeError();
  if (Entry->Kind != llvm::BitstreamEntry::SubBlock ||
      Entry->ID != SnapshotBlock)
    return invalid();
  if (auto E = C.EnterSubBlock(SnapshotBlock))
    return std::move(E);
  std::array<StringRef, 4> Parts;
  StringRef Check;
  unsigned BitstreamVersion = 0;
  for (unsigned ID = Record::Version; ID <= Record::Checksum; ++ID) {
    Entry = C.advance();
    if (!Entry)
      return Entry.takeError();
    if (Entry->Kind != llvm::BitstreamEntry::Record)
      return invalid();
    SmallVector<uint64_t, 4> Values;
    StringRef Blob;
    auto Code = C.readRecord(Entry->ID, Values, &Blob);
    if (!Code)
      return Code.takeError();
    if (*Code != ID)
      return invalid();
    if (ID == Record::Version) {
      if (Values.size() != 1 ||
          (Values[0] != 1 && Values[0] != EncodingVersion) || !Blob.empty())
        return invalid();
      BitstreamVersion = static_cast<unsigned>(Values[0]);
    } else {
      if (!Values.empty())
        return invalid();
      if (ID == Record::Checksum)
        Check = Blob;
      else
        Parts[ID - Record::Strings] = Blob;
    }
  }
  Entry = C.advance();
  if (!Entry)
    return Entry.takeError();
  if (Entry->Kind != llvm::BitstreamEntry::EndBlock ||
      C.GetCurrentBitNo() != Bytes.size() * 8)
    return invalid();
  auto Hash = digest(Parts);
  if (Check !=
      StringRef(reinterpret_cast<const char *>(Hash.data()), Hash.size()))
    return invalid();

  Decoder T{Parts[0], {}};
  SmallVector<StringRef, 0> Strings;
  for (unsigned N = T.count(); N; --N) {
    unsigned Size = T.u32();
    Strings.push_back(T.take(Size));
  }
  if (!T.done())
    return invalid();
  TUSnapshot S;
  Decoder E{Parts[1], Strings};
  S.Version = E.u32();
  if (S.Version != CurrentVersion)
    return invalid();
  S.TUPath = E.text();
  for (unsigned N = E.count(52); N; --N) {
    TUSnapshot::SerializedAST A;
    A.Path = E.text();
    A.Contents = E.hash();
    A.Offset = E.u64();
    A.Size = E.u64();
    if (A.Path.empty() || A.Size < 8 || A.Size > INT64_MAX ||
        A.Offset > INT64_MAX)
      return invalid();
    SmallString<256> Resolved(A.Path);
    if (llvm::sys::path::is_relative(Resolved)) {
      Resolved = llvm::sys::path::parent_path(SnapshotPath);
      llvm::sys::path::append(Resolved, A.Path);
    }
    if (FM) {
      FM->makeAbsolutePath(Resolved);
    } else if (auto BypassSandbox = llvm::sys::sandbox::scopedDisable();
               auto EC = llvm::sys::fs::make_absolute(Resolved))
      return llvm::errorCodeToError(EC);
    llvm::sys::path::remove_dots(Resolved, true);
    A.Path = Resolved.str().str();
    S.SerializedASTs.push_back(std::move(A));
  }
  for (unsigned N = E.count(8); N; --N) {
    S.Modules.emplace_back(E.text());
    S.Modules.back().NoExportedMacros = E.flag();
  }
  if (BitstreamVersion >= 2) {
    E.texts(S.DirectImports);
    E.texts(S.VisibleTransitiveImports);
  }
  for (unsigned N = E.count(36); N; --N) {
    DeclDep D;
    D.Identity = E.u64();
    D.Impact = E.u64();
    unsigned K = E.u32();
    if (K >= std::size(Kinds))
      return invalid();
    D.Kind = Kinds[K].str();
    D.ModuleUnit = E.text();
    unsigned Source = E.u32();
    if (Source > static_cast<unsigned>(DeclDepSource::CodeGen))
      return invalid();
    D.Source = static_cast<DeclDepSource>(Source);
    if (E.flag()) {
      serialization::FunctionLookup L;
      L.Name = E.text();
      L.Operator = E.u32();
      L.LiteralOperator = E.flag();
      if (BitstreamVersion >= 2)
        L.DeductionGuide = E.flag();
      L.ADL = E.flag();
      L.Qualified = E.flag();
      L.DirectOnly = E.flag();
      L.LocalHiding = E.flag();
      L.RecordIdentity = E.u64();
      L.RecordModule = E.text();
      L.BindingIdentity = E.u64();
      L.BindingModule = E.text();
      E.texts(L.Scope);
      D.Lookup = std::move(L);
    }
    if (E.flag()) {
      serialization::MemberLookup L;
      L.RecordIdentity = E.u64();
      L.RecordModule = E.text();
      L.Name = E.text();
      L.Operator = E.u32();
      L.LookupKind = E.u32();
      D.MemberLookup = std::move(L);
    }
    S.DeclDeps.push_back(std::move(D));
  }
  for (unsigned N = E.count(20); N; --N) {
    std::string Name = E.text();
    uint64_t Impact = E.u64();
    std::string Module = E.text();
    unsigned Kind = E.u32();
    if (Name.empty() || Module.empty() || Kind > 2)
      return invalid();
    S.MacroDeps.emplace_back(Name, Impact, Module,
                             static_cast<MacroDependencyKind>(Kind));
  }
  if (E.flag()) {
    E.texts(S.MacroModules);
    for (unsigned N = E.count(8); N; --N) {
      MacroScope Scope;
      Scope.ModuleCount = E.u32();
      E.ids(Scope.Excluded);
      S.MacroScopes.push_back(std::move(Scope));
    }
    for (unsigned N = E.count(12); N; --N) {
      MacroAbsence A;
      A.Identity = E.text();
      A.Scope = E.u32();
      unsigned Kind = E.u32();
      if (Kind > 2)
        return invalid();
      A.Kind = static_cast<MacroDependencyKind>(Kind);
      S.MacroAbsences.push_back(std::move(A));
    }
  }
  if (!E.done() || !validate(S))
    return invalid();
  Decoder D{Parts[3], Strings};
  unsigned Names = D.count();
  if (Names != S.DeclDeps.size())
    return invalid();
  for (auto &Dep : S.DeclDeps)
    Dep.DisplayName = D.text();
  if (!D.done())
    return invalid();
  // Proof indices always refer to normalized dependencies and modules.
  S.sortAndDedup();
  Decoder P{Parts[2], Strings};
  if (P.flag()) {
    LookupInputProof L;
    L.Version = P.u32();
    if (L.Version < 1 || L.Version > 3)
      return invalid();
    L.Signatures = P.hash();
    L.Contents = P.hash();
    if (L.Version >= 2) {
      for (unsigned N = P.count(36); N; --N) {
        LookupInputProof::ModuleInput M;
        M.Contents = P.hash();
        P.ids(M.Imports);
        if (BitstreamVersion >= 2)
          P.ids(M.ExportedImports);
        L.Modules.push_back(std::move(M));
      }
      for (unsigned N = P.count(8); N; --N) {
        LookupInputProof::Selection Selection{P.u32(), {}};
        for (unsigned Count = P.count(12); Count; --Count) {
          unsigned M = P.u32();
          uint64_t Impact = P.u64();
          Selection.Contributions.emplace_back(M, Impact);
        }
        L.Selections.push_back(std::move(Selection));
      }
      for (unsigned N = P.count(); N; --N) {
        SmallVector<unsigned, 4> Scope;
        P.ids(Scope);
        L.Scopes.push_back(std::move(Scope));
      }
      for (unsigned N = P.count(16); N; --N) {
        LookupInputProof::Observation O;
        O.Dependency = P.u32();
        O.Name = P.text();
        O.Scope = P.u32();
        P.texts(O.Qualifiers);
        L.Observations.push_back(std::move(O));
      }
    }
    S.LookupInputs = std::move(L);
  }
  if (!P.done())
    return invalid();
  // Malformed optional evidence is ignored, exactly as for JSON snapshots.
  if (!validateProof(S))
    S.LookupInputs.reset();
  else if (BitstreamVersion == EncodingVersion && S.SerializedASTs.empty() &&
           S.LookupInputs && S.LookupInputs->Version == 3 &&
           Parts[2].size() >= 72) {
    // Parts[0..3] were already validated by Checksum above. For snapshots
    // without SerializedASTs, the binding encoding differs from Parts[2] only
    // by zeroing the 32-byte Contents digest at offset 40 (4 + 4 + 32).
    SmallString<0> ZeroedProof(Parts[2]);
    std::fill_n(ZeroedProof.data() + 40, 32, 0);
    std::array<StringRef, 4> BindingParts = {
        Parts[0], Parts[1], StringRef(ZeroedProof.data(), ZeroedProof.size()),
        Parts[3]};
    S.VerifiedBinaryBinding = llvm::toHex(digest(BindingParts));
  }
  return S;
}
