module clang:impl.Driver.ToolChains.Arch.CSKY;

import std.compat;
import llvm.core;
import :Driver.Driver;

//===--- CSKY.h - CSKY-specific Tool Helpers ------------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//



namespace clang {
namespace driver {
namespace tools {
namespace csky {

enum class FloatABI {
  Invalid,
  Soft,
  SoftFP,
  Hard,
};

FloatABI getCSKYFloatABI(const Driver &D, const llvm::opt::ArgList &Args);

void getCSKYTargetFeatures(const Driver &D, const llvm::Triple &Triple,
                           const llvm::opt::ArgList &Args,
                           llvm::opt::ArgStringList &CmdArgs,
                           std::vector<llvm::StringRef> &Features);

std::optional<llvm::StringRef> getCSKYArchName(const Driver &D,
                                               const llvm::opt::ArgList &Args,
                                               const llvm::Triple &Triple);

} // end namespace csky
} // namespace tools
} // end namespace driver
} // end namespace clang

