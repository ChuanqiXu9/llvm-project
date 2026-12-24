// Verify that the DeclInfo identity of a ParmVarDecl in a function template
// specialization identifies the primary template overload. A specialization
// does not have a described FunctionTemplateDecl; looking only at its concrete
// function signature and template arguments makes the parameters of the two
// constrained overloads below collide.

// RUN: rm -rf %t
// RUN: mkdir -p %t
// RUN: split-file %s %t

// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/base.cppm -I %t -fmodules-reduced-bmi -o %t/Base.pcm
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/b.cppm -I %t -fmodule-file=Base=%t/Base.pcm -fmodules-reduced-bmi -o %t/B.pcm
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/c.cppm -I %t -fmodule-file=Base=%t/Base.pcm -fmodules-reduced-bmi -o %t/C.pcm
// RUN: %clang_cc1 -std=c++20 -emit-obj %t/use.cpp -I %t -fmodule-file=Base=%t/Base.pcm -fmodule-file=B=%t/B.pcm -fmodule-file=C=%t/C.pcm -o %t/use.o

//--- common.h
#ifndef COMMON_H
#define COMMON_H

struct move_type {
  using move_tag = void;
  int value;
};
struct just_type { int value; };

template <class T> struct remove_reference { using type = T; };
template <class T> struct remove_reference<T &> { using type = T; };
template <class T> struct remove_reference<T &&> { using type = T; };

template <class T>
concept move_deref = requires { typename remove_reference<T>::type::move_tag; };

template <class T>
concept just_deref = !move_deref<T>;

struct constrained_overloads {
  template <class T>
    requires move_deref<T>
  __attribute__((noinline)) auto operator()(T &&value) const
      noexcept(noexcept(value.value)) -> decltype(value.value) {
    return value.value;
  }

  template <class T>
    requires just_deref<T>
  __attribute__((noinline)) auto operator()(T &&value) const
      noexcept(noexcept(value.value)) -> decltype(value.value) {
    return value.value;
  }
};

inline constexpr constrained_overloads constrained_call{};

#endif

//--- base.cppm
module;
#include "common.h"
export module Base;

export inline int from_base(move_type value) {
  return constrained_call(value);
}

//--- b.cppm
module;
#include "common.h"
export module B;
import Base;

export inline int from_b(just_type value) {
  return constrained_call(value);
}

export inline int from_b_move(move_type value) {
  return constrained_call(value);
}

//--- c.cppm
module;
#include "common.h"
export module C;
import Base;

export inline int from_c(move_type value) {
  return constrained_call(value);
}

//--- use.cpp
#include "common.h"
import Base;
import B;
import C;

int force_codegen(move_type move, just_type just) {
  return constrained_call(move) + constrained_call(just) + from_base(move) +
         from_b(just) + from_b_move(move) + from_c(move);
}
