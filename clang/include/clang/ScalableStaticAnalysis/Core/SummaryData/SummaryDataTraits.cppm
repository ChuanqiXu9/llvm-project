export module clang:ScalableStaticAnalysis.Core.SummaryData.SummaryDataTraits;

export import std.compat;
export import :ScalableStaticAnalysis.Core.Model.SummaryName;

//===- SummaryDataTraits.h --------------------------------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Type traits for SummaryData subclasses.
//
//===----------------------------------------------------------------------===//



export namespace clang::ssaf {

/// Type trait that checks whether \p T has a static \c summaryName() method
/// returning \c SummaryName. Used to enforce the convention on SummaryData
/// subclasses at instantiation time.
///
/// The expression \c T::summaryName() is only well-formed for static methods —
/// calling a non-static member without an object is ill-formed and causes the
/// partial specialization to be discarded via SFINAE, so non-static overloads
/// are correctly rejected.
template <typename T, typename = void>
struct HasSummaryName : std::false_type {};

template <typename T>
struct HasSummaryName<T, std::void_t<decltype(T::summaryName())>>
    : std::is_same<decltype(T::summaryName()), SummaryName> {};

template <typename T>
inline constexpr bool HasSummaryName_v = HasSummaryName<T>::value;

} // namespace clang::ssaf

