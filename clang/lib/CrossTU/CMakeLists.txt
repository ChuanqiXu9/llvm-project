set(LLVM_LINK_COMPONENTS
  Support
  TargetParser
  )

file(GLOB_RECURSE CLANGCROSSTU_PUB_MODULES_0 CONFIGURE_DEPENDS "${CLANG_SOURCE_DIR}/include/clang/CrossTU/*.cppm")
file(GLOB_RECURSE CLANGCROSSTU_PRIV_MODULES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cppm")

add_clang_library(clangCrossTU

  MODULE_SOURCES
  ${CLANGCROSSTU_PUB_MODULES_0}
  ${CLANGCROSSTU_PRIV_MODULES}
  ${CMAKE_CURRENT_SOURCE_DIR}/CrossTranslationUnit.cpp

  LLVM_MODULES
  clang_llvm_core_module

  LINK_LIBS
  clangAST
  clangBasic
  clangDriver
  clangFrontend
  clangUnifiedSymbolResolution
  
  )
