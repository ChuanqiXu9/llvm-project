set(LLVM_LINK_COMPONENTS
  FrontendHLSL
  FrontendOpenMP
  MC
  MCParser
  Support
  TargetParser
  )

file(GLOB_RECURSE CLANGPARSE_PUB_MODULES_0 CONFIGURE_DEPENDS "${CLANG_SOURCE_DIR}/include/clang/Parse/*.cppm")
file(GLOB_RECURSE CLANGPARSE_PRIV_MODULES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cppm")

add_clang_library(clangParse

  MODULE_SOURCES
  ${CLANGPARSE_PUB_MODULES_0}
  ${CLANGPARSE_PRIV_MODULES}
  ${CMAKE_CURRENT_SOURCE_DIR}/ParseAST.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ParseCXXInlineMethods.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ParseDecl.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ParseDeclCXX.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ParseExpr.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ParseExprCXX.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ParseHLSL.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ParseHLSLRootSignature.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ParseInit.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ParseObjc.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ParseOpenMP.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ParsePragma.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ParseStmt.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ParseStmtAsm.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ParseTemplate.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ParseTentative.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Parser.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ParseOpenACC.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ParseReflect.cpp

  LLVM_MODULES
  clang_llvm_core_module
  clang_llvm_mc_module
  clang_llvm_ir_module

  LINK_LIBS
  clangAST
  clangBasic
  clangLex
  clangSema

  DEPENDS
  omp_gen
  ClangDriverOptions
  
  )
