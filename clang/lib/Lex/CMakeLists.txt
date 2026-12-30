# TODO: Add -maltivec when ARCH is PowerPC.

set(LLVM_LINK_COMPONENTS
  Support
  TargetParser
  )

file(GLOB_RECURSE CLANGLEX_PUB_MODULES_0 CONFIGURE_DEPENDS "${CLANG_SOURCE_DIR}/include/clang/Lex/*.cppm")
file(GLOB_RECURSE CLANGLEX_PRIV_MODULES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cppm")

add_clang_library(clangLex

  MODULE_SOURCES
  ${CLANGLEX_PUB_MODULES_0}
  ${CLANGLEX_PRIV_MODULES}
  ${CMAKE_CURRENT_SOURCE_DIR}/DependencyDirectivesScanner.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/HeaderMap.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/HeaderSearch.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/InitHeaderSearch.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Lexer.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/LexHLSLRootSignature.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/LiteralSupport.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/MacroArgs.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/MacroInfo.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ModuleMap.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ModuleMapFile.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/PPCaching.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/PPCallbacks.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/PPConditionalDirectiveRecord.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/PPDirectives.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/PPExpressions.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/PPLexerChange.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/PPMacroExpansion.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Pragma.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/PreprocessingRecord.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Preprocessor.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/PreprocessorLexer.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ScratchBuffer.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/TextEncoding.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/TokenConcatenation.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/TokenLexer.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/UnicodeCharSetsGenerated.cpp

  LLVM_MODULES
  clang_llvm_core_module

  LINK_LIBS
  clangBasic
  
  )
