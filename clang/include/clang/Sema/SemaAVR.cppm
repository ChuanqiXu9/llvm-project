export module clang:Sema.SemaAVR;

export import std.compat;
export import :AST.ASTFwd;
export import :Sema.SemaBase;

//===----- SemaAVR.h ------- AVR target-specific routines -----*- C++ -*---===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
/// \file
/// This file declares semantic analysis functions specific to AVR.
///
//===----------------------------------------------------------------------===//



export namespace clang {
class ParsedAttr;

class SemaAVR : public SemaBase {
public:
  SemaAVR(Sema &S);

  void handleInterruptAttr(Decl *D, const ParsedAttr &AL);
  void handleSignalAttr(Decl *D, const ParsedAttr &AL);
};

} // namespace clang

