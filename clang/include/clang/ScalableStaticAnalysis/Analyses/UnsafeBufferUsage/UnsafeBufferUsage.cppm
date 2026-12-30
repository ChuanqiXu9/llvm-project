export module clang:ScalableStaticAnalysis.Analyses.UnsafeBufferUsage.UnsafeBufferUsage;

export import std.compat;
export import :ScalableStaticAnalysis.Analyses.EntityPointerLevel.EntityPointerLevel;
export import :ScalableStaticAnalysis.Core.Model.SummaryName;
export import :ScalableStaticAnalysis.Core.TUSummary.EntitySummary;

//===- UnsafeBufferUsage.h --------------------------------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//



export namespace clang::ssaf {
/// An UnsafeBufferUsageEntitySummary contains a set of EntityPointerLevels
/// extracted from unsafe buffer pointers contributed by an entity.
class UnsafeBufferUsageEntitySummary final : public EntitySummary {
  const EntityPointerLevelSet UnsafeBuffers;

  friend class UnsafeBufferUsageTUSummaryExtractor;
  friend UnsafeBufferUsageEntitySummary
      buildUnsafeBufferUsageEntitySummary(EntityPointerLevelSet);
  friend llvm::iterator_range<EntityPointerLevelSet::const_iterator>
  getUnsafeBuffers(const UnsafeBufferUsageEntitySummary &);

  explicit UnsafeBufferUsageEntitySummary(EntityPointerLevelSet UnsafeBuffers)
      : UnsafeBuffers(std::move(UnsafeBuffers)) {}

public:
  static constexpr llvm::StringLiteral Name = "UnsafeBufferUsage";

  SummaryName getSummaryName() const override { return summaryName(); };

  bool operator==(const EntityPointerLevelSet &Other) const {
    return UnsafeBuffers == Other;
  }

  bool operator==(const UnsafeBufferUsageEntitySummary &Other) const {
    return UnsafeBuffers == Other.UnsafeBuffers;
  }

  bool empty() const { return UnsafeBuffers.empty(); }

  static SummaryName summaryName() { return SummaryName{Name.str()}; }
};

UnsafeBufferUsageEntitySummary
    buildUnsafeBufferUsageEntitySummary(EntityPointerLevelSet);

llvm::iterator_range<EntityPointerLevelSet::const_iterator>
getUnsafeBuffers(const UnsafeBufferUsageEntitySummary &);

} // namespace clang::ssaf

