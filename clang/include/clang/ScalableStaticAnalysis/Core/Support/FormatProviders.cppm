export module clang:ScalableStaticAnalysis.Core.Support.FormatProviders;

export import std.compat;
export import llvm.core;
export import :ScalableStaticAnalysis.Core.Model.BuildNamespace;
export import :ScalableStaticAnalysis.Core.Model.EntityId;
export import :ScalableStaticAnalysis.Core.Model.EntityLinkage;
export import :ScalableStaticAnalysis.Core.Model.EntityName;
export import :ScalableStaticAnalysis.Core.Model.SummaryName;
export import :ScalableStaticAnalysis.Core.WholeProgramAnalysis.AnalysisName;

//===- FormatProviders.h - llvm::formatv support for SSAF types -*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// This file provides llvm::format_provider specialisations for SSAF model
// types, enabling them to be used directly with llvm::formatv and ErrorBuilder.
//
//===----------------------------------------------------------------------===//



extern "C++" namespace llvm {

template <> struct format_provider<clang::ssaf::EntityId> {
  static void format(const clang::ssaf::EntityId &Val, raw_ostream &OS,
                     StringRef Style) {
    OS << Val;
  }
};

template <> struct format_provider<clang::ssaf::EntityLinkageType> {
  static void format(clang::ssaf::EntityLinkageType Val, raw_ostream &OS,
                     StringRef Style) {
    OS << Val;
  }
};

template <> struct format_provider<clang::ssaf::EntityLinkage> {
  static void format(clang::ssaf::EntityLinkage Val, raw_ostream &OS,
                     StringRef Style) {
    OS << Val;
  }
};

template <> struct format_provider<clang::ssaf::BuildNamespaceKind> {
  static void format(clang::ssaf::BuildNamespaceKind Val, raw_ostream &OS,
                     StringRef Style) {
    OS << Val;
  }
};

template <> struct format_provider<clang::ssaf::BuildNamespace> {
  static void format(const clang::ssaf::BuildNamespace &Val, raw_ostream &OS,
                     StringRef Style) {
    OS << Val;
  }
};

template <> struct format_provider<clang::ssaf::NestedBuildNamespace> {
  static void format(const clang::ssaf::NestedBuildNamespace &Val,
                     raw_ostream &OS, StringRef Style) {
    OS << Val;
  }
};

template <> struct format_provider<clang::ssaf::EntityName> {
  static void format(const clang::ssaf::EntityName &Val, raw_ostream &OS,
                     StringRef Style) {
    OS << Val;
  }
};

template <> struct format_provider<clang::ssaf::SummaryName> {
  static void format(const clang::ssaf::SummaryName &Val, raw_ostream &OS,
                     StringRef Style) {
    OS << Val;
  }
};

template <> struct format_provider<clang::ssaf::AnalysisName> {
  static void format(const clang::ssaf::AnalysisName &Val, raw_ostream &OS,
                     StringRef Style) {
    OS << Val;
  }
};

template <> struct format_provider<llvm::Triple> {
  static void format(const llvm::Triple &Val, raw_ostream &OS,
                     StringRef Style) {
    OS << llvm::Triple::normalize(Val.str());
  }
};

} // namespace llvm

