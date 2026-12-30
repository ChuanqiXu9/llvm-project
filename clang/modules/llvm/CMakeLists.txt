# Layered export-using C++23 module wrappers for LLVM headers used by Clang.
# No LLVM source files are modified.

add_library(clang_llvm_core_module STATIC)
target_sources(clang_llvm_core_module
  PUBLIC
    FILE_SET CXX_MODULES
    BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}"
    FILES
      "${CMAKE_CURRENT_SOURCE_DIR}/llvm.core.raw.cppm"
      "${CMAKE_CURRENT_SOURCE_DIR}/llvm.core.cppm"
      "${CMAKE_CURRENT_SOURCE_DIR}/clang.c.index.cppm"
)
target_include_directories(clang_llvm_core_module
  PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CLANG_SOURCE_DIR}/include"
    ${LLVM_INCLUDE_DIRS}
)
target_compile_options(clang_llvm_core_module
  PRIVATE
    -Wno-deprecated-declarations
    -Wno-unused-function
    -Wno-pedantic
)
set_target_properties(clang_llvm_core_module PROPERTIES
  CXX_STANDARD 23
  CXX_STANDARD_REQUIRED ON
  CXX_SCAN_FOR_MODULES ON
  CXX_MODULE_STD ON
)

add_library(clang_llvm_mc_module STATIC)
target_sources(clang_llvm_mc_module
  PUBLIC
    FILE_SET CXX_MODULES
    BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}"
    FILES
      "${CMAKE_CURRENT_SOURCE_DIR}/llvm.mc.cppm"
)
target_include_directories(clang_llvm_mc_module
  PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}"
    ${LLVM_INCLUDE_DIRS}
)
target_compile_options(clang_llvm_mc_module
  PRIVATE
    -Wno-deprecated-declarations
    -Wno-unused-function
    -Wno-pedantic
)
set_target_properties(clang_llvm_mc_module PROPERTIES
  CXX_STANDARD 23
  CXX_STANDARD_REQUIRED ON
  CXX_SCAN_FOR_MODULES ON
  CXX_MODULE_STD ON
)

add_library(clang_llvm_ir_module STATIC)
target_sources(clang_llvm_ir_module
  PUBLIC
    FILE_SET CXX_MODULES
    BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}"
    FILES
      "${CMAKE_CURRENT_SOURCE_DIR}/llvm.ir.raw.cppm"
      "${CMAKE_CURRENT_SOURCE_DIR}/llvm.ir.cppm"
)
target_include_directories(clang_llvm_ir_module
  PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}"
    ${LLVM_INCLUDE_DIRS}
)
target_compile_options(clang_llvm_ir_module
  PRIVATE
    -Wno-deprecated-declarations
    -Wno-unused-function
    -Wno-pedantic
)
set_target_properties(clang_llvm_ir_module PROPERTIES
  CXX_STANDARD 23
  CXX_STANDARD_REQUIRED ON
  CXX_SCAN_FOR_MODULES ON
  CXX_MODULE_STD ON
)
