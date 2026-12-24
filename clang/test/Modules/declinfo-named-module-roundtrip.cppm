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

export inline int V = 43;

export int F() { return V + 1; }

//--- B.cppm
export module B;

import A;

export using ::Box;
export using ::F;
export using ::S;
export using ::V;

//--- Use.cpp
// expected-no-diagnostics
import B;

static_assert(sizeof(S) == sizeof(int));

int use() {
  S S0{V};
  Box<int> B0{F()};
  return S0.N + B0.Value;
}
