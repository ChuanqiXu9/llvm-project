// Reusing a lookup interface in a second reference graph must also replay its
// return-type deduction dependencies. Only the second wrapper is consumed.
// REQUIRES: x86-registered-target
// RUN: split-file %s %t
// RUN: %python %S/Inputs/module-rebuild-query-cases.py %clang %t

//--- expect.json
{
  "shared_deduction_recipe": {
    "old_ir": "ret i32 2",
    "new_ir": "ret i32 8"
  }
}

//--- shared_deduction_recipe/old.cppm
export module M;
template<class T> auto helper(T) { return short(0); }
export template<class T> constexpr int first() {
  return sizeof(helper(T{}));
}
export template<class T> constexpr int second() {
  return sizeof(helper(T{}));
}

//--- shared_deduction_recipe/new.cppm
export module M;
template<class T> auto helper(T) { return double(0); }
export template<class T> constexpr int first() {
  return sizeof(helper(T{}));
}
export template<class T> constexpr int second() {
  return sizeof(helper(T{}));
}

//--- shared_deduction_recipe/user.cpp
import M;
int use() { constexpr int result = second<int>(); return result; }
