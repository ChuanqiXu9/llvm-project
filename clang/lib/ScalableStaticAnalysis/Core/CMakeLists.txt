set(LLVM_LINK_COMPONENTS
  Support
  TargetParser
  )

file(GLOB_RECURSE CLANGSCALABLESTATICANALYSISCORE_PUB_MODULES_0 CONFIGURE_DEPENDS "${CLANG_SOURCE_DIR}/include/clang/ScalableStaticAnalysis/Core/*.cppm")
file(GLOB_RECURSE CLANGSCALABLESTATICANALYSISCORE_PRIV_MODULES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cppm")

add_clang_library(clangScalableStaticAnalysisCore

  MODULE_SOURCES
  ${CLANGSCALABLESTATICANALYSISCORE_PUB_MODULES_0}
  ${CLANGSCALABLESTATICANALYSISCORE_PRIV_MODULES}
  ${CMAKE_CURRENT_SOURCE_DIR}/ASTEntityMapping.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/EntityLinker/EntityLinker.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Model/BuildNamespace.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Model/EntityId.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Model/EntityIdTable.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Model/EntityLinkage.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Model/EntityName.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Model/SummaryName.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Serialization/JSONFormat/Artifact.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Serialization/JSONFormat/JSONEntitySummaryEncoding.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Serialization/JSONFormat/JSONFormatImpl.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Serialization/JSONFormat/LUSummary.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Serialization/JSONFormat/LUSummaryEncoding.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Serialization/JSONFormat/MultiArchStaticLibrary.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Serialization/JSONFormat/MultiArchSharedLibrary.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Serialization/JSONFormat/StaticLibrary.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Serialization/JSONFormat/TUSummary.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Serialization/JSONFormat/TUSummaryEncoding.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Serialization/JSONFormat/WPASuite.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Serialization/SerializationFormatRegistry.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SummaryData/LUSummaryConsumer.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SummaryData/SummaryDataBuilderRegistry.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Support/ErrorBuilder.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/TUSummary/ExtractorRegistry.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/TUSummary/TUSummaryBuilder.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/TUSummary/TUSummaryExtractor.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/WholeProgramAnalysis/AnalysisDriver.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/WholeProgramAnalysis/AnalysisName.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/WholeProgramAnalysis/AnalysisRegistry.cpp

  LLVM_MODULES
  clang_llvm_core_module

  LINK_LIBS
  clangAST
  clangUnifiedSymbolResolution

  DEPENDS
  
  )
