// Regressions from the module rebuild-query review. Compare actual compilation
// with both query modes, including unchanged BMIs and unrelated changes.
// REQUIRES: x86-registered-target
// RUN: rm -rf %t
// RUN: split-file %s %t
// RUN: %python %S/Inputs/module-rebuild-query-cases.py %clang %t c++23

//--- expect.json
{
  "default_member_init_chain": {
    "old_ir": "ret i32 1",
    "new_ir": "ret i32 2",
    "rebuild": true
  },
  "defaulted_ctor_chain": {
    "old_ir": "ret i32 1",
    "new_ir": "ret i32 2",
    "rebuild": true
  },
  "inline_default_member_init": {
    "old_ir": "ret i32 1",
    "new_ir": "ret i32 2",
    "rebuild": true
  },
  "qualified_unrelated_overload": {
    "old_ir": "call .*chooseEi",
    "new_ir": "call .*chooseEi",
    "rebuild": false
  },
  "unused_default_argument": {
    "old_ir": "call .*i32 noundef 0",
    "new_ir": "call .*i32 noundef 0",
    "rebuild": false
  },
  "new_unexported_overload": {
    "old_ir": "call .*choosel",
    "new_ir": "call .*choosel",
    "rebuild": false
  },
  "nested_record_absence": {
    "old_ir": "ret i1 false",
    "new_ir": "ret i1 true",
    "rebuild": true
  },
  "nested_enum_absence": {
    "old_ir": "ret i1 false",
    "new_ir": "ret i1 true",
    "rebuild": true
  },
  "overload_moved_namespace": {
    "old_ir": "call .*chooseEl",
    "new_ir": "call .*chooseEi",
    "rebuild": true,
    "decl_kind": [
      "overload_set",
      "overload_name"
    ]
  },
  "overload_newly_exported": {
    "old_ir": "call .*choosel",
    "new_ir": "call .*choosei",
    "rebuild": true,
    "decl_kind": [
      "overload_set",
      "overload_name"
    ]
  },
  "class_template_dmi_exported_constant": {
    "old_ir": "ret i32 1",
    "new_ir": "ret i32 2",
    "rebuild": true
  },
  "constexpr_variable_function_cycle": {
    "old_ir": "ret i32 1",
    "new_ir": "ret i32 1",
    "rebuild": false
  },
  "unused_default_literal": {
    "old_ir": "call .*i32 noundef 0",
    "new_ir": "call .*i32 noundef 0",
    "rebuild": false
  },
  "used_default_literal": {
    "old_ir": "call .*i32 noundef 1",
    "new_ir": "call .*i32 noundef 2",
    "decl_kind": "default_argument"
  },
  "used_inline_default_literal": {
    "old_ir": "call .*i32 noundef 1",
    "new_ir": "call .*i32 noundef 2"
  },
  "qualified_unchanged_template": {
    "old_ir": "ret i32 1",
    "new_ir": "ret i32 1",
    "rebuild": false
  },
  "variable_cycle_changed": {
    "old_ir": "ret i32 1",
    "new_ir": "ret i32 2"
  },
  "private_dependent_overload": {
    "old_ir": "call .*choosel",
    "new_ir": "call .*choosei"
  },
  "unused_private_overload_body": {
    "old_ir": "call .*choosel",
    "new_ir": "call .*choosel",
    "rebuild": false
  },
  "inline_namespace_overload": {
    "old_ir": "call .*chooseEl",
    "new_ir": "call .*chooseEi",
    "decl_kind": [
      "overload_set",
      "overload_name"
    ]
  },
  "namespace_using_directive_overload": {
    "old_ir": "call .*chooseEl",
    "new_ir": "call .*chooseEi",
    "decl_kind": [
      "overload_set",
      "overload_name"
    ]
  },
  "used_template_default_literal": {
    "old_ir": "call .*i32 noundef 0, i32 noundef 1",
    "new_ir": "call .*i32 noundef 0, i32 noundef 2",
    "decl_kind": "default_argument"
  },
  "cached_template_default_literal": {
    "old_ir": "call .*i32 noundef 0, i32 noundef 1",
    "new_ir": "call .*i32 noundef 0, i32 noundef 2",
    "decl_kind": "default_argument"
  },
  "unused_template_default_literal": {
    "old_ir": "call .*i32 noundef 0, i32 noundef 0",
    "new_ir": "call .*i32 noundef 0, i32 noundef 0",
    "rebuild": false
  },
  "new_constexpr_function_specialization": {
    "old_ir": "ret i32 1",
    "new_ir": "ret i32 2",
    "decl_kind": [
      "overload_set",
      "overload_name"
    ]
  },
  "new_inline_function_specialization": {
    "old_ir": "ret i32 1",
    "new_ir": "ret i32 2",
    "decl_kind": [
      "overload_set",
      "overload_name"
    ]
  },
  "unused_function_specialization_body": {
    "old_ir": "ret i32 1",
    "new_ir": "ret i32 1",
    "rebuild": false
  },
  "private_function_specialization": {
    "old_ir": "ret i32 1",
    "new_ir": "ret i32 2"
  },
  "non_type_function_specialization": {
    "old_ir": "ret i32 1",
    "new_ir": "ret i32 2",
    "decl_kind": [
      "overload_set",
      "overload_name"
    ]
  },
  "function_specialization_order": {
    "old_ir": "ret i32 1",
    "new_ir": "ret i32 1",
    "rebuild": false
  }
}

