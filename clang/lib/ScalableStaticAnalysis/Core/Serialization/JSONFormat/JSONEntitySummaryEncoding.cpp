module clang:impl.ScalableStaticAnalysis.Core.Serialization.JSONFormat.JSONEntitySummaryEncoding.tu;

import std.compat;
import llvm.core;
import :ScalableStaticAnalysis.Core.EntityLinker.EntitySummaryEncoding;
import :ScalableStaticAnalysis.Core.Model.BuildNamespace;
import :ScalableStaticAnalysis.Core.Model.EntityLinkage;
import :ScalableStaticAnalysis.Core.Serialization.JSONFormat;
import :ScalableStaticAnalysis.Core.Support.ErrorBuilder;
import :ScalableStaticAnalysis.Core.Support.FormatProviders;
import :ScalableStaticAnalysis.Core.WholeProgramAnalysis.AnalysisName;
import :impl.ScalableStaticAnalysis.Core.ModelStringConversions;
import :impl.ScalableStaticAnalysis.Core.Serialization.JSONFormat.JSONEntitySummaryEncoding;
import :impl.ScalableStaticAnalysis.Core.Serialization.JSONFormat.JSONFormatImpl;

//===- JSONEntitySummaryEncoding.cpp --------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//


namespace clang::ssaf {

llvm::Error JSONEntitySummaryEncoding::patchEntityIdObject(
    llvm::json::Object &Obj, const std::map<EntityId, EntityId> &Table,
    llvm::json::Value *AtVal) {

  if (Obj.size() != 1) {
    return ErrorBuilder::create(std::errc::invalid_argument,
                                ErrorMessages::FailedToReadEntityIdObject,
                                JSONEntityIdKey)
        .build();
  }

  std::optional<uint64_t> OptEntityIdIndex = AtVal->getAsUINT64();
  if (!OptEntityIdIndex) {
    return ErrorBuilder::create(std::errc::invalid_argument,
                                ErrorMessages::FailedToReadEntityIdObject,
                                JSONEntityIdKey)
        .build();
  }

  auto OldId = JSONFormat::makeEntityId(*OptEntityIdIndex);
  auto It = Table.find(OldId);
  if (It == Table.end()) {
    return ErrorBuilder::create(std::errc::invalid_argument,
                                ErrorMessages::FailedToPatchEntityIdNotInTable,
                                OldId)
        .build();
  }

  *AtVal = static_cast<uint64_t>(JSONFormat::getIndex(It->second));

  return llvm::Error::success();
}

llvm::Error JSONEntitySummaryEncoding::patchRegularObject(
    llvm::json::Object &Obj, const std::map<EntityId, EntityId> &Table) {
  for (auto &[Key, Val] : Obj) {
    if (auto Err = patchValue(Val, Table)) {
      return Err;
    }
  }
  return llvm::Error::success();
}

llvm::Error JSONEntitySummaryEncoding::patchObject(
    llvm::json::Object &Obj, const std::map<EntityId, EntityId> &Table) {

  llvm::json::Value *AtVal = Obj.get(JSONEntityIdKey);
  return AtVal ? patchEntityIdObject(Obj, Table, AtVal)
               : patchRegularObject(Obj, Table);
}

llvm::Error JSONEntitySummaryEncoding::patchValue(
    llvm::json::Value &V, const std::map<EntityId, EntityId> &Table) {
  if (llvm::json::Object *Obj = V.getAsObject()) {
    if (auto Err = patchObject(*Obj, Table)) {
      return Err;
    }
  } else if (llvm::json::Array *Arr = V.getAsArray()) {
    for (auto &Val : *Arr) {
      if (auto Err = patchValue(Val, Table)) {
        return Err;
      }
    }
  }
  return llvm::Error::success();
}

llvm::Error JSONEntitySummaryEncoding::patch(
    const std::map<EntityId, EntityId> &EntityResolutionTable) {
  return patchValue(Data, EntityResolutionTable);
}

} // namespace clang::ssaf
