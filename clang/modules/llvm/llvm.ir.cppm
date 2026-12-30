// Thin C++23 module facade over llvm.ir.raw, re-exporting all of llvm.ir.raw
// plus inline-linkage equivalents for static/internal-linkage constants
// (OpenMP Directive/Clause enumerators, GridValues, etc.) without modifying LLVM.
export module llvm.ir;

export import llvm.ir.raw;
import std.compat;

export extern "C++" namespace llvm::omp {

using enum Directive;
using enum Clause;
using enum DefaultKind;
using enum ProcBindKind;
using enum ScheduleKind;
using enum OrderKind;
using enum BindKind;
using enum MemoryOrderKind;
using enum GrainsizeType;
using enum NumTasksType;
using enum NumThreadsType;
using enum CancellationConstructType;
using enum InternalControlVar;
using enum ICVInitValue;
using enum RuntimeFunction;
using enum IdentFlag;
using enum OMPScheduleType;
using enum OpenMPOffloadMappingFlags;
using enum AddressSpace;
using enum OMPInteropType;
using enum OMPAtomicCompareOp;
using enum OMPSyncHint;
using enum RTLDependInfoFields;
using enum RTLDependenceKindTy;
using enum WorksharingLoopType;

inline constexpr std::size_t Association_enumSize = 8;
inline constexpr std::size_t Category_enumSize = 6;
inline constexpr std::size_t SourceLanguage_enumSize = 2;
inline constexpr std::size_t Directive_enumSize = 122;
inline constexpr std::size_t Clause_enumSize = 141;
inline constexpr std::size_t LoopModifier_enumSize = 10;
inline constexpr unsigned DefaultPartialUnrollFactor = 2;
inline constexpr Version FallbackVersion(52);

inline constexpr GV AMDGPUGridValues64 = {
    256, 64, (1 << 16), 440, 896, 1024, 256,
};
inline constexpr GV AMDGPUGridValues32 = {
    256, 32, (1 << 16), 440, 896, 1024, 256,
};
inline constexpr GV NVPTXGridValues = {
    256, 32, (1 << 16), 3200, 896, 1024, 128,
};
inline constexpr GV SPIRVGridValues = {
    256, 64, (1 << 16), 440, 896, 1024, 256,
};

inline constexpr AssumptionClauseMappingInfo AssumptionClauseMappings[] = {
#define OMP_ASSUME_CLAUSE(Identifier, StartsWith, HasDirectiveList,            \
                          HasExpression)                                       \
  {Identifier, StartsWith, HasDirectiveList, HasExpression},
#include "llvm/Frontend/OpenMP/OMPKinds.def"
};

} // namespace llvm::omp

export extern "C++" namespace llvm {
inline constexpr StringRef AssumptionAttrKey = "llvm.assume";
inline auto filterDbgVars(iterator_range<simple_ilist<DbgRecord>::iterator> R) {
  return make_isa_range<DbgVariableRecord>(R);
}
inline bool isConvergenceControlIntrinsic(unsigned IntrinsicID) {
  switch (IntrinsicID) {
  default:
    return false;
  case Intrinsic::experimental_convergence_anchor:
  case Intrinsic::experimental_convergence_entry:
  case Intrinsic::experimental_convergence_loop:
    return true;
  }
}
namespace IndexedInstrProf {
inline constexpr uint64_t Version = 14;
} // namespace IndexedInstrProf
} // namespace llvm

export extern "C++" namespace llvm::hlsl {
using ::llvm::dxbc::PSV::InterpolationMode;
using ::llvm::dxil::ResourceClass;
using ::llvm::dxil::ResourceDimension;
inline constexpr unsigned CBufferRowSizeInBytes = 16U;
namespace rootsig {
inline constexpr uint32_t NumDescriptorsUnbounded = 0xffffffff;
inline constexpr uint32_t DescriptorTableOffsetAppend = 0xffffffff;
} // namespace rootsig
} // namespace llvm::hlsl
