export module clang:ScalableStaticAnalysis.Core.TUSummary.EntitySummary;

export import std.compat;
export import :ScalableStaticAnalysis.Core.Model.SummaryName;

//===- EntitySummary.h ------------------------------------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//



export namespace clang::ssaf {

/// Base class for analysis-specific summary data.
class EntitySummary {
public:
  virtual ~EntitySummary() = default;
  virtual SummaryName getSummaryName() const = 0;
};

template <typename Derived>
using DerivesFromEntitySummary =
    std::enable_if_t<std::is_base_of_v<EntitySummary, Derived>>;

} // namespace clang::ssaf

