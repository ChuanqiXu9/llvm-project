module;
#include "LLVMMacros.h"

module clang:impl.CodeGen.CodeGenCLOptions;

import std.compat;
import llvm.core;
import llvm.ir;

//===----------------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//



extern "C++" {
#define LLVM_ADT_ARRAYREF_H
#define LLVM_ADT_BOOLORDEFAULT_H
#define LLVM_ADT_STRINGREF_H
#define LLVM_SUPPORT_ALLOCATOR_H
#define LLVM_SUPPORT_LIBRARYOPTIONSCONTEXT_H
#define OPTIONS_STRUCT_DECL
#include "CodeGenCLOptions.inc"
}

extern "C++" namespace llvm {
class LLVMContext;
} // namespace llvm

namespace clang::CodeGen {
const CodeGenCLOptions &getCodeGenCLOptions(const llvm::LLVMContext &Ctx);
} // namespace clang::CodeGen

