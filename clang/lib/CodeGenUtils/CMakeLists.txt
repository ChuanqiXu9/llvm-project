set(LLVM_LINK_COMPONENTS
  CodeGen
  Core
  Demangle
  Support
  )

file(GLOB_RECURSE CLANGCODEGENUTILS_PUB_MODULES_0 CONFIGURE_DEPENDS "${CLANG_SOURCE_DIR}/include/clang/CodeGenUtils/*.cppm")
file(GLOB_RECURSE CLANGCODEGENUTILS_PRIV_MODULES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cppm")

add_clang_library(clangCodeGenUtils

  MODULE_SOURCES
  ${CLANGCODEGENUTILS_PUB_MODULES_0}
  ${CLANGCODEGENUTILS_PRIV_MODULES}
  ${CMAKE_CURRENT_SOURCE_DIR}/BackendDiagnosticHandler.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CallUtils.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ClassUtils.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/EHPersonality.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ExprUtils.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/FunctionUtils.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ItaniumCXXABIUtils.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/LoopAttributes.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ModuleUtils.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/RecordLayoutUtils.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/StmtUtils.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/TBAAUtils.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/TargetUtils.cpp

  LLVM_MODULES
  clang_llvm_core_module
  clang_llvm_ir_module

  LINK_LIBS
  clangAST
  clangBasic
  
  )
