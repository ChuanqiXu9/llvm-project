// REQUIRES: x86-registered-target
// RUN: split-file %s %t
// RUN: %python %S/Inputs/module-rebuild-query-cases.py %clang %t

//--- expect.json
{
  "derived_to_base_upcast": {"old_ir": "getelementptr.*i64 4", "new_ir": "getelementptr.*i64 8"},
  "member_pointer_conversion": {"old_ir": "add nsw i64.*, 4", "new_ir": "add nsw i64.*, 8"},
  "rtti_pointer_typeid": {"old_ir": "_ZTI.*1D", "new_ir": "_ZTI.*1D"},
  "sizeof_array": {"old_ir": "ret i64 16", "new_ir": "ret i64 32"},
  "type_trait_pointer_convertible": {"old_ir": "ret i1 true", "new_ir": "ret i1 false"},
  "unevaluated_array_bound_type_category": {"old_ir": "ret i64 1", "new_ir": "ret i64 2"},
  "rewritten_not_equal": {"old_ir": "ret i1 false", "new_ir": "ret i1 true"},
  "ctad_deduction_guide_added": {"old_ir": "ret i64 4", "new_ir": "ret i64 8"},
  "adl_added_base_class": {"old_ir": "ret i32 1", "new_ir": "ret i32 2"},
  "indirect_field_anon_union": {"old_ir": "ret i64 4", "new_ir": "ret i64 8"},
  "class_property_template_conv_op": {"old_ir": "ret i1 false", "new_ir": "ret i1 true"},
  "class_property_inheriting_ctor": {"old_ir": "ret i1 false", "new_ir": "ret i1 true"},
  "class_property_is_empty": {"old_ir": "ret i1 true", "new_ir": "ret i1 false"},
  "local_static_assert_in_template": {"new_error": "static assertion failed"},
  "local_using_in_template": {"old_ir": "ret i64 4", "new_ir": "ret i64 8"},
  "lambda_body_in_template": {"old_ir": "add nsw i32.*, 1", "new_ir": "add nsw i32.*, 2"},
  "if_constexpr_vs_if": {"new_error": "member reference base type 'int' is not a structure or union"},
  "no_unique_address_in_template": {"old_ir": "ret i64 4", "new_ir": "ret i64 8"},
  "bitfield_constexpr_width": {"old_ir": "ret i64 8", "new_ir": "ret i64 4"},
  "var_template_non_constexpr_init": {"old_ir": "global i32 1", "new_ir": "global i32 2"},
  "enum_constexpr_base": {"old_ir": "ret i32 1", "new_ir": "ret i32 5"},
  "concept_sizeof_helper": {"old_ir": "ret i1 true", "new_ir": "ret i1 false"},
  "default_template_arg_redecl": {"old_ir": "ret i64 4", "new_ir": "ret i64 8"},
  "abi_tag_attr": {"old_ir": "1fB2v1v", "new_ir": "1fB2v2v"},
  "var_alignas_attr": {"old_ir": "ret i64 8", "new_ir": "ret i64 64"},
  "extern_c_helper": {"old_ir": "call.*@c_helper\\(\\)", "new_ir": "call.*8c_helperv"},
  "dependent_explicit_expr": {"old_ir": "ret i1 false", "new_ir": "ret i1 true"},
  "non_const_global_var_init_unchanged": {"rebuild": false, "same_ir": true},
  "cpp20_class_nttp_determinism": {"rebuild": false, "same_ir": true},
  "class_abi_unrelated_friend": {"rebuild": false, "same_ir": true},
  "type_trait_is_final_alignas_unchanged": {"rebuild": false, "same_ir": true},
  "unevaluated_member_call_field_layout_unchanged": {"rebuild": false, "same_ir": true}
}

//--- derived_to_base_upcast/old.cppm
export module M;
export struct A { int a; };
export struct B { int b; };
export struct D : A, B {};

//--- derived_to_base_upcast/new.cppm
export module M;
export struct A { int a; int pad; };
export struct B { int b; };
export struct D : A, B {};

//--- derived_to_base_upcast/user.cpp
import M;
B *upcast(D *p) { return p; }

