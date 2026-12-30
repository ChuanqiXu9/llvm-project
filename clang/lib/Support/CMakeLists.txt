set(LLVM_COMMON_DEPENDS_OLD ${LLVM_COMMON_DEPENDS})

# Drop clang-tablegen-targets from LLVM_COMMON_DEPENDS.
# so that we could use clangSupport within clang-tblgen and other clang
# component.
list(REMOVE_ITEM LLVM_COMMON_DEPENDS clang-tablegen-targets)

set(LLVM_LINK_COMPONENTS
  Support
  )

set(clangSupport_module_sources
  ${CLANG_SOURCE_DIR}/include/clang/Support/RISCVVIntrinsicUtils.cppm
  ${CMAKE_CURRENT_SOURCE_DIR}/RISCVVIntrinsicUtils.cpp
  )

add_clang_library(clangSupport
  MODULE_SOURCES
    ${clangSupport_module_sources}
  LLVM_MODULES
    clang_llvm_core_module
  )

if (TARGET obj.clangSupport)
  add_library(clangSupport_tablegen ALIAS obj.clangSupport)
elseif (NOT LLVM_LINK_LLVM_DYLIB)
  add_library(clangSupport_tablegen ALIAS clangSupport)
else()
  add_llvm_library(clangSupport_tablegen
    BUILDTREE_ONLY STATIC DISABLE_LLVM_LINK_LLVM_DYLIB PARTIAL_SOURCES_INTENDED)
  target_sources(clangSupport_tablegen
    PUBLIC
      FILE_SET CXX_MODULES
      BASE_DIRS "${CLANG_SOURCE_DIR}"
      FILES ${clangSupport_module_sources})
  target_link_libraries(clangSupport_tablegen PUBLIC clang_llvm_core_module)
endif()

set(LLVM_COMMON_DEPENDS ${LLVM_COMMON_DEPENDS_OLD})
