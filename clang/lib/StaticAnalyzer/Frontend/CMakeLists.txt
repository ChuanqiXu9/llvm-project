include_directories( ${CMAKE_CURRENT_BINARY_DIR}/../Checkers )

set(LLVM_LINK_COMPONENTS
  Support
  )

file(GLOB_RECURSE CLANGSTATICANALYZERFRONTEND_PUB_MODULES_0 CONFIGURE_DEPENDS "${CLANG_SOURCE_DIR}/include/clang/StaticAnalyzer/Frontend/*.cppm")
file(GLOB_RECURSE CLANGSTATICANALYZERFRONTEND_PRIV_MODULES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cppm")

add_clang_library(clangStaticAnalyzerFrontend

  MODULE_SOURCES
  ${CLANGSTATICANALYZERFRONTEND_PUB_MODULES_0}
  ${CLANGSTATICANALYZERFRONTEND_PRIV_MODULES}
  ${CMAKE_CURRENT_SOURCE_DIR}/AnalysisConsumer.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/AnalyzerHelpFlags.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CheckerRegistry.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CreateCheckerManager.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/FrontendActions.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ModelConsumer.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ModelInjector.cpp

  LLVM_MODULES
  clang_llvm_core_module

  LINK_LIBS
  clangAST
  clangASTMatchers
  clangAnalysis
  clangBasic
  clangCrossTU
  clangFrontend
  clangLex
  clangStaticAnalyzerCheckers
  clangStaticAnalyzerCore

  DEPENDS
  omp_gen
  ClangDriverOptions
  
  )
