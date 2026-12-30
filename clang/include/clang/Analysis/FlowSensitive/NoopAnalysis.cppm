export module clang:Analysis.FlowSensitive.NoopAnalysis;

export import std.compat;
export import :AST.ASTContext;
export import :Analysis.CFG;
export import :Analysis.FlowSensitive.DataflowAnalysis;
export import :Analysis.FlowSensitive.DataflowEnvironment;
export import :Analysis.FlowSensitive.NoopLattice;

//===-- NoopAnalysis.h ------------------------------------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
//  This file defines a NoopAnalysis class that just uses the builtin transfer.
//
//===----------------------------------------------------------------------===//



export namespace clang {
namespace dataflow {

class NoopAnalysis : public DataflowAnalysis<NoopAnalysis, NoopLattice> {
public:
  NoopAnalysis(ASTContext &Context)
      : DataflowAnalysis<NoopAnalysis, NoopLattice>(Context) {}

  NoopAnalysis(ASTContext &Context, DataflowAnalysisOptions Options)
      : DataflowAnalysis<NoopAnalysis, NoopLattice>(Context, Options) {}

  static NoopLattice initialElement() { return {}; }

  void transfer(const CFGElement &E, NoopLattice &L, Environment &Env) {}
};

} // namespace dataflow
} // namespace clang

