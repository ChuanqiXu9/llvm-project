set(LLVM_LINK_COMPONENTS
  Option
  Support
  )

set(link_libs
  clangScalableStaticAnalysisAnalyses
  clangScalableStaticAnalysisCore
  clangScalableStaticAnalysisFrontend
  clangScalableStaticAnalysisSourceTransformation
  clangBasic
  clangCodeGen
  clangDriver
  clangOptions
  clangExtractAPI
  clangFrontend
  clangRewriteFrontend
  )

set(cir_link_libs)
if(CLANG_ENABLE_CIR)
  set(cir_link_libs
    clangCIRFrontendAction
    clangCIRLoweringDirectToLLVM
    MLIRCIRTransforms
    MLIRIR
    MLIRPass
    )

  include_directories(${LLVM_MAIN_SRC_DIR}/../mlir/include)
  include_directories(${LLVM_BINARY_DIR}/tools/mlir/include)
endif()

if(CLANG_ENABLE_STATIC_ANALYZER)
  list(APPEND link_libs
    clangStaticAnalyzerFrontend
    )
endif()

file(GLOB_RECURSE CLANGFRONTENDTOOL_PUB_MODULES_0 CONFIGURE_DEPENDS "${CLANG_SOURCE_DIR}/include/clang/FrontendTool/*.cppm")
file(GLOB_RECURSE CLANGFRONTENDTOOL_PRIV_MODULES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cppm")

add_clang_library(clangFrontendTool

  MODULE_SOURCES
  ${CLANGFRONTENDTOOL_PUB_MODULES_0}
  ${CLANGFRONTENDTOOL_PRIV_MODULES}
  ${CMAKE_CURRENT_SOURCE_DIR}/ExecuteCompilerInvocation.cpp

  LLVM_MODULES
  clang_llvm_core_module

  DEPENDS
  ClangDriverOptions

  LINK_LIBS
  ${link_libs}
  
  )

if(CLANG_ENABLE_CIR)
  # Linked here so that LINK_LIBS keeps one visibility for LLVM components.
  target_link_libraries(clangFrontendTool PRIVATE ${cir_link_libs})
  target_include_directories(clangFrontendTool PRIVATE ${LLVM_MAIN_SRC_DIR}/../mlir/include)
  target_include_directories(clangFrontendTool PRIVATE ${LLVM_BINARY_DIR}/tools/mlir/include)
endif()
