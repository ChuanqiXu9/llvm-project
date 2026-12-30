export module clang:Analysis.Analyses.LifetimeSafety.MovedLoans;

export import std.compat;
export import :Analysis.Analyses.LifetimeSafety.Facts;
export import :Analysis.Analyses.LifetimeSafety.LiveOrigins;
export import :Analysis.Analyses.LifetimeSafety.LoanPropagation;
export import :Analysis.Analyses.LifetimeSafety.Utils;
export import :Analysis.AnalysisDeclContext;
export import :Analysis.CFG;

//===- MovedLoans.h - Moved Loans Analysis -----------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// This file defines the MovedLoansAnalysis, a forward dataflow analysis that
// tracks which loans have been moved out of their original storage location
// at each program point.
//
//===----------------------------------------------------------------------===//


export namespace clang::lifetimes::internal {

// Map from a loan to an expression responsible for moving the borrowed storage.
using MovedLoansMap = utils::MapTy<LoanID, const Expr *>;

class MovedLoansAnalysis {
public:
  MovedLoansAnalysis(const CFG &C, AnalysisDeclContext &AC, FactManager &F,
                     const LoanPropagationAnalysis &LoanPropagation,
                     const LiveOriginsAnalysis &LiveOrigins,
                     const LoanManager &LoanMgr,
                     MovedLoansMap::Factory &MovedLoansMapFactory);
  ~MovedLoansAnalysis();

  MovedLoansMap getMovedLoans(ProgramPoint P) const;

private:
  class Impl;
  std::unique_ptr<Impl> PImpl;
};

} // namespace clang::lifetimes::internal

