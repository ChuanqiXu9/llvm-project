module;
#include "LLVMMacros.h"

export module clang:AST.AbstractTypeWriter;

export import std.compat;
export import :AST.AbstractBasicWriter;
export import :AST.DeclObjC;
export import :AST.Type;

//==--- AbstractTypeWriter.h - Abstract serialization for types -----------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//



export namespace clang {
namespace serialization {

// template <class PropertyWriter>
// class AbstractTypeWriter {
// public:
//   AbstractTypeWriter(PropertyWriter &W);
//   void write(QualType type);
// };
//
// The actual class is auto-generated; see ClangASTPropertiesEmitter.cpp.
#include "clang/AST/AbstractTypeWriter.inc"

} // end namespace serialization
} // end namespace clang

