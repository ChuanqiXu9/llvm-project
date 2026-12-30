module;
#include "LLVMMacros.h"

export module clang:Frontend.MigratorOptions;

export import std.compat;

//===--- MigratorOptions.h - MigratorOptions Options ------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// This header contains the structures necessary for a front-end to specify
// various migration analysis.
//
//===----------------------------------------------------------------------===//



export namespace clang {

class MigratorOptions {
public:
  LLVM_PREFERRED_TYPE(bool)
  unsigned NoNSAllocReallocError : 1;
  LLVM_PREFERRED_TYPE(bool)
  unsigned NoFinalizeRemoval : 1;
  MigratorOptions() {
    NoNSAllocReallocError = 0;
    NoFinalizeRemoval = 0;
  }
};

}
