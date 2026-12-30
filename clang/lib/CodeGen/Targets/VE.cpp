module clang:impl.CodeGen.Targets.VE.tu;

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
import :CodeGen.CodeGenABITypes;
import :CodeGen.ModuleLinker;
import :CodeGenUtils.CallUtils;
import :CodeGenUtils.LoopAttributes;
import :CodeGenUtils.TargetUtils;
import :Lex.PreprocessorOptions;
import :impl.CodeGen.ABIInfo;
import :impl.CodeGen.ABIInfoImpl;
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
import :impl.CodeGen.TargetInfo;
import :impl.CodeGen.TrapReasonBuilder;
import :impl.CodeGen.VarBypassDetector;

//===- VE.cpp -------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//


using namespace clang;
using namespace clang::CodeGen;

//===----------------------------------------------------------------------===//
// VE ABI Implementation.
//
namespace {
class VEABIInfo : public DefaultABIInfo {
public:
  VEABIInfo(CodeGenTypes &CGT) : DefaultABIInfo(CGT) {}

private:
  ABIArgInfo classifyReturnType(QualType RetTy) const;
  ABIArgInfo classifyArgumentType(QualType RetTy) const;
  void computeInfo(CGFunctionInfo &FI) const override;
};
} // end anonymous namespace

ABIArgInfo VEABIInfo::classifyReturnType(QualType Ty) const {
  if (Ty->isAnyComplexType())
    return ABIArgInfo::getDirect();
  uint64_t Size = getContext().getTypeSize(Ty);
  if (Size < 64 && Ty->isIntegerType())
    return ABIArgInfo::getExtend(Ty);
  return DefaultABIInfo::classifyReturnType(Ty);
}

ABIArgInfo VEABIInfo::classifyArgumentType(QualType Ty) const {
  if (Ty->isAnyComplexType())
    return ABIArgInfo::getDirect();
  uint64_t Size = getContext().getTypeSize(Ty);
  if (Size < 64 && Ty->isIntegerType())
    return ABIArgInfo::getExtend(Ty);
  return DefaultABIInfo::classifyArgumentType(Ty);
}

void VEABIInfo::computeInfo(CGFunctionInfo &FI) const {
  FI.getReturnInfo() = classifyReturnType(FI.getReturnType());
  for (auto &Arg : FI.arguments())
    Arg.info = classifyArgumentType(Arg.type);
}

namespace {
class VETargetCodeGenInfo : public TargetCodeGenInfo {
public:
  VETargetCodeGenInfo(CodeGenTypes &CGT)
      : TargetCodeGenInfo(std::make_unique<VEABIInfo>(CGT)) {}
  // VE ABI requires the arguments of variadic and prototype-less functions
  // are passed in both registers and memory.
  bool isNoProtoCallVariadic(const CallArgList &args,
                             const FunctionNoProtoType *fnType) const override {
    return true;
  }
};
} // end anonymous namespace

std::unique_ptr<TargetCodeGenInfo>
CodeGen::createVETargetCodeGenInfo(CodeGenModule &CGM) {
  return std::make_unique<VETargetCodeGenInfo>(CGM.getTypes());
}
