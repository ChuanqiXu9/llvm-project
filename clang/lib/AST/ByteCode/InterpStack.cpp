module;
#include "LLVMMacros.h"
#include "ByteCodeMacros.h"

module clang:impl.AST.ByteCode.InterpStack.tu;

import std.compat;
import llvm.core;
import :AST.APValue;
import :AST.ASTContext;
import :AST.ASTDiagnostic;
import :AST.Attr;
import :AST.CharUnits;
import :AST.ComparisonCategories;
import :AST.Decl;
import :AST.DeclBase;
import :AST.DeclCXX;
import :AST.Expr;
import :AST.OptionalDiagnostic;
import :AST.Reflection;
import :AST.Stmt;
import :AST.TypeBase;
import :Basic.BuiltinTraits;
import :impl.AST.ByteCode.Block;
import :impl.AST.ByteCode.Boolean;
import :impl.AST.ByteCode.Char;
import :impl.AST.ByteCode.DeclOrExpr;
import :impl.AST.ByteCode.Descriptor;
import :impl.AST.ByteCode.FixedPoint;
import :impl.AST.ByteCode.Floating;
import :impl.AST.ByteCode.Function;
import :impl.AST.ByteCode.InitMap;
import :impl.AST.ByteCode.Integral;
import :impl.AST.ByteCode.IntegralAP;
import :impl.AST.ByteCode.InterpStack;
import :impl.AST.ByteCode.MemberPointer;
import :impl.AST.ByteCode.Pointer;
import :impl.AST.ByteCode.PrimType;
import :impl.AST.ByteCode.Primitives;
import :impl.AST.ByteCode.Reflect;
import :impl.AST.ByteCode.Source;
import :impl.AST.ByteCode.State;
import :impl.AST.ExprConstShared;

//===--- InterpStack.cpp - Stack implementation for the VM ------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//


using namespace clang;
using namespace clang::interp;

InterpStack::~InterpStack() {
  if (Chunk && Chunk->Next)
    std::free(Chunk->Next);
  if (Chunk)
    std::free(Chunk);
}

// We keep the last chunk around to reuse.
void InterpStack::clear() {
  for (PrimType Item : llvm::reverse(ItemTypes)) {
    TYPE_SWITCH(Item, { this->discard<T>(); });
  }
  assert(ItemTypes.empty());
  assert(empty());
}

void InterpStack::clearTo(size_t NewSize) {
  if (NewSize == 0)
    return clear();
  if (NewSize == size())
    return;

  assert(NewSize <= size());
  for (PrimType Item : llvm::reverse(ItemTypes)) {
    TYPE_SWITCH(Item, { this->discard<T>(); });

    if (size() == NewSize)
      break;
  }

  // Note: discard() above already removed the types from ItemTypes.
  assert(size() == NewSize);
}

// The "slow" part of peekData().
void *InterpStack::peekDataSlow(size_t Size) const {
  StackChunk *Ptr = Chunk;
  while (Size > Ptr->size()) {
    Size -= Ptr->size();
    Ptr = Ptr->Prev;
    assert(Ptr && "Offset too large");
  }

  return reinterpret_cast<void *>(Ptr->start() + Ptr->Size - Size);
}

// The "slow" part of shrink().
void InterpStack::shrinkSlow(size_t Size) {
  while (Size > Chunk->size()) {
    Size -= Chunk->size();
    if (Chunk->Next) {
      std::free(Chunk->Next);
      Chunk->Next = nullptr;
    }
    Chunk->Size = 0;
    Chunk = Chunk->Prev;
    assert(Chunk && "Offset too large");
  }

  Chunk->Size -= Size;
  StackSize -= Size;
}

void InterpStack::dump() const {
  llvm::errs() << "Items: " << ItemTypes.size() << ". Size: " << size() << '\n';
  if (ItemTypes.empty())
    return;

  size_t Index = 0;
  size_t Offset = 0;

  // The type of the item on the top of the stack is inserted to the back
  // of the vector, so the iteration has to happen backwards.
  for (PrimType Item : llvm::reverse(ItemTypes)) {
    Offset += align(primSize(Item));

    llvm::errs() << Index << '/' << Offset << ": ";
    TYPE_SWITCH(Item, {
      const T &V = peek<T>(Offset);
      llvm::errs() << V;
    });
    llvm::errs() << '\n';

    ++Index;
  }
}

void InterpStack::discardSlow() {
  assert(!empty());

  TYPE_SWITCH(ItemTypes.back(), { discard<T>(); });
}
