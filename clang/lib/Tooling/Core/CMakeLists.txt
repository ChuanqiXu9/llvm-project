set(LLVM_LINK_COMPONENTS support)

file(GLOB_RECURSE CLANGTOOLINGCORE_PUB_MODULES_0 CONFIGURE_DEPENDS "${CLANG_SOURCE_DIR}/include/clang/Tooling/Core/*.cppm")
file(GLOB_RECURSE CLANGTOOLINGCORE_PRIV_MODULES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cppm")

add_clang_library(clangToolingCore

  MODULE_SOURCES
  ${CLANGTOOLINGCORE_PUB_MODULES_0}
  ${CLANG_SOURCE_DIR}/include/clang/Tooling/ReplacementsYaml.cppm
  ${CLANGTOOLINGCORE_PRIV_MODULES}
  ${CMAKE_CURRENT_SOURCE_DIR}/Diagnostic.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Replacement.cpp

  LLVM_MODULES
  clang_llvm_core_module

  LINK_LIBS
  clangBasic
  clangLex
  clangRewrite
  
  )
