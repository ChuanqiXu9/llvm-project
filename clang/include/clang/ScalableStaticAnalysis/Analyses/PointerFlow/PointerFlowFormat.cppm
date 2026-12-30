export module clang:ScalableStaticAnalysis.Analyses.PointerFlow.PointerFlowFormat;

export import std.compat;
export import llvm.core;
export import :ScalableStaticAnalysis.Analyses.PointerFlow.PointerFlow;
export import :ScalableStaticAnalysis.Core.Serialization.JSONFormat;

//===- PointerFlowFormat.h --------------------------------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// JSON serialization helpers for EdgeSet (PointerFlow edge maps).
//
//===----------------------------------------------------------------------===//



export namespace clang::ssaf {

/// Serialize an EdgeSet
///   {(src1, dest1), (src1, dest2), (src2, dest3), (src2, dest4), ...}
/// to an array of arrays of EntityPointerLevels:
///   [ [src1, dest1, dest2, ...], [src2, dest3, dest4, ...], ... ]
llvm::json::Array
edgeSetToJSON(llvm::iterator_range<EdgeSet::const_iterator> Edges,
              JSONFormat::EntityIdToJSONFn IdToJSON);

/// Deserialize an EdgeSet from the array format produced by `edgeSetToJSON`.
llvm::Expected<EdgeSet>
edgeSetFromJSON(const llvm::json::Array &EdgesData,
                JSONFormat::EntityIdFromJSONFn IdFromJSON);

} // namespace clang::ssaf

