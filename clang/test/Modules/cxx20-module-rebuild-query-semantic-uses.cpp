// Check semantic uses against compilation and rebuild queries.
// REQUIRES: x86-registered-target
// RUN: rm -rf %t
// RUN: split-file %s %t
// RUN: %python %S/Inputs/module-rebuild-query-cases.py %clang %t

//--- expect.json
{
  "sizeof": {
    "old_ir": "ret i64 4",
    "new_ir": "ret i64 8"
  },
  "alignof": {
    "old_ir": "ret i64 1",
    "new_ir": "ret i64 16"
  },
  "offsetof": {
    "old_ir": "ret i64 4",
    "new_ir": "ret i64 8"
  },
  "pointer_difference": {
    "old_ir": "sdiv exact i64 .*?, 4",
    "new_ir": "sdiv exact i64 .*?, 8"
  },
  "data_member_pointer": {
    "old_ir": "ret i64 4",
    "new_ir": "ret i64 8"
  },
  "base_cast": {
    "old_ir": "getelementptr inbounds i8, ptr .*?, i64 4",
    "new_ir": "getelementptr inbounds i8, ptr .*?, i64 8"
  },
  "alignas_type": {
    "old_ir": "ret i64 1",
    "new_ir": "ret i64 16"
  },
  "sizeof_member": {
    "old_ir": "ret i64 4",
    "new_ir": "ret i64 8"
  },
  "decltype_member": {
    "old_ir": "define .*?i32 @_Z3runv",
    "new_ir": "define .*?double @_Z3runv"
  },
  "type_trait": {
    "old_ir": "ret i1 true",
    "new_ir": "ret i1 false"
  },
  "requires_member_presence": {
    "old_ir": "ret i1 false",
    "new_ir": "ret i1 true"
  },
  "static_assert_size": {
    "new_error": "static assertion failed"
  },
  "static_object_control": {
    "old_ir": "global %struct.R \\{ i32 1 \\}",
    "new_ir": "global %struct.R \\{ i32 1, i32 2 \\}"
  },
  "field_access_control": {
    "old_ir": "getelementptr .*?i64 4",
    "new_ir": "getelementptr .*?i64 8"
  },
  "pointer_add_control": {
    "old_ir": "getelementptr .*?i64 4",
    "new_ir": "getelementptr .*?i64 8"
  },
  "enum_size_control": {
    "old_ir": "ret i64 4",
    "new_ir": "ret i64 8"
  },
  "pointer_only": {
    "old_ir": "ret ptr",
    "new_ir": "ret ptr",
    "rebuild": false
  },
  "unused_record": {
    "old_ir": "ret i32 7",
    "new_ir": "ret i32 7",
    "rebuild": false
  },
  "nested_record_size": {
    "old_ir": "ret i64 4",
    "new_ir": "ret i64 8"
  }
}

//--- sizeof/old.cppm
export module M;
export struct R { int a; };

//--- sizeof/new.cppm
export module M;
export struct R { int a; int b; };

//--- sizeof/user.cpp
import M;
unsigned long run() { return sizeof(R); }

//--- alignof/old.cppm
export module M;
export struct R { char a; };

//--- alignof/new.cppm
export module M;
export struct alignas(16) R { char a; };

//--- alignof/user.cpp
import M;
unsigned long run() { return alignof(R); }

//--- offsetof/old.cppm
export module M;
export struct R { int a; int b; };

//--- offsetof/new.cppm
export module M;
export struct R { int a; int inserted; int b; };

//--- offsetof/user.cpp
import M;
unsigned long run() { return __builtin_offsetof(R, b); }

//--- pointer_difference/old.cppm
export module M;
export struct R { int a; };

//--- pointer_difference/new.cppm
export module M;
export struct R { int a; int b; };

//--- pointer_difference/user.cpp
import M;
long run(R *a, R *b) { return a - b; }

//--- data_member_pointer/old.cppm
export module M;
export struct R { int a; int b; };

