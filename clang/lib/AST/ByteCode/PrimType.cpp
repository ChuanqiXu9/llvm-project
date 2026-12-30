module;
#include "LLVMMacros.h"
#include "ByteCodeMacros.h"

module clang:impl.AST.ByteCode.PrimType.tu;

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
import :impl.AST.ByteCode.MemberPointer;
import :impl.AST.ByteCode.Pointer;
import :impl.AST.ByteCode.PrimType;
import :impl.AST.ByteCode.Primitives;
import :impl.AST.ByteCode.Reflect;
import :impl.AST.ByteCode.Source;
import :impl.AST.ByteCode.State;
import :impl.AST.ExprConstShared;

//===--- PrimType.cpp - Types for the constexpr VM --------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//


using namespace clang;
using namespace clang::interp;

namespace clang {
namespace interp {

size_t primSize(PrimType Type) {
  TYPE_SWITCH(Type, return sizeof(T));
  llvm_unreachable("not a primitive type");
}

} // namespace interp
} // namespace clang
