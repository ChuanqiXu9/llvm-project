export module clang:AST.ASTContextAllocate;

export import std.compat;

//===- ASTContextAllocate.h - ASTContext allocate functions -----*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
//  This file declares ASTContext allocation functions separate from the main
//  code in ASTContext.h.
//
//===----------------------------------------------------------------------===//



export namespace clang {

class ASTContext;

} // namespace clang

// Defined in ASTContext.cpp
export void *operator new(size_t Bytes, const clang::ASTContext &C,
                          size_t Alignment = 8);
export void *operator new[](size_t Bytes, const clang::ASTContext &C,
                            size_t Alignment = 8);

// It is good practice to pair new/delete operators.  Also, MSVC gives many
// warnings if a matching delete overload is not declared, even though the
// throw() spec guarantees it will not be implicitly called.
export void operator delete(void *Ptr, const clang::ASTContext &C, size_t);
export void operator delete[](void *Ptr, const clang::ASTContext &C, size_t);

