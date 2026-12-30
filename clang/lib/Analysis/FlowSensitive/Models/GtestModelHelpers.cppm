module clang:impl.Analysis.FlowSensitive.Models.GtestModelHelpers;

import std.compat;
import :AST.Expr;
import :AST.ExprCXX;
import :ASTMatchers.ASTMatchers;
import :Analysis.FlowSensitive.DataflowEnvironment;
import :Analysis.FlowSensitive.StorageLocation;

//===-- GtestModelHelpers.h -------------------------------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
//  This file defines helpers for handling gtest constructs in dataflow models.
//
//===----------------------------------------------------------------------===//



namespace clang {
namespace dataflow {
namespace gtest {
void transferAssertionResultExpectationOperatorBoolCall(
    const CXXMemberCallExpr *Expr, Environment &Env,
    llvm::function_ref<StorageLocation &(RecordStorageLocation &)> GetOk);

clang::ast_matchers::StatementMatcher
isAssertionResultExpectationOperatorBoolCall();
} // namespace gtest
} // namespace dataflow
} // namespace clang

