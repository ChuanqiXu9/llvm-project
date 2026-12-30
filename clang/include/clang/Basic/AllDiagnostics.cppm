module;
#include "LLVMMacros.h"

export module clang:Basic.AllDiagnostics;

export import std.compat;
export import :Basic.DiagnosticAST;
export import :Basic.DiagnosticAnalysis;
export import :Basic.DiagnosticCodeGen;
export import :Basic.DiagnosticComment;
export import :Basic.DiagnosticCrossTU;
export import :Basic.DiagnosticDriver;
export import :Basic.DiagnosticFrontend;
export import :Basic.DiagnosticInstallAPI;
export import :Basic.DiagnosticLex;
export import :Basic.DiagnosticParse;
export import :Basic.DiagnosticRefactoring;
export import :Basic.DiagnosticSema;
export import :Basic.DiagnosticSerialization;
export import :Basic.DiagnosticTrap;

//===--- AllDiagnostics.h - Aggregate Diagnostic headers --------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// Includes all the separate Diagnostic headers & some related helpers.
///
//===----------------------------------------------------------------------===//



export namespace clang {
template <size_t SizeOfStr, typename FieldType> class StringSizerHelper {
  static_assert(SizeOfStr <= FieldType(~0U), "Field too small!");

public:
  enum { Size = SizeOfStr };
};
} // end namespace clang

#define STR_SIZE(str, fieldTy)                                                 \
  clang::StringSizerHelper<sizeof(str) - 1, fieldTy>::Size

