export module clang:Sema.SemaNVPTX;

export import std.compat;
export import :AST.ASTFwd;
export import :Sema.SemaBase;

//===----- SemaNVPTX.h ----- NVPTX target-specific routines ---*- C++ -*---===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
/// \file
/// This file declares semantic analysis functions specific to NVPTX.
///
//===----------------------------------------------------------------------===//



export namespace clang {
class TargetInfo;

class SemaNVPTX : public SemaBase {
public:
  SemaNVPTX(Sema &S);

  bool CheckNVPTXBuiltinFunctionCall(const TargetInfo &TI, unsigned BuiltinID,
                                     CallExpr *TheCall);
};
} // namespace clang

