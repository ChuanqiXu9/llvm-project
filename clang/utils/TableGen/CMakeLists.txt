set(LLVM_LINK_COMPONENTS Support)
set(LLVM_OPTIONAL_SOURCES RISCVVEmitter.cpp)

add_tablegen(clang-tblgen CLANG
  DESTINATION "${CLANG_TOOLS_INSTALL_DIR}"
  EXPORT Clang
  ASTTableGen.cpp
  CIRLoweringEmitter.cpp
  ClangASTNodesEmitter.cpp
  ClangASTPropertiesEmitter.cpp
  ClangAttrEmitter.cpp
  ClangBuiltinsEmitter.cpp
  ClangBuiltinTemplatesEmitter.cpp
  ClangBuiltinTraitsEmitter.cpp
  ClangCommentCommandInfoEmitter.cpp
  ClangCommentHTMLNamedCharacterReferenceEmitter.cpp
  ClangCommentHTMLTagsEmitter.cpp
  ClangDataCollectorsEmitter.cpp
  ClangDiagnosticsEmitter.cpp
  ClangOpcodesEmitter.cpp
  ClangOpenCLBuiltinEmitter.cpp
  ClangOptionDocEmitter.cpp
  ClangSACheckersEmitter.cpp
  ClangSyntaxEmitter.cpp
  ClangTypeNodesEmitter.cpp
  HLSLEmitter.cpp
  MveEmitter.cpp
  NeonEmitter.cpp
  SveEmitter.cpp
  TableGen.cpp
  )

target_sources(clang-tblgen
  PRIVATE
    FILE_SET CXX_MODULES
    BASE_DIRS "${CLANG_SOURCE_DIR}"
    FILES "${CMAKE_CURRENT_SOURCE_DIR}/RISCVVEmitter.cpp"
  )
set_target_properties(clang-tblgen PROPERTIES
  CXX_STANDARD 23
  CXX_STANDARD_REQUIRED ON
  CXX_SCAN_FOR_MODULES ON
  CXX_MODULE_STD ON
  )
target_link_libraries(clang-tblgen PRIVATE clangSupport_tablegen)
