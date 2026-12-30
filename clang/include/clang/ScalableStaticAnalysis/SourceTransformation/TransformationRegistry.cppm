module;
#include "LLVMMacros.h"

export module clang:ScalableStaticAnalysis.SourceTransformation.TransformationRegistry;

export import std.compat;
export import llvm.core;
export import :ScalableStaticAnalysis.Core.WholeProgramAnalysis.WPASuite;
export import :ScalableStaticAnalysis.SourceTransformation.SourceEditEmitter;
export import :ScalableStaticAnalysis.SourceTransformation.Transformation;
export import :ScalableStaticAnalysis.SourceTransformation.TransformationReportEmitter;

//===- TransformationRegistry.h ---------------------------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Registry for Transformations, and some helper functions.
// To register a transformation, insert this code:
//
//   namespace clang::ssaf {
//   // NOLINTNEXTLINE(misc-use-internal-linkage)
//   volatile int MyTransformationAnchorSource = 0;
//   } // namespace clang::ssaf
//   static TransformationRegistry::Add<MyTransformation>
//     X("MyTransformation", "My awesome transformation");
//
// For a statically-linked transformation also extend the `AnchorSources`
// list in
// clang/include/clang/ScalableStaticAnalysis/SSAFBuiltinForceLinker.h
// (plugin-loaded transformations do not need an anchor — the dynamic loader
// runs every global ctor on load).
//
//===----------------------------------------------------------------------===//



export namespace clang::ssaf {

/// Check if a Transformation was registered with a given name.
bool isTransformationRegistered(llvm::StringRef Name);

/// Try to instantiate a Transformation with a given name.
/// This might return null if the construction of the desired Transformation
/// failed.
/// It's a fatal error if there is no transformation registered with the name.
std::unique_ptr<Transformation>
makeTransformation(llvm::StringRef Name, const WPASuite &Suite,
                   const SSAFOptions &Opts, SourceEditEmitter &Edits,
                   TransformationReportEmitter &Report);

/// Print the list of available Transformations.
void printAvailableTransformations(llvm::raw_ostream &OS);

// Registry for adding new Transformation implementations.
using TransformationRegistry =
    llvm::Registry<Transformation, const WPASuite &, const SSAFOptions &,
                   SourceEditEmitter &, TransformationReportEmitter &>;

} // namespace clang::ssaf

LLVM_DECLARE_REGISTRY_EX(CLANG_ABI_EXPORT, clang::ssaf::TransformationRegistry)

