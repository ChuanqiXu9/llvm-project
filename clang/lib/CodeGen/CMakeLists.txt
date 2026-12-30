set(LLVM_LINK_COMPONENTS
  ABI
  AggressiveInstCombine
  Analysis
  BitReader
  BitWriter
  CodeGen
  CodeGenTypes
  Core
  Coroutines
  Coverage
  Demangle
  Extensions
  FrontendDriver
  FrontendHLSL
  FrontendOpenMP
  FrontendOffloading
  HIPStdPar
  IPO
  IRPrinter
  IRReader
  InstCombine
  Instrumentation
  LTO
  Linker
  MC
  ObjCARCOpts
  Object
  Option
  Passes
  Plugins
  ProfileData
  ScalarOpts
  Support
  Target
  TargetParser
  TransformUtils
  )

# Workaround for MSVC ARM64 performance regression:
# https://developercommunity.visualstudio.com/t/Compiling-a-specific-code-for-ARM64-with/10444970
# Since /O1 and /O2 represent a set of optimizations,
# our goal is to disable the /Og flag while retaining the other optimizations from the /O1|/O2 set
if(MSVC AND NOT CMAKE_CXX_COMPILER_ID MATCHES Clang
    AND MSVC_VERSION VERSION_GREATER_EQUAL 1932
    AND MSVC_VERSION VERSION_LESS 1939
    AND CMAKE_SYSTEM_PROCESSOR MATCHES "ARM64")

  string(TOUPPER "${CMAKE_BUILD_TYPE}" uppercase_CMAKE_BUILD_TYPE)
  string(REGEX MATCHALL "/[Oo][12]" opt_flags "${CMAKE_CXX_FLAGS} ${CMAKE_CXX_FLAGS_${uppercase_CMAKE_BUILD_TYPE}}")
  if (opt_flags)
    if(opt_flags MATCHES "1$")
      set(opt_flags "/Od;/Os;/Oy;/Ob2;/GF;/Gy")
    elseif (opt_flags MATCHES "2$")
      set(opt_flags "/Od;/Oi;/Ot;/Oy;/Ob2;/GF;/Gy")
    endif()
    set_source_files_properties(CGBuiltin.cpp PROPERTIES COMPILE_OPTIONS "${opt_flags}")
  endif()
endif()

set(LLVM_TARGET_DEFINITIONS CodeGenCLOptions.td)
llvm_tablegen(CodeGenCLOptions.inc -gen-opt-parser-defs)
add_public_tablegen_target(CodeGenCLOptionsTableGen)

file(GLOB_RECURSE CLANGCODEGEN_PUB_MODULES_0 CONFIGURE_DEPENDS "${CLANG_SOURCE_DIR}/include/clang/CodeGen/*.cppm")
file(GLOB_RECURSE CLANGCODEGEN_PRIV_MODULES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cppm")

add_clang_library(clangCodeGen

  MODULE_SOURCES
  ${CLANGCODEGEN_PUB_MODULES_0}
  ${CLANGCODEGEN_PRIV_MODULES}
  ${CMAKE_CURRENT_SOURCE_DIR}/ABIInfo.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ABIInfoImpl.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/BackendUtil.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CGAtomic.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CGBlocks.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CGBuiltin.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CGCUDANV.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CGCUDARuntime.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CGCXX.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CGCXXABI.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CGCall.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CGClass.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CGCleanup.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CGCoroutine.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CGDebugInfo.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CGDecl.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CGDeclCXX.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CGException.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CGExpr.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CGExprAgg.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CGExprCXX.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CGExprComplex.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CGExprConstant.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CGExprScalar.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CGGPUBuiltin.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CGHLSLRuntime.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CGHLSLBuiltins.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CGLoopInfo.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CGNonTrivialStruct.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CGObjC.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CGObjCGNU.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CGObjCMac.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CGObjCRuntime.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CGOpenCLRuntime.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CGOpenMPRuntime.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CGOpenMPRuntimeGPU.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CGPointerAuth.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CGRecordLayoutBuilder.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CGStmt.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CGStmtOpenMP.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CGVTT.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CGVTables.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CodeGenABITypes.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CodeGenAction.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CodeGenCLOptions.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CodeGenFunction.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CodeGenModule.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CodeGenPGO.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CodeGenSYCL.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CodeGenTBAA.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CodeGenTypes.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ConstantInitBuilder.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CoverageMappingGen.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ItaniumCXXABI.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/HLSLBufferLayoutBuilder.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/LinkInModulesPass.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/MacroPPCallbacks.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/MicrosoftCXXABI.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ModuleBuilder.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ModuleLinker.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ObjectFilePCHContainerWriter.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/PatternInit.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/QualTypeMapper.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SanitizerMetadata.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SwiftCallingConv.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/TargetBuiltins/ARM.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/TargetBuiltins/AVR.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/TargetBuiltins/AMDGPU.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/TargetBuiltins/DirectX.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/TargetBuiltins/Hexagon.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/TargetBuiltins/NVPTX.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/TargetBuiltins/PPC.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/TargetBuiltins/RISCV.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/TargetBuiltins/SPIR.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/TargetBuiltins/SystemZ.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/TargetBuiltins/WebAssembly.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/TargetBuiltins/X86.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/TargetInfo.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/AArch64.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/AMDGPU.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/ARC.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/ARM.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/AVR.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/BPF.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/CSKY.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/DirectX.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/Hexagon.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/Lanai.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/LoongArch.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/M68k.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/MSP430.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/Mips.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/NVPTX.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/PPC.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/RISCV.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/SPIR.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/Sparc.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/SystemZ.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/TCE.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/VE.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/WebAssembly.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/X86.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/XCore.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/Xtensa.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/TrapReasonBuilder.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/VarBypassDetector.cpp

  LLVM_MODULES
  clang_llvm_core_module
  clang_llvm_mc_module
  clang_llvm_ir_module

  DEPENDS
  CodeGenCLOptionsTableGen
  intrinsics_gen
  ClangDriverOptions
  # These generated headers are included transitively.
  analysis_gen
  target_parser_gen

  LINK_LIBS
  clangAST
  clangAnalysis
  clangBasic
  clangCodeGenUtils
  clangFrontend
  clangLex
  clangSerialization
  
  )
