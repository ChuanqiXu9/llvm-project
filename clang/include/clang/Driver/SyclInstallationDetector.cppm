export module clang:Driver.SyclInstallationDetector;

export import std.compat;
export import :Driver.Driver;

//===-- SyclInstallationDetector.h - SYCL Instalation Detector --*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//



export namespace clang {
namespace driver {

class SYCLInstallationDetector {
public:
  SYCLInstallationDetector(const Driver &D, const llvm::Triple &HostTriple,
                           const llvm::opt::ArgList &Args);

  void addSYCLIncludeArgs(const llvm::opt::ArgList &DriverArgs,
                          llvm::opt::ArgStringList &CC1Args) const;

  // Return the filesystem path to the detected SYCL runtime library.
  StringRef getSYCLRTLibPath() const { return SYCLRTLibPath; }

private:
  const Driver &D;
  SmallString<0> SYCLRTLibPath;
};

} // namespace driver
} // namespace clang

