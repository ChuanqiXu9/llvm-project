set(LLVM_LINK_COMPONENTS
  BinaryFormat
  Core
  FrontendOpenMP
  FrontendHLSL
  Support
  TargetParser
  )

# FIXME: the entry points to the interpreter should be moved out of clangAST
# into the parser or Sema in order to allow the interpreter to be moved to
# another library which depends on clangAST.
clang_tablegen(Opcodes.inc
  -gen-clang-opcodes
  SOURCE ByteCode/Opcodes.td
  TARGET Opcodes)

clang_tablegen(AttrDocTable.inc -gen-clang-attr-doc-table
  EXTRA_INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/../../include/
  SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/../../include/clang/Basic/Attr.td
  TARGET ClangAttrDocTable)

file(GLOB_RECURSE CLANGAST_PUB_MODULES_0 CONFIGURE_DEPENDS "${CLANG_SOURCE_DIR}/include/clang/AST/*.cppm")
file(GLOB_RECURSE CLANGAST_PRIV_MODULES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cppm")

add_clang_library(clangAST

  MODULE_SOURCES
  ${CLANGAST_PUB_MODULES_0}
  ${CLANGAST_PRIV_MODULES}
  ${CMAKE_CURRENT_SOURCE_DIR}/APValue.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ASTConcept.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ASTConsumer.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ASTContext.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ASTDiagnostic.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ASTDumper.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ASTImporter.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ASTImporterLookupTable.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ASTStructuralEquivalence.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ASTTypeTraits.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/AttrDocTable.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/AttrImpl.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Availability.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Comment.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CommentBriefParser.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CommentCommandTraits.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CommentLexer.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CommentParser.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CommentSema.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ComparisonCategories.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ComputeDependence.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CXXInheritance.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/DataCollection.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Decl.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/DeclarationName.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/DeclBase.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/DeclCXX.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/DeclFriend.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/DeclGroup.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/DeclObjC.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/DeclOpenACC.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/DeclOpenMP.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/DeclPrinter.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/DeclTemplate.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/DynamicRecursiveASTVisitor.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ParentMapContext.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Expr.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ExprClassification.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ExprConcepts.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ExprConstant.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ExprCXX.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ExprObjC.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ExternalASTMerger.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ExternalASTSource.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/FormatString.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/GlobalDecl.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/InferAlloc.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/InheritViz.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ByteCode/BitcastBuffer.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ByteCode/Block.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ByteCode/ByteCodeEmitter.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ByteCode/Compiler.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ByteCode/Context.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ByteCode/Descriptor.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ByteCode/Disasm.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ByteCode/EvalEmitter.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ByteCode/Function.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ByteCode/InterpBuiltin.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ByteCode/InterpBuiltinBitCast.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ByteCode/InterpBuiltinObjectSize.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ByteCode/Floating.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ByteCode/EvaluationResult.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ByteCode/DynamicAllocator.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ByteCode/InitMap.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ByteCode/Interp.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ByteCode/InterpFrame.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ByteCode/InterpStack.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ByteCode/InterpState.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ByteCode/Pointer.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ByteCode/PrimType.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ByteCode/Program.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ByteCode/Record.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ByteCode/Source.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ByteCode/State.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ByteCode/MemberPointer.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ByteCode/InterpShared.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/HLSLResource.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ItaniumCXXABI.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ItaniumMangle.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/JSONNodeDumper.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Mangle.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/MicrosoftCXXABI.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/MicrosoftMangle.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/NestedNameSpecifier.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/NSAPI.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ODRDiagsEmitter.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ODRHash.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/OpenACCClause.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/OpenMPClause.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/OSLog.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ParentMap.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/PrintfFormatString.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/QualTypeNames.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Randstruct.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/RawCommentList.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/RecordLayout.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/RecordLayoutBuilder.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ScanfFormatString.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SelectorLocationsKind.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Stmt.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/StmtCXX.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/StmtIterator.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/StmtObjC.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/StmtOpenACC.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/StmtOpenMP.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/StmtPrinter.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/StmtProfile.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/StmtViz.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/TemplateBase.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/TemplateName.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/TextNodeDumper.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Type.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/TypeLoc.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/TypePrinter.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/VTableBuilder.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/VTTBuilder.cpp

  LLVM_MODULES
  clang_llvm_core_module
  clang_llvm_ir_module

  LINK_LIBS
  clangBasic
  clangLex

  DEPENDS
  ClangAttrDocTable
  Opcodes
  omp_gen
  ClangDriverOptions
  intrinsics_gen
  # These generated headers are included transitively.
  target_parser_gen
  
  )