//--- default_member_init_chain/old.cppm
export module M;
export constexpr int k=1; export struct R { int x=k; }; export constexpr int value=R{}.x;

//--- default_member_init_chain/new.cppm
export module M;
export constexpr int k=2; export struct R { int x=k; }; export constexpr int value=R{}.x;

//--- default_member_init_chain/user.cpp
import M;
int run(){return value;}

//--- defaulted_ctor_chain/old.cppm
export module M;
export constexpr int k=1; export struct R { int x=k; constexpr R()=default; }; export constexpr int value=R{}.x;

//--- defaulted_ctor_chain/new.cppm
export module M;
export constexpr int k=2; export struct R { int x=k; constexpr R()=default; }; export constexpr int value=R{}.x;

//--- defaulted_ctor_chain/user.cpp
import M;
int run(){return value;}

//--- inline_default_member_init/old.cppm
export module M;
export constexpr int k=1; export struct R { int x=k; }; export inline int read(){return R{}.x;}

//--- inline_default_member_init/new.cppm
export module M;
export constexpr int k=2; export struct R { int x=k; }; export inline int read(){return R{}.x;}

//--- inline_default_member_init/user.cpp
import M;
int run(){return read();}

//--- qualified_unrelated_overload/old.cppm
export module M;
export namespace A{int choose(int);} export namespace B{int choose(long);}

//--- qualified_unrelated_overload/new.cppm
export module M;
export namespace A{int choose(int);} export namespace B{int choose(long);int choose(int);}

//--- qualified_unrelated_overload/user.cpp
import M;
int run(){return A::choose(1);}

//--- unused_default_argument/old.cppm
export module M;
export constexpr int k=1; export int f(int = k);

//--- unused_default_argument/new.cppm
export module M;
export constexpr int k=2; export int f(int = k);

//--- unused_default_argument/user.cpp
import M;
int run(){return f(0);}

//--- new_unexported_overload/old.cppm
export module M;
export int choose(long);

//--- new_unexported_overload/new.cppm
export module M;
export int choose(long); int choose(int);

//--- new_unexported_overload/user.cpp
import M;
int run(){return choose(1);}

//--- nested_record_absence/old.cppm
export module M;
export struct R {};

//--- nested_record_absence/new.cppm
export module M;
export struct R { struct Nested {}; };

//--- nested_record_absence/user.cpp
import M;
template<class T> constexpr bool has(){return requires{typename T::Nested;};} bool run(){return has<R>();}

//--- nested_enum_absence/old.cppm
export module M;
export struct R {};

//--- nested_enum_absence/new.cppm
export module M;
export struct R { enum E{v}; };

//--- nested_enum_absence/user.cpp
import M;
template<class T> constexpr bool has(){return requires{typename T::E;};} bool run(){return has<R>();}

