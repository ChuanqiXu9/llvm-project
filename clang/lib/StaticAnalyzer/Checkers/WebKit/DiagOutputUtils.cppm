module;
#include "LLVMMacros.h"

module clang:impl.StaticAnalyzer.Checkers.WebKit.DiagOutputUtils;

import std.compat;
import llvm.core;
import :AST.ASTContext;
import :AST.Decl;
import :AST.DeclCXX;
import :AST.DeclObjC;
import :impl.StaticAnalyzer.Checkers.WebKit.ASTUtils;

//=======- DiagOutputUtils.h -------------------------------------*- C++ -*-==//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//



namespace clang {

template <typename NamedDeclDerivedT>
void printQuotedQualifiedName(llvm::raw_ostream &Os,
                              const NamedDeclDerivedT &D) {
  Os << "'";
  D->getNameForDiagnostic(Os, D->getASTContext().getPrintingPolicy(),
                          /*Qualified=*/true);
  Os << "'";
}

template <typename NamedDeclDerivedT>
void printQuotedName(llvm::raw_ostream &Os, const NamedDeclDerivedT &D) {
  Os << "'";
  D->getNameForDiagnostic(Os, D->getASTContext().getPrintingPolicy(),
                          /*Qualified=*/false);
  Os << "'";
}

inline void printTypeName(llvm::raw_ostream &Os, const QualType QT) {
  auto *Type = QT.getTypePtr();
  assert(Type);
  if (auto *CXXRD = Type->getPointeeCXXRecordDecl()) {
    printQuotedQualifiedName(Os, CXXRD);
    return;
  }
  if (auto *ObjCDecl = getObjCDeclFromObjCPtr(Type)) {
    printQuotedQualifiedName(Os, ObjCDecl);
    return;
  }
  if (!Type->isPointerOrReferenceType()) {
    if (auto *RD = Type->getAsRecordDecl())
      printQuotedQualifiedName(Os, RD);
  }
}

} // namespace clang

