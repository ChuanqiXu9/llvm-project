export module clang:Sema.SemaPseudoObject;

export import std.compat;
export import :AST.ASTFwd;
export import :AST.OperationKinds;
export import :Basic.SourceLocation;
export import :Sema.Ownership;
export import :Sema.SemaBase;

//===----- SemaPseudoObject.h --- Semantic Analysis for Pseudo-Objects ----===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
/// \file
/// This file declares semantic analysis for expressions involving
//  pseudo-object references.
///
//===----------------------------------------------------------------------===//



export namespace clang {
class Scope;

class SemaPseudoObject : public SemaBase {
public:
  SemaPseudoObject(Sema &S);

  ExprResult checkIncDec(Scope *S, SourceLocation OpLoc,
                         UnaryOperatorKind Opcode, Expr *Op);
  ExprResult checkAssignment(Scope *S, SourceLocation OpLoc,
                             BinaryOperatorKind Opcode, Expr *LHS, Expr *RHS);
  ExprResult checkRValue(Expr *E);
  Expr *recreateSyntacticForm(PseudoObjectExpr *E);
};

} // namespace clang

