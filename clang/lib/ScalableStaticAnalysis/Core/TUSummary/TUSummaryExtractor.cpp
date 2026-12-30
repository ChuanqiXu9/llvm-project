module clang:impl.ScalableStaticAnalysis.Core.TUSummary.TUSummaryExtractor.tu;

import std.compat;
import :AST.Decl;
import :AST.DeclBase;
import :ScalableStaticAnalysis.Core.ASTEntityMapping;
import :ScalableStaticAnalysis.Core.Model.EntityId;
import :ScalableStaticAnalysis.Core.TUSummary.TUSummaryBuilder;
import :ScalableStaticAnalysis.Core.TUSummary.TUSummaryExtractor;

//===- TUSummaryExtractor.cpp ---------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//


using namespace clang;
using namespace ssaf;

std::optional<EntityId> TUSummaryExtractor::addEntity(const NamedDecl *D) {
  auto Name = getEntityName(D);
  if (!Name)
    return std::nullopt;
  return SummaryBuilder.addEntity(*Name, getLinkageForDecl(D));
}

std::optional<EntityId>
TUSummaryExtractor::addEntityForReturn(const FunctionDecl *FD) {
  auto Name = getEntityNameForReturn(FD);
  if (!Name)
    return std::nullopt;
  return SummaryBuilder.addEntity(*Name, getLinkageForDecl(FD));
}

const SSAFOptions &TUSummaryExtractor::getOptions() const {
  return SummaryBuilder.getOptions();
}
