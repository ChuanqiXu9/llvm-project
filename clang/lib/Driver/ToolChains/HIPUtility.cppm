module clang:impl.Driver.ToolChains.HIPUtility;

import std.compat;
import :Driver.Tool;

//===--- HIPUtility.h - Common HIP Tool Chain Utilities ---------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//



namespace clang {
namespace driver {
namespace tools {
namespace HIP {

const char *getTempFile(Compilation &C, StringRef Prefix, StringRef Extension);

// Construct command for creating HIP fatbin.
void constructHIPFatbinCommand(Compilation &C, const JobAction &JA,
                               StringRef OutputFileName,
                               const InputInfoList &Inputs,
                               const llvm::opt::ArgList &TCArgs, const Tool &T);

} // namespace HIP
} // namespace tools
} // namespace driver
} // namespace clang

