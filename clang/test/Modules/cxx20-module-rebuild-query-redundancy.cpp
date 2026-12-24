// REQUIRES: x86-registered-target
// RUN: split-file %s %t
// RUN: %python %S/Inputs/module-rebuild-query-cases.py %clang %t

//--- expect.json
{
  "unused_member_body": {"rebuild": false},
  "unused_member_template_body": {"rebuild": false},
  "specialization_member_body": {"rebuild": false},
  "used_member_body": {"old_ir": "ret i32 1", "new_ir": "ret i32 2"},
  "member_signature": {"old_ir": "ret i1 false", "new_ir": "ret i1 true"},
  "outer_overload": {"rebuild": false},
  "block_using_hides_outer": {"rebuild": false},
  "outer_overload_absent": {"rebuild": false},
  "nearer_overload_added": {"old_ir": "call .*choosel", "new_ir": "call .*chooseEi"},
  "recursive_exit": {"old_ir": "ret i32 1", "new_ir": "ret i32 2"},
  "recursive_reordered": {"rebuild": false}
}

//--- unused_member_body/old.cppm
export module M;
export struct R { int x; int unused() { return 1; } };
//--- unused_member_body/new.cppm
export module M;
export struct R { int x; int unused() { return 2; } };
//--- unused_member_body/user.cpp
import M;
int use() { return sizeof(R); }

//--- unused_member_template_body/old.cppm
export module M;
export struct R { int x; template<class T> int unused() { return 1; } };
//--- unused_member_template_body/new.cppm
export module M;
export struct R { int x; template<class T> int unused() { return 2; } };
//--- unused_member_template_body/user.cpp
import M;
int use() { return sizeof(R); }

//--- specialization_member_body/old.cppm
export module M;
export template<class T> struct R;
export template<> struct R<int> { int x; int unused() { return 1; } };
//--- specialization_member_body/new.cppm
export module M;
export template<class T> struct R;
export template<> struct R<int> { int x; int unused() { return 2; } };
//--- specialization_member_body/user.cpp
import M;
int use() { return sizeof(R<int>); }

//--- used_member_body/old.cppm
export module M;
export struct R { constexpr int used() const { return 1; } };
//--- used_member_body/new.cppm
export module M;
export struct R { constexpr int used() const { return 2; } };
//--- used_member_body/user.cpp
import M;
int use() { constexpr int value = R{}.used(); return value; }

//--- member_signature/old.cppm
export module M;
export struct R { int used(); };
//--- member_signature/new.cppm
export module M;
export struct R { int used(int); };
//--- member_signature/user.cpp
import M;
template<class T> constexpr bool accepts_int = requires(T t) { t.used(1); };
bool use() { return accepts_int<R>; }

//--- outer_overload/old.cppm
export module M;
export int choose(int);
export namespace inner { int choose(int); }
//--- outer_overload/new.cppm
export module M;
export int choose(int);
export int choose(double);
export namespace inner { int choose(int); }
//--- outer_overload/user.cpp
import M;
namespace inner { int use() { return choose(1); } }

//--- outer_overload_absent/old.cppm
export module M;
export namespace inner { int choose(int); }
//--- outer_overload_absent/new.cppm
export module M;
export int choose(double);
export namespace inner { int choose(int); }
//--- outer_overload_absent/user.cpp
import M;
namespace inner { int use() { return choose(1); } }

//--- nearer_overload_added/old.cppm
export module M;
export int choose(long);
export namespace inner {}
//--- nearer_overload_added/new.cppm
export module M;
export int choose(long);
export namespace inner { int choose(int); }
//--- nearer_overload_added/user.cpp
import M;
namespace inner { int use() { return choose(1); } }

//--- recursive_exit/old.cppm
export module M;
constexpr int leaf() { return 1; }
export constexpr int a(int);
export constexpr int b(int n) { return n ? a(n - 1) : leaf(); }
export constexpr int a(int n) { return b(n); }
//--- recursive_exit/new.cppm
export module M;
constexpr int leaf() { return 2; }
export constexpr int a(int);
export constexpr int b(int n) { return n ? a(n - 1) : leaf(); }
export constexpr int a(int n) { return b(n); }
//--- recursive_exit/user.cpp
import M;
int first() { constexpr int x = a(2); return x; }
int second() { constexpr int x = b(2); return x; }

//--- recursive_reordered/old.cppm
export module M;
export constexpr int a(int);
export constexpr int b(int);
export constexpr int b(int n) { return n ? a(n - 1) : 1; }
export constexpr int a(int n) { return n ? b(n - 1) : 2; }
//--- recursive_reordered/new.cppm
export module M;
export constexpr int a(int);
export constexpr int b(int);
export constexpr int a(int n) { return n ? b(n - 1) : 2; }
export constexpr int b(int n) { return n ? a(n - 1) : 1; }
//--- recursive_reordered/user.cpp
import M;
int first() { constexpr int x = a(2); return x; }
int second() { constexpr int x = b(2); return x; }

//--- block_using_hides_outer/old.cppm
export module M;
export namespace inner { int choose(int); }
//--- block_using_hides_outer/new.cppm
export module M;
export int choose(double);
export namespace inner { int choose(int); }
//--- block_using_hides_outer/user.cpp
import M;
int use() { using inner::choose; return choose(1); }
