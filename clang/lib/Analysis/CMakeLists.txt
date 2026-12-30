set(LLVM_LINK_COMPONENTS
  FrontendOpenMP
  Support
  )

file(GLOB_RECURSE CLANGANALYSIS_PUB_MODULES_0 CONFIGURE_DEPENDS "${CLANG_SOURCE_DIR}/include/clang/Analysis/*.cppm")
list(FILTER CLANGANALYSIS_PUB_MODULES_0 EXCLUDE REGEX "/FlowSensitive/")
list(FILTER CLANGANALYSIS_PUB_MODULES_0 EXCLUDE REGEX "/LifetimeSafety/")
file(GLOB CLANGANALYSIS_PRIV_MODULES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cppm")

add_clang_library(clangAnalysis

  MODULE_SOURCES
  ${CLANGANALYSIS_PUB_MODULES_0}
  ${CLANG_SOURCE_DIR}/include/clang/Analysis/FlowSensitive/DataflowWorklist.cppm
  ${CLANG_SOURCE_DIR}/include/clang/StaticAnalyzer/Core/AnalyzerOptions.cppm
  ${CLANGANALYSIS_PRIV_MODULES}
  ${CMAKE_CURRENT_SOURCE_DIR}/AnalysisDeclContext.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/AnnexKDetection.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/BodyFarm.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CalledOnceCheck.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CFG.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CFGBackEdges.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CFGReachabilityAnalysis.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CFGStmtMap.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CallGraph.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CloneDetection.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CocoaConventions.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ConstructionContext.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Consumed.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CodeInjector.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Dominators.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ExprMutationAnalyzer.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/FixitUtil.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/IntervalPartition.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/IssueHash.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/LiveVariables.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/MacroExpansionContext.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ObjCNoReturn.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/PathDiagnostic.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/PostOrderCFGView.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ProgramPoint.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ReachableCode.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/RetainSummaryManager.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ThreadSafety.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ThreadSafetyCommon.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ThreadSafetyLogical.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ThreadSafetyTIL.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/UninitializedValues.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/UnsafeBufferUsage.cpp

  LLVM_MODULES
  clang_llvm_core_module

  LINK_LIBS
  clangAST
  clangASTMatchers
  clangBasic
  clangLex

  DEPENDS
  omp_gen
  ClangDriverOptions
  
  )

if(NOT CLANG_NATIVE_MODULES_CORE_ONLY)
  add_subdirectory(plugins)
  add_subdirectory(FlowSensitive)
endif()
add_subdirectory(LifetimeSafety)
