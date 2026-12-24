// Check transitive impact against compilation and rebuild queries.
// REQUIRES: x86-registered-target
// RUN: rm -rf %t
// RUN: split-file %s %t
// RUN: %python %S/Inputs/module-rebuild-query-cases.py %clang %t

//--- expect.json
{
  "constexpr_variable_chain": {
    "old_ir": "ret i32 2",
    "new_ir": "ret i32 3"
  },
  "constexpr_variable_sizeof": {
    "old_ir": "ret i64 4",
    "new_ir": "ret i64 8"
  },
  "constexpr_function_chain": {
    "old_ir": "ret i32 1",
    "new_ir": "ret i32 2"
  },
  "inline_function_constant": {
    "old_ir": "ret i32 1",
    "new_ir": "ret i32 2"
  },
  "inline_callee_control": {
    "old_ir": "ret i32 1",
    "new_ir": "ret i32 2"
  }
}

//--- constexpr_variable_chain/old.cppm
export module M;
export constexpr int base = 1; export constexpr int derived = base + 1;

//--- constexpr_variable_chain/new.cppm
export module M;
export constexpr int base = 2; export constexpr int derived = base + 1;

//--- constexpr_variable_chain/user.cpp
import M;
int run() { return derived; }

//--- constexpr_variable_sizeof/old.cppm
export module M;
export struct R { int a; }; export constexpr unsigned long value = sizeof(R);

//--- constexpr_variable_sizeof/new.cppm
export module M;
export struct R { int a; int b; }; export constexpr unsigned long value = sizeof(R);

//--- constexpr_variable_sizeof/user.cpp
import M;
unsigned long run() { return value; }

//--- constexpr_function_chain/old.cppm
export module M;
export constexpr int base() { return 1; } export constexpr int derived() { return base(); }

//--- constexpr_function_chain/new.cppm
export module M;
export constexpr int base() { return 2; } export constexpr int derived() { return base(); }

//--- constexpr_function_chain/user.cpp
import M;
constexpr int result = derived(); int run() { return result; }

//--- inline_function_constant/old.cppm
export module M;
export constexpr int base = 1; export inline int read() { return base; }

//--- inline_function_constant/new.cppm
export module M;
export constexpr int base = 2; export inline int read() { return base; }

//--- inline_function_constant/user.cpp
import M;
int run() { return read(); }

//--- inline_callee_control/old.cppm
export module M;
export inline int base() { return 1; } export inline int derived() { return base(); }

//--- inline_callee_control/new.cppm
export module M;
export inline int base() { return 2; } export inline int derived() { return base(); }

//--- inline_callee_control/user.cpp
import M;
int run() { return derived(); }
