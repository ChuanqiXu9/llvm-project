export module clang:AST.AST;

export import std.compat;
export import :AST.ASTContext;
export import :AST.Decl;
export import :AST.DeclCXX;
export import :AST.DeclObjC;
export import :AST.DeclTemplate;
export import :AST.Expr;
export import :AST.ExprObjC;
export import :AST.StmtVisitor;
export import :AST.Type;

//===--- AST.h - "Umbrella" header for AST library --------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
//  This file defines the interface to the AST classes.
//
//===----------------------------------------------------------------------===//


// This header exports all AST interfaces.

