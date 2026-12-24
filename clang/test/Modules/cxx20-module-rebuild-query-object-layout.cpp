// Object storage and field accesses depend on imported record layouts, even
// when no constructor call, RTTI, or vtable is emitted.
// REQUIRES: x86-registered-target

// RUN: rm -rf %t
// RUN: mkdir -p %t
// RUN: split-file %s %t
// RUN: %clang_cc1 -triple x86_64-unknown-linux-gnu -std=c++20 -emit-module-interface %t/layout-v1.cppm -o %t/Layout.pcm
// RUN: %clang_cc1 -triple x86_64-unknown-linux-gnu -std=c++20 -fmodule-file=Layout=%t/Layout.pcm %t/implementation.cpp -emit-obj -o %t/implementation.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/implementation.json
// RUN: FileCheck %s --check-prefix=RECORD-SNAPSHOT < %t/implementation.json
// RUN: %clang_cc1 -triple x86_64-unknown-linux-gnu -std=c++20 -fsanitize=address -fmodule-file=Layout=%t/Layout.pcm %t/implementation.cpp -emit-obj -o %t/implementation-asan.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/implementation-asan.json
// RUN: FileCheck %s --check-prefix=RECORD-SNAPSHOT < %t/implementation-asan.json
// RUN: %clang_cc1 -triple x86_64-unknown-linux-gnu -std=c++20 -fmodule-file=Layout=%t/Layout.pcm %t/field.cpp -emit-obj -o %t/field.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/field.json
// RUN: FileCheck %s --check-prefix=RECORD-SNAPSHOT < %t/field.json
// RUN: %clang_cc1 -triple x86_64-unknown-linux-gnu -std=c++20 -fmodule-file=Layout=%t/Layout.pcm %t/pointer.cpp -emit-obj -o %t/pointer.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/pointer.json
// RUN: FileCheck %s --check-prefix=POINTER-SNAPSHOT < %t/pointer.json
// RUN: %clang_cc1 -triple x86_64-unknown-linux-gnu -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-snapshot=%t/implementation.json -fmodule-file=Layout=%t/Layout.pcm %t/query.cpp | FileCheck %s --check-prefix=UNCHANGED
// RUN: %clang_cc1 -triple x86_64-unknown-linux-gnu -std=c++20 -emit-module-interface %t/layout-v2.cppm -o %t/Layout-v2.pcm
// RUN: %clang_cc1 -triple x86_64-unknown-linux-gnu -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/implementation.json -fmodule-file=Layout=%t/Layout-v2.pcm %t/query.cpp | FileCheck %s --check-prefix=CHANGED
// RUN: %clang_cc1 -triple x86_64-unknown-linux-gnu -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/implementation-asan.json -fmodule-file=Layout=%t/Layout-v2.pcm %t/query.cpp | FileCheck %s --check-prefix=CHANGED
// RUN: %clang_cc1 -triple x86_64-unknown-linux-gnu -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/field.json -fmodule-file=Layout=%t/Layout-v2.pcm %t/query.cpp | FileCheck %s --check-prefix=CHANGED
// RUN: %clang_cc1 -triple x86_64-unknown-linux-gnu -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-snapshot=%t/implementation.json -fmodule-file=Layout=%t/Layout-v2.pcm %t/query.cpp | FileCheck %s --check-prefix=CHANGED-BOOLEAN
// RUN: %clang_cc1 -triple x86_64-unknown-linux-gnu -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/pointer.json -fmodule-file=Layout=%t/Layout-v2.pcm %t/query.cpp | FileCheck %s --check-prefix=UNCHANGED

// RECORD-SNAPSHOT: "kind": "class_layout"
// RECORD-SNAPSHOT: "module_unit": "Layout"
// RECORD-SNAPSHOT: "source": "codegen"
// RECORD-SNAPSHOT: "display_name": "mini::Flag"
// POINTER-SNAPSHOT: "decl_deps": []
// UNCHANGED: "needs_rebuild": false
// CHANGED: "needs_rebuild": true
// CHANGED: "kind": "decl-impact-changed"
// CHANGED: "decl_kind": "class_layout"
// CHANGED: "display_name": "mini::Flag"
// CHANGED: "source": "codegen"
// CHANGED: "detail": "class_layout-impact-changed"
// CHANGED-BOOLEAN: "needs_rebuild": true

//--- layout-v1.cppm
export module Layout;
export namespace mini {
struct Flag {
  int a = 1;
  char buf[64] = {};
  char tail[32] = {};
  double z = 2.0;
};
Flag *get();
}

//--- layout-v2.cppm
export module Layout;
export namespace mini {
struct Flag {
  int a = 1;
  char buf[64] = {};
  char inserted[44] = {};
  char tail[32] = {};
  double z = 2.0;
};
Flag *get();
}

//--- implementation.cpp
module Layout;
namespace mini {
Flag *get() {
  static Flag flag;
  return &flag;
}
}

//--- field.cpp
import Layout;
int read(const mini::Flag &flag) { return flag.tail[0]; }

//--- pointer.cpp
import Layout;
mini::Flag *forward(mini::Flag *flag) { return flag; }

//--- query.cpp
int dummy;
