set(LLVM_LINK_COMPONENTS
  Support
  TargetParser
  )

file(GLOB_RECURSE CLANGSCALABLESTATICANALYSISFRONTEND_PUB_MODULES_0 CONFIGURE_DEPENDS "${CLANG_SOURCE_DIR}/include/clang/ScalableStaticAnalysis/Frontend/*.cppm")
file(GLOB_RECURSE CLANGSCALABLESTATICANALYSISFRONTEND_PRIV_MODULES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cppm")

add_clang_library(clangScalableStaticAnalysisFrontend

  MODULE_SOURCES
  ${CLANGSCALABLESTATICANALYSISFRONTEND_PUB_MODULES_0}
  ${CLANG_SOURCE_DIR}/include/clang/ScalableStaticAnalysis/SSAFBuiltinForceLinker.cppm
  ${CLANG_SOURCE_DIR}/include/clang/ScalableStaticAnalysis/SSAFForceLinker.cppm
  ${CLANGSCALABLESTATICANALYSISFRONTEND_PRIV_MODULES}
  ${CMAKE_CURRENT_SOURCE_DIR}/SourceTransformationFrontendAction.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/TUSummaryExtractorFrontendAction.cpp

  LLVM_MODULES
  clang_llvm_core_module

  LINK_LIBS
  clangAST
  clangBasic
  clangFrontend
  clangScalableStaticAnalysisAnalyses
  clangScalableStaticAnalysisCore
  clangScalableStaticAnalysisSourceTransformation
  clangSema
  clangToolingCore
  
  )
