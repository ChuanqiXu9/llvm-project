// Test that a CXXAddedFunctionDefinition decl update is attached to the
// exact redeclaration copy the writing module saw.
//
// Multiple module units may each hold a copy of the same implicit function
// template instantiation. When unit R (importing B's copy) instantiates the
// body, it emits a decl update whose statements reference B's ParmVarDecls.
// The update target used to be encoded as a copy-agnostic DeclInfoID hash,
// so the reader could attach the body to another unit's copy (A's), whose
// own ParmVarDecls are then registered in CodeGen's LocalDeclMap while the
// body references B's -- crashing IRGen with
// "DeclRefExpr for Decl not entered in LocalDeclMap?".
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
// The user TU loads A (and its copy of the instantiation) before R, so a
// copy-agnostic resolution of R's update target would pick A's copy.
// RUN: %clang_cc1 -std=c++20 -fmodule-file=M=%t/M.pcm \
// RUN:     -fmodule-file=A=%t/A.pcm -fmodule-file=B=%t/B.pcm \
// RUN:     -fmodule-file=R=%t/R.pcm -emit-obj %t/main.cc -o %t/main.o

//--- m.cppm
export module M;
export template <typename T>
int to_str(const T& value) {
  if (value > 0)
    return 1;
  return 0;
}

//--- a.cppm
export module A;
import M;
// Declaration-level use: creates A's copy of to_str<long> without a body.
export decltype(&to_str<long>) dummy_a = nullptr;

//--- b.cppm
export module B;
import M;
// Declaration-level use: creates B's copy of to_str<long> without a body.
export decltype(&to_str<long>) dummy_b = nullptr;

//--- r.cppm
export module R;
import B;
import M;
// Odr-use forces the body instantiation at the end of R's TU. The copy R
// sees is the one imported from B, so R writes a function definition update
// whose body references B's parameters.
export inline int call_it(long v) { return to_str(v); }

//--- main.cc
import A;
import R;
import M;
long g = 1;
int main() { return to_str(g); }
