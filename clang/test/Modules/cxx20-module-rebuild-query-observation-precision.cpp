// Regression tests for redundant body, lookup and initializer dependencies.
// REQUIRES: x86-registered-target
// RUN: split-file %s %t
// RUN: %python %S/Inputs/module-rebuild-query-cases.py %clang %t
// RUN: %clang_cc1 -std=c++20 -emit-pch -x c++-header %t/prefix.h -o %t/prefix.pch
// RUN: %clang_cc1 -std=c++20 -include-pch %t/prefix.pch %t/pch-user.cpp -emit-llvm -o %t/pch.ll -ftu-snapshot-format=json -ftu-snapshot-output=%t/pch.json
// RUN: FileCheck %s --check-prefix=PCH < %t/pch.json
// PCH: "modules": []
// PCH: "decl_deps": []

//--- expect.json
{
  "sizeof": {
    "rebuild": false,
    "same_ir": true
  },
  "noexcept": {
    "rebuild": false,
    "same_ir": true
  },
  "discarded": {
    "rebuild": false,
    "same_ir": true
  },
  "sizeof_interface": {
    "rebuild": true,
    "old_ir": "ret i32 4",
    "new_ir": "ret i32 8"
  },
  "noexcept_interface": {
    "rebuild": true,
    "old_ir": "ret i1 true",
    "new_ir": "ret i1 false"
  },
  "evaluated_after_unevaluated": {
    "rebuild": true
  },
  "discarded_condition": {
    "rebuild": true
  },
  "dependent_branch": {
    "rebuild": true
  },
  "sizeof_type_bound": {
    "rebuild": true,
    "old_ir": "ret i32 4",
    "new_ir": "ret i32 8"
  },
  "using_namespace": {
    "rebuild": false,
    "same_ir": true
  },
  "using_block": {
    "rebuild": false,
    "same_ir": true
  },
  "using_nested": {
    "rebuild": false,
    "same_ir": true
  },
  "qualified": {
    "rebuild": false,
    "same_ir": true
  },
  "using_new_candidate": {
    "rebuild": true,
    "old_ir": "call .*fEl",
    "new_ir": "call .*fEi"
  },
  "using_nominated_candidate": {
    "rebuild": true,
    "old_ir": "call .*fEl",
    "new_ir": "call .*fEi"
  },
  "unused_static": {
    "rebuild": false,
    "same_ir": true
  },
  "unused_field": {
    "rebuild": false,
    "same_ir": true
  },
  "explicit_field": {
    "rebuild": false,
    "same_ir": true
  },
  "used_field": {
    "rebuild": true
  },
  "used_field_default": {
    "rebuild": true
  },
  "used_field_defaulted": {
    "rebuild": true
  },
  "used_field_template": {
    "rebuild": true
  },
  "unused_field_template": {
    "rebuild": false,
    "same_ir": true
  },
  "used_static": {
    "rebuild": true
  },
  "used_field_transitive": {
    "rebuild": true
  },
  "used_field_inline": {
    "rebuild": true
  },
  "initializer_noexcept": {
    "rebuild": true,
    "old_ir": "ret i1 true",
    "new_ir": "ret i1 false"
  },
  "using_qualifier_changed": {
    "rebuild": true,
    "old_ir": "call .*fEl",
    "new_ir": "call .*fEi"
  },
  "discarded_static_assert": {
    "rebuild": true
  },
  "sizeof_nested_type_bound": {
    "rebuild": true,
    "old_ir": "ret i32 4",
    "new_ir": "ret i32 8"
  },
  "unused_static_primary": {
    "rebuild": false,
    "same_ir": true
  },
  "used_static_primary": {
    "rebuild": true
  },
  "unused_static_partial": {
    "rebuild": false,
    "same_ir": true
  },
  "used_static_partial": {
    "rebuild": true
  },
  "unused_static_explicit": {
    "rebuild": false,
    "same_ir": true
  },
  "used_static_explicit": {
    "rebuild": true
  }
}

//--- sizeof/old.cppm
export module M;
inline int hidden() noexcept { return 1; }
export inline int f() { return sizeof(hidden()); }