//--- data_member_pointer/new.cppm
export module M;
export struct R { int a; int inserted; int b; };

//--- data_member_pointer/user.cpp
import M;
int R::* run() { return &R::b; }

//--- base_cast/old.cppm
export module M;
export struct A { int a; }; export struct B { int b; }; export struct R : A, B {};

//--- base_cast/new.cppm
export module M;
export struct A { int a; int extra; }; export struct B { int b; }; export struct R : A, B {};

//--- base_cast/user.cpp
import M;
B *run(R *p) { return p; }

//--- alignas_type/old.cppm
export module M;
export struct R { char a; };

//--- alignas_type/new.cppm
export module M;
export struct alignas(16) R { char a; };

//--- alignas_type/user.cpp
import M;
struct alignas(R) Local { char x; }; unsigned long run() { return alignof(Local); }

//--- sizeof_member/old.cppm
export module M;
export struct R { int x; };

//--- sizeof_member/new.cppm
export module M;
export struct R { long x; };

//--- sizeof_member/user.cpp
import M;
unsigned long run() { return sizeof(R::x); }

//--- decltype_member/old.cppm
export module M;
export struct R { int x; };

//--- decltype_member/new.cppm
export module M;
export struct R { double x; };

//--- decltype_member/user.cpp
import M;
decltype(R::x) run() { return 1; }

//--- type_trait/old.cppm
export module M;
export struct R { int x; };

//--- type_trait/new.cppm
export module M;
export struct R { int x; ~R() {} };

//--- type_trait/user.cpp
import M;
bool run() { return __is_trivially_copyable(R); }

//--- requires_member_presence/old.cppm
export module M;
export struct R {};

//--- requires_member_presence/new.cppm
export module M;
export struct R { using added = int; };

//--- requires_member_presence/user.cpp
import M;
template<class T> constexpr bool has() { return requires { typename T::added; }; } bool run() { return has<R>(); }

//--- static_assert_size/old.cppm
export module M;
export struct R { int a; };

//--- static_assert_size/new.cppm
export module M;
export struct R { int a; int b; };

//--- static_assert_size/user.cpp
import M;
static_assert(sizeof(R) == 4); int run() { return 1; }

//--- static_object_control/old.cppm
export module M;
export struct R { int a = 1; };

//--- static_object_control/new.cppm
export module M;
export struct R { int a = 1; int b = 2; };

//--- static_object_control/user.cpp
import M;
R *run() { static R r; return &r; }

//--- field_access_control/old.cppm
export module M;
export struct R { int a; int b; };

//--- field_access_control/new.cppm
export module M;
export struct R { int a; int inserted; int b; };

//--- field_access_control/user.cpp
import M;
int run(R *p) { return p->b; }

//--- pointer_add_control/old.cppm
export module M;
export struct R { int a; };

//--- pointer_add_control/new.cppm
export module M;
export struct R { int a; int b; };

//--- pointer_add_control/user.cpp
import M;
R *run(R *p) { return p + 1; }

//--- enum_size_control/old.cppm
export module M;
export enum E : int { A };

//--- enum_size_control/new.cppm
export module M;
export enum E : long { A };

//--- enum_size_control/user.cpp
import M;
unsigned long run() { return sizeof(E); }

//--- pointer_only/old.cppm
export module M;
export struct R { int a; };

//--- pointer_only/new.cppm
export module M;
export struct R { int a; int b; };

//--- pointer_only/user.cpp
import M;
R *run(R *p) { return p; }

//--- unused_record/old.cppm
export module M;
export struct R { int a; };

//--- unused_record/new.cppm
export module M;
export struct R { int a; int b; };

//--- unused_record/user.cpp
import M;
int run() { return 7; }

//--- nested_record_size/old.cppm
export module M;
export struct Inner { int a; };
export struct Outer { Inner value; };

//--- nested_record_size/new.cppm
export module M;
export struct Inner { int a; int b; };
export struct Outer { Inner value; };

//--- nested_record_size/user.cpp
import M;
unsigned long run() { return sizeof(Outer); }
