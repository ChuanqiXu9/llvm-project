export module clang:ScalableStaticAnalysis.SourceTransformation.Transformation;

export import std.compat;
export import :AST.ASTConsumer;
export import :ScalableStaticAnalysis.Core.WholeProgramAnalysis.WPASuite;
export import :ScalableStaticAnalysis.SourceTransformation.SourceEditEmitter;
export import :ScalableStaticAnalysis.SourceTransformation.TransformationReportEmitter;

//===- Transformation.h -----------------------------------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Abstract base class for source transformations. A Transformation is an
// ASTConsumer that consumes a previously computed WPASuite.
//
//===----------------------------------------------------------------------===//



export namespace clang::ssaf {

class SSAFOptions;

class Transformation : public clang::ASTConsumer {
public:
  Transformation(const WPASuite &Suite, const SSAFOptions &Opts,
                 SourceEditEmitter &Edits, TransformationReportEmitter &Report)
      : Suite(Suite), Opts(Opts), Edits(Edits), Report(Report) {}

protected:
  const WPASuite &Suite;
  const SSAFOptions &Opts;
  SourceEditEmitter &Edits;
  TransformationReportEmitter &Report;
};

} // namespace clang::ssaf

