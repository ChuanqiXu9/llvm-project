// RUN: rm -rf %t
// RUN: mkdir -p %t
// RUN: split-file %s %t
//
// RUN: %clang_cc1 -std=c++20 %t/A.cppm -emit-module-interface -o %t/A.pcm
// RUN: %clang_cc1 -std=c++20 -fprebuilt-module-path=%t %t/B.cppm -emit-module-interface -o %t/B.pcm
// RUN: %clang_cc1 -std=c++20 -fprebuilt-module-path=%t %t/Use.cpp -fsyntax-only -verify
//
// RUN: %clang_cc1 -std=c++20 %t/A.cppm -emit-reduced-module-interface -o %t/A.pcm
// RUN: %clang_cc1 -std=c++20 -fprebuilt-module-path=%t %t/B.cppm -emit-reduced-module-interface -o %t/B.pcm
// RUN: %clang_cc1 -std=c++20 -fprebuilt-module-path=%t %t/Use.cpp -fsyntax-only -verify

//--- A.cppm
export module A;

export struct S {
  int N;
};

export template <typename T> struct Box {
  T Value;
};

export inline int V = 7;

export int F() { return V + 5; }

//--- B.cppm
export module B;

import A;

export struct Holder {
  S S0;
  Box<int> B0;
  int (*PF)();
  int *PV;
};

export inline Holder makeHolder() {
  return {{V}, {F()}, &F, &V};
}

//--- Use.cpp
// expected-no-diagnostics
import B;

int use() {
  Holder H = makeHolder();
  return H.S0.N + H.B0.Value + H.PF() + *H.PV;
}
