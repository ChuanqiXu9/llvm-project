module clang:impl.CodeGen.TargetBuiltins.AVR.tu;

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
import :Basic.TargetBuiltins;
import :Basic.TargetInfo;
import :Basic.XRayLists;
import :CodeGen.CGFunctionInfo;
import :CodeGen.ModuleLinker;
import :CodeGenUtils.CallUtils;
import :CodeGenUtils.LoopAttributes;
import :CodeGenUtils.TargetUtils;
import :Lex.PreprocessorOptions;
import :impl.CodeGen.Address;
import :impl.CodeGen.CGBuilder;
import :impl.CodeGen.CGBuiltin;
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

//===------ AVR.cpp - Emit LLVM Code for AVR builtins ---------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// This contains code to emit Builtin calls as LLVM code.
//
//===----------------------------------------------------------------------===//


using namespace clang;
using namespace CodeGen;
using namespace llvm;

Value *CodeGenFunction::EmitAVRBuiltinExpr(unsigned BuiltinID,
                                           const CallExpr *E) {
  switch (BuiltinID) {
  default:
    return nullptr;
  case AVR::BI__builtin_avr_nop:
    return Builder.CreateCall(CGM.getIntrinsic(Intrinsic::avr_nop));
  case AVR::BI__builtin_avr_sei:
    return Builder.CreateCall(CGM.getIntrinsic(Intrinsic::avr_sei));
  case AVR::BI__builtin_avr_cli:
    return Builder.CreateCall(CGM.getIntrinsic(Intrinsic::avr_cli));
  case AVR::BI__builtin_avr_sleep:
    return Builder.CreateCall(CGM.getIntrinsic(Intrinsic::avr_sleep));
  case AVR::BI__builtin_avr_wdr:
    return Builder.CreateCall(CGM.getIntrinsic(Intrinsic::avr_wdr));
  case AVR::BI__builtin_avr_swap: {
    Value *Arg0 = EmitScalarExpr(E->getArg(0));
    return Builder.CreateCall(CGM.getIntrinsic(Intrinsic::avr_swap), Arg0);
  }
  }
}
