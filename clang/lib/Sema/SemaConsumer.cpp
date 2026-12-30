module clang:impl.Sema.SemaConsumer.tu;

import std.compat;
import :Sema.SemaConsumer;

//===-- SemaConsumer.cpp - Abstract interface for AST semantics -*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//


using namespace clang;

void SemaConsumer::anchor() { }
