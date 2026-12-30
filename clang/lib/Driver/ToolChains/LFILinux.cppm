module;
#include "LLVMMacros.h"

module clang:impl.Driver.ToolChains.LFILinux;

import std.compat;
import :impl.Driver.ToolChains.Linux;

//===--- LFILinux.h - LFI ToolChain Implementations -------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//



namespace clang {
namespace driver {
namespace toolchains {

class LLVM_LIBRARY_VISIBILITY LFILinux : public Linux {
public:
  LFILinux(const Driver &D, const llvm::Triple &Triple,
           const llvm::opt::ArgList &Args)
      : Linux(D, Triple, Args) {
    ExtraOpts.push_back("-z");
    ExtraOpts.push_back("separate-code");
  }

  CXXStdlibType GetDefaultCXXStdlibType() const override;

  void AddCXXStdlibLibArgs(const llvm::opt::ArgList &Args,
                           llvm::opt::ArgStringList &CmdArgs) const override;
};

} // end namespace toolchains
} // end namespace driver
} // end namespace clang

