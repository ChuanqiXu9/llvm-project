set(LLVM_LINK_COMPONENTS
  Core
  Demangle
  FrontendHLSL
  FrontendOpenMP
  MC
  Support
  TargetParser
  )

clang_tablegen(OpenCLBuiltins.inc -gen-clang-opencl-builtins
  SOURCE OpenCLBuiltins.td
  TARGET ClangOpenCLBuiltinsImpl
  )

file(GLOB_RECURSE CLANGSEMA_PUB_MODULES_0 CONFIGURE_DEPENDS "${CLANG_SOURCE_DIR}/include/clang/Sema/*.cppm")
file(GLOB_RECURSE CLANGSEMA_PRIV_MODULES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cppm")

add_clang_library(clangSema

  MODULE_SOURCES
  ${CLANGSEMA_PUB_MODULES_0}
  ${CLANGSEMA_PRIV_MODULES}
  ${CMAKE_CURRENT_SOURCE_DIR}/AnalysisBasedWarnings.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CheckExprLifetime.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CodeCompleteConsumer.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/DeclSpec.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/DelayedDiagnostic.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/HeuristicResolver.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/HLSLBuiltinTypeDeclBuilder.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/HLSLExternalSemaSource.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/IdentifierResolver.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/JumpDiagnostics.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/MultiplexExternalSemaSource.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ParsedAttr.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Scope.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ScopeInfo.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Sema.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaAMDGPU.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaARM.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaAVR.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaAccess.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaAttr.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaAPINotes.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaAvailability.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaBPF.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaBase.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaBoundsSafety.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaCXXScopeSpec.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaCast.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaChecking.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaCodeComplete.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaConcept.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaConsumer.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaCoroutine.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaCUDA.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaDirectX.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaDecl.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaDeclAttr.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaDeclCXX.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaDeclObjC.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaExceptionSpec.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaExpand.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaExpr.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaExprCXX.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaExprMember.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaExprObjC.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaFixItUtils.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaFunctionEffects.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaHLSL.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaHexagon.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaInit.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaLambda.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaLookup.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaLoongArch.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaM68k.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaMIPS.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaMSP430.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaModule.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaNVPTX.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaObjC.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaObjCProperty.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaOpenACC.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaOpenACCAtomic.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaOpenACCClause.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaOpenACCClauseAppertainment.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaOpenCL.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaOpenMP.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaOverload.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaPPC.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaProxy.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaPseudoObject.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaRISCV.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaStmt.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaStmtAsm.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaStmtAttr.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaSPIRV.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaSYCL.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaSwift.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaSystemZ.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaTemplate.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaTemplateDeduction.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaTemplateDeductionGuide.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaTemplateInstantiate.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaTemplateInstantiateDecl.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaTemplateVariadic.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaType.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaTypeTraits.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaWasm.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SemaX86.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/TypeLocBuilder.cpp

  LLVM_MODULES
  clang_llvm_core_module
  clang_llvm_mc_module
  clang_llvm_ir_module

  DEPENDS
  ClangOpenCLBuiltinsImpl
  acc_gen
  omp_gen
  ClangDriverOptions
  # SemaAMDGPU.cpp includes AMDGPUTargetParser.h, which includes generated
  # TargetParser headers.
  target_parser_gen

  LINK_LIBS
  clangAPINotes
  clangAST
  clangAnalysis
  clangAnalysisLifetimeSafety
  clangBasic
  clangEdit
  clangLex
  clangSupport
  
  )
