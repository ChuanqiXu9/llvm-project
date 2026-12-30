module;
#include "LLVMMacros.h"

export module clang:AST.AbstractTypeReader;

export import std.compat;
export import :AST.AbstractBasicReader;
export import :AST.DeclObjC;
export import :AST.Type;

//==--- AbstractTypeReader.h - Abstract deserialization for types ---------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//



export namespace clang {
namespace serialization {

// template <class PropertyReader>
// class AbstractTypeReader {
// public:
//   AbstractTypeReader(PropertyReader &W);
//   QualType read(Type::TypeClass kind);
// };
//
// The actual class is auto-generated; see ClangASTPropertiesEmitter.cpp.
#include "clang/AST/AbstractTypeReader.inc"

} // end namespace serialization
} // end namespace clang

