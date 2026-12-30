module;
#include "LLVMMacros.h"

module clang:impl.CodeGen.CGVTT.tu;

import std.compat;
import llvm.core;
import llvm.ir;
import :AST.ASTContext;
import :AST.ASTFwd;
import :AST.Attr;
import :AST.BaseSubobject;
import :AST.CanonicalType;
import :AST.CharUnits;
import :AST.CurrentSourceLocExprScope;
import :AST.Decl;
import :AST.DeclCXX;
import :AST.DeclObjC;
import :AST.DeclOpenMP;
import :AST.ExprCXX;
import :AST.ExprObjC;
import :AST.ExprOpenMP;
import :AST.GlobalDecl;
import :AST.Mangle;
import :AST.RecordLayout;
import :AST.StmtOpenACC;
import :AST.StmtOpenMP;
import :AST.StmtSYCL;
import :AST.Type;
import :AST.VTTBuilder;
import :AST.VTableBuilder;
import :Basic.ABI;
import :Basic.AddressSpaces;
import :Basic.BitmaskEnum;
import :Basic.CapturedStmt;
import :Basic.CodeGenOptions;
import :Basic.Diagnostic;
import :Basic.LLVM;
import :Basic.LangOptions;
import :Basic.NoSanitizeList;
import :Basic.OpenMPKinds;
import :Basic.ProfileList;
import :Basic.Sanitizers;
import :Basic.SourceLocation;
import :Basic.StackExhaustionHandler;
import :Basic.TargetInfo;
import :Basic.XRayLists;
import :CodeGen.CGFunctionInfo;
import :CodeGen.CodeGenABITypes;
import :CodeGen.ModuleLinker;
import :CodeGenUtils.CallUtils;
import :CodeGenUtils.LoopAttributes;
import :CodeGenUtils.TargetUtils;
import :Lex.PreprocessorOptions;
import :impl.CodeGen.Address;
import :impl.CodeGen.CGBuilder;
import :impl.CodeGen.CGCXXABI;
import :impl.CodeGen.CGCall;
import :impl.CodeGen.CGLoopInfo;
import :impl.CodeGen.CGPointerAuthInfo;
import :impl.CodeGen.CGVTables;
import :impl.CodeGen.CGValue;
import :impl.CodeGen.CodeGenFunction;
import :impl.CodeGen.CodeGenModule;
import :impl.CodeGen.CodeGenTBAA;
import :impl.CodeGen.CodeGenTypeCache;
import :impl.CodeGen.CodeGenTypes;
import :impl.CodeGen.EHScopeStack;
import :impl.CodeGen.SanitizerHandler;
import :impl.CodeGen.SanitizerMetadata;
import :impl.CodeGen.TrapReasonBuilder;
import :impl.CodeGen.VarBypassDetector;

//===--- CGVTT.cpp - Emit LLVM Code for C++ VTTs --------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// This contains code dealing with C++ code generation of VTTs (vtable tables).
//
//===----------------------------------------------------------------------===//

using namespace clang;
using namespace CodeGen;

static llvm::GlobalVariable *
GetAddrOfVTTVTable(CodeGenVTables &CGVT, CodeGenModule &CGM,
                   const CXXRecordDecl *MostDerivedClass,
                   const VTTVTable &VTable,
                   llvm::GlobalVariable::LinkageTypes Linkage,
                   VTableLayout::AddressPointsMapTy &AddressPoints) {
  if (VTable.getBase() == MostDerivedClass) {
    assert(VTable.getBaseOffset().isZero() &&
           "Most derived class vtable must have a zero offset!");
    // This is a regular vtable.
    return CGM.getCXXABI().getAddrOfVTable(MostDerivedClass, CharUnits());
  }

  return CGVT.GenerateConstructionVTable(MostDerivedClass,
                                         VTable.getBaseSubobject(),
                                         VTable.isVirtual(),
                                         Linkage,
                                         AddressPoints);
}