//--- sizeof/new.cppm
export module M;
inline int hidden() noexcept { return 2; }
export inline int f() { return sizeof(hidden()); }

//--- sizeof/user.cpp
import M;
int use() { return f(); }

//--- noexcept/old.cppm
export module M;
inline int hidden() noexcept { return 1; }
export inline int f() { return noexcept(hidden()); }

//--- noexcept/new.cppm
export module M;
inline int hidden() noexcept { return 2; }
export inline int f() { return noexcept(hidden()); }

//--- noexcept/user.cpp
import M;
int use() { return f(); }

//--- discarded/old.cppm
export module M;
inline int hidden() noexcept { return 1; }
export inline int f() { if constexpr(false) return hidden(); return 0; }

//--- discarded/new.cppm
export module M;
inline int hidden() noexcept { return 2; }
export inline int f() { if constexpr(false) return hidden(); return 0; }

//--- discarded/user.cpp
import M;
int use() { return f(); }

//--- sizeof_interface/old.cppm
export module M;
int hidden(); export inline int f(){return sizeof(hidden());}

//--- sizeof_interface/new.cppm
export module M;
long hidden(); export inline int f(){return sizeof(hidden());}

//--- sizeof_interface/user.cpp
import M;
int use(){return f();}

//--- noexcept_interface/old.cppm
export module M;
int hidden() noexcept; export inline bool f(){return noexcept(hidden());}

//--- noexcept_interface/new.cppm
export module M;
int hidden(); export inline bool f(){return noexcept(hidden());}

//--- noexcept_interface/user.cpp
import M;
bool use(){return f();}

//--- evaluated_after_unevaluated/old.cppm
export module M;
inline int hidden(){return 1;} export inline int f(){(void)sizeof(hidden());return hidden();}

//--- evaluated_after_unevaluated/new.cppm
export module M;
inline int hidden(){return 2;} export inline int f(){(void)sizeof(hidden());return hidden();}

//--- evaluated_after_unevaluated/user.cpp
import M;
int use(){return f();}

//--- discarded_condition/old.cppm
export module M;
inline constexpr bool enabled=false; inline int hidden(){return 1;} export inline int f(){if constexpr(enabled) return hidden(); return 0;}

//--- discarded_condition/new.cppm
export module M;
inline constexpr bool enabled=true; inline int hidden(){return 1;} export inline int f(){if constexpr(enabled) return hidden(); return 0;}

//--- discarded_condition/user.cpp
import M;
int use(){return f();}

//--- dependent_branch/old.cppm
export module M;
inline int hidden(){return 1;} export template<bool B> int f(){if constexpr(B) return hidden(); return 0;}

//--- dependent_branch/new.cppm
export module M;
inline int hidden(){return 2;} export template<bool B> int f(){if constexpr(B) return hidden(); return 0;}

//--- dependent_branch/user.cpp
import M;
int use(){return f<true>();}

//--- sizeof_type_bound/old.cppm
export module M;
constexpr int hidden(){return 1;} export inline int f(){return sizeof(int[hidden()]);}

//--- sizeof_type_bound/new.cppm
export module M;
constexpr int hidden(){return 2;} export inline int f(){return sizeof(int[hidden()]);}

//--- sizeof_type_bound/user.cpp
import M;
int use(){return f();}

//--- using_namespace/old.cppm
export module M;
export namespace A { namespace B { int f(long);  } using namespace B; int f(int); }

//--- using_namespace/new.cppm
export module M;
export namespace A { namespace B { int f(long); int f(double); } using namespace B; int f(int); }

//--- using_namespace/user.cpp
import M;
using A::f; int use(){return f(1);}

//--- using_block/old.cppm
export module M;
export namespace A { namespace B { int f(long);  } using namespace B; int f(int); }

//--- using_block/new.cppm
export module M;
export namespace A { namespace B { int f(long); int f(double); } using namespace B; int f(int); }

//--- using_block/user.cpp
import M;
int use(){using A::f;return f(1);}

