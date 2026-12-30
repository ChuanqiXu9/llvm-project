set(LLVM_LINK_COMPONENTS
  Core
  Option
  Support
  TargetParser
  )

file(GLOB_RECURSE CLANGDEPENDENCYSCANNING_PUB_MODULES_0 CONFIGURE_DEPENDS "${CLANG_SOURCE_DIR}/include/clang/DependencyScanning/*.cppm")
file(GLOB_RECURSE CLANGDEPENDENCYSCANNING_PRIV_MODULES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cppm")

add_clang_library(clangDependencyScanning

  MODULE_SOURCES
  ${CLANGDEPENDENCYSCANNING_PUB_MODULES_0}
  ${CLANGDEPENDENCYSCANNING_PRIV_MODULES}
  ${CMAKE_CURRENT_SOURCE_DIR}/DependencyGraph.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/DependencyScanningFilesystem.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/DependencyScanningService.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/DependencyScanningWorker.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/DependencyScanningUtils.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/InProcessModuleCache.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ModuleDepCollector.cpp

  LLVM_MODULES
  clang_llvm_core_module

  DEPENDS
  ClangDriverOptions

  LINK_LIBS
  clangAST
  clangBasic
  clangFrontend
  clangLex
  clangSerialization
  ${LLVM_PTHREAD_LIB}
  
  )
