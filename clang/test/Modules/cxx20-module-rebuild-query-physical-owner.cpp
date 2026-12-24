// Test that a DeclImpact dependency is attributed to the module file whose
// table supplied the identity / impact pair. An implicit special member can be
// semantically owned by module A but first materialized and serialized by B;
// querying A's table for B's entry would spuriously report decl-missing.

// RUN: rm -rf %t
// RUN: mkdir -p %t
// RUN: split-file %s %t

// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/a.cppm -o %t/A.pcm
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/b.cppm -fmodule-file=A=%t/A.pcm -o %t/B.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=A=%t/A.pcm -fmodule-file=B=%t/B.pcm %t/user.cpp -emit-obj -o %t/user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/user.snapshot.json
// RUN: FileCheck %s --check-prefix=CHECK-SNAPSHOT < %t/user.snapshot.json
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/user.snapshot.json -fmodule-file=A=%t/A.pcm -fmodule-file=B=%t/B.pcm %t/query-dummy.cpp | FileCheck %s --check-prefix=CHECK-NO-REBUILD

// CHECK-SNAPSHOT:      "module_unit": "B",
// CHECK-SNAPSHOT-NEXT: "source": "codegen",
// CHECK-SNAPSHOT-NEXT: "display_name": "Flag::Flag()"

// CHECK-NO-REBUILD:      "needs_rebuild": false
// CHECK-NO-REBUILD:      "reasons": []

//--- a.cppm
export module A;
export struct Flag {
  int value = 0;
};

//--- b.cppm
export module B;
export import A;
export inline int read_flag() {
  Flag flag;
  return flag.value;
}

//--- user.cpp
import B;
int use_flag() {
  Flag flag;
  return flag.value;
}

//--- query-dummy.cpp
int dummy();
