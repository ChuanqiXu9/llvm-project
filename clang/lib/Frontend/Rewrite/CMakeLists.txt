set(LLVM_LINK_COMPONENTS
  Support
  )

file(GLOB_RECURSE CLANGREWRITEFRONTEND_PUB_MODULES_0 CONFIGURE_DEPENDS "${CLANG_SOURCE_DIR}/include/clang/Rewrite/Frontend/*.cppm")
file(GLOB_RECURSE CLANGREWRITEFRONTEND_PRIV_MODULES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cppm")

add_clang_library(clangRewriteFrontend

  MODULE_SOURCES
  ${CLANGREWRITEFRONTEND_PUB_MODULES_0}
  ${CLANGREWRITEFRONTEND_PRIV_MODULES}
  ${CMAKE_CURRENT_SOURCE_DIR}/FixItRewriter.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/FrontendActions.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/HTMLPrint.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/InclusionRewriter.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/RewriteMacros.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/RewriteModernObjC.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/RewriteObjC.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/RewriteTest.cpp

  LLVM_MODULES
  clang_llvm_core_module

  LINK_LIBS
  clangAST
  clangBasic
  clangEdit
  clangFrontend
  clangLex
  clangRewrite
  clangSerialization

  DEPENDS
  omp_gen
  
  )
