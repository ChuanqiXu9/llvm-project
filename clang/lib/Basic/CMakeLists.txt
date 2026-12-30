set(LLVM_LINK_COMPONENTS
  Support
  TargetParser
  FrontendOpenMP
  )

find_first_existing_vc_file("${LLVM_MAIN_SRC_DIR}" llvm_vc)
find_first_existing_vc_file("${CLANG_SOURCE_DIR}" clang_vc)

# The VC revision include that we want to generate.
set(version_inc "${CMAKE_CURRENT_BINARY_DIR}/VCSVersion.inc")

set(generate_vcs_version_script "${LLVM_CMAKE_DIR}/GenerateVersionFromVCS.cmake")

if(llvm_vc AND LLVM_APPEND_VC_REV)
  set(llvm_source_dir ${LLVM_MAIN_SRC_DIR})
endif()
if (LLVM_VC_REPOSITORY AND LLVM_VC_REVISION)
  set(llvm_source_dir ${LLVM_SOURCE_DIR})
  set(llvm_vc_repository ${LLVM_VC_REPOSITORY})
  set(llvm_vc_revision ${LLVM_VC_REVISION})
endif()
if(clang_vc AND LLVM_APPEND_VC_REV)
  set(clang_source_dir ${CLANG_SOURCE_DIR})
endif()
if (CLANG_VC_REPOSITORY AND CLANG_VC_REVISION)
  set(clang_source_dir ${CLANG_SOURCE_DIR})
  set(clang_vc_repository ${CLANG_VC_REPOSITORY})
  set(clang_vc_revision ${CLANG_VC_REVISION})
endif()

# Create custom target to generate the VC revision include.
add_custom_command(OUTPUT "${version_inc}"
  DEPENDS "${llvm_vc}" "${clang_vc}" "${generate_vcs_version_script}"
  COMMAND ${CMAKE_COMMAND} "-DNAMES=\"LLVM;CLANG\""
                           "-DLLVM_SOURCE_DIR=${llvm_source_dir}"
                           "-DCLANG_SOURCE_DIR=${clang_source_dir}"
                           "-DCLANG_VC_REPOSITORY=${clang_vc_repository}"
                           "-DCLANG_VC_REVISION=${clang_vc_revision}"
                           "-DHEADER_FILE=${version_inc}"
                           "-DLLVM_VC_REPOSITORY=${llvm_vc_repository}"
                           "-DLLVM_VC_REVISION=${llvm_vc_revision}"
                           "-DLLVM_FORCE_VC_REVISION=${LLVM_FORCE_VC_REVISION}"
                           "-DLLVM_FORCE_VC_REPOSITORY=${LLVM_FORCE_VC_REPOSITORY}"
                           -P "${generate_vcs_version_script}")

# Mark the generated header as being generated.
set_source_files_properties("${version_inc}"
  PROPERTIES GENERATED TRUE
             HEADER_FILE_ONLY TRUE)

if(CLANG_VENDOR)
  set_source_files_properties(Version.cpp
    PROPERTIES COMPILE_DEFINITIONS "CLANG_VENDOR=\"${CLANG_VENDOR} \"")
endif()

file(GLOB_RECURSE CLANG_BASIC_PUBLIC_MODULES CONFIGURE_DEPENDS
  "${CLANG_SOURCE_DIR}/include/clang/Basic/*.cppm")
file(GLOB_RECURSE CLANG_BASIC_INTERNAL_MODULES CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/*.cppm")

add_clang_library(clangBasic
  ${version_inc}

  MODULE_SOURCES
  ${CLANG_BASIC_PUBLIC_MODULES}
  ${CLANG_BASIC_INTERNAL_MODULES}
  ${CMAKE_CURRENT_SOURCE_DIR}/ASTSourceDescriptor.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Attributes.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/AtomicLineLogger.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Builtins.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/BuiltinTraits.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CLWarnings.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CharInfo.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CodeGenOptions.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Cuda.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/DarwinSDKInfo.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Diagnostic.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/DiagnosticIDs.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/DiagnosticOptions.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/FileEntry.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/FileManager.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/IdentifierTable.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/LangOptions.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/LangStandards.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/MakeSupport.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Module.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ObjCRuntime.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/OffloadArch.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/OpenCLOptions.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/OpenMPKinds.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/OperatorPrecedence.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ParsedAttrInfo.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ProfileList.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/NoSanitizeList.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SanitizerSpecialCaseList.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Sanitizers.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Sarif.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SimpleTypoCorrection.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SourceLocation.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SourceManager.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SourceMgrAdapter.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Stack.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/StackExhaustionHandler.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/TargetID.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/TargetInfo.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/AArch64.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/AMDGPU.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/ARC.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/ARM.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/AVR.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/BPF.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/CSKY.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/DirectX.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/Hexagon.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/Lanai.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/LoongArch.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/M68k.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/MSP430.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/Mips.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/NVPTX.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/OSTargets.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/PPC.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/RISCV.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/SPIR.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/Sparc.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/SystemZ.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/TCE.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/VE.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/WebAssembly.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/X86.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/XCore.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Targets/Xtensa.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/TokenKinds.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Version.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Warnings.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/XRayInstr.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/XRayLists.cpp

  LLVM_MODULES
  clang_llvm_core_module
  clang_llvm_mc_module
  clang_llvm_ir_module

  DEPENDS
  omp_gen
  ClangDriverOptions
  # These generated headers are included transitively.
  target_parser_gen
  )

target_link_libraries(clangBasic
  PRIVATE
  ${LLVM_ATOMIC_LIB}
)
