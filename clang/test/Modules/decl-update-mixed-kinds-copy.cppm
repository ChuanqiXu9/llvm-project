// Test that mixed decl updates written by one module unit resolve to the
// right targets:
//
//  - CXXAddedFunctionDefinition updates are copy-directed: the body written
//    by unit R references the ParmVarDecls of the exact redeclaration copy R
//    imported, so the reader must attach it to that copy (see
//    decl-update-body-attach-copy.cppm for the dedicated crash regression).
//
//  - Copy-neutral updates (e.g. CXXInstantiatedClassDefinition) must keep
//    resolving to the commonly loaded copy. Directing them to the copy the
//    writer saw can strand the pending update on a redeclaration no reader
//    ever deserializes, silently losing the class definition ("no member
//    named ..." on a fully-defined class template specialization).
//
// This test locks in the combined behavior: unit R emits both kinds of
// updates in one DECL_UPDATE_OFFSETS block while another unit A holds a
// competing declaration-level copy of the same specializations, and the
// final TU consumes the definitions through destructor instantiation.
//
// RUN: rm -rf %t
// RUN: mkdir -p %t
// RUN: split-file %s %t
//
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/m.cppm -o %t/M.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=M=%t/M.pcm \
// RUN:     -emit-module-interface %t/a.cppm -o %t/A.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=M=%t/M.pcm \
// RUN:     -emit-module-interface %t/b.cppm -o %t/B.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=M=%t/M.pcm \
// RUN:     -fmodule-file=B=%t/B.pcm \
// RUN:     -emit-module-interface %t/r.cppm -o %t/R.pcm
//
// A is loaded before R, so A's copies are the first-loaded ones.
// RUN: %clang_cc1 -std=c++20 -fmodule-file=M=%t/M.pcm \
// RUN:     -fmodule-file=A=%t/A.pcm -fmodule-file=B=%t/B.pcm \
// RUN:     -fmodule-file=R=%t/R.pcm -emit-obj %t/main.cc -o %t/main.o

//--- m.cppm
export module M;
export template <int N = 8>
struct Grower {
  int size_degree = N;
  int bufSize() const { return 1 << size_degree; }
};
export template <typename T, typename G = Grower<>>
struct Table {
  G grower;
  T* buf = nullptr;
  T* begin() { return buf + grower.bufSize(); }
  ~Table() { (void)begin(); }
};
export template <typename T>
struct Wrapper {
  Table<T>* t = nullptr;
  ~Wrapper() { delete t; }
};
export template <typename T>
int to_str(const T& value) {
  if (value > 0)
    return 1;
  return 0;
}

//--- a.cppm
export module A;
import M;
// Declaration-level uses: A holds its own copies without definitions/bodies.
export Grower<>* pa = nullptr;
export Wrapper<int>* wa = nullptr;
export decltype(&to_str<long>) fa = nullptr;

//--- b.cppm
export module B;
import M;
export Grower<>* pb = nullptr;
export decltype(&to_str<long>) fb = nullptr;

//--- r.cppm
export module R;
import B;
import M;
// Forces, at the end of R's TU, both a class definition instantiation update
// (Grower<>, Table<int>) and a function body instantiation update
// (to_str<long>) against the copies R imported from B.
export inline int use_it(long v) {
  Table<int> t;
  return t.grower.bufSize() + to_str(v);
}

//--- main.cc
import A;
import R;
import M;
long g = 1;
int main() {
  Wrapper<int> w;
  return to_str(g);
}
