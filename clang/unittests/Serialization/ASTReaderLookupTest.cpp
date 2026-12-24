//===- ASTReaderLookupTest.cpp - Lookup table decoding tests ---------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "../../lib/Serialization/ASTReaderInternals.h"
#include "llvm/Support/LEB128.h"
#include "gtest/gtest.h"
#include <limits>

using namespace clang::serialization::reader;

namespace {

TEST(ASTReaderLookup, SingleByteLengths) {
  for (unsigned KeyLen = 0; KeyLen < 128; ++KeyLen) {
    for (unsigned DataLen = 0; DataLen < 128; ++DataLen) {
      const unsigned char Bytes[] = {static_cast<unsigned char>(KeyLen),
                                     static_cast<unsigned char>(DataLen)};
      const unsigned char *Ptr = Bytes;
      EXPECT_EQ(DeclInfoLookupTrait::ReadKeyDataLength(Ptr),
                std::make_pair(KeyLen, DataLen));
      EXPECT_EQ(Ptr, Bytes + 2);
    }
  }
}

TEST(ASTReaderLookup, MultiByteAndPaddedLengths) {
  for (uint64_t KeyLen : {0ULL, 127ULL, 128ULL, 16383ULL, 16384ULL,
                          0xffffffffULL, 0x100000000ULL}) {
    for (uint64_t DataLen : {0ULL, 127ULL, 128ULL, 16383ULL, 16384ULL,
                             0xffffffffULL, 0x100000000ULL}) {
      for (unsigned PadTo : {0, 2, 10}) {
        unsigned char Bytes[32];
        unsigned KeyBytes = llvm::encodeULEB128(KeyLen, Bytes, PadTo);
        unsigned DataBytes =
            llvm::encodeULEB128(DataLen, Bytes + KeyBytes, PadTo);
        const unsigned char *Ptr = Bytes;
        // Preserve the existing unsigned conversion even for large lengths.
        EXPECT_EQ(DeclInfoLookupTrait::ReadKeyDataLength(Ptr),
                  std::make_pair(unsigned(KeyLen), unsigned(DataLen)));
        EXPECT_EQ(Ptr, Bytes + KeyBytes + DataBytes);
      }
    }
  }
}

TEST(ASTReaderLookup, LengthOverflowStillDiagnosed) {
  unsigned char Bytes[32];
  Bytes[0] = 1;
  unsigned Size =
      llvm::encodeULEB128(std::numeric_limits<uint64_t>::max(), Bytes + 1);
  Bytes[Size] = 2; // Set a bit beyond the 64-bit ULEB value.
  const unsigned char *Ptr = Bytes;
  EXPECT_DEATH(DeclInfoLookupTrait::ReadKeyDataLength(Ptr),
               "uleb128 too big for uint64");
  Ptr = Bytes + 1;
  EXPECT_DEATH(DeclInfoLookupTrait::ReadKeyDataLength(Ptr),
               "uleb128 too big for uint64");
}

} // namespace
