//===- BitstreamReaderTest.cpp - Tests for BitstreamReader ----------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "llvm/Bitstream/BitstreamReader.h"
#include "llvm/ADT/STLExtras.h"
#include "llvm/Bitstream/BitstreamWriter.h"
#include "gtest/gtest.h"
#include <algorithm>
#include <iterator>
#include <limits>
#include <string>

using namespace llvm;

namespace {

TEST(BitstreamReaderTest, AtEndOfStream) {
  uint8_t Bytes[4] = {
    0x00, 0x01, 0x02, 0x03
  };
  BitstreamCursor Cursor(Bytes);

  EXPECT_FALSE(Cursor.AtEndOfStream());
  Expected<SimpleBitstreamCursor::word_t> MaybeRead = Cursor.Read(8);
  EXPECT_TRUE((bool)MaybeRead);
  EXPECT_FALSE(Cursor.AtEndOfStream());
  MaybeRead = Cursor.Read(24);
  EXPECT_TRUE((bool)MaybeRead);
  EXPECT_TRUE(Cursor.AtEndOfStream());

  EXPECT_FALSE(Cursor.JumpToBit(0));
  EXPECT_FALSE(Cursor.AtEndOfStream());

  EXPECT_FALSE(Cursor.JumpToBit(32));
  EXPECT_TRUE(Cursor.AtEndOfStream());
}

TEST(BitstreamReaderTest, AtEndOfStreamJump) {
  uint8_t Bytes[4] = {
    0x00, 0x01, 0x02, 0x03
  };
  BitstreamCursor Cursor(Bytes);

  EXPECT_FALSE(Cursor.JumpToBit(32));
  EXPECT_TRUE(Cursor.AtEndOfStream());
}

TEST(BitstreamReaderTest, AtEndOfStreamEmpty) {
  BitstreamCursor Cursor(ArrayRef<uint8_t>{});

  EXPECT_TRUE(Cursor.AtEndOfStream());
}

TEST(BitstreamReaderTest, getCurrentByteNo) {
  uint8_t Bytes[] = {0x00, 0x01, 0x02, 0x03};
  SimpleBitstreamCursor Cursor(Bytes);

  for (unsigned I = 0, E = 32; I != E; ++I) {
    EXPECT_EQ(I / 8, Cursor.getCurrentByteNo());
    Expected<SimpleBitstreamCursor::word_t> MaybeRead = Cursor.Read(1);
    EXPECT_TRUE((bool)MaybeRead);
  }
  EXPECT_EQ(4u, Cursor.getCurrentByteNo());
}

TEST(BitstreamReaderTest, getPointerToByte) {
  uint8_t Bytes[] = {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07};
  SimpleBitstreamCursor Cursor(Bytes);

  for (unsigned I = 0, E = 8; I != E; ++I) {
    EXPECT_EQ(Bytes + I, Cursor.getPointerToByte(I, 1));
  }
}

TEST(BitstreamReaderTest, getPointerToBit) {
  uint8_t Bytes[] = {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07};
  SimpleBitstreamCursor Cursor(Bytes);

  for (unsigned I = 0, E = 8; I != E; ++I) {
    EXPECT_EQ(Bytes + I, Cursor.getPointerToBit(I * 8, 1));
  }
}

TEST(BitstreamReaderTest, readRecordWithBlobWhileStreaming) {
  SmallVector<uint8_t, 1> BlobData;
  for (unsigned I = 0, E = 1024; I != E; ++I)
    BlobData.push_back(I);

  // Try a bunch of different sizes.
  const unsigned Magic = 0x12345678;
  const unsigned BlockID = bitc::FIRST_APPLICATION_BLOCKID;
  const unsigned RecordID = 1;
  for (unsigned I = 0, BlobSize = 0, E = BlobData.size(); BlobSize < E;
       BlobSize += ++I) {
    StringRef BlobIn((const char *)BlobData.begin(), BlobSize);

    // Write the bitcode.
    SmallVector<char, 1> Buffer;
    unsigned AbbrevID;
    {
      BitstreamWriter Stream(Buffer);
      Stream.Emit(Magic, 32);
      Stream.EnterSubblock(BlockID, 3);

      auto Abbrev = std::make_shared<BitCodeAbbrev>();
      Abbrev->Add(BitCodeAbbrevOp(RecordID));
      Abbrev->Add(BitCodeAbbrevOp(BitCodeAbbrevOp::Blob));
      AbbrevID = Stream.EmitAbbrev(std::move(Abbrev));
      unsigned Record[] = {RecordID};
      Stream.EmitRecordWithBlob(AbbrevID, ArrayRef(Record), BlobIn);

      Stream.ExitBlock();
    }

    // Stream the buffer into the reader.
    BitstreamCursor Stream(
        ArrayRef<uint8_t>((const uint8_t *)Buffer.begin(), Buffer.size()));

    // Header.  Included in test so that we can run llvm-bcanalyzer to debug
    // when there are problems.
    Expected<SimpleBitstreamCursor::word_t> MaybeRead = Stream.Read(32);
    ASSERT_TRUE((bool)MaybeRead);
    ASSERT_EQ(Magic, MaybeRead.get());

    // Block.
    Expected<BitstreamEntry> MaybeEntry =
        Stream.advance(BitstreamCursor::AF_DontAutoprocessAbbrevs);
    ASSERT_TRUE((bool)MaybeEntry);
    BitstreamEntry Entry = MaybeEntry.get();
    ASSERT_EQ(BitstreamEntry::SubBlock, Entry.Kind);
    ASSERT_EQ(BlockID, Entry.ID);
    ASSERT_FALSE(Stream.EnterSubBlock(BlockID));

    // Abbreviation.
    MaybeEntry = Stream.advance();
    ASSERT_TRUE((bool)MaybeEntry);
    Entry = MaybeEntry.get();
    ASSERT_EQ(BitstreamEntry::Record, Entry.Kind);
    ASSERT_EQ(AbbrevID, Entry.ID);

    // Record.
    StringRef BlobOut;
    SmallVector<uint64_t, 1> Record;
    Expected<unsigned> MaybeRecord =
        Stream.readRecord(Entry.ID, Record, &BlobOut);
    ASSERT_TRUE((bool)MaybeRecord);
    ASSERT_EQ(RecordID, MaybeRecord.get());
    EXPECT_TRUE(Record.empty());
    EXPECT_EQ(BlobIn, BlobOut);
  }
}

TEST(BitstreamReaderTest, VBRRecordsAppendAllValues) {
  for (unsigned Width : {0, 2, 6, 16, 32}) {
    for (unsigned Count : {0, 1, 7, 65}) {
      SmallVector<uint64_t> Input;
      for (unsigned I = 0; I != Count; ++I)
        Input.push_back(I % 2 ? std::numeric_limits<uint64_t>::max() : I);
      SmallVector<char> Buffer;
      {
        BitstreamWriter W(Buffer);
        unsigned Abbrev = 0;
        if (Width) {
          W.EnterSubblock(bitc::FIRST_APPLICATION_BLOCKID, 3);
          auto A = std::make_shared<BitCodeAbbrev>();
          A->Add(BitCodeAbbrevOp(71));
          A->Add(BitCodeAbbrevOp(BitCodeAbbrevOp::Array));
          A->Add(BitCodeAbbrevOp(BitCodeAbbrevOp::VBR, Width));
          Abbrev = W.EmitAbbrev(A);
        }
        W.EmitRecord(71, Input, Abbrev);
        if (Width)
          W.ExitBlock();
        W.FlushToWord();
      }
      BitstreamCursor C(StringRef(Buffer.data(), Buffer.size()));
      auto E = C.advance();
      ASSERT_TRUE(bool(E));
      if (Width) {
        ASSERT_EQ(E->Kind, BitstreamEntry::SubBlock);
        ASSERT_FALSE(C.EnterSubBlock(E->ID));
        E = C.advance();
        ASSERT_TRUE(bool(E));
      }
      ASSERT_EQ(E->Kind, BitstreamEntry::Record);
      SmallVector<uint64_t, 1> Output{999};
      auto Code = C.readRecord(E->ID, Output);
      ASSERT_TRUE(bool(Code));
      EXPECT_EQ(*Code, 71u);
      ASSERT_EQ(Output.size(), Input.size() + 1);
      EXPECT_EQ(Output.front(), 999u);
      EXPECT_EQ(ArrayRef(Output).drop_front(), ArrayRef(Input));
    }
  }
}

TEST(BitstreamReaderTest, FailedVBRRecordsRetainDecodedPrefix) {
  for (bool Abbreviated : {false, true}) {
    for (bool Truncate : {false, true}) {
      SmallVector<char> Buffer;
      uint64_t GarbageStart;
      {
        BitstreamWriter W(Buffer);
        unsigned Abbrev = bitc::UNABBREV_RECORD;
        if (Abbreviated) {
          W.EnterSubblock(bitc::FIRST_APPLICATION_BLOCKID, 3);
          auto A = std::make_shared<BitCodeAbbrev>();
          A->Add(BitCodeAbbrevOp(71));
          A->Add(BitCodeAbbrevOp(BitCodeAbbrevOp::Array));
          A->Add(BitCodeAbbrevOp(BitCodeAbbrevOp::VBR, 6));
          Abbrev = W.EmitAbbrev(A);
        }
        W.EmitCode(Abbrev);
        if (!Abbreviated)
          W.EmitVBR(71, 6);
        W.EmitVBR(3, 6);
        W.EmitVBR64(17, 6);
        W.EmitVBR64(12345, 6);
        GarbageStart = W.GetCurrentBitNo();
        // Thirteen continuation groups exceed the 64-bit VBR limit.
        for (unsigned I = 0; I != 13; ++I)
          W.Emit(63, 6);
        if (Abbreviated)
          W.ExitBlock();
        W.FlushToWord();
      }
      if (Truncate)
        Buffer.resize((GarbageStart + 8) / 8);
      BitstreamCursor C(StringRef(Buffer.data(), Buffer.size()));
      auto E = C.advance();
      ASSERT_TRUE(bool(E));
      if (Abbreviated) {
        ASSERT_EQ(E->Kind, BitstreamEntry::SubBlock);
        ASSERT_FALSE(C.EnterSubBlock(E->ID));
        E = C.advance();
        ASSERT_TRUE(bool(E));
      }
      ASSERT_EQ(E->Kind, BitstreamEntry::Record);
      // The scalar decoder defines the failure message and cursor position.
      BitstreamCursor Reference = C;
      if (!Abbreviated) {
        auto Code = Reference.ReadVBR(6);
        ASSERT_TRUE(bool(Code));
        ASSERT_EQ(*Code, 71u);
      }
      auto Count = Reference.ReadVBR(6);
      ASSERT_TRUE(bool(Count));
      ASSERT_EQ(*Count, 3u);
      for (uint64_t Expected : {17u, 12345u}) {
        auto Value = Reference.ReadVBR64(6);
        ASSERT_TRUE(bool(Value));
        ASSERT_EQ(*Value, Expected);
      }
      auto Failure = Reference.ReadVBR64(6);
      ASSERT_FALSE(bool(Failure));
      std::string Message = toString(Failure.takeError());
      SmallVector<uint64_t, 1> Output{999};
      auto Code = C.readRecord(E->ID, Output);
      ASSERT_FALSE(bool(Code));
      EXPECT_EQ(toString(Code.takeError()), Message);
      EXPECT_EQ(C.GetCurrentBitNo(), Reference.GetCurrentBitNo());
      EXPECT_EQ(ArrayRef(Output), ArrayRef<uint64_t>({999, 17, 12345}));
    }
  }
}

TEST(BitstreamReaderTest, shortRead) {
  uint8_t Bytes[] = {8, 7, 6, 5, 4, 3, 2, 1};
  for (unsigned I = 1; I != 8; ++I) {
    SimpleBitstreamCursor Cursor(ArrayRef<uint8_t>(Bytes, I));
    Expected<SimpleBitstreamCursor::word_t> MaybeRead = Cursor.Read(8);
    ASSERT_TRUE((bool)MaybeRead);
    EXPECT_EQ(8ull, MaybeRead.get());
  }
}

TEST(BitstreamReaderTest, BufferedAndCrossWordReads) {
  using Word = SimpleBitstreamCursor::word_t;
  constexpr unsigned WordBits = sizeof(Word) * 8;
  uint8_t Bytes[3 * sizeof(Word) + 1];
  for (unsigned I = 0; I != sizeof(Bytes); ++I)
    Bytes[I] = I * 73 + 19;

  for (unsigned Offset = 0; Offset != 2 * WordBits; ++Offset) {
    for (unsigned Width = 1; Width <= WordBits; ++Width) {
      SimpleBitstreamCursor Cursor(Bytes);
      ASSERT_FALSE(Cursor.JumpToBit(Offset));
      Word Expected = 0;
      for (unsigned Bit = 0; Bit != Width; ++Bit) {
        unsigned Position = Offset + Bit;
        Expected |= Word((Bytes[Position / 8] >> (Position % 8)) & 1) << Bit;
      }
      auto Value = Cursor.Read(Width);
      ASSERT_TRUE(bool(Value));
      EXPECT_EQ(*Value, Expected);
      EXPECT_EQ(Cursor.GetCurrentBitNo(), Offset + Width);
      auto Next = Cursor.Read(1);
      ASSERT_TRUE(bool(Next));
      unsigned Position = Offset + Width;
      EXPECT_EQ(*Next, (Bytes[Position / 8] >> (Position % 8)) & 1u);
    }
  }
}

TEST(BitstreamReaderTest, VBRAtEveryWordOffset) {
  constexpr unsigned WordBits = sizeof(SimpleBitstreamCursor::word_t) * 8;
  for (unsigned Offset = 0; Offset != WordBits; ++Offset) {
    for (unsigned Width = 2; Width <= 32; ++Width) {
      SmallVector<char> Bytes;
      BitstreamWriter Writer(Bytes);
      for (unsigned I = 0; I != Offset; ++I)
        Writer.Emit(0, 1);
      uint64_t Values[] = {0,
                           1,
                           127,
                           128,
                           0xffffffff,
                           0x100000000,
                           std::numeric_limits<uint64_t>::max()};
      for (uint64_t Value : Values)
        Writer.EmitVBR64(Value, Width);
      uint64_t End = Writer.GetCurrentBitNo();
      Writer.FlushToWord();
      SimpleBitstreamCursor Cursor(StringRef(Bytes.data(), Bytes.size()));
      ASSERT_FALSE(Cursor.JumpToBit(Offset));
      for (uint64_t Expected : Values) {
        auto Value = Cursor.ReadVBR64(Width);
        ASSERT_TRUE(bool(Value));
        EXPECT_EQ(*Value, Expected);
      }
      EXPECT_EQ(Cursor.GetCurrentBitNo(), End);
    }
  }
}

static_assert(std::is_trivially_copyable_v<BitCodeAbbrevOp>,
              "trivially copyable");

} // end anonymous namespace
