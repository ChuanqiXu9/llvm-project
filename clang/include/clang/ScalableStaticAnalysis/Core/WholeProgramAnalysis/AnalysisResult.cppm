export module clang:ScalableStaticAnalysis.Core.WholeProgramAnalysis.AnalysisResult;

export import std.compat;

//===- AnalysisResult.h -----------------------------------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Base class for all whole-program analysis results produced by AnalysisDriver.
// Concrete subclasses carry a static analysisName().
//
//===----------------------------------------------------------------------===//


export namespace clang::ssaf {

/// Base class for whole-program analysis results.
///
/// Concrete subclasses must provide:
///   static AnalysisName analysisName();
class AnalysisResult {
public:
  virtual ~AnalysisResult() = default;
};

} // namespace clang::ssaf

