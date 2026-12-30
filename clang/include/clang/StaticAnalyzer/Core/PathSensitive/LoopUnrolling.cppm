export module clang:StaticAnalyzer.Core.PathSensitive.LoopUnrolling;

export import std.compat;
export import llvm.core;
export import :Analysis.CFG;
export import :StaticAnalyzer.Core.PathSensitive.ExplodedGraph;
export import :StaticAnalyzer.Core.PathSensitive.ProgramState;

//===--- LoopUnrolling.h - Unroll loops -------------------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
/// \file
/// This header contains the declarations of functions which are used to decide
/// which loops should be completely unrolled and mark their corresponding
/// CFGBlocks. It is done by tracking a stack of loops in the ProgramState. This
/// way specific loops can be marked as completely unrolled. For considering a
/// loop to be completely unrolled it has to fulfill the following requirements:
/// - Currently only forStmts can be considered.
/// - The bound has to be known.
/// - The counter variable has not escaped before/in the body of the loop and
///   changed only in the increment statement corresponding to the loop. It also
///   has to be initialized by a literal in the corresponding initStmt.
/// - Does not contain goto, switch and returnStmt.
///
//===----------------------------------------------------------------------===//


export namespace clang {
namespace ento {

/// Memoizes the part of the loop unrolling decision that depends only on the
/// AST of a loop (as opposed to the path that reached it), so that the AST
/// matchers run once per loop instead of every time a path enters the loop.
struct LoopUnrollingCache {
  struct Entry {
    /// The loop counter reference, or null if the loop is not a candidate for
    /// complete unrolling.
    const DeclRefExpr *CounterVarRef = nullptr;
    unsigned MaxStep = 0;
  };
  /// The entry of a loop that is not a candidate for complete unrolling.
  static const Entry NotUnrollable;

  llvm::DenseMap<const Stmt *, Entry> Entries;
};

/// Returns if the given State indicates that is inside a completely unrolled
/// loop.
bool isUnrolledState(ProgramStateRef State);

/// Updates the stack of loops contained by the ProgramState.
ProgramStateRef updateLoopStack(const Stmt *LoopStmt, ASTContext &ASTCtx,
                                ExplodedNode *Pred, unsigned maxVisitOnPath,
                                LoopUnrollingCache &Cache);

/// Updates the given ProgramState. In current implementation it removes the top
/// element of the stack of loops.
ProgramStateRef processLoopEnd(const Stmt *LoopStmt, ProgramStateRef State);

} // end namespace ento
} // end namespace clang

