module;
#include "LLVMMacros.h"

export module clang:Basic.CFProtectionOptions;

export import std.compat;
export import llvm.core;

//===--- CFProtectionOptions.h ----------------------------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
//  This file defines constants for -fcf-protection and other related flags.
//
//===----------------------------------------------------------------------===//



export namespace clang {

enum class CFBranchLabelSchemeKind {
  Default,
#define CF_BRANCH_LABEL_SCHEME(Kind, FlagVal) Kind,
#include "clang/Basic/CFProtectionOptions.def"
};

inline const char *
getCFBranchLabelSchemeFlagVal(const CFBranchLabelSchemeKind Scheme) {
#define CF_BRANCH_LABEL_SCHEME(Kind, FlagVal)                                  \
  if (Scheme == CFBranchLabelSchemeKind::Kind)                                 \
    return #FlagVal;
#include "clang/Basic/CFProtectionOptions.def"

  llvm::report_fatal_error("invalid scheme");
}

} // namespace clang

