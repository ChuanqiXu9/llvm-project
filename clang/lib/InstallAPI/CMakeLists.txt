set(LLVM_LINK_COMPONENTS
  Support
  TextAPI
  TextAPIBinaryReader
  Demangle
  Core
  )

file(GLOB_RECURSE CLANGINSTALLAPI_PUB_MODULES_0 CONFIGURE_DEPENDS "${CLANG_SOURCE_DIR}/include/clang/InstallAPI/*.cppm")
file(GLOB_RECURSE CLANGINSTALLAPI_PRIV_MODULES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cppm")

add_clang_library(clangInstallAPI

  MODULE_SOURCES
  ${CLANGINSTALLAPI_PUB_MODULES_0}
  ${CLANGINSTALLAPI_PRIV_MODULES}
  ${CMAKE_CURRENT_SOURCE_DIR}/DiagnosticBuilderWrappers.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/DirectoryScanner.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/DylibVerifier.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/FileList.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Frontend.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/HeaderFile.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Library.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Visitor.cpp

  LLVM_MODULES
  clang_llvm_core_module
  clang_llvm_mc_module
  clang_llvm_ir_module

  LINK_LIBS
  clangAST
  clangBasic
  clangFrontend
  clangLex
  
  )
