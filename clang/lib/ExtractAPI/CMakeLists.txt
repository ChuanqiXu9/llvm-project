set(LLVM_LINK_COMPONENTS
  Support
  TargetParser
  )

file(GLOB_RECURSE CLANGEXTRACTAPI_PUB_MODULES_0 CONFIGURE_DEPENDS "${CLANG_SOURCE_DIR}/include/clang/ExtractAPI/*.cppm")
file(GLOB_RECURSE CLANGEXTRACTAPI_PRIV_MODULES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cppm")

add_clang_library(clangExtractAPI

  MODULE_SOURCES
  ${CLANGEXTRACTAPI_PUB_MODULES_0}
  ${CLANGEXTRACTAPI_PRIV_MODULES}
  ${CMAKE_CURRENT_SOURCE_DIR}/API.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/APIIgnoresList.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ExtractAPIConsumer.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/DeclarationFragments.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Serialization/SymbolGraphSerializer.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/TypedefUnderlyingTypeResolver.cpp

  LLVM_MODULES
  clang_llvm_core_module

  LINK_LIBS
  clangAST
  clangBasic
  clangFrontend
  clangInstallAPI
  clangLex
  clangUnifiedSymbolResolution
  
  )
