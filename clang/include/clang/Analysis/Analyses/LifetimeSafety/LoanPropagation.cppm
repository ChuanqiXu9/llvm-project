export module clang:Analysis.Analyses.LifetimeSafety.LoanPropagation;

export import std.compat;
export import :Analysis.Analyses.LifetimeSafety.Facts;
export import :Analysis.Analyses.LifetimeSafety.Utils;
export import :Analysis.AnalysisDeclContext;
export import :Analysis.CFG;

//===- LoanPropagation.h - Loan Propagation Analysis -----------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// This file defines the LoanPropagationAnalysis, a forward dataflow analysis
// that tracks which loans each origin holds at each program point. Loans
// represent borrows of storage locations and are propagated through the
// program as pointers are copied or assigned.
//
//===----------------------------------------------------------------------===//


export namespace clang::lifetimes::internal {

// Using LLVM's immutable collections is efficient for dataflow analysis
// as it avoids deep copies during state transitions.
// TODO(opt): Consider using a bitset to represent the set of loans.
using LoanSet = utils::SetTy<LoanID>;
using OriginLoanMap = utils::MapTy<OriginID, LoanSet>;

class LoanPropagationAnalysis {
public:
  LoanPropagationAnalysis(const CFG &C, AnalysisDeclContext &AC, FactManager &F,
                          OriginLoanMap::Factory &OriginLoanMapFactory,
                          LoanSet::Factory &LoanSetFactory);
  ~LoanPropagationAnalysis();

  LoanSet getLoans(OriginID OID, ProgramPoint P) const;

  /// Builds the chain of origins through which a loan has propagated.
  ///
  /// Starting from the last fact of the block containing StartPoint, this
  /// function performs a DFS over CFG blocks to explore all reachable blocks.
  /// Within each block, facts are processed in reverse order.
  ///
  /// The traversal follows OriginFlowFacts backwards to reconstruct the
  /// sequence of origins through which the loan flowed, ending at the origin
  /// where the loan was originally issued.
  llvm::SmallVector<OriginID> buildOriginFlowChain(ProgramPoint StartPoint,
                                                   const OriginID StartOID,
                                                   const LoanID TargetLoan,
                                                   const CFG *Cfg) const;

  /// Like the above, starting from the used origin holding \p TargetLoan. The
  /// casts that load the used variable itself are left out.
  llvm::SmallVector<OriginID> buildOriginFlowChain(const Fact *F,
                                                   const LoanID TargetLoan,
                                                   const CFG *Cfg) const;

private:
  class Impl;
  std::unique_ptr<Impl> PImpl;
};

} // namespace clang::lifetimes::internal