//--- overload_moved_namespace/old.cppm
export module M;
export namespace A{int choose(long);} export namespace B{int choose(int);}

//--- overload_moved_namespace/new.cppm
export module M;
export namespace A{int choose(long);int choose(int);} export namespace B{}

//--- overload_moved_namespace/user.cpp
import M;
int run(){return A::choose(1);}

//--- overload_newly_exported/old.cppm
export module M;
export int choose(long); int choose(int);

//--- overload_newly_exported/new.cppm
export module M;
export int choose(long); export int choose(int);

//--- overload_newly_exported/user.cpp
import M;
int run(){return choose(1);}

//--- class_template_dmi_exported_constant/old.cppm
export module M;
export constexpr int k=1; export template<class T> struct R{int x=k;}; export constexpr int value=R<int>{}.x;

//--- class_template_dmi_exported_constant/new.cppm
export module M;
export constexpr int k=2; export template<class T> struct R{int x=k;}; export constexpr int value=R<int>{}.x;

//--- class_template_dmi_exported_constant/user.cpp
import M;
int run(){return value;}

//--- constexpr_variable_function_cycle/old.cppm
export module M;
export extern const int k; export constexpr int f(bool use){return use?k:1;} export constexpr int k=f(false);

//--- constexpr_variable_function_cycle/new.cppm
export module M;
export extern const int k; export constexpr int f(bool use){return use?k:1;} export constexpr int k=f(false); export int unrelated();

//--- constexpr_variable_function_cycle/user.cpp
import M;
int run(){return k;}

//--- unused_default_literal/old.cppm
export module M;
export int f(int=1);

//--- unused_default_literal/new.cppm
export module M;
export int f(int=2);

//--- unused_default_literal/user.cpp
import M;
int run(){return f(0);}

//--- used_default_literal/old.cppm
export module M;
export int f(int=1);

//--- used_default_literal/new.cppm
export module M;
export int f(int=2);

//--- used_default_literal/user.cpp
import M;
int run(){return f();}

//--- used_inline_default_literal/old.cppm
export module M;
export int f(int=1); export inline int read(){return f();}

//--- used_inline_default_literal/new.cppm
export module M;
export int f(int=2); export inline int read(){return f();}

//--- used_inline_default_literal/user.cpp
import M;
int run(){return read();}

//--- qualified_unchanged_template/old.cppm
export module M;
export namespace A { template<class T> int choose(T){return 1;} } export namespace B { int choose(long); }

//--- qualified_unchanged_template/new.cppm
export module M;
export namespace A { template<class T> int choose(T){return 1;} } export namespace B { int choose(long); int choose(int); }

//--- qualified_unchanged_template/user.cpp
import M;
int run(){return A::choose(1);}

//--- variable_cycle_changed/old.cppm
export module M;
export extern const int k; export constexpr int f(bool use){return use?k:1;} export constexpr int k=f(false);

//--- variable_cycle_changed/new.cppm
export module M;
export extern const int k; export constexpr int f(bool use){return use?k:2;} export constexpr int k=f(false);

//--- variable_cycle_changed/user.cpp
import M;
int run(){return k;}

//--- private_dependent_overload/old.cppm
export module M;
int choose(long); export template<class T> int read(T x){return choose(x);}

//--- private_dependent_overload/new.cppm
export module M;
int choose(long); int choose(int); export template<class T> int read(T x){return choose(x);}

//--- private_dependent_overload/user.cpp
import M;
int run(){return read(1);}

//--- unused_private_overload_body/old.cppm
export module M;
int choose(long); inline int choose(int){return 1;} export template<class T> int read(T x){return choose(x);}

//--- unused_private_overload_body/new.cppm
export module M;
int choose(long); inline int choose(int){return 2;} export template<class T> int read(T x){return choose(x);}

//--- unused_private_overload_body/user.cpp
import M;
int run(){return read(1L);}

//--- inline_namespace_overload/old.cppm
export module M;
export namespace A { int choose(long); inline namespace B {} }

//--- inline_namespace_overload/new.cppm
export module M;
export namespace A { int choose(long); inline namespace B { int choose(int); } }

