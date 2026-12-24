//===- MultiOnDiskHashTableTest.cpp - Sparse lookups --------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "../../lib/Serialization/MultiOnDiskHashTable.h"
#include "gtest/gtest.h"
#include <optional>

using namespace clang::serialization;

namespace {

unsigned Files[160];

// Like DeclInfoLookupTrait, keep the first valid value in table order.
struct LookupTrait {
  using key_type = uint64_t;
  using key_type_ref = uint64_t;
  using internal_key_type = uint64_t;
  using external_key_type = uint64_t;
  using data_type = std::optional<uint64_t>;
  using data_type_ref = data_type;
  using hash_value_type = uint64_t;
  using offset_type = unsigned;
  using file_type = unsigned *;
  static constexpr int MaxTables = 4;

  unsigned *Reads = nullptr;

  struct data_type_builder {
    data_type &Data;
    explicit data_type_builder(data_type &Data) : Data(Data) {}
    void insert(data_type Value) {
      if (!Data)
        Data = Value;
    }
  };

  static hash_value_type ComputeHash(key_type Key) { return Key; }
  static key_type GetInternalKey(key_type Key) { return Key; }
  static key_type GetExternalKey(key_type Key) { return Key; }
  static bool EqualKey(key_type A, key_type B) { return A == B; }
  static std::pair<unsigned, unsigned>
  ReadKeyDataLength(const unsigned char *&) {
    return {8, 8};
  }
  static key_type ReadKey(const unsigned char *Data, unsigned) {
    return llvm::support::endian::read64le(Data);
  }
  void ReadDataInto(key_type, const unsigned char *Data, unsigned,
                    data_type_builder &Builder) {
    ++*Reads;
    uint64_t Value = llvm::support::endian::read64le(Data);
    if (Value)
      Builder.insert(Value);
  }
  static void MergeDataInto(data_type From, data_type_builder &To) {
    To.insert(From);
  }
  static file_type ReadFileRef(const unsigned char *&Data) {
    return Files +
           llvm::support::endian::readNext<uint32_t, llvm::endianness::little>(
               Data);
  }
  static std::pair<unsigned, unsigned> EmitKeyDataLength(llvm::raw_ostream &,
                                                         key_type, data_type) {
    return {8, 8};
  }
  static void EmitKey(llvm::raw_ostream &Out, key_type Key, unsigned) {
    llvm::support::endian::write<uint64_t>(Out, Key, llvm::endianness::little);
  }
  static void EmitData(llvm::raw_ostream &Out, key_type, data_type Value,
                       unsigned) {
    llvm::support::endian::write<uint64_t>(Out, Value.value_or(0),
                                           llvm::endianness::little);
  }
  static data_type ImportData(data_type Value) { return Value; }
  static void EmitFileRef(llvm::raw_ostream &Out, file_type File) {
    llvm::support::endian::write<uint32_t>(Out, File - Files,
                                           llvm::endianness::little);
  }
};

using Table = MultiOnDiskHashTable<LookupTrait>;
using Generator = MultiOnDiskHashTableGenerator<LookupTrait, LookupTrait>;

static bool isComplete(LookupTrait::data_type Value) {
  return Value.has_value();
}

static llvm::SmallVector<char>
makeTable(std::initializer_list<std::pair<uint64_t, uint64_t>> Entries,
          const Table *Base = nullptr) {
  Generator Gen;
  LookupTrait Trait;
  for (auto [Key, Value] : Entries)
    Gen.insert(Key, Value, Trait);
  llvm::SmallVector<char> Buffer;
  Gen.emit(Buffer, Trait, Base);
  return Buffer;
}

static bool add(Table &T, unsigned File, llvm::ArrayRef<char> Buffer,
                unsigned &Reads) {
  return T.add(Files + File,
               reinterpret_cast<const unsigned char *>(Buffer.data()),
               LookupTrait{&Reads});
}

template <typename Hash> struct StoredHashTrait : LookupTrait {
  using hash_value_type = Hash;
  static hash_value_type ComputeHash(key_type Key) {
    return Key ^ 0xa5b6c7d8e9f00123ULL;
  }
};

template <typename Hash> static void checkStoredHashes() {
  using Trait = StoredHashTrait<Hash>;
  llvm::OnDiskChainedHashTableGenerator<Trait> Gen;
  Trait Info;
  for (unsigned I = 0; I != 67; ++I) {
    uint64_t Key = (uint64_t(I) << 32) | (I % 5);
    Gen.insert(Key, I + 1, Info);
  }
  llvm::SmallVector<char> Buffer;
  llvm::raw_svector_ostream Out(Buffer);
  Out.write_zeros(4); // Offset zero is reserved for an empty bucket.
  unsigned BucketOffset = Gen.Emit(Out, Info);
  const auto *Base = reinterpret_cast<const unsigned char *>(Buffer.data());
  using OnDiskTable = llvm::OnDiskIterableChainedHashTable<Trait>;
  std::unique_ptr<OnDiskTable> T(
      OnDiskTable::Create(Base + BucketOffset, Base + 4, Base, Info));
  auto Data = T->data_begin();
  unsigned Count = 0;
  // Exercise both the first entry of a bucket and following entries, including
  // hashes whose width is narrower than their key and unaligned 64-bit hashes.
  for (auto Key = T->key_begin(); Key != T->key_end(); ++Key, ++Data) {
    EXPECT_EQ(Key.getHash(), Info.ComputeHash(Key.getInternalKey()));
    EXPECT_EQ(Data.getHash(), Key.getHash());
    ++Count;
  }
  EXPECT_EQ(Count, 67u);
  EXPECT_EQ(Data, T->data_end());
}

TEST(MultiOnDiskHashTable, StoredHashes32) { checkStoredHashes<uint32_t>(); }
TEST(MultiOnDiskHashTable, StoredHashes64) { checkStoredHashes<uint64_t>(); }

TEST(MultiOnDiskHashTable, SmallPrefixesPreserveAllProvidersAndCollisions) {
  using Trait = StoredHashTrait<uint32_t>;
  using SmallTable = MultiOnDiskHashTable<Trait>;
  using SmallGenerator = MultiOnDiskHashTableGenerator<Trait, Trait>;
  SmallTable Lazy, Eager;
  unsigned LazyReads = 0, EagerReads = 0;
  Trait LazyInfo, EagerInfo;
  LazyInfo.Reads = &LazyReads;
  EagerInfo.Reads = &EagerReads;
  std::vector<llvm::SmallVector<char>> Buffers;
  Buffers.reserve(67);
  for (unsigned I = 0; I != 67; ++I) {
    SmallGenerator Gen;
    Gen.insert(1, 10 + I, LazyInfo);
    // Collide in both 10-bit fragments, then in the entire stored hash.
    Gen.insert(0x100001, 100 + I, LazyInfo);
    Gen.insert(0x100000001ULL, 200 + I, LazyInfo);
    Buffers.emplace_back();
    Gen.emit(Buffers.back(), LazyInfo, nullptr);
    auto *Data = reinterpret_cast<const unsigned char *>(Buffers.back().data());
    Lazy.add(Files + I, Data, LazyInfo);
    Eager.add(Files + I, Data, EagerInfo);
  }
  auto VisitAll = [](const auto &) { return false; };
  // Exhaust the probe budget so the following lookup builds the prefix index.
  EXPECT_FALSE(Lazy.findLazy(17, VisitAll));
  for (uint64_t Key : {1ULL, 0x100001ULL, 0x100000001ULL}) {
    unsigned Before = LazyReads;
    EXPECT_EQ(Lazy.findLazy(Key, VisitAll), Eager.find(Key));
    // All matching providers must be visited, even after obtaining a value.
    EXPECT_EQ(LazyReads - Before, 67u);
  }
  EXPECT_FALSE(Lazy.findLazy(17, VisitAll));
}

TEST(MultiOnDiskHashTable, MembershipNeverReadsValues) {
  Table T;
  unsigned Reads = 0;
  std::vector<llvm::SmallVector<char>> Buffers;
  Buffers.reserve(8);
  for (unsigned I = 0; I != 8; ++I) {
    Buffers.push_back(makeTable({{I + 10, I + 100}, {1, 0}}));
    add(T, I, Buffers.back(), Reads);
  }
  // More than MaxTables must not trigger condensation or value decoding.
  EXPECT_TRUE(T.containsKey(1));
  EXPECT_TRUE(T.containsKey(10));
  EXPECT_TRUE(T.containsKey(17));
  EXPECT_FALSE(T.containsKey(99));
  EXPECT_EQ(Reads, 0u);

  // Membership also works with a merged table and later pending overrides.
  ASSERT_EQ(T.find(10), 100u);
  auto Override = makeTable({{99, 123}}, &T);
  Reads = 0;
  EXPECT_TRUE(add(T, 8, Override, Reads));
  EXPECT_TRUE(T.containsKey(99));
  EXPECT_TRUE(T.containsKey(10));
  EXPECT_FALSE(T.containsKey(1000));
  EXPECT_EQ(Reads, 0u);
}

TEST(MultiOnDiskHashTable, SparseLookupPreservesFirstValidResult) {
  Table Lazy, Merged;
  unsigned LazyReads = 0, MergedReads = 0;
  std::vector<llvm::SmallVector<char>> Buffers;
  Buffers.reserve(8);
  for (unsigned I = 0; I != 8; ++I) {
    Buffers.push_back(makeTable({{1, I == 0 ? 0 : I}, {I + 10, I + 100}}));
    add(Lazy, I, Buffers.back(), LazyReads);
    add(Merged, I, Buffers.back(), MergedReads);
  }
  EXPECT_EQ(Lazy.findLazy(1, isComplete), 1u);
  // Skip the invalid value, stop at the first valid value, and never decode
  // any unrelated key even with more than MaxTables providers.
  EXPECT_EQ(LazyReads, 2u);
  EXPECT_EQ(Merged.find(1), 1u);
  EXPECT_EQ(MergedReads, 16u);
  for (uint64_t Key : {1, 10, 17, 99})
    EXPECT_EQ(Lazy.findLazy(Key, isComplete), Merged.find(Key));
  EXPECT_FALSE(Lazy.findLazy(99, isComplete));

  auto Later = makeTable({{1, 99}, {99, 123}});
  EXPECT_FALSE(add(Lazy, 8, Later, LazyReads));
  add(Merged, 8, Later, MergedReads);
  EXPECT_EQ(Lazy.findLazy(1, isComplete), Merged.find(1));
  EXPECT_EQ(Lazy.findLazy(99, isComplete), 123u);
  EXPECT_EQ(Lazy.findLazy(99, isComplete), Merged.find(99));
}

TEST(MultiOnDiskHashTable, DenseLazyLookupsAvoidValueMaterialization) {
  Table T;
  unsigned Reads = 0;
  std::vector<llvm::SmallVector<char>> Buffers;
  Buffers.reserve(8);
  for (unsigned I = 0; I != 8; ++I) {
    Buffers.push_back(makeTable({{I + 10, I + 100}}));
    add(T, I, Buffers.back(), Reads);
  }
  // Repeated misses build a key-only index without decoding any values.
  for (unsigned I = 0; I != 32; ++I)
    EXPECT_FALSE(T.findLazy(999, isComplete));
  EXPECT_EQ(Reads, 0u);
  for (unsigned I = 0; I != 8; ++I)
    EXPECT_EQ(T.findLazy(I + 10, isComplete), I + 100);
  EXPECT_EQ(Reads, 8u);
}

TEST(MultiOnDiskHashTable, PrefixCollisionsAcrossGroupsAndLaterImports) {
  Table T;
  unsigned Reads = 0;
  std::vector<llvm::SmallVector<char>> Buffers;
  Buffers.reserve(130);
  for (unsigned I = 0; I != 129; ++I) {
    uint64_t Key = (uint64_t(I) << 32) | 17;
    Buffers.push_back(makeTable({{Key, I + 100}, {5, I + 1}}));
    add(T, I, Buffers.back(), Reads);
  }
  // All unique keys share both hash fragments, including the missing key.
  // The filter must never substitute a prefix match for an exact lookup.
  uint64_t Missing = (uint64_t(129) << 32) | 17;
  for (unsigned I = 0; I != 32; ++I)
    EXPECT_FALSE(T.findLazy(Missing, isComplete));
  EXPECT_EQ(Reads, 0u);
  EXPECT_EQ(T.findLazy(5, isComplete), 1u);
  for (unsigned I : {0, 63, 64, 127, 128})
    EXPECT_EQ(T.findLazy((uint64_t(I) << 32) | 17, isComplete), I + 100);
  Table Moved(std::move(T));
  Table Assigned;
  Assigned = std::move(Moved);
  auto Later = makeTable({{Missing, 1000}, {5, 999}});
  EXPECT_FALSE(add(Assigned, 129, Later, Reads));
  EXPECT_EQ(Assigned.findLazy(Missing, isComplete), 1000u);
  EXPECT_EQ(Assigned.findLazy(5, isComplete), 1u);
  // Switching back to the eager API discards the filter without changing IDs.
  EXPECT_EQ(Assigned.find(Missing), 1000u);
  EXPECT_EQ(Assigned.findLazy(5, isComplete), 1u);
}

TEST(MultiOnDiskHashTable, HashFragmentsFromDifferentKeysDoNotMatch) {
  Table Lazy, Eager;
  unsigned Reads = 0;
  std::vector<llvm::SmallVector<char>> Buffers;
  Buffers.reserve(8);
  for (unsigned I = 0; I != 8; ++I) {
    Buffers.push_back(
        makeTable({{(1u << 16) | 17, I + 100}, {(2u << 16) | 18, I + 200}}));
    add(Lazy, I, Buffers.back(), Reads);
    add(Eager, I, Buffers.back(), Reads);
  }
  uint64_t Missing = (2u << 16) | 17;
  // Both bitmaps admit every table, but their bits came from different keys.
  for (unsigned I = 0; I != 32; ++I)
    EXPECT_FALSE(Lazy.findLazy(Missing, isComplete));
  EXPECT_EQ(Reads, 0u);
  for (uint64_t Key : {(1u << 16) | 17, (2u << 16) | 18})
    EXPECT_EQ(Lazy.findLazy(Key, isComplete), Eager.find(Key));
  auto Later = makeTable({{Missing, 42}});
  add(Lazy, 8, Later, Reads);
  EXPECT_EQ(Lazy.findLazy(Missing, isComplete), 42u);
}

TEST(MultiOnDiskHashTable, SparseLookupHonorsPendingOverrides) {
  Table Base, Lazy, Eager;
  unsigned Reads = 0;
  std::vector<llvm::SmallVector<char>> Buffers;
  Buffers.reserve(8);
  for (unsigned I = 0; I != 5; ++I) {
    Buffers.push_back(makeTable({{1, I + 1}, {I + 10, I + 100}}));
    add(Base, I, Buffers.back(), Reads);
    add(Lazy, I, Buffers.back(), Reads);
    add(Eager, I, Buffers.back(), Reads);
  }
  // Generate a table replacing the five original providers. Lazy lookups
  // must discard the overridden providers before selecting a result.
  ASSERT_EQ(Base.find(1), 1u);
  for (unsigned I = 0; I != 32; ++I)
    EXPECT_FALSE(Lazy.findLazy(999, isComplete));
  EXPECT_EQ(Lazy.findLazy(1, isComplete), 1u);
  auto Override = makeTable({{1, 42}}, &Base);
  EXPECT_TRUE(add(Lazy, 5, Override, Reads));
  EXPECT_TRUE(add(Eager, 5, Override, Reads));
  EXPECT_EQ(Lazy.findLazy(1, isComplete), 42u);
  EXPECT_EQ(Lazy.findLazy(1, isComplete), Eager.find(1));
  EXPECT_EQ(Lazy.findLazy(14, isComplete), 104u);
}

TEST(MultiOnDiskHashTable, SparseLookupAfterCondensingAndMoving) {
  Table T;
  unsigned Reads = 0;
  std::vector<llvm::SmallVector<char>> Buffers;
  Buffers.reserve(8);
  for (unsigned I = 0; I != 5; ++I) {
    Buffers.push_back(makeTable({{1, I + 1}}));
    add(T, I, Buffers.back(), Reads);
  }
  ASSERT_EQ(T.find(1), 1u);
  auto Later = makeTable({{1, 42}, {2, 43}});
  add(T, 5, Later, Reads);
  Table Moved(std::move(T));
  Reads = 0;
  EXPECT_EQ(Moved.findLazy(1, isComplete), 1u);
  EXPECT_EQ(Reads, 0u);
  EXPECT_EQ(Moved.findLazy(2, isComplete), 43u);
}

} // namespace
