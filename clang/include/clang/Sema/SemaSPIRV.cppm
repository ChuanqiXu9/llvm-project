export module clang:Sema.SemaSPIRV;

export import std.compat;
export import :AST.ASTFwd;
export import :Sema.SemaBase;

//===----- SemaSPIRV.h ----- Semantic Analysis for SPIRV constructs--------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
/// \file
/// This file declares semantic analysis for SPIRV constructs.
///
//===----------------------------------------------------------------------===//



export namespace clang {
class SemaSPIRV : public SemaBase {
public:
  SemaSPIRV(Sema &S);

  bool CheckSPIRVBuiltinFunctionCall(const TargetInfo &TI, unsigned BuiltinID,
                                     CallExpr *TheCall);
};
} // namespace clang

