module;
#include "LLVMMacros.h"

module clang:impl.Driver.ToolChains.PPCFreeBSD;

import std.compat;
import :impl.Driver.ToolChains.FreeBSD;

//===--- PPCFreeBSD.h - PowerPC ToolChain Implementations -------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//



namespace clang {
namespace driver {
namespace toolchains {

class LLVM_LIBRARY_VISIBILITY PPCFreeBSDToolChain : public FreeBSD {
public:
  PPCFreeBSDToolChain(const Driver &D, const llvm::Triple &Triple,
                      const llvm::opt::ArgList &Args)
      : FreeBSD(D, Triple, Args) {}

  void
  AddClangSystemIncludeArgs(const llvm::opt::ArgList &DriverArgs,
                            llvm::opt::ArgStringList &CC1Args) const override;
};

} // end namespace toolchains
} // end namespace driver
} // end namespace clang

