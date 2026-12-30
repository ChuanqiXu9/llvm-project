module;
#include "LLVMMacros.h"
#include "ByteCodeMacros.h"

module clang:impl.AST.ByteCode.MemberPointer.tu;

import std.compat;
import llvm.core;
import :AST.APValue;
import :AST.ASTContext;
import :AST.ASTDiagnostic;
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
import :impl.AST.ByteCode.Context;
import :impl.AST.ByteCode.DeclOrExpr;
import :impl.AST.ByteCode.Descriptor;
import :impl.AST.ByteCode.FixedPoint;
import :impl.AST.ByteCode.FrameAllocator;
import :impl.AST.ByteCode.Function;
import :impl.AST.ByteCode.InitMap;
import :impl.AST.ByteCode.IntegralAP;
import :impl.AST.ByteCode.InterpStack;
import :impl.AST.ByteCode.MemberPointer;
import :impl.AST.ByteCode.Pointer;
import :impl.AST.ByteCode.PrimType;
import :impl.AST.ByteCode.Primitives;
import :impl.AST.ByteCode.Program;
import :impl.AST.ByteCode.Record;
import :impl.AST.ByteCode.Reflect;
import :impl.AST.ByteCode.Source;
import :impl.AST.ByteCode.State;
import :impl.AST.ExprConstShared;

//===------------------------- MemberPointer.cpp ----------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//


namespace clang {
namespace interp {

std::optional<Pointer> MemberPointer::toPointer(const Context &Ctx) const {
  if (!getDecl() || isa<FunctionDecl>(getDecl()))
    return Base;
  assert((isa<FieldDecl, IndirectFieldDecl>(getDecl())));

  if (!Base.isBlockPointer())
    return std::nullopt;

  std::optional<Pointer> MaybeCastedBase = getCastedBase(Ctx);
  if (!MaybeCastedBase)
    return std::nullopt;

  Pointer CastedBase = *MaybeCastedBase;

  const Record *BaseRecord = CastedBase.getRecord();
  if (!BaseRecord)
    return std::nullopt;

  unsigned Offset = 0;

  if (const auto *FD = dyn_cast<FieldDecl>(getDecl())) {
    if (FD->getParent() == BaseRecord->getDecl())
      return CastedBase.atField(BaseRecord->getField(FD)->Offset);

    const RecordDecl *FieldParent = FD->getParent();
    const Record *FieldRecord = Ctx.getRecord(FieldParent);

    Offset += FieldRecord->getField(FD)->Offset;
    if (Offset > CastedBase.block()->getSize())
      return std::nullopt;

    if (const RecordDecl *BaseDecl = Base.getDeclPtr().getRecord()->getDecl();
        BaseDecl != FieldParent)
      Offset += Ctx.collectBaseOffset(FieldParent, BaseDecl);

  } else {
    const auto *IFD = cast<IndirectFieldDecl>(getDecl());

    for (const NamedDecl *ND : IFD->chain()) {
      const FieldDecl *F = cast<FieldDecl>(ND);
      const RecordDecl *FieldParent = F->getParent();
      const Record *FieldRecord = Ctx.getRecord(FieldParent);
      Offset += FieldRecord->getField(F)->Offset;
    }
  }

  assert(BaseRecord);
  if (Offset > CastedBase.block()->getSize())
    return std::nullopt;

  assert(Offset <= CastedBase.block()->getSize());
  return Pointer(const_cast<Block *>(Base.block()), Offset, Offset);
}

std::optional<Pointer> MemberPointer::getCastedBase(const Context &Ctx) const {
  if (!Base.isBlockPointer())
    return std::nullopt;

  const Record *BaseRecord = Base.getRecord();
  const CXXRecordDecl *RecordDecl = getRecordDecl();

  if (!RecordDecl || BaseRecord->getDecl() == RecordDecl)
    return Base;

  if (cast<CXXRecordDecl>(BaseRecord->getDecl())->isDerivedFrom(RecordDecl)) {
    unsigned Offset = Ctx.collectBaseOffset(RecordDecl, BaseRecord->getDecl());
    return Base.atField(Offset);
  }

  unsigned Offset = Ctx.collectBaseOffset(BaseRecord->getDecl(), RecordDecl);
  if (Offset > Base.getByteOffset())
    return std::nullopt;
  return Base.atFieldSub(Offset);
}

APValue MemberPointer::toAPValue(const ASTContext &ASTCtx) const {
  if (isZero())
    return APValue(static_cast<ValueDecl *>(nullptr), /*IsDerivedMember=*/false,
                   /*Path=*/{});

  if (hasBase())
    return Base.toAPValue(ASTCtx);

  return APValue(getDecl(), /*IsDerivedMember=*/isDerivedMember(),
                 /*Path=*/ArrayRef(Path, PathLength));
}

ComparisonCategoryResult
MemberPointer::compare(const MemberPointer &RHS) const {
  assert(!isZero());
  assert(!RHS.isZero());

  const auto getCmpDecl = [](const MemberPointer &P) -> const Decl * {
    const Decl *D = P.getDecl()->getMostRecentDecl();
    if (const auto *FD = dyn_cast<FieldDecl>(D))
      D = FD->getFirstDecl();
    return D;
  };

  const Decl *LHSCmpDecl = getCmpDecl(*this);
  const Decl *RHSCmpDecl = getCmpDecl(RHS);

  if (LHSCmpDecl == RHSCmpDecl) {
    if (this->PathLength != RHS.PathLength)
      return ComparisonCategoryResult::Unordered;

    if (PathLength != 0 &&
        std::memcmp(Path, RHS.Path, PathLength * sizeof(CXXRecordDecl *)) != 0)
      return ComparisonCategoryResult::Unordered;

    return ComparisonCategoryResult::Equal;
  }
  return ComparisonCategoryResult::Unordered;
}

} // namespace interp
} // namespace clang
