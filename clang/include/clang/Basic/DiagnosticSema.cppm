module;
#include "LLVMMacros.h"

export module clang:Basic.DiagnosticSema;

export import std.compat;
export import :Basic.Diagnostic;

//===--- DiagnosticSema.h - Diagnostics for libsema -------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//


#include "clang/Basic/DiagnosticSemaInterface.inc"

