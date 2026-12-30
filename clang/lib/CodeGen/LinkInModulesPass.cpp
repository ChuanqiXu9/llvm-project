module clang:impl.CodeGen.LinkInModulesPass.tu;

import std.compat;
import llvm.core;
import llvm.ir;
import :CodeGen.BackendUtil;
import :CodeGen.CodeGenAction;
import :CodeGen.ModuleLinker;
import :CodeGenUtils.BackendDiagnosticHandler;
import :impl.CodeGen.BackendConsumer;
import :impl.CodeGen.LinkInModulesPass;

//===-- LinkInModulesPass.cpp - Module Linking pass --------------- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
/// \file
///
/// LinkInModulesPass implementation.
///
//===----------------------------------------------------------------------===//


using namespace llvm;

extern "C++" {

LinkInModulesPass::LinkInModulesPass(clang::BackendConsumer *BC) : BC(BC) {}

PreservedAnalyses LinkInModulesPass::run(Module &M, ModuleAnalysisManager &AM) {
  if (!BC)
    return PreservedAnalyses::all();

  if (BC->LinkInModules(&M))
    report_fatal_error("Bitcode module postopt linking failed, aborted!");

  return PreservedAnalyses::none();
}

} // extern "C++"
