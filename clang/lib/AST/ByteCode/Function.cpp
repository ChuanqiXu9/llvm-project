module;
#include "LLVMMacros.h"
#include "ByteCodeMacros.h"

module clang:impl.AST.ByteCode.Function.tu;

import std.compat;
import llvm.core;
import :AST.APValue;
import :AST.ASTContext;
import :AST.ASTDiagnostic;
import :AST.ASTLambda;
import :AST.Attr;
import :AST.ComparisonCategories;
import :AST.Decl;
import :AST.DeclBase;
import :AST.DeclCXX;
import :AST.Expr;
import :AST.OptionalDiagnostic;
import :AST.Reflection;
import :AST.Stmt;
import :AST.TypeBase;
import :Basic.BuiltinTraits;
import :impl.AST.ByteCode.Block;
import :impl.AST.ByteCode.DeclOrExpr;
import :impl.AST.ByteCode.Descriptor;
import :impl.AST.ByteCode.Function;
import :impl.AST.ByteCode.InitMap;
import :impl.AST.ByteCode.Pointer;
import :impl.AST.ByteCode.PrimType;
import :impl.AST.ByteCode.Program;
import :impl.AST.ByteCode.Record;
import :impl.AST.ByteCode.Reflect;
import :impl.AST.ByteCode.Source;
import :impl.AST.ByteCode.State;
import :impl.AST.ExprConstShared;

//===--- Function.h - Bytecode function for the VM --------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//


using namespace clang;
using namespace clang::interp;

Function::Function(FunctionDeclTy Source, unsigned ArgSize,
                   llvm::SmallVectorImpl<ParamDescriptor> &&ParamDescriptors,
                   bool HasThisPointer, bool HasRVO, bool IsLambdaStaticInvoker)
    : Source(Source), ParamDescriptors(std::move(ParamDescriptors)),
      ArgSize(ArgSize), Kind(FunctionKind::Normal), IsValid(false),
      IsFullyCompiled(false), HasThisPointer(HasThisPointer), HasRVO(HasRVO),
      HasBody(false), Defined(false) {

  if (const auto *F = dyn_cast<const FunctionDecl *>(Source)) {
    Variadic = F->isVariadic();
    Immediate = F->isImmediateFunction();
    Constexpr = F->isConstexpr();
    if (const auto *CD = dyn_cast<CXXConstructorDecl>(F)) {
      Virtual = CD->isVirtual();
      ExplicitThisPointer = CD->isExplicitObjectMemberFunction();
      Kind = CD->isCopyOrMoveConstructor() ? FunctionKind::CopyOrMoveCtor
                                           : FunctionKind::Ctor;
    } else if (const auto *CD = dyn_cast<CXXDestructorDecl>(F)) {
      ExplicitThisPointer = CD->isExplicitObjectMemberFunction();
      Virtual = CD->isVirtual();
      Kind = FunctionKind::Dtor;
    } else if (const auto *MD = dyn_cast<CXXMethodDecl>(F)) {
      ExplicitThisPointer = MD->isExplicitObjectMemberFunction();
      Virtual = MD->isVirtual();
      if (IsLambdaStaticInvoker) {
        Kind = FunctionKind::LambdaStaticInvoker;
        Constexpr = true;
      } else if (clang::isLambdaCallOperator(F))
        Kind = FunctionKind::LambdaCallOperator;
      else if (MD->isCopyAssignmentOperator() || MD->isMoveAssignmentOperator())
        Kind = FunctionKind::CopyOrMoveOperator;
    } else {
      ExplicitThisPointer = false;
      Virtual = false;
    }
  } else {
    ExplicitThisPointer = false;
    Variadic = false;
    Virtual = false;
    Immediate = false;
    Constexpr = false;
  }
}

SourceInfo Function::getSource(CodePtr PC) const {
  assert(PC >= getCodeBegin() && "PC does not belong to this function");
  assert(PC <= getCodeEnd() && "PC Does not belong to this function");
  assert(hasBody() && "Function has no body");
  unsigned Offset = PC - getCodeBegin();
  return SrcMap.findSourceForOffset(Offset);
}
