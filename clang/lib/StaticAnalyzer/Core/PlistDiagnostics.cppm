module clang:impl.StaticAnalyzer.Core.PlistDiagnostics;

import std.compat;
import :CrossTU.CrossTranslationUnit;
import :Lex.Preprocessor;
import :StaticAnalyzer.Core.PathDiagnosticConsumers;

//==- PlistDiagnostics.h - Plist Diagnostics for Paths -------------*- C++ -*-//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//



namespace clang::ento {

void createPlistDiagnosticConsumerImpl(
    PathDiagnosticConsumerOptions DiagOpts, PathDiagnosticConsumers &C,
    const std::string &Output, const Preprocessor &PP,
    const cross_tu::CrossTranslationUnitContext &CTU,
    const MacroExpansionContext &MacroExpansions, bool SupportsMultipleFiles);

} // namespace clang::ento

