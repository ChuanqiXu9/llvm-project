//===- MultiOnDiskHashTable.h - Merged set of hash tables -------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
//  This file provides a hash table data structure suitable for incremental and
//  distributed storage across a set of files.
//
//  Multiple hash tables from different files are implicitly merged to improve
//  performance, and on reload the merged table will override those from other
//  files.
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_CLANG_LIB_SERIALIZATION_MULTIONDISKHASHTABLE_H
#define LLVM_CLANG_LIB_SERIALIZATION_MULTIONDISKHASHTABLE_H

#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/DenseSet.h"
#include "llvm/ADT/PointerUnion.h"
#include "llvm/ADT/STLExtras.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/ADT/TinyPtrVector.h"
#include "llvm/ADT/bit.h"
#include "llvm/ADT/iterator_range.h"
#include "llvm/Support/Endian.h"
#include "llvm/Support/EndianStream.h"
#include "llvm/Support/OnDiskHashTable.h"
#include "llvm/Support/raw_ostream.h"
#include <algorithm>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

namespace clang {
namespace serialization {

/// A collection of on-disk hash tables, merged when relevant for performance.
template<typename Info> class MultiOnDiskHashTable {
public:
  /// A handle to a file, used when overriding tables.
  using file_type = typename Info::file_type;

  /// A pointer to an on-disk representation of the hash table.
  using storage_type = const unsigned char *;

  using external_key_type = typename Info::external_key_type;
  using internal_key_type = typename Info::internal_key_type;
  using data_type = typename Info::data_type;
  using data_type_builder = typename Info::data_type_builder;
  using hash_value_type = unsigned;

private:
  /// The generator is permitted to read our merged table.
  template<typename ReaderInfo, typename WriterInfo>
  friend class MultiOnDiskHashTableGenerator;

  /// A hash table stored on disk.
  struct OnDiskTable {
    using HashTable = llvm::OnDiskIterableChainedHashTable<Info>;

    file_type File;
    HashTable Table;

    OnDiskTable(file_type File, unsigned NumBuckets, unsigned NumEntries,
                storage_type Buckets, storage_type Payload, storage_type Base,
                const Info &InfoObj)
        : File(File),
          Table(NumBuckets, NumEntries, Buckets, Payload, Base, InfoObj) {}
  };

  struct MergedTable {
    std::vector<file_type> Files;
    llvm::DenseMap<internal_key_type, data_type> Data;
  };

  /// A lossy index of which tables contain each of two hash fragments.
  /// Each group covers 64 tables in insertion order. False positives are
  /// resolved by the original on-disk lookup; no declaration data is decoded.
  /// Declaration identities use two 16-bit fragments (16 KiB per table).
  /// The smaller name tables use two 10-bit fragments of their 32-bit hashes
  /// (1 KiB per table), avoiding a 1 MiB minimum allocation per declaration
  /// context. Both are rounded up to a group of 64 tables.
  struct HashPrefixIndex {
    static constexpr unsigned PrefixBits =
        sizeof(typename Info::hash_value_type) <= 4 ? 10 : 16;
    static constexpr unsigned NumPrefixes = 1 << PrefixBits;
    static constexpr unsigned PrefixMask = NumPrefixes - 1;
    std::vector<OnDiskTable *> IndexedTables;
    std::vector<std::unique_ptr<uint64_t[]>> Groups;

    void add(OnDiskTable *ODT) {
      size_t Index = IndexedTables.size();
      if (Index % 64 == 0)
        Groups.push_back(std::make_unique<uint64_t[]>(2 * NumPrefixes));
      auto &HT = ODT->Table;
      uint64_t Bit = uint64_t(1) << (Index % 64);
      auto &Group = Groups[Index / 64];
      for (auto I = HT.key_begin(), E = HT.key_end(); I != E; ++I) {
        // Exact lookup compares this stored hash before reading the key.
        // Reuse it instead of decoding lengths and hashing each key again.
        auto Hash = I.getHash();
        Group[Hash & PrefixMask] |= Bit;
        Group[NumPrefixes + ((Hash >> PrefixBits) & PrefixMask)] |= Bit;
      }
      IndexedTables.push_back(ODT);
    }
  };

  using Table = llvm::PointerUnion<OnDiskTable *, MergedTable *>;
  using TableVector = llvm::TinyPtrVector<void *>;

  /// The current set of on-disk and merged tables.
  /// We manually store the opaque value of the Table because TinyPtrVector
  /// can't cope with holding a PointerUnion directly.
  /// There can be at most one MergedTable in this vector, and if present,
  /// it is the first table.
  TableVector Tables;

  uint64_t NumOnDiskEntries = 0;
  uint64_t NumLazyProbes = 0;
  std::unique_ptr<HashPrefixIndex> PrefixIndex;

  /// Files corresponding to overridden tables that we've not yet
  /// discarded.
  llvm::TinyPtrVector<file_type> PendingOverrides;

  struct AsOnDiskTable {
    using result_type = OnDiskTable *;

    result_type operator()(void *P) const {
      return llvm::cast<OnDiskTable *>(Table::getFromOpaqueValue(P));
    }
  };

  using table_iterator =
      llvm::mapped_iterator<TableVector::iterator, AsOnDiskTable>;
  using table_range = llvm::iterator_range<table_iterator>;

  /// The current set of on-disk tables.
  table_range tables() {
    unsigned DropBegin = getMergedTable() ? 1 : 0;
    return llvm::map_range(llvm::drop_begin(Tables, DropBegin),
                           AsOnDiskTable());
  }

  MergedTable *getMergedTable() const {
    // If we already have a merged table, it's the first one.
    return Tables.empty() ? nullptr
                          : llvm::dyn_cast<MergedTable *>(
                                Table::getFromOpaqueValue(*Tables.begin()));
  }

  /// Delete all our current on-disk tables.
  void clear() {
    PrefixIndex.reset();
    for (auto *T : tables())
      delete T;
    if (auto *M = getMergedTable())
      delete M;
    Tables.clear();
    NumOnDiskEntries = 0;
    NumLazyProbes = 0;
  }

  void removeOverriddenTables() {
    PrefixIndex.reset();
    llvm::DenseSet<file_type> Files;
    Files.insert_range(PendingOverrides);
    // Explicitly capture Files to work around an MSVC 2015 rejects-valid bug.
    auto ShouldRemove = [this, &Files](void *T) -> bool {
      auto *ODT = llvm::cast<OnDiskTable *>(Table::getFromOpaqueValue(T));
      bool Remove = Files.count(ODT->File);
      if (Remove) {
        NumOnDiskEntries -= ODT->Table.getNumEntries();
        delete ODT;
      }
      return Remove;
    };
    Tables.erase(std::remove_if(tables().begin().getCurrent(), Tables.end(),
                                ShouldRemove),
                 Tables.end());
    PendingOverrides.clear();
  }

  void condense() {
    PrefixIndex.reset();
    MergedTable *Merged = getMergedTable();
    if (!Merged)
      Merged = new MergedTable;

    // The union has at least as many keys as its largest input table. Reserve
    // that lower bound, not the sum: module tables can overlap extensively.
    size_t MinSize = Merged->Data.size();
    for (auto *ODT : tables())
      MinSize = std::max(MinSize, size_t(ODT->Table.getNumEntries()));
    Merged->Data.reserve(MinSize);

    // Read in all the tables and merge them together.
    // FIXME: Be smarter about which tables we merge.
    for (auto *ODT : tables()) {
      auto &HT = ODT->Table;
      Info &InfoObj = HT.getInfoObj();

      for (auto I = HT.data_begin(), E = HT.data_end(); I != E; ++I) {
        auto *LocalPtr = I.getItem();

        // FIXME: Don't rely on the OnDiskHashTable format here.
        auto L = InfoObj.ReadKeyDataLength(LocalPtr);
        const internal_key_type &Key = InfoObj.ReadKey(LocalPtr, L.first);
        data_type_builder ValueBuilder(Merged->Data[Key]);
        InfoObj.ReadDataInto(Key, LocalPtr + L.first, L.second,
                             ValueBuilder);
      }

      Merged->Files.push_back(ODT->File);
      delete ODT;
    }

    Tables.clear();
    Tables.push_back(Table(Merged).getOpaqueValue());
    NumOnDiskEntries = 0;
    NumLazyProbes = 0;
  }

public:
  MultiOnDiskHashTable() = default;

  MultiOnDiskHashTable(MultiOnDiskHashTable &&O)
      : Tables(std::move(O.Tables)),
        NumOnDiskEntries(std::exchange(O.NumOnDiskEntries, 0)),
        NumLazyProbes(std::exchange(O.NumLazyProbes, 0)),
        PrefixIndex(std::move(O.PrefixIndex)),
        PendingOverrides(std::move(O.PendingOverrides)) {
    O.Tables.clear();
  }

  MultiOnDiskHashTable &operator=(MultiOnDiskHashTable &&O) {
    if (&O == this)
      return *this;
    clear();
    Tables = std::move(O.Tables);
    NumOnDiskEntries = std::exchange(O.NumOnDiskEntries, 0);
    NumLazyProbes = std::exchange(O.NumLazyProbes, 0);
    PrefixIndex = std::move(O.PrefixIndex);
    O.Tables.clear();
    PendingOverrides = std::move(O.PendingOverrides);
    return *this;
  }

  ~MultiOnDiskHashTable() { clear(); }

  /// Add the table \p Data loaded from file \p File. Return whether it overrides
  /// earlier tables, invalidating cached first-match lookup results.
  bool add(file_type File, storage_type Data, Info InfoObj = Info()) {
    using namespace llvm::support;

    storage_type Ptr = Data;

    uint32_t BucketOffset =
        endian::readNext<uint32_t, llvm::endianness::little>(Ptr);

    // Read the list of overridden files.
    uint32_t NumFiles =
        endian::readNext<uint32_t, llvm::endianness::little>(Ptr);
    bool Overrides = NumFiles != 0;
    // FIXME: Add a reserve() to TinyPtrVector so that we don't need to make
    // an additional copy.
    llvm::SmallVector<file_type, 16> OverriddenFiles;
    OverriddenFiles.reserve(NumFiles);
    for (/**/; NumFiles != 0; --NumFiles)
      OverriddenFiles.push_back(InfoObj.ReadFileRef(Ptr));
    llvm::append_range(PendingOverrides, OverriddenFiles);

    // Read the OnDiskChainedHashTable header.
    storage_type Buckets = Data + BucketOffset;
    auto NumBucketsAndEntries =
        OnDiskTable::HashTable::readNumBucketsAndEntries(Buckets);
    NumOnDiskEntries += NumBucketsAndEntries.second;

    // Register the table.
    Table NewTable = new OnDiskTable(File, NumBucketsAndEntries.first,
                                     NumBucketsAndEntries.second,
                                     Buckets, Ptr, Data, std::move(InfoObj));
    Tables.push_back(NewTable.getOpaqueValue());
    if (PrefixIndex)
      PrefixIndex->add(llvm::cast<OnDiskTable *>(NewTable));
    return Overrides;
  }

  /// Find and read the lookup results for \p EKey.
  data_type find(const external_key_type &EKey) {
    return findImpl(EKey, /*MayCondense=*/true,
                    [](const data_type &) { return false; });
  }

  /// Look up a sparse query without eagerly materializing unrelated keys.
  /// Stop once IsComplete says later tables cannot contribute to the result.
  /// Tables are still visited in merge order, including any previously merged
  /// table. Bound probing work relative to the index size, then index hash
  /// prefixes so dense workloads do not keep scanning all the on-disk tables.
  template <typename IsCompleteFn>
  data_type findLazy(const external_key_type &EKey, IsCompleteFn IsComplete) {
    return findImpl(EKey, /*MayCondense=*/false, IsComplete);
  }

private:
  template <typename IsCompleteFn>
  data_type findImpl(const external_key_type &EKey, bool MayCondense,
                     IsCompleteFn IsComplete) {
    data_type Result;

    if (!PendingOverrides.empty())
      removeOverriddenTables();

    // Avoid building an index for a handful of sparse lookups. Once probing
    // becomes expensive, scan keys to build a compact table-selection index,
    // rather than materializing every key's value in a merged hash table.
    uint64_t ProbeBudget = std::max<uint64_t>(1, NumOnDiskEntries / 8);
    if (Tables.size() > static_cast<unsigned>(Info::MaxTables)) {
      if (MayCondense)
        condense();
      else if (!PrefixIndex && NumLazyProbes >= ProbeBudget) {
        PrefixIndex = std::make_unique<HashPrefixIndex>();
        for (auto *ODT : tables())
          PrefixIndex->add(ODT);
      }
    }

    internal_key_type Key = Info::GetInternalKey(EKey);
    auto KeyHash = Info::ComputeHash(Key);

    if (MergedTable *M = getMergedTable()) {
      auto It = M->Data.find(Key);
      if (It != M->Data.end())
        Result = It->second;
    }

    data_type_builder ResultBuilder(Result);

    auto Lookup = [&](OnDiskTable *ODT) {
      auto &HT = ODT->Table;
      auto It = HT.find_hashed(Key, KeyHash);
      if (It != HT.end())
        HT.getInfoObj().ReadDataInto(Key, It.getDataPtr(), It.getDataLen(),
                                     ResultBuilder);
    };
    if (!MayCondense && PrefixIndex) {
      unsigned Prefix = KeyHash & HashPrefixIndex::PrefixMask;
      unsigned SecondPrefix = HashPrefixIndex::NumPrefixes +
                              ((KeyHash >> HashPrefixIndex::PrefixBits) &
                               HashPrefixIndex::PrefixMask);
      for (size_t Group = 0; Group != PrefixIndex->Groups.size(); ++Group) {
        uint64_t Candidates = PrefixIndex->Groups[Group][Prefix] &
                              PrefixIndex->Groups[Group][SecondPrefix];
        while (Candidates) {
          if (IsComplete(Result))
            return Result;
          unsigned Bit = llvm::countr_zero(Candidates);
          Candidates &= Candidates - 1;
          Lookup(PrefixIndex->IndexedTables[Group * 64 + Bit]);
        }
      }
      return Result;
    }
    for (auto *ODT : tables()) {
      if (IsComplete(Result))
        break;
      if (!MayCondense)
        ++NumLazyProbes;
      Lookup(ODT);
    }

    return Result;
  }

public:
  /// Read all the lookup results into a single value. This only makes
  /// sense if merging values across keys is meaningful.
  data_type findAll() {
    data_type Result;
    data_type_builder ResultBuilder(Result);

    if (!PendingOverrides.empty())
      removeOverriddenTables();

    if (MergedTable *M = getMergedTable()) {
      for (auto &KV : M->Data)
        Info::MergeDataInto(KV.second, ResultBuilder);
    }

    for (auto *ODT : tables()) {
      auto &HT = ODT->Table;
      Info &InfoObj = HT.getInfoObj();
      for (auto I = HT.data_begin(), E = HT.data_end(); I != E; ++I) {
        auto *LocalPtr = I.getItem();

        // FIXME: Don't rely on the OnDiskHashTable format here.
        auto L = InfoObj.ReadKeyDataLength(LocalPtr);
        const internal_key_type &Key = InfoObj.ReadKey(LocalPtr, L.first);
        InfoObj.ReadDataInto(Key, LocalPtr + L.first, L.second, ResultBuilder);
      }
    }

    return Result;
  }

  /// Test membership without decoding values (in particular without resolving
  /// declaration IDs or deserializing AST nodes).
  bool containsKey(const external_key_type &EKey) {
    if (!PendingOverrides.empty())
      removeOverriddenTables();
    internal_key_type Key = Info::GetInternalKey(EKey);
    if (MergedTable *M = getMergedTable())
      if (M->Data.contains(Key))
        return true;
    for (auto *ODT : tables())
      if (ODT->Table.find(EKey) != ODT->Table.end())
        return true;
    return false;
  }
};

/// Writer for the on-disk hash table.
template<typename ReaderInfo, typename WriterInfo>
class MultiOnDiskHashTableGenerator {
  using BaseTable = MultiOnDiskHashTable<ReaderInfo>;
  using Generator = llvm::OnDiskChainedHashTableGenerator<WriterInfo>;

