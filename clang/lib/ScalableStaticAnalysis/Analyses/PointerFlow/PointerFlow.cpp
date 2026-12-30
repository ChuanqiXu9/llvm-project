module clang:impl.ScalableStaticAnalysis.Analyses.PointerFlow.PointerFlow.tu;

import std.compat;
import :ScalableStaticAnalysis.Analyses.PointerFlow.PointerFlow;

//===- PointerFlow.cpp ----------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//


using namespace clang;
using namespace ssaf;

ssaf::PointerFlowEntitySummary
ssaf::buildPointerFlowEntitySummary(EdgeSet Edges) {
  return PointerFlowEntitySummary(std::move(Edges));
}

llvm::iterator_range<EdgeSet::const_iterator>
ssaf::getEdges(const PointerFlowEntitySummary &Sum) {
  return Sum.Edges;
}