void
CodeGenVTables::EmitVTTDefinition(llvm::GlobalVariable *VTT,
                                  llvm::GlobalVariable::LinkageTypes Linkage,
                                  const CXXRecordDecl *RD) {
  VTTBuilder Builder(CGM.getContext(), RD, /*GenerateDefinition=*/true);
  llvm::ArrayType *ArrayType = llvm::ArrayType::get(
      CGM.GlobalsInt8PtrTy, Builder.getVTTComponents().size());

  SmallVector<llvm::GlobalVariable *, 8> VTables;
  SmallVector<VTableAddressPointsMapTy, 8> VTableAddressPoints;
  for (const VTTVTable *i = Builder.getVTTVTables().begin(),
                       *e = Builder.getVTTVTables().end(); i != e; ++i) {
    VTableAddressPoints.push_back(VTableAddressPointsMapTy());
    VTables.push_back(GetAddrOfVTTVTable(*this, CGM, RD, *i, Linkage,
                                         VTableAddressPoints.back()));
  }

  SmallVector<llvm::Constant *, 8> VTTComponents;
  for (const auto &[Idx, C] : llvm::enumerate(Builder.getVTTComponents())) {
    const VTTVTable &VTTVT = Builder.getVTTVTables()[C.VTableIndex];
    llvm::GlobalVariable *VTable = VTables[C.VTableIndex];
    VTableLayout::AddressPointLocation AddressPoint;
    if (VTTVT.getBase() == RD) {
      // Just get the address point for the regular vtable.
      AddressPoint =
          getItaniumVTableContext().getVTableLayout(RD).getAddressPoint(
              C.VTableBase);
    } else {
      AddressPoint = VTableAddressPoints[C.VTableIndex].lookup(C.VTableBase);
      assert(AddressPoint.AddressPointIndex != 0 &&
             "Did not find ctor vtable address point!");
    }

    llvm::Constant *Idxs[] = {
        llvm::ConstantInt::get(CGM.Int32Ty, 0),
        llvm::ConstantInt::get(CGM.Int32Ty, AddressPoint.VTableIndex),
        llvm::ConstantInt::get(CGM.Int32Ty, AddressPoint.AddressPointIndex),
    };

    // Add inrange attribute to indicate that only the VTableIndex can be
    // accessed.
    unsigned ComponentSize =
        CGM.getDataLayout().getTypeAllocSize(getVTableComponentType());
    unsigned VTableSize = CGM.getDataLayout().getTypeAllocSize(
        cast<llvm::StructType>(VTable->getValueType())
            ->getElementType(AddressPoint.VTableIndex));
    unsigned Offset = ComponentSize * AddressPoint.AddressPointIndex;
    llvm::ConstantRange InRange(
        llvm::APInt(32, (int)-Offset, true),
        llvm::APInt(32, (int)(VTableSize - Offset), true));
    llvm::Constant *Init = llvm::ConstantExpr::getGetElementPtr(
        CGM.getDataLayout(), VTable->getValueType(), VTable, Idxs,
        llvm::GEPNoWrapFlags::inBounds(), InRange);

    if (auto PAuthQual =
            CGM.getVTablePointerAuthentication(VTTVT.getBase(),
                                               /*IsVTTEntry=*/true)) {
      llvm::Constant *Address = nullptr;
      if (PAuthQual->isAddressDiscriminated())
        Address = llvm::ConstantExpr::getGetElementPtr(
            CGM.getDataLayout(), VTT->getType(), VTT,
            llvm::ConstantInt::get(CGM.Int32Ty, Idx));
      auto *Discriminator = llvm::ConstantInt::get(
          CGM.IntPtrTy, PAuthQual->getExtraDiscriminator());
      Init = CGM.getConstantSignedPointer(Init, PAuthQual->getKey(), Address,
                                          Discriminator);
    }
    VTTComponents.push_back(Init);
  }

  llvm::Constant *Init = llvm::ConstantArray::get(ArrayType, VTTComponents);

  VTT->setInitializer(Init);

  // Set the correct linkage.
  VTT->setLinkage(Linkage);

  if (CGM.supportsCOMDAT() && VTT->isWeakForLinker())
    VTT->setComdat(CGM.getModule().getOrInsertComdat(VTT->getName()));

  // Set the visibility. This will already have been set on the VTT declaration.
  // Set it again, now that we have a definition, as the implicit visibility can
  // apply differently to definitions.
  CGM.setGVProperties(VTT, RD);
}

