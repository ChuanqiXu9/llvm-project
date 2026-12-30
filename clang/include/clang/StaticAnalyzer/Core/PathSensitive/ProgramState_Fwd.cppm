export module clang:StaticAnalyzer.Core.PathSensitive.ProgramState_Fwd;

export import std.compat;
export import llvm.core;
export import :Basic.LLVM;

//== ProgramState_Fwd.h - Incomplete declarations of ProgramState -*- C++ -*--=/
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//



export namespace clang {
namespace ento {
  class ProgramState;
  class ProgramStateManager;
}
}

extern "C++" namespace llvm {
  template <> struct IntrusiveRefCntPtrInfo<const clang::ento::ProgramState> {
    // These are templates so that their bodies are only instantiated where
    // ProgramState is complete, which lets them be inlined. Destroying a
    // ProgramStateRef needs the complete type, including in a function that
    // takes one by value, as the callee destroys the arguments in some ABIs.
    template <typename T> static void retain(T *state) { state->retain(); }
    template <typename T> static void release(T *state) { state->release(); }
  };
}

export namespace clang {
namespace ento {
using ProgramStateRef = IntrusiveRefCntPtr<const ProgramState>;
}
}


