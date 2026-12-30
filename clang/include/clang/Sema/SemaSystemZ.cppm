export module clang:Sema.SemaSystemZ;

export import std.compat;
export import :AST.ASTFwd;
export import :Sema.SemaBase;

//===----- SemaSystemZ.h -- SystemZ target-specific routines --*- C++ -*---===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
/// \file
/// This file declares semantic analysis functions specific to SystemZ.
///
//===----------------------------------------------------------------------===//



export namespace clang {
class SemaSystemZ : public SemaBase {
public:
  SemaSystemZ(Sema &S);

  bool CheckSystemZBuiltinFunctionCall(unsigned BuiltinID, CallExpr *TheCall);
};
} // namespace clang

