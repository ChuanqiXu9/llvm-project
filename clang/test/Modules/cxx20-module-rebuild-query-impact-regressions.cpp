// Regression cases for declaration defaults, member/constructor impact chains,
// template layouts, macro lookup and recursive function graphs. Check actual IR
// as well as unchanged/changed BMI queries in both output modes.
// Use C++23 for the elifdef/elifndef cases.
// REQUIRES: x86-registered-target
// RUN: rm -rf %t
// RUN: split-file %s %t
// RUN: %python %S/Inputs/module-rebuild-query-cases.py %clang %t c++23

//--- expect.json
{
  "late_default": {
    "old_ir": "call .*choosel",
    "new_ir": "call .*chooseii",
    "decl_kind": ["overload_set", "overload_name"]
  },
  "explicit_align": {
    "old_ir": "ret i64 1",
    "new_ir": "ret i64 16"
  },
  "partial_align": {
    "old_ir": "ret i64 1",
    "new_ir": "ret i64 16"
  },
  "primary_align": {
    "old_ir": "ret i64 1",
    "new_ir": "ret i64 16"
  },
  "member_chain": {
    "old_ir": "ret i32 1",
    "new_ir": "ret i32 2"
  },
  "constructor_chain": {
    "old_ir": "ret i32 1",
    "new_ir": "ret i32 2"
  },
  "constexpr_template_size": {
    "old_ir": "ret i64 4",
    "new_ir": "ret i64 8"
  },
  "specialization_base_virtual": {
    "old_ir": "ret i64 1",
    "new_ir": "ret i64 8"
  },
  "recursive_inline": {
    "old_ir": "call .*fibi",
    "new_ir": "call .*fibi",
    "rebuild": false
  },
  "parameter_rename": {
    "old_ir": "call .*choosei",
    "new_ir": "call .*choosei",
    "rebuild": false
  },
  "mutual_recursion": {
    "old_ir": "call .*eveni",
    "new_ir": "call .*eveni",
    "rebuild": false
  },
  "mutual_recursion_changed": {
    "old_ir": "phi i32 .*?\\[ 0, %cond.false \\]",
    "new_ir": "phi i32 .*?\\[ 2, %cond.false \\]",
    "decl_kind": "function"
  },
  "recursive_inline_changed": {
    "old_ir": "call .*fibi",
    "new_ir": "call .*fibi",
    "decl_kind": "function"
  },
  "default_argument_chain": {
    "old_ir": "ret i32 1",
    "new_ir": "ret i32 2"
  },
  "template_alignment_constant": {
    "old_ir": "ret i64 1",
    "new_ir": "ret i64 16"
  }
}

