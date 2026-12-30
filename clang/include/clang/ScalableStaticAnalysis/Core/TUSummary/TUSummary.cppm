export module clang:ScalableStaticAnalysis.Core.TUSummary.TUSummary;

export import std.compat;
export import llvm.core;
export import :ScalableStaticAnalysis.Core.Model.BuildNamespace;
export import :ScalableStaticAnalysis.Core.Model.EntityId;
export import :ScalableStaticAnalysis.Core.Model.EntityIdTable;
export import :ScalableStaticAnalysis.Core.Model.EntityLinkage;
export import :ScalableStaticAnalysis.Core.Model.SummaryName;
export import :ScalableStaticAnalysis.Core.TUSummary.EntitySummary;

//===- TUSummary.h ----------------------------------------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//



export namespace clang::ssaf {

/// Data extracted for a given translation unit and for a given set of analyses.
class TUSummary {
  /// Target triple of the translation unit.
  llvm::Triple TargetTriple;

  /// Identifies the translation unit.
  BuildNamespace TUNamespace;

  EntityIdTable IdTable;

  std::map<EntityId, EntityLinkage> LinkageTable;

  std::map<SummaryName, std::map<EntityId, std::unique_ptr<EntitySummary>>>
      Data;

public:
  TUSummary(llvm::Triple TargetTriple, BuildNamespace TUNamespace)
      : TargetTriple(std::move(TargetTriple)),
        TUNamespace(std::move(TUNamespace)) {}

  friend class SerializationFormat;
  friend class TestFixture;
  friend class TUSummaryBuilder;
};

} // namespace clang::ssaf

