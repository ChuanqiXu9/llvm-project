module clang:impl.StaticAnalyzer.Checkers.Move;

import std.compat;
import :StaticAnalyzer.Core.PathSensitive.ProgramState;

//=== Move.h - Tracking moved-from objects. ------------------------*- C++ -*-//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Defines inter-checker API for the use-after-move checker. It allows
// dependent checkers to figure out if an object is in a moved-from state.
//
//===----------------------------------------------------------------------===//



namespace clang {
namespace ento {
namespace move {

/// Returns true if the object is known to have been recently std::moved.
bool isMovedFrom(ProgramStateRef State, const MemRegion *Region);

} // namespace move
} // namespace ento
} // namespace clang

