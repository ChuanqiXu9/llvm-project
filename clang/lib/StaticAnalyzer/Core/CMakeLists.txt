set(LLVM_LINK_COMPONENTS
  FrontendOpenMP
  Support
)

file(GLOB_RECURSE CLANGSTATICANALYZERCORE_PUB_MODULES_0 CONFIGURE_DEPENDS "${CLANG_SOURCE_DIR}/include/clang/StaticAnalyzer/Core/*.cppm")
list(FILTER CLANGSTATICANALYZERCORE_PUB_MODULES_0 EXCLUDE REGEX "AnalyzerOptions\.cppm$")
file(GLOB_RECURSE CLANGSTATICANALYZERCORE_PRIV_MODULES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cppm")

add_clang_library(clangStaticAnalyzerCore

  MODULE_SOURCES
  ${CLANGSTATICANALYZERCORE_PUB_MODULES_0}
  ${CLANGSTATICANALYZERCORE_PRIV_MODULES}
  ${CMAKE_CURRENT_SOURCE_DIR}/APSIntType.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/AnalysisManager.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/AnalyzerOptions.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/BasicValueFactory.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/BlockCounter.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/BugReporter.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/BugReporterVisitors.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/BugSuppression.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CallDescription.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CallEvent.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Checker.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CheckerContext.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CheckerHelpers.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CheckerManager.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CheckerRegistryData.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CommonBugCategories.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ConstraintManager.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CoreEngine.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/DynamicExtent.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/DynamicType.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/EntryPointStats.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Environment.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ExplodedGraph.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ExprEngine.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ExprEngineC.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ExprEngineCXX.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ExprEngineCallAndReturn.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ExprEngineObjC.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/FunctionSummary.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/HTMLDiagnostics.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/LoopUnrolling.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/LoopWidening.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/MemRegion.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/PlistDiagnostics.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ProgramState.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/RangeConstraintManager.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/RangedConstraintManager.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/RegionStore.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SarifDiagnostics.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SimpleConstraintManager.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SimpleSValBuilder.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SMTConstraintManager.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Store.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SValBuilder.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SVals.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SymbolManager.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/TextDiagnostics.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/WorkList.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Z3CrosscheckVisitor.cpp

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
  clangRewrite
  clangToolingCore
  clangUnifiedSymbolResolution

  DEPENDS
  omp_gen
  
  )