//--- late_default/old.cppm
export module M;
export int choose(long);
export int choose(int, int);
export int choose(int, int);
//--- late_default/new.cppm
export module M;
export int choose(long);
export int choose(int, int);
export int choose(int, int = 0);
//--- late_default/user.cpp
import M;
int run() { return choose(1); }
//--- explicit_align/old.cppm
export module M;
export template <class T> struct R {
  char x;
};
export template <> struct R<int> {
  char x;
};
//--- explicit_align/new.cppm
export module M;
export template <class T> struct R {
  char x;
};
export template <> struct alignas(16) R<int> {
  char x;
};
//--- explicit_align/user.cpp
import M;
unsigned long run() { return sizeof(R<int>); }
//--- partial_align/old.cppm
export module M;
export template <class T> struct R {
  char x;
};
export template <class T> struct R<T *> {
  char x;
};
//--- partial_align/new.cppm
export module M;
export template <class T> struct R {
  char x;
};
export template <class T> struct alignas(16) R<T *> {
  char x;
};
//--- partial_align/user.cpp
import M;
unsigned long run() { return sizeof(R<int *>); }
//--- primary_align/old.cppm
export module M;
export template <class T> struct R {
  char x;
};
//--- primary_align/new.cppm
export module M;
export template <class T> struct alignas(16) R {
  char x;
};
//--- primary_align/user.cpp
import M;
unsigned long run() { return sizeof(R<int>); }
//--- member_chain/old.cppm
export module M;
export constexpr int k = 1;
export struct R {
  constexpr int get() const { return k; }
};
export constexpr int value = R{}.get();
//--- member_chain/new.cppm
export module M;
export constexpr int k = 2;
export struct R {
  constexpr int get() const { return k; }
};
export constexpr int value = R{}.get();
//--- member_chain/user.cpp
import M;
int run() { return value; }
//--- constructor_chain/old.cppm
export module M;
export constexpr int k = 1;
export struct R {
  int x;
  constexpr R() : x(k) {}
};
export constexpr int value = R{}.x;
//--- constructor_chain/new.cppm
export module M;
export constexpr int k = 2;
export struct R {
  int x;
  constexpr R() : x(k) {}
};
export constexpr int value = R{}.x;
//--- constructor_chain/user.cpp
import M;
int run() { return value; }
//--- constexpr_template_size/old.cppm
export module M;
export template <class T> struct R {
  int x;
};
export constexpr unsigned long value = sizeof(R<int>);
//--- constexpr_template_size/new.cppm
export module M;
export template <class T> struct R {
  int x;
  int y;
};
export constexpr unsigned long value = sizeof(R<int>);
//--- constexpr_template_size/user.cpp
import M;
unsigned long run() { return value; }
//--- specialization_base_virtual/old.cppm
export module M;
export struct B {};
export template <class T> struct R {};
export template <> struct R<int> : B {};
//--- specialization_base_virtual/new.cppm
export module M;
export struct B {};
export template <class T> struct R {};
export template <> struct R<int> : virtual B {};
//--- specialization_base_virtual/user.cpp
import M;
unsigned long run() { return sizeof(R<int>); }
//--- recursive_inline/old.cppm
export module M;
export inline int fib(int n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }
//--- recursive_inline/new.cppm
export module M;
export inline int fib(int n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }
//--- recursive_inline/user.cpp
import M;
int run() { return fib(5); }
//--- parameter_rename/old.cppm
export module M;
export int choose(int);
export int choose(long old_name);
//--- parameter_rename/new.cppm
export module M;
export int choose(int);
export int choose(long new_name);
//--- parameter_rename/user.cpp
import M;
int run() { return choose(1); }
//--- mutual_recursion/old.cppm
export module M;
export inline int odd(int);
export inline int even(int n) { return n ? odd(n - 1) : 1; }
export inline int odd(int n) { return n ? even(n - 1) : 0; }
//--- mutual_recursion/new.cppm
export module M;
export inline int odd(int);
export inline int even(int n) { return n ? odd(n - 1) : 1; }
export inline int odd(int n) { return n ? even(n - 1) : 0; }
//--- mutual_recursion/user.cpp
import M;
int run(int n) { return even(n) + odd(n); }
//--- mutual_recursion_changed/old.cppm
export module M;
export inline int odd(int);
export inline int even(int n) { return n ? odd(n - 1) : 1; }
export inline int odd(int n) { return n ? even(n - 1) : 0; }
//--- mutual_recursion_changed/new.cppm
export module M;
export inline int odd(int);
export inline int even(int n) { return n ? odd(n - 1) : 1; }
export inline int odd(int n) { return n ? even(n - 1) : 2; }
//--- mutual_recursion_changed/user.cpp
import M;
int run(int n) { return even(n); }
//--- recursive_inline_changed/old.cppm
export module M;
export inline int fib(int n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }
//--- recursive_inline_changed/new.cppm
export module M;
export inline int fib(int n) { return n < 2 ? n + 1 : fib(n - 1) + fib(n - 2); }
//--- recursive_inline_changed/user.cpp
import M;
int run(int n) { return fib(n); }

//--- default_argument_chain/old.cppm
export module M;
export constexpr int k = 1;
export constexpr int base(int x = k) { return x; }
export constexpr int derived() { return base(); }

//--- default_argument_chain/new.cppm
export module M;
export constexpr int k = 2;
export constexpr int base(int x = k) { return x; }
export constexpr int derived() { return base(); }

//--- default_argument_chain/user.cpp
import M;
constexpr int value = derived();
int run() { return value; }

//--- template_alignment_constant/old.cppm
export module M;
export constexpr int alignment = 1;
export template<class T> struct alignas(alignment) R { char x; };

//--- template_alignment_constant/new.cppm
export module M;
export constexpr int alignment = 16;
export template<class T> struct alignas(alignment) R { char x; };

//--- template_alignment_constant/user.cpp
import M;
unsigned long run() { return sizeof(R<int>); }
