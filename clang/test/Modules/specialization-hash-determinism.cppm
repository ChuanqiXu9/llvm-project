// Test that BMIs containing template specialization lookup tables are
// byte-identical across compiler invocations.
//
// The specialization lookup table keys are produced by
// serialization::StableHashForTemplateArguments, which must use
// FoldingSetNodeID::computeStableHash(). Its sibling ComputeHash() hashes
// with a per-process seed under LLVM_ENABLE_ABI_BREAKING_CHECKS builds
// (see llvm::hashing::detail::get_execution_seed), so a regression to
// ComputeHash() makes every clang process write different specialization
// keys: BMIs become nondeterministic and readers of another process's BMI
// silently miss specializations (explicit specializations "lose" their
// members, e.g. "no member named ... in ..." on a fully-defined
// specialization).
//
// In no-assertion builds the seed is a compile-time constant, which hides
// the bug; this determinism check still guards the regression there and
// fails loudly in assertion builds.
//
// RUN: rm -rf %t
// RUN: mkdir -p %t
// RUN: split-file %s %t
//
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/m.cppm -o %t/M.1.pcm
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/m.cppm -o %t/M.2.pcm
// RUN: diff %t/M.1.pcm %t/M.2.pcm
//
// Also make sure a fresh process can consume the specialization table
// written by another process: the explicit specialization's members must be
// found through the hash-keyed lookup.
// RUN: %clang_cc1 -std=c++20 -fmodule-file=M=%t/M.1.pcm -emit-obj \
// RUN:     %t/use.cc -o %t/use.o
//
// DeclImpact table entries must also have a stable on-disk order. Their
// insertion order can depend on the pointer-keyed DeclIDs map even when all
// keys and values are stable. Exercise the AArch64 AST on every host and vary
// glibc's allocation strategy to expose address-dependent ordering. Other
// allocators may ignore these environment variables.
// RUN: %clang_cc1 -triple aarch64-unknown-linux-gnu -std=c++20 \
// RUN:     -emit-module-interface %t/m.cppm -o %t/M.aarch64.1.pcm
// RUN: env MALLOC_TOP_PAD_=1 %clang_cc1 -triple aarch64-unknown-linux-gnu \
// RUN:     -std=c++20 -emit-module-interface %t/m.cppm -o %t/M.aarch64.2.pcm
// RUN: env MALLOC_MMAP_THRESHOLD_=1 %clang_cc1 -triple aarch64-unknown-linux-gnu \
// RUN:     -std=c++20 -emit-module-interface %t/m.cppm -o %t/M.aarch64.3.pcm
// RUN: diff %t/M.aarch64.1.pcm %t/M.aarch64.2.pcm
// RUN: diff %t/M.aarch64.1.pcm %t/M.aarch64.3.pcm
// RUN: %clang_cc1 -triple aarch64-unknown-linux-gnu -std=c++20 \
// RUN:     -fmodule-file=M=%t/M.aarch64.1.pcm -fsyntax-only %t/use.cc

//--- m.cppm
export module M;
export namespace lib {
namespace internal {
template <typename T> struct mid {};
template <> struct mid<long> {
  typedef long DenomType;
  template <int ALGO, int J = 0> struct algo {};
  template <int J> struct algo<-1, J> { typedef int divider; };
};
} // namespace internal
template <typename T, int ALGO = -1>
class divider {
  typename internal::mid<T>::template algo<ALGO>::divider sub{};
 public:
  divider(T n) : sub(static_cast<int>(n)) {}
};
} // namespace lib

//--- use.cc
import M;
lib::divider<long> d(3);
