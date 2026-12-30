set(LLVM_LINK_COMPONENTS
  Option
  Support
)

file(GLOB_RECURSE CLANGOPTIONS_PUB_MODULES_0 CONFIGURE_DEPENDS "${CLANG_SOURCE_DIR}/include/clang/Options/*.cppm")
file(GLOB_RECURSE CLANGOPTIONS_PRIV_MODULES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cppm")

add_clang_library(clangOptions

  MODULE_SOURCES
  ${CLANGOPTIONS_PUB_MODULES_0}
  ${CLANGOPTIONS_PRIV_MODULES}
  ${CMAKE_CURRENT_SOURCE_DIR}/DriverOptions.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/OptionUtils.cpp

  LLVM_MODULES
  clang_llvm_core_module

  DEPENDS
  ClangDriverOptions
  # These generated headers are included transitively.
  target_parser_gen

  LINK_LIBS
  clangBasic
  ${system_libs}

  )