//--- member_pointer_conversion/old.cppm
export module M;
export struct A { int a; };
export struct B { int b; };
export struct D : A, B {};

//--- member_pointer_conversion/new.cppm
export module M;
export struct A { int a; int pad; };
export struct B { int b; };
export struct D : A, B {};

//--- member_pointer_conversion/user.cpp
import M;
int D::*convert(int B::*mp) { return mp; }

//--- rtti_pointer_typeid/old.cppm
export module M;
export struct B1 { int a; };
export struct D : B1 {};

//--- rtti_pointer_typeid/new.cppm
export module M;
export struct B1 { int a; };
export struct B2 { int b; };
export struct D : B1, B2 {};

//--- rtti_pointer_typeid/user.cpp
import M;
namespace std { class type_info { public: virtual ~type_info(); }; }
const std::type_info &get_ti() { return typeid(D *); }

//--- sizeof_array/old.cppm
export module M;
export struct S { int x; };

//--- sizeof_array/new.cppm
export module M;
export struct S { int x; int y; };

//--- sizeof_array/user.cpp
import M;
unsigned long use() { return sizeof(S[4]); }

//--- type_trait_pointer_convertible/old.cppm
export module M;
export struct B {};
export struct D : B {};

//--- type_trait_pointer_convertible/new.cppm
export module M;
export struct B {};
export struct D {};

//--- type_trait_pointer_convertible/user.cpp
import M;
bool use() { return __is_convertible_to(D *, B *); }

//--- unevaluated_array_bound_type_category/old.cppm
export module M;
export struct T { int x; };

//--- unevaluated_array_bound_type_category/new.cppm
export module M;
export union T { int x; };

//--- unevaluated_array_bound_type_category/user.cpp
import M;
unsigned long use() { return sizeof(char[__is_union(T) ? 2 : 1]); }

//--- rewritten_not_equal/old.cppm
export module M;
export struct S { int v; };
export constexpr bool operator==(S a, S b) { return a.v == b.v; }

//--- rewritten_not_equal/new.cppm
export module M;
export struct S { int v; };
export constexpr bool operator==(S a, S b) { return a.v == b.v; }
export constexpr bool operator!=(S, S) { return true; }

//--- rewritten_not_equal/user.cpp
import M;
bool use() { constexpr S a{1}, b{1}; constexpr bool r = (a != b); return r; }

//--- ctad_deduction_guide_added/old.cppm
export module M;
export template <class T> struct Box {
  T val;
  Box(T v) : val(v) {}
};

//--- ctad_deduction_guide_added/new.cppm
export module M;
export template <class T> struct Box {
  T val;
  Box(T v) : val(v) {}
};
export Box(int) -> Box<long long>;

//--- ctad_deduction_guide_added/user.cpp
import M;
unsigned long use() {
  Box b(1);
  return sizeof(b);
}

//--- adl_added_base_class/old.cppm
export module M;
export namespace N2 {
  struct B {};
  constexpr int f(const B &) { return 2; }
}
export namespace N1 {
  struct A {};
  constexpr int f(...) { return 1; }
}

//--- adl_added_base_class/new.cppm
export module M;
export namespace N2 {
  struct B {};
  constexpr int f(const B &) { return 2; }
}
export namespace N1 {
  struct A : N2::B {};
  constexpr int f(...) { return 1; }
}

//--- adl_added_base_class/user.cpp
import M;
int use() {
  constexpr N1::A a{};
  constexpr int r = f(a);
  return r;
}

//--- indirect_field_anon_union/old.cppm
export module M;
export struct S {
  union {
    int x;
    float y;
  };
};

//--- indirect_field_anon_union/new.cppm
export module M;
export struct S {
  union {
    long long x;
    double y;
  };
};

//--- indirect_field_anon_union/user.cpp
import M;
unsigned long use(S *p) { return sizeof(p->x); }

//--- class_property_template_conv_op/old.cppm
export module M;
export struct S {};

//--- class_property_template_conv_op/new.cppm
export module M;
export struct S {
  template <class T> operator T();
};

