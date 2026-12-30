export module clang:StaticAnalyzer.Core.PathSensitive.LoopWidening;

export import std.compat;
export import :Analysis.CFG;
export import :StaticAnalyzer.Core.PathSensitive.ProgramState;

//===--- LoopWidening.h - Widen loops ---------------------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
/// \file
/// This header contains the declarations of functions which are used to widen
/// loops which do not otherwise exit. The widening is done by invalidating
/// anything which might be modified by the body of the loop.
///
//===----------------------------------------------------------------------===//



export namespace clang {
namespace ento {

/// Get the states that result from widening the loop.
///
/// Widen the loop by invalidating anything that might be modified
/// by the loop body in any iteration.
ProgramStateRef getWidenedLoopState(ProgramStateRef PrevState,
                                    const StackFrame *SF, unsigned BlockCount,
                                    ConstCFGElementRef Elem);

} // end namespace ento
} // end namespace clang