//--- using_nested/old.cppm
export module M;
export namespace A { namespace B { int f(long);  } using namespace B; int f(int); }

//--- using_nested/new.cppm
export module M;
export namespace A { namespace B { int f(long); int f(double); } using namespace B; int f(int); }

//--- using_nested/user.cpp
import M;
namespace C {using A::f; int use(){return f(1);}}

//--- qualified/old.cppm
export module M;
export namespace A { namespace B { int f(long);  } using namespace B; int f(int); }

//--- qualified/new.cppm
export module M;
export namespace A { namespace B { int f(long); int f(double); } using namespace B; int f(int); }

//--- qualified/user.cpp
import M;
int use(){return A::f(1);}

//--- using_new_candidate/old.cppm
export module M;
export namespace A {int f(long);}

//--- using_new_candidate/new.cppm
export module M;
export namespace A {int f(long);int f(int);}

//--- using_new_candidate/user.cpp
import M;
using A::f; int use(){return f(1);}

//--- using_nominated_candidate/old.cppm
export module M;
export namespace A {namespace B {int f(long);} using namespace B;}

//--- using_nominated_candidate/new.cppm
export module M;
export namespace A {namespace B {int f(long);int f(int);} using namespace B;}

//--- using_nominated_candidate/user.cpp
import M;
using A::f; int use(){return f(1);}

//--- unused_static/old.cppm
export module M;
export struct R { int x; static constexpr int unused=1; };

//--- unused_static/new.cppm
export module M;
export struct R { int x; static constexpr int unused=2; };

//--- unused_static/user.cpp
import M;
int use(){return sizeof(R);}

//--- unused_field/old.cppm
export module M;
export struct R {int x=1;};

//--- unused_field/new.cppm
export module M;
export struct R {int x=2;};

//--- unused_field/user.cpp
import M;
int use(){return sizeof(R);}

//--- explicit_field/old.cppm
export module M;
export struct R {int x=1;};

//--- explicit_field/new.cppm
export module M;
export struct R {int x=2;};

//--- explicit_field/user.cpp
import M;
int use(){return R{3}.x;}

//--- used_field/old.cppm
export module M;
export struct R {int x=1;};

//--- used_field/new.cppm
export module M;
export struct R {int x=2;};

//--- used_field/user.cpp
import M;
int use(){return R{}.x;}

//--- used_field_default/old.cppm
export module M;
export struct R {int x=1;};

//--- used_field_default/new.cppm
export module M;
export struct R {int x=2;};

//--- used_field_default/user.cpp
import M;
int use(){R r; return r.x;}

//--- used_field_defaulted/old.cppm
export module M;
export struct R {int x=1; constexpr R()=default;};

//--- used_field_defaulted/new.cppm
export module M;
export struct R {int x=2; constexpr R()=default;};

//--- used_field_defaulted/user.cpp
import M;
int use(){return R{}.x;}

//--- used_field_template/old.cppm
export module M;
export template<class T> struct R {int x=1;};

//--- used_field_template/new.cppm
export module M;
export template<class T> struct R {int x=2;};

//--- used_field_template/user.cpp
import M;
int use(){return R<int>{}.x;}

//--- unused_field_template/old.cppm
export module M;
export template<class T> struct R {int x=1;};

//--- unused_field_template/new.cppm
export module M;
export template<class T> struct R {int x=2;};

//--- unused_field_template/user.cpp
import M;
int use(){return sizeof(R<int>);}

//--- used_static/old.cppm
export module M;
export struct R {int x; static constexpr int value=1;};

//--- used_static/new.cppm
export module M;
export struct R {int x; static constexpr int value=2;};

//--- used_static/user.cpp
import M;
int use(){return R::value;}

//--- used_field_transitive/old.cppm
export module M;
constexpr int k=1; export struct R {int x=k;};

//--- used_field_transitive/new.cppm
export module M;
constexpr int k=2; export struct R {int x=k;};

//--- used_field_transitive/user.cpp
import M;
int use(){return R{}.x;}

//--- used_field_inline/old.cppm
export module M;
export struct R {int x=1;}; export inline int f(){return R{}.x;}