//--- class_property_template_conv_op/user.cpp
import M;
bool use() { return __is_convertible_to(S, int); }

//--- class_property_inheriting_ctor/old.cppm
export module M;
export struct B { B(int); };
export struct D : B { D(); };

//--- class_property_inheriting_ctor/new.cppm
export module M;
export struct B { B(int); };
export struct D : B { D(); using B::B; };

//--- class_property_inheriting_ctor/user.cpp
import M;
bool use() { return __is_constructible(D, int); }

//--- class_property_is_empty/old.cppm
export module M;
export struct S {};

//--- class_property_is_empty/new.cppm
export module M;
export struct S { int x; };

//--- class_property_is_empty/user.cpp
import M;
bool use() { return __is_empty(S); }

//--- local_static_assert_in_template/old.cppm
export module M;
export template <class T> int f() {
  static_assert(sizeof(T) == 4);
  return 1;
}

//--- local_static_assert_in_template/new.cppm
export module M;
export template <class T> int f() {
  static_assert(sizeof(T) == 8);
  return 1;
}

//--- local_static_assert_in_template/user.cpp
import M;
int use() { return f<int>(); }

//--- local_using_in_template/old.cppm
export module M;
export template <class T> unsigned long f() {
  using U = int;
  return sizeof(U);
}

//--- local_using_in_template/new.cppm
export module M;
export template <class T> unsigned long f() {
  using U = long long;
  return sizeof(U);
}

//--- local_using_in_template/user.cpp
import M;
unsigned long use() { return f<int>(); }

//--- lambda_body_in_template/old.cppm
export module M;
export template <class T> int f(T x) {
  auto fn = [](int a) { return a + 1; };
  return fn(x);
}

//--- lambda_body_in_template/new.cppm
export module M;
export template <class T> int f(T x) {
  auto fn = [](int a) { return a + 2; };
  return fn(x);
}

//--- lambda_body_in_template/user.cpp
import M;
int use(int x) { return f(x); }

//--- if_constexpr_vs_if/old.cppm
export module M;
export template <class T> int f(T x) {
  if constexpr (sizeof(T) == 4)
    return x;
  else
    return x.missing();
}

//--- if_constexpr_vs_if/new.cppm
export module M;
export template <class T> int f(T x) {
  if (sizeof(T) == 4)
    return x;
  else
    return x.missing();
}

//--- if_constexpr_vs_if/user.cpp
import M;
int use() { return f(1); }

//--- no_unique_address_in_template/old.cppm
export module M;
export struct Empty {};
export template <class T> struct Box {
  [[no_unique_address]] T e;
  int x;
};

//--- no_unique_address_in_template/new.cppm
export module M;
export struct Empty {};
export template <class T> struct Box {
  T e;
  int x;
};

//--- no_unique_address_in_template/user.cpp
import M;
unsigned long use() { return sizeof(Box<Empty>); }

//--- bitfield_constexpr_width/old.cppm
export module M;
constexpr int W = 3;
export struct S {
  int a : W;
  int b : 30;
};

//--- bitfield_constexpr_width/new.cppm
export module M;
constexpr int W = 1;
export struct S {
  int a : W;
  int b : 30;
};

//--- bitfield_constexpr_width/user.cpp
import M;
unsigned long use() { return sizeof(S); }

//--- var_template_non_constexpr_init/old.cppm
export module M;
export template <class T> inline int V = 1;

//--- var_template_non_constexpr_init/new.cppm
export module M;
export template <class T> inline int V = 2;

//--- var_template_non_constexpr_init/user.cpp
import M;
int use() { return V<int>; }

//--- enum_constexpr_base/old.cppm
export module M;
constexpr int Base = 1;
export enum E { A = Base };

//--- enum_constexpr_base/new.cppm
export module M;
constexpr int Base = 5;
export enum E { A = Base };

//--- enum_constexpr_base/user.cpp
import M;
int use() { return A; }

//--- concept_sizeof_helper/old.cppm
export module M;
struct Helper { int a; };
export template <class T> concept Big = sizeof(Helper) == 4;

