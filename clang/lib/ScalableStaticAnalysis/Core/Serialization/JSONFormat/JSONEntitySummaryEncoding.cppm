module clang:impl.ScalableStaticAnalysis.Core.Serialization.JSONFormat.JSONEntitySummaryEncoding;

import std.compat;
import llvm.core;
import :ScalableStaticAnalysis.Core.EntityLinker.EntitySummaryEncoding;
import :ScalableStaticAnalysis.Core.Serialization.JSONFormat;

//===- JSONEntitySummaryEncoding.h ------------------------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Opaque JSON-based entity summary encoding used by JSONFormat. Stores raw
// EntitySummary JSON blobs and patches embedded entity ID references without
// requiring knowledge of the analysis schema.
//
//===----------------------------------------------------------------------===//




namespace clang::ssaf {

class JSONEntitySummaryEncoding final : public EntitySummaryEncoding {
  friend JSONFormat;

public:
  llvm::Error
  patch(const std::map<EntityId, EntityId> &EntityResolutionTable) override;

private:
  explicit JSONEntitySummaryEncoding(llvm::json::Value Data)
      : Data(std::move(Data)) {}

  llvm::Error patchEntityIdObject(llvm::json::Object &Obj,
                                  const std::map<EntityId, EntityId> &Table,
                                  llvm::json::Value *AtVal);
  llvm::Error patchRegularObject(llvm::json::Object &Obj,
                                 const std::map<EntityId, EntityId> &Table);
  llvm::Error patchObject(llvm::json::Object &Obj,
                          const std::map<EntityId, EntityId> &Table);
  llvm::Error patchValue(llvm::json::Value &V,
                         const std::map<EntityId, EntityId> &Table);

  llvm::json::Value Data;
};

} // namespace clang::ssaf

