export module clang:ScalableStaticAnalysis.Core.EntityLinker.LUSummaryEncoding;

export import std.compat;
export import llvm.core;
export import :ScalableStaticAnalysis.Core.EntityLinker.EntitySummaryEncoding;
export import :ScalableStaticAnalysis.Core.Model.BuildNamespace;
export import :ScalableStaticAnalysis.Core.Model.EntityId;
export import :ScalableStaticAnalysis.Core.Model.EntityIdTable;
export import :ScalableStaticAnalysis.Core.Model.EntityLinkage;
export import :ScalableStaticAnalysis.Core.Model.SummaryName;

//===- LUSummaryEncoding.h --------------------------------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// This file defines the LUSummaryEncoding class, which represents a link unit
// summary in its serialized, format-specific encoding.
//
//===----------------------------------------------------------------------===//



export namespace clang::ssaf {

class MultiArchCreateCLI;

/// Represents a link unit summary in its serialized encoding.
///
/// LUSummaryEncoding holds the combined entity summary data from multiple
/// translation units in a format-specific encoding. It is produced by the
/// entity linker and contains deduplicated and patched entity summaries.
class LUSummaryEncoding {
  friend class EntityLinker;
  friend class MultiArchCreateCLI;
  friend class MultiArchSharedLibrary;
  friend class SerializationFormat;
  friend class TestFixture;

  // Target triple of the link unit.
  llvm::Triple TargetTriple;

  // The namespace identifying this link unit.
  NestedBuildNamespace LUNamespace;

  // Maps entity names to their unique identifiers within this link unit.
  EntityIdTable IdTable;

  // Maps entity IDs to their linkage properties.
  std::map<EntityId, EntityLinkage> LinkageTable;

  // Encoded summary data organized by summary type and entity ID.
  std::map<SummaryName,
           std::map<EntityId, std::unique_ptr<EntitySummaryEncoding>>>
      Data;

public:
  LUSummaryEncoding(llvm::Triple TargetTriple, NestedBuildNamespace LUNamespace)
      : TargetTriple(std::move(TargetTriple)),
        LUNamespace(std::move(LUNamespace)) {}
};

} // namespace clang::ssaf

