// Test the OwnerModuleFileIndex emission policy for DECL_UPDATE_OFFSETS
// entries, which are (TargetRef, OwnerModuleFileIndex, Offset) triples.
//
// Policy under test (see ASTWriter::WriteDeclUpdatesBlocks):
//
//  - Function-definition updates are copy-directed (OwnerModuleFileIndex is
//    the module file owning the exact redeclaration copy the writer saw).
//    The added body references that copy's ParmVarDecls; attaching it to a
//    different copy makes IRGen pair the body with another copy's parameters
//    and crash with "DeclRefExpr for Decl not entered in LocalDeclMap?".
//
//  - All other updates (e.g. class definition instantiation) are copy-neutral
//    and must keep OwnerModuleFileIndex == 0 so the target resolves to the
//    commonly loaded copy. Directing them to the writer's copy can strand the
//    pending update on a redeclaration no reader ever deserializes, silently
//    losing the definition ("no member named ..." on a fully-defined class
//    template specialization).
//
// Both regressions above were observed in production; this test locks the
// writer-side policy directly since the stranding scenario additionally
// depends on large-scale load ordering that a small test cannot force.
//
// RUN: rm -rf %t
// RUN: mkdir -p %t
// RUN: split-file %s %t
//
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/m.cppm -o %t/M.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=M=%t/M.pcm \
// RUN:     -emit-module-interface %t/b.cppm -o %t/B.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=M=%t/M.pcm \
// RUN:     -fmodule-file=B=%t/B.pcm \
// RUN:     -emit-module-interface %t/r1.cppm -o %t/R1.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=M=%t/M.pcm \
// RUN:     -fmodule-file=B=%t/B.pcm \
// RUN:     -emit-module-interface %t/r2.cppm -o %t/R2.pcm
//
// RUN: llvm-bcanalyzer --dump %t/R1.pcm | FileCheck %s --check-prefix=CLASSDEF
// RUN: llvm-bcanalyzer --dump %t/R2.pcm | FileCheck %s --check-prefix=BODY
//
// R1 completes the imported declared-only specialization G<>: a copy-neutral
// class definition update; OwnerModuleFileIndex must be 0.
// CLASSDEF: <DECL_UPDATE_OFFSETS op0={{[0-9]+}} op1=0 op2={{[0-9]+}}/>
//
// R2 instantiates the body of the imported to_str<long>: a copy-directed
// function definition update; OwnerModuleFileIndex must be non-zero.
// BODY: <DECL_UPDATE_OFFSETS op0={{[0-9]+}} op1={{[1-9][0-9]*}} op2={{[0-9]+}}/>

//--- m.cppm
export module M;
export template <int N = 8>
struct G {
  int size_degree = N;
  int bufSize() const { return 1 << size_degree; }
};
export template <typename T>
int to_str(const T& value) {
  if (value > 0)
    return 1;
  return 0;
}

//--- b.cppm
export module B;
import M;
// Declaration-level uses: B holds declared-only copies of G<> and
// to_str<long> (no class definition, no function body).
export G<>* pb = nullptr;
export decltype(&to_str<long>) fb = nullptr;

//--- r1.cppm
export module R1;
import B;
import M;
// sizeof requires completeness: completes the imported specialization G<>
// and emits a class definition update targeting B's copy.
export inline int sz() { return (int)sizeof(G<>); }

//--- r2.cppm
export module R2;
import B;
import M;
// Odr-use instantiates the body of the imported to_str<long> at the end of
// R2's TU and emits a function definition update targeting B's copy.
export inline int (*fp)(const long&) = to_str<long>;
