module clang:impl.CodeGen.Targets.TCE.tu;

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

//===- TCE.cpp ------------------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//


using namespace clang;
using namespace clang::CodeGen;

//===----------------------------------------------------------------------===//
// TCE ABI Implementation (see http://tce.cs.tut.fi). Uses mostly the defaults.
// Currently subclassed only to implement custom OpenCL C function attribute
// handling.
//===----------------------------------------------------------------------===//

namespace {

class TCETargetCodeGenInfo : public TargetCodeGenInfo {
public:
  TCETargetCodeGenInfo(CodeGenTypes &CGT)
      : TargetCodeGenInfo(std::make_unique<DefaultABIInfo>(CGT)) {}

  void setTargetAttributes(const Decl *D, llvm::GlobalValue *GV,
                           CodeGen::CodeGenModule &M) const override;
};

void TCETargetCodeGenInfo::setTargetAttributes(
    const Decl *D, llvm::GlobalValue *GV, CodeGen::CodeGenModule &M) const {
  if (GV->isDeclaration())
    return;
  const FunctionDecl *FD = dyn_cast_or_null<FunctionDecl>(D);
  if (!FD) return;

  llvm::Function *F = cast<llvm::Function>(GV);

  if (M.getLangOpts().OpenCL) {
    if (FD->hasAttr<DeviceKernelAttr>()) {
      const ReqdWorkGroupSizeAttr *Attr = FD->getAttr<ReqdWorkGroupSizeAttr>();
      if (Attr) {
        // Convert the reqd_work_group_size() attributes to metadata.
        llvm::LLVMContext &Context = F->getContext();
        llvm::NamedMDNode *OpenCLMetadata =
            M.getModule().getOrInsertNamedMetadata(
                "opencl.kernel_wg_size_info");

        auto Eval = [&](Expr *E) {
          return E->EvaluateKnownConstInt(FD->getASTContext());
        };
        SmallVector<llvm::Metadata *, 5> Operands{
            llvm::ConstantAsMetadata::get(F),
            llvm::ConstantAsMetadata::get(llvm::Constant::getIntegerValue(
                M.Int32Ty, Eval(Attr->getXDim()))),
            llvm::ConstantAsMetadata::get(llvm::Constant::getIntegerValue(
                M.Int32Ty, Eval(Attr->getYDim()))),
            llvm::ConstantAsMetadata::get(llvm::Constant::getIntegerValue(
                M.Int32Ty, Eval(Attr->getZDim()))),
            // Add a boolean constant operand for "required" (true) or "hint"
            // (false) for implementing the work_group_size_hint attr later.
            // Currently always true as the hint is not yet implemented.
            llvm::ConstantAsMetadata::get(llvm::ConstantInt::getTrue(Context))};
        OpenCLMetadata->addOperand(llvm::MDNode::get(Context, Operands));
      }
    }
  }
}

}

std::unique_ptr<TargetCodeGenInfo>
CodeGen::createTCETargetCodeGenInfo(CodeGenModule &CGM) {
  return std::make_unique<TCETargetCodeGenInfo>(CGM.getTypes());
}
