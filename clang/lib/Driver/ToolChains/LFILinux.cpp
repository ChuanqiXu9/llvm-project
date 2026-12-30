module clang:impl.Driver.ToolChains.LFILinux.tu;

import std.compat;
import :Driver.CudaInstallationDetector;
import :Driver.Driver;
import :Driver.LazyDetector;
import :Driver.RocmInstallationDetector;
import :Driver.SyclInstallationDetector;
import :Driver.Tool;
import :Driver.ToolChain;
import :impl.Driver.ToolChains.Gnu;
import :impl.Driver.ToolChains.LFILinux;
import :impl.Driver.ToolChains.Linux;

//===-- LFILinux.cpp - LFI ToolChain Implementations ------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//


using namespace clang::driver;
using namespace clang::driver::toolchains;
using namespace llvm::opt;

ToolChain::CXXStdlibType LFILinux::GetDefaultCXXStdlibType() const {
  return ToolChain::CST_Libstdcxx;
}

void LFILinux::AddCXXStdlibLibArgs(const ArgList &Args,
                                   ArgStringList &CmdArgs) const {
  ToolChain::AddCXXStdlibLibArgs(Args, CmdArgs);
  CmdArgs.push_back("-lc++abi");
}
