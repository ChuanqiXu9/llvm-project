export module clang:ScalableStaticAnalysis.Core.EntityLinker.LUSummary;

export import std.compat;
export import llvm.core;
export import :ScalableStaticAnalysis.Core.Model.BuildNamespace;
export import :ScalableStaticAnalysis.Core.Model.EntityId;
export import :ScalableStaticAnalysis.Core.Model.EntityIdTable;
export import :ScalableStaticAnalysis.Core.Model.EntityLinkage;
export import :ScalableStaticAnalysis.Core.Model.SummaryName;
export import :ScalableStaticAnalysis.Core.TUSummary.EntitySummary;

//===- LUSummary.h ----------------------------------------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// This file defines the LUSummary class, which represents a link unit summary
// containing merged and deduplicated entity summaries from multiple TUs.
//
//===----------------------------------------------------------------------===//



export namespace clang::ssaf {

/// Represents a link unit (LU) summary containing merged entity summaries.
///
/// LUSummary is the result of linking multiple translation unit summaries
/// together. It contains deduplicated entities with their linkage information
/// and the merged entity summaries.
class LUSummary {
  friend class AnalysisDriver;
  friend class LUSummaryConsumer;
  friend class SerializationFormat;
  friend class TestFixture;

  /// Target triple of the link unit.
  llvm::Triple TargetTriple;

  NestedBuildNamespace LUNamespace;

  EntityIdTable IdTable;

  std::map<EntityId, EntityLinkage> LinkageTable;

  std::map<SummaryName, std::map<EntityId, std::unique_ptr<EntitySummary>>>
      Data;

public:
  LUSummary(llvm::Triple TargetTriple, NestedBuildNamespace LUNamespace)
      : TargetTriple(std::move(TargetTriple)),
        LUNamespace(std::move(LUNamespace)) {}

  const NestedBuildNamespace &getNamespace() const { return LUNamespace; }
};

} // namespace clang::ssaf

