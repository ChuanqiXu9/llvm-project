module clang:impl.Driver.ToolChains.Arch.LoongArch;

import std.compat;
import llvm.core;
import :Driver.Driver;

//===--- LoongArch.h - LoongArch-specific Tool Helpers ----------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//



namespace clang {
namespace driver {
namespace tools {
namespace loongarch {
void getLoongArchTargetFeatures(const Driver &D, const llvm::Triple &Triple,
                                const llvm::opt::ArgList &Args,
                                std::vector<llvm::StringRef> &Features);

StringRef getLoongArchABI(const Driver &D, const llvm::opt::ArgList &Args,
                          const llvm::Triple &Triple);

std::string postProcessTargetCPUString(const std::string &CPU,
                                       const llvm::Triple &Triple);

std::string getLoongArchTargetCPU(const llvm::opt::ArgList &Args,
                                  const llvm::Triple &Triple);
} // end namespace loongarch
} // end namespace tools
} // end namespace driver
} // end namespace clang

