module clang:impl.CodeGen.SanitizerMetadata;

import std.compat;
import :AST.Type;
import :Basic.LLVM;
import :Basic.Sanitizers;
import :Basic.SourceLocation;

//===--- SanitizerMetadata.h - Metadata for sanitizers ----------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Class which emits metadata consumed by sanitizer instrumentation passes.
//
//===----------------------------------------------------------------------===//


extern "C++" namespace llvm {
class GlobalVariable;
class Instruction;
} // namespace llvm

namespace clang {
class VarDecl;

namespace CodeGen {

class CodeGenModule;

class SanitizerMetadata {
  SanitizerMetadata(const SanitizerMetadata &) = delete;
  void operator=(const SanitizerMetadata &) = delete;

  CodeGenModule &CGM;

public:
  SanitizerMetadata(CodeGenModule &CGM);
  void reportGlobal(llvm::GlobalVariable *GV, const VarDecl &D,
                    bool IsDynInit = false);
  void reportGlobal(llvm::GlobalVariable *GV, SourceLocation Loc,
                    StringRef Name, QualType Ty = {},
                    SanitizerMask NoSanitizeAttrMask = {},
                    bool IsDynInit = false);
  void disableSanitizerForGlobal(llvm::GlobalVariable *GV);
};
} // end namespace CodeGen
} // end namespace clang

