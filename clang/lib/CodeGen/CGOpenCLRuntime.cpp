module;
#include "LLVMMacros.h"

module clang:impl.CodeGen.CGOpenCLRuntime.tu;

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
import :AST.Expr;
import :AST.ExprCXX;
import :AST.ExprObjC;
import :AST.ExprOpenMP;
import :AST.GlobalDecl;
import :AST.Mangle;
import :AST.StmtOpenACC;
import :AST.StmtOpenMP;
import :AST.StmtSYCL;
import :AST.Type;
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
import :Basic.SyncScope;
import :Basic.TargetInfo;
import :Basic.XRayLists;
import :CodeGen.CGFunctionInfo;
import :CodeGen.ConstantInitBuilder;
import :CodeGen.ModuleLinker;
import :CodeGenUtils.CallUtils;
import :CodeGenUtils.LoopAttributes;
import :CodeGenUtils.TargetUtils;
import :Lex.PreprocessorOptions;
import :impl.CodeGen.Address;
import :impl.CodeGen.CGBuilder;
import :impl.CodeGen.CGCall;
import :impl.CodeGen.CGLoopInfo;
import :impl.CodeGen.CGOpenCLRuntime;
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
import :impl.CodeGen.TargetInfo;
import :impl.CodeGen.TrapReasonBuilder;
import :impl.CodeGen.VarBypassDetector;

//===----- CGOpenCLRuntime.cpp - Interface to OpenCL Runtimes -------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// This provides an abstract class for OpenCL code generation.  Concrete
// subclasses of this implement code generation for specific OpenCL
// runtime libraries.
//
//===----------------------------------------------------------------------===//


using namespace clang;
using namespace CodeGen;

CGOpenCLRuntime::~CGOpenCLRuntime() {}

void CGOpenCLRuntime::EmitWorkGroupLocalVarDecl(CodeGenFunction &CGF,
                                                const VarDecl &D) {
  return CGF.EmitStaticVarDecl(D, llvm::GlobalValue::InternalLinkage);
}

llvm::Type *CGOpenCLRuntime::convertOpenCLSpecificType(const Type *T) {
  assert(T->isOpenCLSpecificType() && "Not an OpenCL specific type!");

  // Check if the target has a specific translation for this type first.
  if (llvm::Type *TransTy = CGM.getTargetCodeGenInfo().getOpenCLType(CGM, T))
    return TransTy;

  if (T->isSamplerT())
    return getSamplerType(T);

  return getPointerType(T);
}

llvm::PointerType *CGOpenCLRuntime::getPointerType(const Type *T) {
  uint32_t AddrSpc = CGM.getContext().getTargetAddressSpace(
      CGM.getContext().getOpenCLTypeAddrSpace(T));
  return llvm::PointerType::get(CGM.getLLVMContext(), AddrSpc);
}

llvm::Type *CGOpenCLRuntime::getPipeType(const PipeType *T) {
  if (llvm::Type *PipeTy = CGM.getTargetCodeGenInfo().getOpenCLType(CGM, T))
    return PipeTy;

  if (!PipeTy)
    PipeTy = getPointerType(T);
  return PipeTy;
}

llvm::Type *CGOpenCLRuntime::getSamplerType(const Type *T) {
  if (SamplerTy)
    return SamplerTy;

  if (llvm::Type *TransTy = CGM.getTargetCodeGenInfo().getOpenCLType(
          CGM, CGM.getContext().OCLSamplerTy.getTypePtr()))
    SamplerTy = TransTy;
  else
    SamplerTy = getPointerType(T);
  return SamplerTy;
}

llvm::Value *CGOpenCLRuntime::getPipeElemSize(const Expr *PipeArg) {
  const PipeType *PipeTy = PipeArg->getType()->castAs<PipeType>();
  // The type of the last (implicit) argument to be passed.
  llvm::Type *Int32Ty = llvm::IntegerType::getInt32Ty(CGM.getLLVMContext());
  unsigned TypeSize = CGM.getContext()
                          .getTypeSizeInChars(PipeTy->getElementType())
                          .getQuantity();
  return llvm::ConstantInt::get(Int32Ty, TypeSize, false);
}