  Generator Gen;

public:
  MultiOnDiskHashTableGenerator() : Gen() {}

  void insert(typename WriterInfo::key_type_ref Key,
              typename WriterInfo::data_type_ref Data, WriterInfo &Info) {
    Gen.insert(Key, Data, Info);
  }

  void emit(llvm::SmallVectorImpl<char> &Out, WriterInfo &Info,
            const BaseTable *Base) {
    using namespace llvm::support;

    llvm::raw_svector_ostream OutStream(Out);

    // Write our header information.
    {
      endian::Writer Writer(OutStream, llvm::endianness::little);

      // Reserve four bytes for the bucket offset.
      Writer.write<uint32_t>(0);

      if (auto *Merged = Base ? Base->getMergedTable() : nullptr) {
        // Write list of overridden files.
        Writer.write<uint32_t>(Merged->Files.size());
        for (const auto &F : Merged->Files)
          Info.EmitFileRef(OutStream, F);

        // Add all merged entries from Base to the generator.
        for (auto &KV : Merged->Data) {
          if (!Gen.contains(KV.first, Info))
            Gen.insert(KV.first, Info.ImportData(KV.second), Info);
        }
      } else {
        Writer.write<uint32_t>(0);
      }
    }

    // Write the table itself.
    uint32_t BucketOffset = Gen.Emit(OutStream, Info);

    // Replace the first four bytes with the bucket offset.
    endian::write32le(Out.data(), BucketOffset);
  }
};

} // namespace serialization
} // namespace clang

#endif // LLVM_CLANG_LIB_SERIALIZATION_MULTIONDISKHASHTABLE_H
