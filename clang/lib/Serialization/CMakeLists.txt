set(LLVM_LINK_COMPONENTS
  BitReader
  BitstreamReader
  Object
  Support
  TargetParser
  )


file(GLOB_RECURSE CLANGSERIALIZATION_PUB_MODULES_0 CONFIGURE_DEPENDS "${CLANG_SOURCE_DIR}/include/clang/Serialization/*.cppm")
file(GLOB_RECURSE CLANGSERIALIZATION_PRIV_MODULES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cppm")

add_clang_library(clangSerialization

  MODULE_SOURCES
  ${CLANGSERIALIZATION_PUB_MODULES_0}
  ${CLANGSERIALIZATION_PRIV_MODULES}
  ${CMAKE_CURRENT_SOURCE_DIR}/ASTCommon.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ASTReader.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ASTReaderDecl.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ASTReaderStmt.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ASTWriter.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ASTWriterDecl.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ASTWriterStmt.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/GeneratePCH.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/GlobalModuleIndex.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/InMemoryModuleCache.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ModuleCache.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ModuleFile.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ModuleFileExtension.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ModuleManager.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/PCHContainerOperations.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ObjectFilePCHContainerReader.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/TemplateArgumentHasher.cpp

  LLVM_MODULES
  clang_llvm_core_module
  clang_llvm_mc_module

  LINK_LIBS
  clangAST
  clangBasic
  clangLex
  clangSema

  DEPENDS
  omp_gen
  ClangDriverOptions
  
  )
