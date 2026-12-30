set(LLVM_LINK_COMPONENTS
  BinaryFormat
  MC
  Object
  Option
  ProfileData
  Support
  TargetParser
  WindowsDriver
  )

if(WIN32)
  # MSVCToolChain.cpp uses version.dll.
  set(system_libs version)
endif()

if(CLANG_USE_XCSELECT)
  set(system_libs xcselect)
endif()

if(LLVM_PTHREAD_LIB)
  list(APPEND system_libs ${LLVM_PTHREAD_LIB})
endif()

file(GLOB_RECURSE CLANGDRIVER_PUB_MODULES_0 CONFIGURE_DEPENDS "${CLANG_SOURCE_DIR}/include/clang/Driver/*.cppm")
file(GLOB_RECURSE CLANGDRIVER_PRIV_MODULES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cppm")

add_clang_library(clangDriver

  MODULE_SOURCES
  ${CLANGDRIVER_PUB_MODULES_0}
  ${CLANGDRIVER_PRIV_MODULES}
  ${CMAKE_CURRENT_SOURCE_DIR}/Action.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ClangCLArgs.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Compilation.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CreateASTUnitFromArgs.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/CreateInvocationFromArgs.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Distro.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Driver.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Job.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ModulesDriver.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Multilib.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/MultilibBuilder.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/OffloadBundler.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Phases.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/SanitizerArgs.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Tool.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChain.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/Arch/AArch64.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/Arch/AMDGPU.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/Arch/ARM.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/Arch/CSKY.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/Arch/LoongArch.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/Arch/M68k.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/Arch/Mips.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/Arch/PPC.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/Arch/RISCV.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/Arch/Sparc.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/Arch/SystemZ.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/Arch/VE.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/Arch/X86.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/AIX.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/AMDGPU.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/AVR.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/BareMetal.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/Clang.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/CommonArgs.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/CrossWindows.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/Cuda.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/Cygwin.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/Darwin.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/DragonFly.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/Flang.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/FreeBSD.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/Fuchsia.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/Gnu.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/Haiku.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/HIPUtility.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/HIPAMD.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/HIPSPV.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/Hexagon.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/HLSL.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/Hurd.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/LFILinux.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/Linux.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/Managarm.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/MipsLinux.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/MinGW.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/MSP430.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/MSVC.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/NetBSD.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/OHOS.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/OpenBSD.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/PS4CPU.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/Serenity.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/Solaris.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/SPIRV.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/SPIRVOpenMP.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/SYCL.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/TCE.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/UEFI.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/VEToolchain.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/WebAssembly.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/XCore.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/PPCLinux.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/PPCFreeBSD.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/InterfaceStubs.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/ToolChains/ZOS.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/Types.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/XRayArgs.cpp

  LLVM_MODULES
  clang_llvm_core_module
  clang_llvm_mc_module
  clang_llvm_ir_module

  DEPENDS
  ClangDriverOptions
  # These generated headers are included transitively.
  target_parser_gen

  LINK_LIBS
  clangBasic
  clangDependencyScanning
  clangFrontend
  clangScalableStaticAnalysisAnalyses
  clangScalableStaticAnalysisCore
  clangScalableStaticAnalysisFrontend
  clangScalableStaticAnalysisSourceTransformation
  clangSerialization
  clangLex
  clangOptions
  ${system_libs}
  
  )
