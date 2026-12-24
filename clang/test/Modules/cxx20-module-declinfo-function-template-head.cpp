// Verify that the DeclInfo identity of a templated FunctionDecl includes the
// template-head, including its constraints. The overloads below have the same
// ordinary function signature; without the template-head they collide when
// copies from several global module fragments are merged.

// RUN: rm -rf %t
// RUN: mkdir -p %t
// RUN: split-file %s %t

// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/base.cppm -I %t -fmodules-reduced-bmi -o %t/Base.pcm
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/b.cppm -I %t -fmodule-file=Base=%t/Base.pcm -fmodules-reduced-bmi -o %t/B.pcm
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/c.cppm -I %t -fmodule-file=Base=%t/Base.pcm -fmodules-reduced-bmi -o %t/C.pcm
// RUN: %clang_cc1 -std=c++20 -emit-obj %t/use.cpp -fmodule-file=Base=%t/Base.pcm -fmodule-file=B=%t/B.pcm -fmodule-file=C=%t/C.pcm -o %t/use.o

//--- common.h
#ifndef COMMON_H
#define COMMON_H

template <bool Condition, class T = void> struct enable_if {};
template <class T> struct enable_if<true, T> { using type = T; };
template <bool Condition, class T = void>
using enable_if_t = typename enable_if<Condition, T>::type;

struct with_copy_hook {};
struct without_copy_hook {};

template <class> inline constexpr bool has_copy_hook = false;
template <> inline constexpr bool has_copy_hook<with_copy_hook> = true;

template <class T> struct FunctionTemplateOverloads {
  template <class U = T, enable_if_t<has_copy_hook<U>, int> = 0>
  static constexpr int select(int) {
    return 1;
  }

  template <class U = T, class = void,
            enable_if_t<!has_copy_hook<U>, int> = 0>
  static constexpr int select(int) {
    return 2;
  }
};

template <class T> struct ConstrainedFunctionTemplateOverloads {
  template <class U = T>
    requires has_copy_hook<U>
  static constexpr int select(int) {
    return 3;
  }

  template <class U = T>
    requires (!has_copy_hook<U>)
  static constexpr int select(int) {
    return 4;
  }
};

struct ConstrainedCallOperatorOverloads {
  template <class U>
    requires has_copy_hook<U>
  constexpr int operator()(U &&) const {
    return 5;
  }

  template <class U>
    requires (!has_copy_hook<U>)
  constexpr int operator()(U &&) const {
    return 6;
  }
};

inline constexpr ConstrainedCallOperatorOverloads constrained_call{};

#endif

//--- base.cppm
module;
#include "common.h"
export module Base;

export constexpr int constrained_from_base() {
  return constrained_call(with_copy_hook{});
}

//--- b.cppm
module;
#include "common.h"
export module B;
import Base;

export constexpr int from_b() {
  return FunctionTemplateOverloads<without_copy_hook>::select(0);
}

export constexpr int constrained_from_b() {
  return constrained_call(without_copy_hook{});
}

//--- c.cppm
module;
#include "common.h"
export module C;
import Base;

export constexpr int from_c() {
  return FunctionTemplateOverloads<with_copy_hook>::select(0);
}

export constexpr int constrained_from_c() {
  return constrained_call(with_copy_hook{});
}

//--- use.cpp
import Base;
import B;
import C;

static_assert(constrained_from_base() == 5);
static_assert(from_b() == 2);
static_assert(from_c() == 1);
static_assert(constrained_from_b() == 6);
static_assert(constrained_from_c() == 5);
