export module clang:Sema.SemaLoongArch;

export import std.compat;
export import :AST.ASTFwd;
export import :Sema.SemaBase;

//===-- SemaLoongArch.h -- LoongArch target-specific routines --*- C++ -*--===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
/// \file
/// This file declares semantic analysis functions specific to LoongArch.
///
//===----------------------------------------------------------------------===//



export namespace clang {
class TargetInfo;

class SemaLoongArch : public SemaBase {
public:
  SemaLoongArch(Sema &S);

  bool CheckLoongArchBuiltinFunctionCall(const TargetInfo &TI,
                                         unsigned BuiltinID, CallExpr *TheCall);
};
} // namespace clang