//--- concept_sizeof_helper/new.cppm
export module M;
struct Helper { int a; int b; };
export template <class T> concept Big = sizeof(Helper) == 4;

//--- concept_sizeof_helper/user.cpp
import M;
bool use() { return Big<int>; }

//--- default_template_arg_redecl/old.cppm
export module M;
export template <class T, class U = int> struct Box;
export template <class T, class U> struct Box {
  static constexpr unsigned long sz = sizeof(U);
};

//--- default_template_arg_redecl/new.cppm
export module M;
export template <class T, class U = long long> struct Box;
export template <class T, class U> struct Box {
  static constexpr unsigned long sz = sizeof(U);
};

//--- default_template_arg_redecl/user.cpp
import M;
unsigned long use() { return Box<int>::sz; }

//--- abi_tag_attr/old.cppm
export module M;
export [[gnu::abi_tag("v1")]] void f();

//--- abi_tag_attr/new.cppm
export module M;
export [[gnu::abi_tag("v2")]] void f();

//--- abi_tag_attr/user.cpp
import M;
void use() { f(); }

//--- var_alignas_attr/old.cppm
export module M;
export alignas(8) int g;

//--- var_alignas_attr/new.cppm
export module M;
export alignas(64) int g;

//--- var_alignas_attr/user.cpp
import M;
unsigned long use() { return alignof(g); }

//--- extern_c_helper/old.cppm
export module M;
extern "C" int c_helper();
export inline int f() { return c_helper(); }

//--- extern_c_helper/new.cppm
export module M;
int c_helper();
export inline int f() { return c_helper(); }

//--- extern_c_helper/user.cpp
import M;
int use() { return f(); }

//--- dependent_explicit_expr/old.cppm
export module M;
export template <class T> struct S {
  explicit(sizeof(T) == 4) S(int);
};

//--- dependent_explicit_expr/new.cppm
export module M;
export template <class T> struct S {
  explicit(sizeof(T) == 8) S(int);
};

//--- dependent_explicit_expr/user.cpp
import M;
bool use() { return __is_convertible_to(int, S<int>); }

//--- non_const_global_var_init_unchanged/old.cppm
export module M;
export int g = 1;

//--- non_const_global_var_init_unchanged/new.cppm
export module M;
export int g = 2;

//--- non_const_global_var_init_unchanged/user.cpp
import M;
int use() { return g; }

//--- cpp20_class_nttp_determinism/old.cppm
export module M;
export struct Key { int a; int b; };
export template <Key K> int get() { return K.a; }

//--- cpp20_class_nttp_determinism/new.cppm
export module M;
// Unrelated change must not perturb class-type NTTP structural value hashing.
export struct Key { int a; int b; };
export template <Key K> int get() { return K.a; }
export int unrelated_decl();

//--- cpp20_class_nttp_determinism/user.cpp
import M;
int use() { return get<Key{3, 4}>(); }

//--- class_abi_unrelated_friend/old.cppm
export module M;
export struct S {
  virtual ~S();
  virtual int f();
};

//--- class_abi_unrelated_friend/new.cppm
export module M;
struct InternalFriend {};
export struct S {
  friend struct InternalFriend;
  virtual ~S();
  virtual int f();
};

//--- class_abi_unrelated_friend/user.cpp
import M;
int use(S *p) { return p->f(); }

//--- type_trait_is_final_alignas_unchanged/old.cppm
export module M;
export struct S {
  int a;
};

//--- type_trait_is_final_alignas_unchanged/new.cppm
export module M;
export struct alignas(32) S {
  int a;
};

//--- type_trait_is_final_alignas_unchanged/user.cpp
import M;
bool use() { return __is_final(S); }

//--- unevaluated_member_call_field_layout_unchanged/old.cppm
export module M;
export struct S {
  int a;
  long long b;
  int c;
  int get() const;
};

//--- unevaluated_member_call_field_layout_unchanged/new.cppm
export module M;
export struct S {
  long long b;
  int a;
  int c;
  int get() const;
};

//--- unevaluated_member_call_field_layout_unchanged/user.cpp
import M;
unsigned long use(S *p) { return sizeof(p->get()); }