llvm::GlobalVariable *CodeGenVTables::GetAddrOfVTT(const CXXRecordDecl *RD) {
  assert(RD->getNumVBases() && "Only classes with virtual bases need a VTT");

  SmallString<256> OutName;
  llvm::raw_svector_ostream Out(OutName);
  cast<ItaniumMangleContext>(CGM.getCXXABI().getMangleContext())
      .mangleCXXVTT(RD, Out);
  StringRef Name = OutName.str();

  // This will also defer the definition of the VTT.
  (void) CGM.getCXXABI().getAddrOfVTable(RD, CharUnits());

  VTTBuilder Builder(CGM.getContext(), RD, /*GenerateDefinition=*/false);

  llvm::ArrayType *ArrayType = llvm::ArrayType::get(
      CGM.GlobalsInt8PtrTy, Builder.getVTTComponents().size());
  llvm::Align Align = CGM.getDataLayout().getABITypeAlign(CGM.GlobalsInt8PtrTy);

  llvm::GlobalVariable *GV = CGM.CreateOrReplaceCXXRuntimeVariable(
      Name, ArrayType, llvm::GlobalValue::ExternalLinkage, Align);
  GV->setUnnamedAddr(llvm::GlobalValue::UnnamedAddr::Global);
  CGM.setGVProperties(GV, RD);
  return GV;
}

uint64_t CodeGenVTables::getSubVTTIndex(const CXXRecordDecl *RD,
                                        BaseSubobject Base) {
  BaseSubobjectPairTy ClassSubobjectPair(RD, Base);

  SubVTTIndicesMapTy::iterator I = SubVTTIndices.find(ClassSubobjectPair);
  if (I != SubVTTIndices.end())
    return I->second;

  VTTBuilder Builder(CGM.getContext(), RD, /*GenerateDefinition=*/false);

  for (llvm::DenseMap<BaseSubobject, uint64_t>::const_iterator
           I = Builder.getSubVTTIndices().begin(),
           E = Builder.getSubVTTIndices().end();
       I != E; ++I) {
    // Insert all indices.
    BaseSubobjectPairTy ClassSubobjectPair(RD, I->first);

    SubVTTIndices.insert(std::make_pair(ClassSubobjectPair, I->second));
  }

  I = SubVTTIndices.find(ClassSubobjectPair);
  assert(I != SubVTTIndices.end() && "Did not find index!");

  return I->second;
}

uint64_t
CodeGenVTables::getSecondaryVirtualPointerIndex(const CXXRecordDecl *RD,
                                                BaseSubobject Base) {
  SecondaryVirtualPointerIndicesMapTy::iterator I =
    SecondaryVirtualPointerIndices.find(std::make_pair(RD, Base));

  if (I != SecondaryVirtualPointerIndices.end())
    return I->second;

  VTTBuilder Builder(CGM.getContext(), RD, /*GenerateDefinition=*/false);

  // Insert all secondary vpointer indices.
  for (llvm::DenseMap<BaseSubobject, uint64_t>::const_iterator I =
       Builder.getSecondaryVirtualPointerIndices().begin(),
       E = Builder.getSecondaryVirtualPointerIndices().end(); I != E; ++I) {
    std::pair<const CXXRecordDecl *, BaseSubobject> Pair =
      std::make_pair(RD, I->first);

    SecondaryVirtualPointerIndices.insert(std::make_pair(Pair, I->second));
  }

  I = SecondaryVirtualPointerIndices.find(std::make_pair(RD, Base));
  assert(I != SecondaryVirtualPointerIndices.end() && "Did not find index!");

  return I->second;
}
