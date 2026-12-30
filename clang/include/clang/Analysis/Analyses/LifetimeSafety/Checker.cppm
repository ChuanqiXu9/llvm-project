export module clang:Analysis.Analyses.LifetimeSafety.Checker;

export import std.compat;
export import :Analysis.Analyses.LifetimeSafety.Facts;
export import :Analysis.Analyses.LifetimeSafety.LifetimeSafety;
export import :Analysis.Analyses.LifetimeSafety.LiveOrigins;
export import :Analysis.Analyses.LifetimeSafety.LoanPropagation;

//===- Checker.h - C++ Lifetime Safety Analysis -*----------- C++-*-=========//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// This file defines and enforces the lifetime safety policy. It detects
// use-after-free errors by examining loan expiration points and checking if
// any live origins hold the expired loans.
//
//===----------------------------------------------------------------------===//



export namespace clang::lifetimes::internal {

/// Runs the lifetime checker, which detects use-after-free errors by
/// examining loan expiration points and checking if any live origins hold
/// the expired loan.
void runLifetimeChecker(const LoanPropagationAnalysis &LoanPropagation,
                        const MovedLoansAnalysis &MovedLoans,
                        const LiveOriginsAnalysis &LiveOrigins,
                        FactManager &FactMgr, AnalysisDeclContext &ADC,
                        LifetimeSafetySemaHelper *SemaHelper,
                        const LifetimeSafetyOpts &LSOpts);

} // namespace clang::lifetimes::internal

