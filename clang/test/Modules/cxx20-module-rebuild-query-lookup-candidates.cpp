// Check lookup candidates against compilation and rebuild queries.
// REQUIRES: x86-registered-target
// RUN: rm -rf %t
// RUN: split-file %s %t
// RUN: %python %S/Inputs/module-rebuild-query-cases.py %clang %t

//--- expect.json
{
  "instantiated_adl": {"old_ir": "ret i32 1", "new_ir": "ret i32 2"},
  "unrelated_namespace": {"rebuild": false},
  "local_using_directive": {"rebuild": true},
  "local_using_declaration": {"rebuild": true},
  "hidden_friend": {"rebuild": true},
  "unrelated_adl_namespace": {"rebuild": false},
  "using_directive_moved_candidate": {
    "old_ir": "ret i32 1",
    "new_ir": "ret i32 2",
    "decl_kind": "overload_name"
  },
  "cross_namespace_module": {
    "old_ir": "call .*chooseEl",
    "new_ir": "call .*chooseEi",
    "decl_kind": "overload_name"
  },
  "qualified_local_callee": {
    "old_ir": "call .*chooseEl",
    "new_ir": "call .*chooseEi",
    "decl_kind": "overload_name"
  },
  "adl_other_context": {
    "old_ir": "ret i32 1",
    "new_ir": "ret i32 2",
    "decl_kind": "overload_name"
  },
  "using_directive_new_direct_candidate": {
    "old_ir": "ret i32 1",
    "new_ir": "ret i32 2",
    "decl_kind": "overload_name"
  },
  "added_overload": {
    "old_ir": "call .*?choosel",
    "new_ir": "call .*?choosei",
    "decl_kind": ["overload_set", "overload_name"]
  },
  "added_partial_specialization": {
    "old_ir": "ret i32 1",
    "new_ir": "ret i32 2"
  },
  "cross_module_overload": {
    "old_ir": "call .*choosel",
    "new_ir": "call .*choosei",
    "decl_kind": ["overload_set", "overload_name"]
  },
  "unused_overload_body": {
    "old_ir": "call .*choosei",
    "new_ir": "call .*choosei",
    "rebuild": false
  },
  "overload_order": {
    "old_ir": "call .*choosei",
    "new_ir": "call .*choosei",
    "rebuild": false
  },
  "added_explicit_specialization": {
    "old_ir": "ret i32 1",
    "new_ir": "ret i32 2"
  },
  "changed_partial_specialization": {
    "old_ir": "ret i32 2",
    "new_ir": "ret i32 3"
  },
  "local_callee_new_imported_overload": {
    "old_ir": "call .*choosel",
    "new_ir": "call .*choosei",
    "decl_kind": "overload_name"
  }
}

//--- added_overload/old.cppm
export module M;
export int choose(long);

//--- added_overload/new.cppm
export module M;
export int choose(long); export int choose(int);

//--- added_overload/user.cpp
import M;
int run() { return choose(1); }

//--- added_partial_specialization/old.cppm
export module M;
export template<class T> struct Trait { static constexpr int value = 1; };

//--- added_partial_specialization/new.cppm
export module M;
export template<class T> struct Trait { static constexpr int value = 1; }; export template<class T> struct Trait<T *> { static constexpr int value = 2; };

//--- added_partial_specialization/user.cpp
import M;
int run() { return Trait<int *>::value; }

//--- cross_module_overload/old.cppm
export module M;
export int choose(long);

//--- cross_module_overload/new.cppm
export module M;
export int choose(long);

//--- cross_module_overload/old-N.cppm
export module N;

//--- cross_module_overload/new-N.cppm
export module N;
export int choose(int);

//--- cross_module_overload/user.cpp
import M;
import N;
int run() { return choose(1); }

//--- unused_overload_body/old.cppm
export module M;
export int choose(int); export inline int choose(long) { return 1; }

//--- unused_overload_body/new.cppm
export module M;
export int choose(int); export inline int choose(long) { return 2; }

//--- unused_overload_body/user.cpp
import M;
int run() { return choose(1); }

//--- overload_order/old.cppm
export module M;
export int choose(int); export int choose(long);

//--- overload_order/new.cppm
export module M;
export int choose(long); export int choose(int);

//--- overload_order/user.cpp
import M;
int run() { return choose(1); }

//--- added_explicit_specialization/old.cppm
export module M;
export template<class T> struct Trait { static constexpr int value = 1; };

//--- added_explicit_specialization/new.cppm
export module M;
export template<class T> struct Trait { static constexpr int value = 1; }; export template<> struct Trait<int> { static constexpr int value = 2; };

//--- added_explicit_specialization/user.cpp
import M;
int run() { return Trait<int>::value; }

//--- changed_partial_specialization/old.cppm
export module M;
export template<class T> struct Trait { static constexpr int value = 1; }; export template<class T> struct Trait<T *> { static constexpr int value = 2; };

//--- changed_partial_specialization/new.cppm
export module M;
export template<class T> struct Trait { static constexpr int value = 1; }; export template<class T> struct Trait<T *> { static constexpr int value = 3; };

//--- changed_partial_specialization/user.cpp
import M;
int run() { return Trait<int *>::value; }