//--- used_field_inline/new.cppm
export module M;
export struct R {int x=2;}; export inline int f(){return R{}.x;}

//--- used_field_inline/user.cpp
import M;
int use(){return f();}

//--- initializer_noexcept/old.cppm
export module M;
int g() noexcept; export struct R {int x=g();};

//--- initializer_noexcept/new.cppm
export module M;
int g(); export struct R {int x=g();};

//--- initializer_noexcept/user.cpp
import M;
bool use(){return __is_nothrow_constructible(R);}

//--- using_qualifier_changed/old.cppm
export module M;
export namespace A {namespace B {int f(long);} using namespace B;}

//--- using_qualifier_changed/new.cppm
export module M;
export namespace A {namespace B {int f(long);} using namespace B;int f(int);}

//--- using_qualifier_changed/user.cpp
import M;
using A::f; int use(){return f(1);}

//--- discarded_static_assert/old.cppm
export module M;
constexpr int hidden(){return 1;} export inline int f(){if constexpr(false){static_assert(hidden()>0);} return 0;}

//--- discarded_static_assert/new.cppm
export module M;
constexpr int hidden(){return 2;} export inline int f(){if constexpr(false){static_assert(hidden()>0);} return 0;}

//--- discarded_static_assert/user.cpp
import M;
int use(){return f();}

//--- sizeof_nested_type_bound/old.cppm
export module M;
constexpr int hidden(){return 1;} export inline int f(){return sizeof(*(int(*)[hidden()])0);}

//--- sizeof_nested_type_bound/new.cppm
export module M;
constexpr int hidden(){return 2;} export inline int f(){return sizeof(*(int(*)[hidden()])0);}

//--- sizeof_nested_type_bound/user.cpp
import M;
int use(){return f();}

//--- unused_static_primary/old.cppm
export module M;
export template<class T> struct R {static constexpr int value=1;};

//--- unused_static_primary/new.cppm
export module M;
export template<class T> struct R {static constexpr int value=2;};

//--- unused_static_primary/user.cpp
import M;
int use(){return sizeof(R<int>);}

//--- used_static_primary/old.cppm
export module M;
export template<class T> struct R {static constexpr int value=1;};

//--- used_static_primary/new.cppm
export module M;
export template<class T> struct R {static constexpr int value=2;};

//--- used_static_primary/user.cpp
import M;
int use(){return R<int>::value;}

//--- unused_static_partial/old.cppm
export module M;
export template<class T> struct R {}; export template<class T> struct R<T*> {static constexpr int value=1;};

//--- unused_static_partial/new.cppm
export module M;
export template<class T> struct R {}; export template<class T> struct R<T*> {static constexpr int value=2;};

//--- unused_static_partial/user.cpp
import M;
int use(){return sizeof(R<int*>);}

//--- used_static_partial/old.cppm
export module M;
export template<class T> struct R {}; export template<class T> struct R<T*> {static constexpr int value=1;};

//--- used_static_partial/new.cppm
export module M;
export template<class T> struct R {}; export template<class T> struct R<T*> {static constexpr int value=2;};

//--- used_static_partial/user.cpp
import M;
int use(){return R<int*>::value;}

//--- unused_static_explicit/old.cppm
export module M;
export template<class T> struct R {}; export template<> struct R<int> {static constexpr int value=1;};

//--- unused_static_explicit/new.cppm
export module M;
export template<class T> struct R {}; export template<> struct R<int> {static constexpr int value=2;};

//--- unused_static_explicit/user.cpp
import M;
int use(){return sizeof(R<int>);}

//--- used_static_explicit/old.cppm
export module M;
export template<class T> struct R {}; export template<> struct R<int> {static constexpr int value=1;};

//--- used_static_explicit/new.cppm
export module M;
export template<class T> struct R {}; export template<> struct R<int> {static constexpr int value=2;};

//--- used_static_explicit/user.cpp
import M;
int use(){return R<int>::value;}

//--- prefix.h
struct Plain { int x = 1; };

//--- pch-user.cpp
int use() { return Plain{}.x; }
