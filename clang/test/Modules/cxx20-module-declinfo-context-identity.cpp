// Verify that a declaration's identity contains only the stable identity of
// its declaration context. Changes to other semantic state in the context must
// not make all nested declarations disappear from DeclInfo lookup.

// RUN: rm -rf %t
// RUN: mkdir -p %t
// RUN: split-file %s %t

// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/a-v1.cppm -o %t/A-v1.pcm
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/b.cppm -fmodule-file=A=%t/A-v1.pcm -o %t/B.pcm
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/a-v2.cppm -o %t/A-v2.pcm
// RUN: %clang_cc1 -std=c++20 -fsyntax-only %t/use.cpp -fmodule-file=A=%t/A-v2.pcm -fmodule-file=B=%t/B.pcm

//--- a-v1.cppm
export module A;

export template <class T> struct S;
export template <> struct S<int> {
  void function();
  int padding;
  int value;
};
export template <> struct S<long> {
  int value;
  int padding;
};

//--- a-v2.cppm
export module A;

export template <class T> struct S;
export template <> struct S<int> {
  void function() {}
  int padding;
  int value;
};
export template <> struct S<long> {
  int value;
  int padding;
};

//--- b.cppm
export module B;
import A;

export constexpr int read_int(const S<int> &object) {
  return object.value;
}
export constexpr int read_long(const S<long> &object) {
  return object.value;
}

//--- use.cpp
import A;
import B;

constexpr S<int> int_object{1, 2};
constexpr S<long> long_object{3, 4};
static_assert(read_int(int_object) == 2);
static_assert(read_long(long_object) == 3);
