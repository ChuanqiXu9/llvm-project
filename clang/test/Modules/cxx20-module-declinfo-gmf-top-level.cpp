// Test that declarations owned by a named module's global module fragment use
// DeclInfo IDs when referenced from another PCM.  Adding an unrelated GMF
// declaration must not shift those references to a different declaration.

// RUN: rm -rf %t
// RUN: mkdir -p %t
// RUN: split-file %s %t

// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/s-v1.cppm -o %t/S-v1.pcm
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/b.cppm -fmodule-file=S=%t/S-v1.pcm -o %t/B.pcm
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/s-v2.cppm -o %t/S-v2.pcm
// RUN: %clang_cc1 -std=c++20 -fsyntax-only %t/use.cpp -fmodule-file=S=%t/S-v2.pcm -fmodule-file=B=%t/B.pcm

//--- s-v1.cppm
module;

template <class T> struct Holder {
  ~Holder() noexcept(noexcept(T()));
};

struct X {
  X() noexcept;
};

extern template struct Holder<X>;

export module S;
export using ::Holder;
export using ::X;
export using HX = Holder<X>;

//--- s-v2.cppm
module;

void unrelated();

template <class T> struct Holder {
  ~Holder() noexcept(noexcept(T()));
};

struct X {
  X() noexcept;
};

extern template struct Holder<X>;

export module S;
export using ::Holder;
export using ::X;
export using HX = Holder<X>;

//--- b.cppm
export module B;
import S;

export void destroy(HX *P) {
  P->~Holder();
}

//--- use.cpp
import B;

void use() {
  destroy(nullptr);
}
