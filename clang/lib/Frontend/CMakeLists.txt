add_subdirectory(Rewrite)

set(LLVM_LINK_COMPONENTS
  BitReader
  BitstreamReader
  Option
  Plugins
  ProfileData
  Support
  TargetParser
  )

file(GLOB_RECURSE CLANGFRONTEND_PUB_MODULES_0 CONFIGURE_DEPENDS "${CLANG_SOURCE_DIR}/include/clang/Frontend/*.cppm")
file(GLOB CLANGFRONTEND_PRIV_MODULES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cppm")

add_clang_library(clangFrontend

  MODULE_SOURCES
  ${CLANGFRONTEND_PUB_MODULES_0}
  ${CLANGFRONTEND_PRIV_MODULES}
  ${CMAKE_CURRENT_SOURCE_DIR}/ASTConsumers.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ASTMerge.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ASTUnit.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ChainedDiagnosticConsumer.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ChainedIncludesSource.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CompilerInstance.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CompilerInvocation.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/DependencyFile.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/DependencyGraph.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/DiagnosticRenderer.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/FrontendAction.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/FrontendActions.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/FrontendOptions.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/HeaderIncludeGen.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/InitPreprocessor.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/LayoutOverrideSource.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/LogDiagnosticPrinter.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ModuleDependencyCollector.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/MultiplexConsumer.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/PrecompiledPreamble.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/PrintPreprocessedOutput.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SARIFDiagnostic.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SARIFDiagnosticPrinter.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SerializedDiagnosticPrinter.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SerializedDiagnosticReader.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/StandaloneDiagnostic.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/TestModuleFileExtension.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/TextDiagnostic.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/TextDiagnosticBuffer.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/TextDiagnosticPrinter.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/VerifyDiagnosticConsumer.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/InterfaceStubFunctionsConsumer.cpp

  LLVM_MODULES
  clang_llvm_core_module
  clang_llvm_mc_module
  clang_llvm_ir_module

  DEPENDS
  ClangDriverOptions
  intrinsics_gen

  LINK_LIBS
  clangAnalysis
  clangAPINotes
  clangAST
  clangBasic
  clangOptions
  clangEdit
  clangLex
  clangParse
  clangSema
  clangSerialization
  
  )
