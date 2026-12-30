set(LLVM_LINK_COMPONENTS
  Support
  )

file(GLOB_RECURSE CLANGSCALABLESTATICANALYSISSOURCETRANSFORMATION_PUB_MODULES_0 CONFIGURE_DEPENDS "${CLANG_SOURCE_DIR}/include/clang/ScalableStaticAnalysis/SourceTransformation/*.cppm")
file(GLOB_RECURSE CLANGSCALABLESTATICANALYSISSOURCETRANSFORMATION_PRIV_MODULES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cppm")

add_clang_library(clangScalableStaticAnalysisSourceTransformation

  MODULE_SOURCES
  ${CLANGSCALABLESTATICANALYSISSOURCETRANSFORMATION_PUB_MODULES_0}
  ${CLANGSCALABLESTATICANALYSISSOURCETRANSFORMATION_PRIV_MODULES}
  ${CMAKE_CURRENT_SOURCE_DIR}/SARIFTransformationReportFormat.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/TransformationRegistry.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Transformations/CppBoundedBuffers.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/YAMLSourceEditFormat.cpp

  LLVM_MODULES
  clang_llvm_core_module

  LINK_LIBS
  clangAST
  clangBasic
  clangFrontend
  clangLex
  clangScalableStaticAnalysisAnalyses
  clangScalableStaticAnalysisCore
  clangToolingCore
  
  )