//--- inline_namespace_overload/user.cpp
import M;
int run(){return A::choose(1);}

//--- namespace_using_directive_overload/old.cppm
export module M;
export namespace B { int choose(long); } export namespace A { using namespace B; }

//--- namespace_using_directive_overload/new.cppm
export module M;
export namespace B { int choose(long); int choose(int); } export namespace A { using namespace B; }

//--- namespace_using_directive_overload/user.cpp
import M;
int run(){return A::choose(1);}

//--- used_template_default_literal/old.cppm
export module M;
export template<class T> int f(T, int n=1){return n;}

//--- used_template_default_literal/new.cppm
export module M;
export template<class T> int f(T, int n=2){return n;}

//--- used_template_default_literal/user.cpp
import M;
int run(){return f(0);}

//--- cached_template_default_literal/old.cppm
export module M;
export template<class T> int f(T, int n=1){return n;}
int cached(){return f(0, 0);}

//--- cached_template_default_literal/new.cppm
export module M;
export template<class T> int f(T, int n=2){return n;}
int cached(){return f(0, 0);}

//--- cached_template_default_literal/user.cpp
import M;
int run(){return f(0);}

//--- unused_template_default_literal/old.cppm
export module M;
export template<class T> int f(T, int n=1){return n;}

//--- unused_template_default_literal/new.cppm
export module M;
export template<class T> int f(T, int n=2){return n;}

//--- unused_template_default_literal/user.cpp
import M;
int run(){return f(0, 0);}

//--- new_constexpr_function_specialization/old.cppm
export module M;
export template<class T> constexpr int f(T){return 1;}

//--- new_constexpr_function_specialization/new.cppm
export module M;
export template<class T> constexpr int f(T){return 1;}
template<> constexpr int f<int>(int){return 2;}

//--- new_constexpr_function_specialization/user.cpp
import M;
int run(){constexpr int k=f(0);return k;}

//--- new_inline_function_specialization/old.cppm
export module M;
export template<class T> int f(T){return 1;}

//--- new_inline_function_specialization/new.cppm
export module M;
export template<class T> int f(T){return 1;}
template<> inline int f<int>(int){return 2;}

//--- new_inline_function_specialization/user.cpp
import M;
int run(){return f(0);}

//--- unused_function_specialization_body/old.cppm
export module M;
export template<class T> int f(T){return 1;}
template<> inline int f<int>(int){return 2;}

//--- unused_function_specialization_body/new.cppm
export module M;
export template<class T> int f(T){return 1;}
template<> inline int f<int>(int){return 3;}

//--- unused_function_specialization_body/user.cpp
import M;
int run(){return f(0L);}

//--- private_function_specialization/old.cppm
export module M;
template<class T> constexpr int f(T){return 1;}
export template<class T> constexpr int read(T x){return f(x);}

//--- private_function_specialization/new.cppm
export module M;
template<class T> constexpr int f(T){return 1;}
template<> constexpr int f<int>(int){return 2;}
export template<class T> constexpr int read(T x){return f(x);}

//--- private_function_specialization/user.cpp
import M;
int run(){constexpr int k=read(0);return k;}

//--- non_type_function_specialization/old.cppm
export module M;
export template<int N> constexpr int f(){return 1;}
template<> constexpr int f<0>(){return 2;}

//--- non_type_function_specialization/new.cppm
export module M;
export template<int N> constexpr int f(){return 1;}
template<> constexpr int f<1>(){return 2;}

//--- non_type_function_specialization/user.cpp
import M;
int run(){constexpr int k=f<1>();return k;}

//--- function_specialization_order/old.cppm
export module M;
export template<class T> constexpr int f(T){return 1;}
template<> constexpr int f<int>(int){return 2;}
template<> constexpr int f<char>(char){return 3;}

//--- function_specialization_order/new.cppm
export module M;
export template<class T> constexpr int f(T){return 1;}
template<> constexpr int f<char>(char){return 3;}
template<> constexpr int f<int>(int){return 2;}

//--- function_specialization_order/user.cpp
import M;
int run(){constexpr int k=f(0L);return k;}
