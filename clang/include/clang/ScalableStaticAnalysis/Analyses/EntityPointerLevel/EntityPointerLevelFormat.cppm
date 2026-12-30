export module clang:ScalableStaticAnalysis.Analyses.EntityPointerLevel.EntityPointerLevelFormat;

export import std.compat;
export import llvm.core;
export import :ScalableStaticAnalysis.Analyses.EntityPointerLevel.EntityPointerLevel;
export import :ScalableStaticAnalysis.Core.Model.EntityId;
export import :ScalableStaticAnalysis.Core.Serialization.JSONFormat;

//===- EntityPointerLevelFormat.h -------------------------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//



export namespace clang::ssaf {
llvm::json::Value
entityPointerLevelToJSON(const EntityPointerLevel &EPL,
                         JSONFormat::EntityIdToJSONFn EntityId2JSON);

Expected<EntityPointerLevel>
entityPointerLevelFromJSON(const llvm::json::Value &EPLData,
                           JSONFormat::EntityIdFromJSONFn EntityIdFromJSON);

llvm::json::Array entityPointerLevelSetToJSON(
    llvm::iterator_range<EntityPointerLevelSet::const_iterator> EPLs,
    JSONFormat::EntityIdToJSONFn EntityId2JSON);

Expected<EntityPointerLevelSet>
entityPointerLevelSetFromJSON(const llvm::json::Array &EPLsData,
                              JSONFormat::EntityIdFromJSONFn EntityIdFromJSON);

/// Serialize a map<EntityId, EntityPointerLevelSet> as a flat array of
/// alternating [EntityId, EntityPointerLevelSet, ...] pairs.
llvm::json::Array entityPointerLevelMapToJSON(
    const std::map<EntityId, EntityPointerLevelSet> &Map,
    JSONFormat::EntityIdToJSONFn IdToJSON);

/// Deserialize a flat array of alternating [EntityId, EntityPointerLevelSet,
/// ...] pairs into a map.
Expected<std::map<EntityId, EntityPointerLevelSet>>
entityPointerLevelMapFromJSON(const llvm::json::Array &Content,
                              JSONFormat::EntityIdFromJSONFn IdFromJSON);
} // namespace clang::ssaf

