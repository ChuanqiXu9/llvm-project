export module clang:ScalableStaticAnalysis.SourceTransformation.SourceEditEmitter;

export import std.compat;
export import :Tooling.Core.Replacement;

//===- SourceEditEmitter.h --------------------------------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Abstract accumulator for source edits.
//
//===----------------------------------------------------------------------===//



export namespace clang::ssaf {

class SourceEditEmitter {
public:
  virtual ~SourceEditEmitter() = default;

  virtual void addReplacement(clang::tooling::Replacement R) = 0;
};

} // namespace clang::ssaf

