module clang:impl.StaticAnalyzer.Core.SarifDiagnostics;

import std.compat;
import :Lex.Preprocessor;
import :StaticAnalyzer.Core.PathDiagnosticConsumers;

//==- SarifDiagnostics.h - SARIF Diagnostics for Paths -------------*- C++ -*-//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//



namespace clang::ento {

void createSarifDiagnosticConsumerImpl(PathDiagnosticConsumerOptions DiagOpts,
                                       PathDiagnosticConsumers &C,
                                       const std::string &Output,
                                       const Preprocessor &PP);

} // namespace clang::ento

