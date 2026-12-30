export module clang:ScalableStaticAnalysis.Core.SummaryData.SummaryData;

export import std.compat;

//===- SummaryData.h --------------------------------------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Base class for all whole-program analysis data built from
// LUSummary data. Carries no query API — all analysis-specific methods live
// on concrete subclasses.
//
//===----------------------------------------------------------------------===//


export namespace clang::ssaf {

/// Base class for whole-program analysis data.
class SummaryData {
public:
  virtual ~SummaryData() = default;
};

} // namespace clang::ssaf

