module clang:impl.StaticAnalyzer.Checkers.LifetimeModeling;

import std.compat;
import llvm.core;
import :StaticAnalyzer.Core.PathSensitive.CheckerContext;
import :StaticAnalyzer.Core.PathSensitive.MemRegion;
import :StaticAnalyzer.Core.PathSensitive.SVals;



namespace clang::ento::lifetime_modeling {
/// Returns the set of lifetime sources bound to \p Source that are dangling
/// stack regions.
SmallVector<const MemRegion *>
getDanglingRegionsAfterReturn(SVal Source, ProgramStateRef State,
                              CheckerContext &C);

/// Returns true if the underlying MemRegion is deallocated.
bool isDeallocated(ProgramStateRef State, const MemRegion *Region);

/// Returns true if \p Val is a key in the LifetimeBoundMap.
bool isBoundToLifetimeSource(ProgramStateRef State, SVal Val);

/// Returns the descriptive name of the memory region or a placeholder if a
/// descriptive name cannot be constructed for it.
std::string getRegionName(const MemRegion *Reg);

/// Returns the updated \p State with \p R marked as reported if \p R is seen
/// the first time. Returns nullptr if \p R was already reported.
ProgramStateRef markAsReported(ProgramStateRef State, const MemRegion *Region);

} // namespace clang::ento::lifetime_modeling

