module clang:impl.Frontend.ChainedDiagnosticConsumer.tu;

import std.compat;
import :Frontend.ChainedDiagnosticConsumer;

//===- ChainedDiagnosticConsumer.cpp - Chain Diagnostic Clients -----------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//


using namespace clang;

void ChainedDiagnosticConsumer::anchor() { }
