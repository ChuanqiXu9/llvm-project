// Test the default DeclImpact policy that ignores only values originating from
// the builtin __LINE__ macro, and its explicit strict-mode override.

// RUN: rm -rf %t
// RUN: mkdir -p %t
// RUN: split-file %s %t

// Explicitly disabling normalization preserves the strict policy.
// RUN: %clang_cc1 -std=c++20 -fno-module-rebuild-ignore-line-macro-impact -emit-module-interface %t/line-v1.cppm -o %t/LINE-strict.pcm
// RUN: %clang_cc1 -std=c++20 -fno-module-rebuild-ignore-line-macro-impact -fmodule-file=LINE=%t/LINE-strict.pcm %t/line-user.cpp -emit-obj -o %t/line-strict-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/line-strict.snapshot.json
// RUN: %clang_cc1 -std=c++20 -fno-module-rebuild-ignore-line-macro-impact -emit-module-interface %t/line-v2.cppm -o %t/LINE-strict-v2.pcm
// RUN: %clang_cc1 -std=c++20 -fno-module-rebuild-ignore-line-macro-impact -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/line-strict.snapshot.json -fmodule-file=LINE=%t/LINE-strict-v2.pcm %t/query-dummy.cpp | FileCheck %s --check-prefix=STRICT-LINE

// By default, a nested expansion of __LINE__ is normalized.
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/line-v1.cppm -o %t/LINE.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=LINE=%t/LINE.pcm %t/line-user.cpp -emit-obj -o %t/line-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/line.snapshot.json
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/line-v2.cppm -o %t/LINE-v2.pcm
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/line.snapshot.json -fmodule-file=LINE=%t/LINE-v2.pcm %t/query-dummy.cpp | FileCheck %s --check-prefix=NORMALIZED-LINE

// Values from ordinary macros remain part of DeclImpact.
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/macro-v1.cppm -o %t/MACRO.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=MACRO=%t/MACRO.pcm %t/macro-user.cpp -emit-obj -o %t/macro-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/macro.snapshot.json
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/macro-v2.cppm -o %t/MACRO-v2.pcm
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/macro.snapshot.json -fmodule-file=MACRO=%t/MACRO-v2.pcm %t/query-dummy.cpp | FileCheck %s --check-prefix=ORDINARY-MACRO

// Ordinary integer literals also remain part of DeclImpact.
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/literal-v1.cppm -o %t/LITERAL.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=LITERAL=%t/LITERAL.pcm %t/literal-user.cpp -emit-obj -o %t/literal-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/literal.snapshot.json
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/literal-v2.cppm -o %t/LITERAL-v2.pcm
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/literal.snapshot.json -fmodule-file=LITERAL=%t/LITERAL-v2.pcm %t/query-dummy.cpp | FileCheck %s --check-prefix=ORDINARY-LITERAL

// RUN: %clang --driver-mode=g++ -std=c++20 -fmodule-rebuild-ignore-line-macro-impact -c %t/query-dummy.cpp -### 2>&1 | FileCheck %s --check-prefix=DRIVER
// RUN: %clang --driver-mode=g++ -std=c++20 -fno-module-rebuild-ignore-line-macro-impact -c %t/query-dummy.cpp -### 2>&1 | FileCheck %s --check-prefix=DRIVER-NO

// STRICT-LINE:      "needs_rebuild": true
// STRICT-LINE:      "kind": "decl-impact-changed"

// NORMALIZED-LINE:  "needs_rebuild": false
// NORMALIZED-LINE:  "reasons": []

// ORDINARY-MACRO:   "needs_rebuild": true
// ORDINARY-MACRO:   "kind": "decl-impact-changed"

// ORDINARY-LITERAL: "needs_rebuild": true
// ORDINARY-LITERAL: "kind": "decl-impact-changed"

// DRIVER: "-fmodule-rebuild-ignore-line-macro-impact"
// DRIVER-NO: "-fno-module-rebuild-ignore-line-macro-impact"

//--- line-v1.cppm
export module LINE;
#define INNER_LINE __LINE__
#define OUTER_LINE INNER_LINE
export inline int line_value() { return OUTER_LINE; }
export struct line_record {
  int value() const { return OUTER_LINE; }
};

//--- line-v2.cppm
export module LINE;
#define INNER_LINE __LINE__
#define OUTER_LINE INNER_LINE

export inline int line_value() { return OUTER_LINE; }
export struct line_record {
  int value() const { return OUTER_LINE; }
};

//--- line-user.cpp
import LINE;
int use_line() { return line_value() + line_record{}.value(); }

//--- macro-v1.cppm
export module MACRO;
#define API_VALUE 1
export inline int macro_value() { return API_VALUE; }

//--- macro-v2.cppm
export module MACRO;
#define API_VALUE 2
export inline int macro_value() { return API_VALUE; }

//--- macro-user.cpp
import MACRO;
int use_macro() { return macro_value(); }

//--- literal-v1.cppm
export module LITERAL;
export inline int literal_value() { return 1; }

//--- literal-v2.cppm
export module LITERAL;
export inline int literal_value() { return 2; }

//--- literal-user.cpp
import LITERAL;
int use_literal() { return literal_value(); }

//--- query-dummy.cpp
int dummy();
