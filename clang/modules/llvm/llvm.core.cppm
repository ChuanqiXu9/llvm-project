// Thin C++23 module facade over llvm.core.raw, re-exporting all of llvm.core.raw
// plus inline-linkage equivalents for static/internal-linkage constants & helpers
// defined in LLVM headers (without modifying any LLVM source files).
export module llvm.core;

export import llvm.core.raw;
import std.compat;

export extern "C++" namespace llvm {

template <typename T>
inline size_t capacity_in_bytes(const T &X) {
  if constexpr (requires { X.capacity_in_bytes(); })
    return X.capacity_in_bytes();
  else if constexpr (requires { X.getMemorySize(); })
    return X.getMemorySize();
  else if constexpr (requires { X.capacity(); typename T::value_type; })
    return X.capacity() * sizeof(typename T::value_type);
  else if constexpr (requires { X.size(); typename T::value_type; })
    return X.size() * sizeof(typename T::value_type);
  else
    return sizeof(X);
}

namespace sys {
inline constexpr bool IsBigEndianHost =
    (std::endian::native == std::endian::big);
inline constexpr bool IsLittleEndianHost = !IsBigEndianHost;
#ifdef _WIN32
inline constexpr char EnvPathSeparator = ';';
#else
inline constexpr char EnvPathSeparator = ':';
#endif
} // namespace sys

namespace compression {
namespace zlib {
inline constexpr int DefaultCompression = 6;
} // namespace zlib
namespace zstd {
inline constexpr int DefaultCompression = 5;
} // namespace zstd
} // namespace compression

namespace ARM {
inline constexpr ExtName ARCHExtNames[] = {
#define ARM_ARCH_EXT_NAME(NAME, ID, FEATURE, NEGFEATURE)                       \
  {NAME, ID, FEATURE, NEGFEATURE},
#include "llvm/TargetParser/ARMTargetParser.def"
};
inline constexpr FPUName FPUNames[] = {
#define ARM_FPU(NAME, KIND, VERSION, NEON_SUPPORT, RESTRICTION)                \
  {NAME, KIND, VERSION, NEON_SUPPORT, RESTRICTION},
#include "llvm/TargetParser/ARMTargetParser.def"
};
inline constexpr ArchNames ARMArchNames[] = {
#define ARM_ARCH(NAME, ID, CPU_ATTR, ARCH_FEATURE, ARCH_ATTR, ARCH_FPU,        \
                 ARCH_BASE_EXT)                                                \
  {NAME,          CPU_ATTR,     ARCH_FEATURE, ARCH_FPU,                        \
   ARCH_BASE_EXT, ArchKind::ID, ARCH_ATTR},
#include "llvm/TargetParser/ARMTargetParser.def"
};
} // namespace ARM

namespace RISCV {
inline constexpr unsigned RVVBitsPerBlock = 64;
inline constexpr unsigned RVVBytesPerBlock = RVVBitsPerBlock / 8;
} // namespace RISCV

namespace AArch64 {
#define EMIT_STRTAB
#define static inline
#include "llvm/TargetParser/AArch64TargetParserDef.inc"
#undef static
inline constexpr const ArchInfo &ARMV8A = ArchInfos[0];
inline constexpr const ArchInfo &ARMV8R = ArchInfos[1];
inline constexpr const ArchInfo &ARMV8_1A = ArchInfos[2];
inline constexpr const ArchInfo &ARMV8_2A = ArchInfos[3];
inline constexpr const ArchInfo &ARMV8_3A = ArchInfos[4];
inline constexpr const ArchInfo &ARMV8_4A = ArchInfos[5];
inline constexpr const ArchInfo &ARMV8_5A = ArchInfos[6];
inline constexpr const ArchInfo &ARMV8_6A = ArchInfos[7];
inline constexpr const ArchInfo &ARMV8_7A = ArchInfos[8];
inline constexpr const ArchInfo &ARMV8_8A = ArchInfos[9];
inline constexpr const ArchInfo &ARMV8_9A = ArchInfos[10];
inline constexpr const ArchInfo &ARMV9A = ArchInfos[11];
inline constexpr const ArchInfo &ARMV9_1A = ArchInfos[12];
inline constexpr const ArchInfo &ARMV9_2A = ArchInfos[13];
inline constexpr const ArchInfo &ARMV9_3A = ArchInfos[14];
inline constexpr const ArchInfo &ARMV9_4A = ArchInfos[15];
inline constexpr const ArchInfo &ARMV9_5A = ArchInfos[16];
inline constexpr const ArchInfo &ARMV9_6A = ArchInfos[17];
inline constexpr const ArchInfo &ARMV9_7A = ArchInfos[18];
inline constexpr const ArchInfo &ARMV9_8A = ArchInfos[19];
} // namespace AArch64

namespace dxil {
inline constexpr unsigned MinWaveSize = 4;
inline constexpr unsigned MaxWaveSize = 128;
} // namespace dxil

namespace NVVMAttr {
inline constexpr StringLiteral MaxNTID("nvvm.maxntid");
inline constexpr StringLiteral ReqNTID("nvvm.reqntid");
inline constexpr StringLiteral ClusterDim("nvvm.cluster_dim");
inline constexpr StringLiteral MaxClusterRank("nvvm.maxclusterrank");
inline constexpr StringLiteral MinCTASm("nvvm.minctasm");
inline constexpr StringLiteral MaxNReg("nvvm.maxnreg");
inline constexpr StringLiteral BlocksAreClusters("nvvm.blocksareclusters");
inline constexpr StringLiteral GridConstant("nvvm.grid_constant");
inline constexpr StringLiteral AbiPreserve("nvvm.abi_preserve");
inline constexpr StringLiteral AbiPreserveControl("nvvm.abi_preserve_control");
inline constexpr StringLiteral AbiPreserveAttrs[] = {AbiPreserve,
                                                     AbiPreserveControl};
} // namespace NVVMAttr

} // namespace llvm

export extern "C++" namespace std {
template <typename T>
inline void swap(llvm::SmallVectorImpl<T> &LHS, llvm::SmallVectorImpl<T> &RHS) {
  LHS.swap(RHS);
}
template <typename T, unsigned N>
inline void swap(llvm::SmallVector<T, N> &LHS, llvm::SmallVector<T, N> &RHS) {
  LHS.swap(RHS);
}
} // namespace std
