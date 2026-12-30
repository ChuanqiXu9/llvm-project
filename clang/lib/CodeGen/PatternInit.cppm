module clang:impl.CodeGen.PatternInit;

import std.compat;

//===- PatternInit - Pattern initialization ---------------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//


extern "C++" namespace llvm {
class Constant;
class Type;
} // namespace llvm

namespace clang {
namespace CodeGen {

class CodeGenModule;

llvm::Constant *initializationPatternFor(CodeGenModule &, llvm::Type *);

} // end namespace CodeGen
} // end namespace clang

