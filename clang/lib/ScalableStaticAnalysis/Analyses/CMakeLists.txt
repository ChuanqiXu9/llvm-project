set(LLVM_LINK_COMPONENTS
  Support
  TargetParser
  )

file(GLOB_RECURSE CLANGSCALABLESTATICANALYSISANALYSES_PUB_MODULES_0 CONFIGURE_DEPENDS "${CLANG_SOURCE_DIR}/include/clang/ScalableStaticAnalysis/Analyses/*.cppm")
file(GLOB_RECURSE CLANGSCALABLESTATICANALYSISANALYSES_PRIV_MODULES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cppm")

add_clang_library(clangScalableStaticAnalysisAnalyses

  MODULE_SOURCES
  ${CLANGSCALABLESTATICANALYSISANALYSES_PUB_MODULES_0}
  ${CLANGSCALABLESTATICANALYSISANALYSES_PRIV_MODULES}
  ${CMAKE_CURRENT_SOURCE_DIR}/CallGraph/CallGraphExtractor.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CallGraph/CallGraphJSONFormat.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/EntityPointerLevel/EntityPointerLevel.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/EntityPointerLevel/EntityPointerLevelFormat.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/PointerFlow/PointerFlow.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/PointerFlow/PointerFlowAnalysis.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/PointerFlow/PointerFlowExtractor.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/PointerFlow/PointerFlowFormat.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SharedLexicalRepresentation/EntitySourceLocationExtractor.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SharedLexicalRepresentation/SharedLexicalRepresentationFormat.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SSAFAnalysesCommon.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/TypeConstrainedPointers/TypeConstrainedPointers.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/UnsafeBufferUsage/UnsafeBufferUsage.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/UnsafeBufferUsage/UnsafeBufferUsageAnalysis.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/UnsafeBufferUsage/UnsafeBufferUsageExtractor.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/UnsafeBufferUsage/UnsafeBufferUsageFormat.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/VirtualMethodFamily/VirtualMethodEntityExtractor.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/VirtualMethodFamily/VirtualMethodFamilyAnalysis.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/VirtualMethodFamily/VirtualMethodFamilyFormat.cpp

  LLVM_MODULES
  clang_llvm_core_module

  LINK_LIBS
  clangAST
  clangAnalysis
  clangBasic
  clangFrontend
  clangScalableStaticAnalysisCore

  DEPENDS
  
  )