//--- local_callee_new_imported_overload/old.cppm
export module M;

//--- local_callee_new_imported_overload/new.cppm
export module M;
export int choose(int);

//--- local_callee_new_imported_overload/user.cpp
import M;
int choose(long) { return 1; }
int run() { return choose(1); }

//--- adl_other_context/old.cppm
export module M;
export namespace B { struct X {}; }
export namespace A { template<class T> constexpr int choose(T) { return 1; } }

//--- adl_other_context/new.cppm
export module M;
export namespace B { struct X {}; constexpr int choose(X) { return 2; } }
export namespace A { template<class T> constexpr int choose(T) { return 1; } }

//--- adl_other_context/user.cpp
import M;
using A::choose;
int run() { constexpr int result = choose(B::X{}); return result; }

//--- using_directive_new_direct_candidate/old.cppm
export module M;
export namespace B { constexpr int choose(long) { return 1; } }
export namespace A { using namespace B; }

//--- using_directive_new_direct_candidate/new.cppm
export module M;
export namespace B { constexpr int choose(long) { return 1; } }
export namespace A { using namespace B; constexpr int choose(int) { return 2; } }

//--- using_directive_new_direct_candidate/user.cpp
import M;
int run() { constexpr int result = A::choose(1); return result; }

//--- cross_namespace_module/old.cppm
export module M;
export namespace A { int choose(long); }

//--- cross_namespace_module/new.cppm
export module M;
export namespace A { int choose(long); }

//--- cross_namespace_module/old-N.cppm
export module N;
export namespace A { int unrelated(); }

//--- cross_namespace_module/new-N.cppm
export module N;
export namespace A { int unrelated(); int choose(int); }

//--- cross_namespace_module/user.cpp
import M;
import N;
using A::choose;
int run() { return choose(1); }

//--- qualified_local_callee/old.cppm
export module M;

//--- qualified_local_callee/new.cppm
export module M;
export namespace A { int choose(int); }

//--- qualified_local_callee/user.cpp
import M;
namespace A { int choose(long) { return 1; } }
int run() { return A::choose(1); }

//--- using_directive_moved_candidate/old.cppm
export module M;
export namespace B { constexpr int choose(long) { return 1; } }
export namespace C { constexpr int choose(int) { return 2; } }
export namespace A { using namespace B; }

//--- using_directive_moved_candidate/new.cppm
export module M;
export namespace B { constexpr int choose(long) { return 1; } }
export namespace A { using namespace B; constexpr int choose(int) { return 2; } }

//--- using_directive_moved_candidate/user.cpp
import M;
int run() { constexpr int result = A::choose(1); return result; }

//--- unrelated_namespace/old.cppm
export module M;
export namespace A { inline int f(int) { return 1; } }
//--- unrelated_namespace/new.cppm
export module M;
export namespace A { inline int f(int) { return 1; } }
export namespace B { inline int f(double) { return 2; } }
//--- unrelated_namespace/user.cpp
import M;
using A::f;
int use() { return f(1); }

//--- local_using_directive/old.cppm
export module M;
export namespace B { int f(long); }
//--- local_using_directive/new.cppm
export module M;
export namespace B { int f(long); int f(int); }
//--- local_using_directive/user.cpp
import M;
namespace A { using namespace B; }
int use() { return A::f(1); }

//--- local_using_declaration/old.cppm
export module M;
export namespace B { int f(long); }
//--- local_using_declaration/new.cppm
export module M;
export namespace B { int f(long); int f(int); }
//--- local_using_declaration/user.cpp
import M;
namespace A { using B::f; }
int use() { return A::f(1); }

//--- hidden_friend/old.cppm
export module M;
export namespace B { struct X {}; }
export template<class T> int f(T) { return 1; }
//--- hidden_friend/new.cppm
export module M;
export namespace B { struct X { friend int f(X) { return 2; } }; }
export template<class T> int f(T) { return 1; }
//--- hidden_friend/user.cpp
import M;
int use() { return f(B::X{}); }

//--- unrelated_adl_namespace/old.cppm
export module M;
export namespace B { struct X {}; }
export template<class T> int f(T) { return 1; }
//--- unrelated_adl_namespace/new.cppm
export module M;
export namespace B { struct X {}; }
export namespace C { int f(B::X); }
export template<class T> int f(T) { return 1; }
//--- unrelated_adl_namespace/user.cpp
import M;
int use() { return f(B::X{}); }

//--- instantiated_adl/old.cppm
export module M;
export namespace A { template<class T> constexpr int choose(T) { return 1; } }
//--- instantiated_adl/new.cppm
export module M;
export namespace A { template<class T> constexpr int choose(T) { return 1; } }
//--- instantiated_adl/old-N.cppm
export module N;
export namespace B { struct X {}; }
//--- instantiated_adl/new-N.cppm
export module N;
export namespace B { struct X {}; constexpr int choose(X) { return 2; } }
//--- instantiated_adl/user.cpp
import M;
import N;
template<class T> constexpr int wrapper(T x) {
  using A::choose;
  return choose(x);
}
int use() { constexpr int value = wrapper(B::X{}); return value; }
