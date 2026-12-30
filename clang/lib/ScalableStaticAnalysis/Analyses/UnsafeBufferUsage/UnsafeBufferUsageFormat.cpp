module clang:impl.ScalableStaticAnalysis.Analyses.UnsafeBufferUsage.UnsafeBufferUsageFormat.tu;

import std.compat;
import llvm.core;
import :AST.ASTContext;
import :AST.ASTTypeTraits;
import :AST.Decl;
import :Frontend.SSAFOptions;
import :ScalableStaticAnalysis.Analyses.EntityPointerLevel.EntityPointerLevel;
import :ScalableStaticAnalysis.Analyses.EntityPointerLevel.EntityPointerLevelFormat;
import :ScalableStaticAnalysis.Analyses.UnsafeBufferUsage.UnsafeBufferUsage;
import :ScalableStaticAnalysis.Core.Model.EntityId;
import :ScalableStaticAnalysis.Core.Serialization.JSONFormat;
import :ScalableStaticAnalysis.Core.TUSummary.TUSummaryBuilder;
import :ScalableStaticAnalysis.Core.TUSummary.TUSummaryExtractor;
import :impl.ScalableStaticAnalysis.Analyses.SSAFAnalysesCommon;

//===- UnsafeBufferUsageFormat.cpp ----------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//


using namespace clang;
using namespace ssaf;
using Array = llvm::json::Array;
using Object = llvm::json::Object;

static constexpr llvm::StringLiteral SummarySerializationKey = "UnsafeBuffers";

static Object serialize(const EntitySummary &S,
                        JSONFormat::EntityIdToJSONFn Fn) {
  const auto &SS = static_cast<const UnsafeBufferUsageEntitySummary &>(S);
  Array UnsafeBuffersData;

  for (const auto &EPL : getUnsafeBuffers(SS))
    UnsafeBuffersData.push_back(entityPointerLevelToJSON(EPL, Fn));
  return Object{{SummarySerializationKey.data(), std::move(UnsafeBuffersData)}};
}

static llvm::Expected<std::unique_ptr<EntitySummary>>
deserializeImpl(const Object &Data, JSONFormat::EntityIdFromJSONFn Fn) {
  const Array *UnsafeBuffersData =
      Data.getArray(SummarySerializationKey.data());

  if (!UnsafeBuffersData)
    return makeSawButExpectedError(Object(Data), "an Object with a key %s",
                                   SummarySerializationKey.data());

  EntityPointerLevelSet EPLs;

  for (const auto &EltData : *UnsafeBuffersData) {
    llvm::Expected<EntityPointerLevel> EPL =
        entityPointerLevelFromJSON(EltData, Fn);

    if (!EPL)
      return EPL.takeError();
    EPLs.insert(*EPL);
  }
  return std::make_unique<UnsafeBufferUsageEntitySummary>(
      buildUnsafeBufferUsageEntitySummary(std::move(EPLs)));
}

static llvm::Expected<std::unique_ptr<EntitySummary>>
deserialize(const Object &Data, EntityIdTable &,
            JSONFormat::EntityIdFromJSONFn Fn) {
  return deserializeImpl(Data, Fn);
}

namespace {
struct UnsafeBufferUsageJSONFormatInfo final : JSONFormat::FormatInfo {
  UnsafeBufferUsageJSONFormatInfo()
      : JSONFormat::FormatInfo(UnsafeBufferUsageEntitySummary::summaryName(),
                               serialize, deserialize) {}
};
} // namespace

static llvm::Registry<JSONFormat::FormatInfo>::Add<
    UnsafeBufferUsageJSONFormatInfo>
    RegisterUnsafeBufferUsageJSONFormatInfo(
        UnsafeBufferUsageEntitySummary::Name,
        "JSON Format info for UnsafeBufferUsageEntitySummary");

namespace clang::ssaf {
// NOLINTNEXTLINE(misc-use-internal-linkage)
volatile int UnsafeBufferUsageJSONFormatAnchorSource = 0;
} // namespace clang::ssaf