llvm::Value *CGOpenCLRuntime::getPipeElemAlign(const Expr *PipeArg) {
  const PipeType *PipeTy = PipeArg->getType()->castAs<PipeType>();
  // The type of the last (implicit) argument to be passed.
  llvm::Type *Int32Ty = llvm::IntegerType::getInt32Ty(CGM.getLLVMContext());
  unsigned TypeSize = CGM.getContext()
                          .getTypeAlignInChars(PipeTy->getElementType())
                          .getQuantity();
  return llvm::ConstantInt::get(Int32Ty, TypeSize, false);
}

llvm::PointerType *CGOpenCLRuntime::getGenericVoidPointerType() {
  assert(CGM.getLangOpts().OpenCL);
  return llvm::PointerType::get(
      CGM.getLLVMContext(),
      CGM.getContext().getTargetAddressSpace(LangAS::opencl_generic));
}

// Get the block literal from an expression derived from the block expression.
// OpenCL v2.0 s6.12.5:
// Block variable declarations are implicitly qualified with const. Therefore
// all block variables must be initialized at declaration time and may not be
// reassigned.
static const BlockExpr *getBlockExpr(const Expr *E) {
  const Expr *Prev = nullptr; // to make sure we do not stuck in infinite loop.
  while(!isa<BlockExpr>(E) && E != Prev) {
    Prev = E;
    E = E->IgnoreCasts();
    if (auto DR = dyn_cast<DeclRefExpr>(E)) {
      E = cast<VarDecl>(DR->getDecl())->getInit();
    }
  }
  return cast<BlockExpr>(E);
}

/// Record emitted llvm invoke function and llvm block literal for the
/// corresponding block expression.
void CGOpenCLRuntime::recordBlockInfo(const BlockExpr *E,
                                      llvm::Function *InvokeF,
                                      llvm::Value *Block, llvm::Type *BlockTy) {
  assert(!EnqueuedBlockMap.contains(E) && "Block expression emitted twice");
  assert(isa<llvm::Function>(InvokeF) && "Invalid invoke function");
  assert(Block->getType()->isPointerTy() && "Invalid block literal type");
  EnqueuedBlockInfo &BlockInfo = EnqueuedBlockMap[E];
  BlockInfo.InvokeFunc = InvokeF;
  BlockInfo.BlockArg = Block;
  BlockInfo.BlockTy = BlockTy;
  BlockInfo.KernelHandle = nullptr;
}

llvm::Function *CGOpenCLRuntime::getInvokeFunction(const Expr *E) {
  return EnqueuedBlockMap[getBlockExpr(E)].InvokeFunc;
}

CGOpenCLRuntime::EnqueuedBlockInfo
CGOpenCLRuntime::emitOpenCLEnqueuedBlock(CodeGenFunction &CGF, const Expr *E) {
  CGF.EmitScalarExpr(E);

  // The block literal may be assigned to a const variable. Chasing down
  // to get the block literal.
  const BlockExpr *Block = getBlockExpr(E);

  auto It = EnqueuedBlockMap.find(Block);
  assert(It != EnqueuedBlockMap.end() && "Block expression not emitted");
  EnqueuedBlockInfo &BlockInfo = It->second;

  // Do not emit the block wrapper again if it has been emitted.
  if (BlockInfo.KernelHandle) {
    return BlockInfo;
  }

  auto *F = CGF.getTargetHooks().createEnqueuedBlockKernel(
      CGF, BlockInfo.InvokeFunc, BlockInfo.BlockTy);

  // The common part of the post-processing of the kernel goes here.
  BlockInfo.KernelHandle = F;
  return BlockInfo;
}
