// Verify that anonymous enums in the same declaration context have distinct
// DeclInfo identities. Their enumerator values are intentionally not part of
// the identity, but their enumerator names distinguish the declarations.

// RUN: rm -rf %t
// RUN: mkdir -p %t
// RUN: split-file %s %t

// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/a.cppm -fmodules-reduced-bmi -o %t/A.pcm
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/b.cppm -fmodule-file=A=%t/A.pcm -fmodules-reduced-bmi -o %t/B.pcm
// RUN: %clang_cc1 -std=c++20 -emit-obj %t/use.cpp -fmodule-file=A=%t/A.pcm -fmodule-file=B=%t/B.pcm -o %t/use.o

//--- a.cppm
export module A;

export template <class T> struct Holder {
  enum { first = sizeof(T) };
  enum { second = sizeof(T) + 1 };

  static constexpr int read_first() { return first; }
  static constexpr int read_second() { return second; }
};

//--- b.cppm
export module B;
import A;

export constexpr int force_specialization_in_b() {
  return Holder<int>::read_first();
}

//--- use.cpp
import A;
import B;

static_assert(force_specialization_in_b() == sizeof(int));
static_assert(Holder<int>::read_second() == sizeof(int) + 1);
