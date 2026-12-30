module clang:impl.Driver.ToolChains.PPCFreeBSD.tu;

import std.compat;
import llvm.core;
import :Driver.CudaInstallationDetector;
import :Driver.Driver;
import :Driver.LazyDetector;
import :Driver.RocmInstallationDetector;
import :Driver.SyclInstallationDetector;
import :Driver.Tool;
import :Driver.ToolChain;
import :Options.Options;
import :impl.Driver.ToolChains.FreeBSD;
import :impl.Driver.ToolChains.Gnu;
import :impl.Driver.ToolChains.PPCFreeBSD;

//===-- PPCFreeBSD.cpp - PowerPC ToolChain Implementations ------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//


using namespace clang::driver::toolchains;
using namespace llvm::opt;

void PPCFreeBSDToolChain::AddClangSystemIncludeArgs(
    const ArgList &DriverArgs, ArgStringList &CC1Args) const {
  if (!DriverArgs.hasArg(options::OPT_nostdinc) &&
      !DriverArgs.hasArg(options::OPT_nobuiltininc)) {
    const Driver &D = getDriver();
    SmallString<128> P(D.ResourceDir);
    llvm::sys::path::append(P, "include", "ppc_wrappers");
    addSystemInclude(DriverArgs, CC1Args, P);
  }

  FreeBSD::AddClangSystemIncludeArgs(DriverArgs, CC1Args);
}
