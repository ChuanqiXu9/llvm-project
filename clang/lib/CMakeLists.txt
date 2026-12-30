# HAS_WERROR_GLOBAL_CTORS and LLVM_HAS_NOGLOBAL_CTOR_MUTEX are cached by
# llvm/lib/Support/CMakeLists.txt. They are unset in a standalone build, which
# skips the check.
if (HAS_WERROR_GLOBAL_CTORS AND LLVM_HAS_NOGLOBAL_CTOR_MUTEX)
  set(CLANG_LIB_WERROR_GLOBAL_CTORS ON)
  string(APPEND CMAKE_CXX_FLAGS " -Werror=global-constructors")
endif()

add_subdirectory(Headers)
add_subdirectory(Basic)
add_subdirectory(APINotes)
add_subdirectory(Lex)
add_subdirectory(Parse)
add_subdirectory(AST)
add_subdirectory(ASTMatchers)
add_subdirectory(CrossTU)
add_subdirectory(Sema)
add_subdirectory(CodeGenUtils)
add_subdirectory(CodeGen)
add_subdirectory(Analysis)
add_subdirectory(Edit)
add_subdirectory(ExtractAPI)
add_subdirectory(Rewrite)
add_subdirectory(Driver)
add_subdirectory(Options)
add_subdirectory(Serialization)
add_subdirectory(Frontend)
add_subdirectory(FrontendTool)
add_subdirectory(Tooling)
add_subdirectory(DependencyScanning)
if(NOT CLANG_NATIVE_MODULES_CORE_ONLY)
  add_subdirectory(DirectoryWatcher)
  add_subdirectory(Index)
  add_subdirectory(IndexSerialization)
endif()
add_subdirectory(InstallAPI)
add_subdirectory(ScalableStaticAnalysis)
add_subdirectory(StaticAnalyzer)
if(NOT CLANG_NATIVE_MODULES_CORE_ONLY)
  add_subdirectory(Format)
  if(CLANG_INCLUDE_TESTS)
    add_subdirectory(Testing)
  endif()
  add_subdirectory(Interpreter)
endif()
add_subdirectory(Support)
add_subdirectory(UnifiedSymbolResolution)

if(CLANG_ENABLE_CIR)
  add_subdirectory(CIR)
endif()

# Primary module interface (`export module clang;`) re-exporting all Core Clang
# public interface partitions.
add_clang_library(clangCoreModule
  MODULE_SOURCES
  ${CLANG_SOURCE_DIR}/include/clang/clang.cppm

  LLVM_MODULES
  clang_llvm_core_module
  clang_llvm_mc_module
  clang_llvm_ir_module

  LINK_LIBS
  clangSupport
  clangBasic
  clangOptions
  clangAPINotes
  clangLex
  clangRewrite
  clangToolingCore
  clangAST
  clangEdit
  clangASTMatchers
  clangCodeGenUtils
  clangUnifiedSymbolResolution
  clangAnalysis
  clangAnalysisLifetimeSafety
  clangSema
  clangParse
  clangSerialization
  clangCrossTU
  clangFrontend
  clangRewriteFrontend
  clangCodeGen
  clangDependencyScanning
  clangExtractAPI
  clangInstallAPI
  clangScalableStaticAnalysisCore
  clangScalableStaticAnalysisAnalyses
  clangScalableStaticAnalysisSourceTransformation
  clangScalableStaticAnalysisFrontend
  clangDriver
  clangStaticAnalyzerCore
  clangStaticAnalyzerCheckers
  clangStaticAnalyzerFrontend
  clangFrontendTool
)

# Libraries that still have static initializers. Remove a library once it has
# none, so that it cannot regain them.
if (CLANG_LIB_WERROR_GLOBAL_CTORS)
  foreach(lib
      SSAFExamplePlugin
      clangBasic
      clangDriver
      clangFormat
      clangFrontendTool
      clangInstallAPI
      clangInterpreter
      clangScalableStaticAnalysisAnalyses
      clangScalableStaticAnalysisCore
      clangScalableStaticAnalysisSourceTransformation
      clangSema
      clangSerialization
      clangStaticAnalyzerCheckers
      clangStaticAnalyzerCore
      clangStaticAnalyzerFrontend
      clangTooling
      clangToolingInclusions
      )
    if (TARGET obj.${lib})
      target_compile_options(obj.${lib} PRIVATE -Wno-global-constructors)
    elseif (TARGET ${lib})
      target_compile_options(${lib} PRIVATE -Wno-global-constructors)
    endif()
  endforeach()
endif()
