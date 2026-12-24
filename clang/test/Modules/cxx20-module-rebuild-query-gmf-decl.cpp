// Test that decls originating from the global module fragment (GMF) are recorded
// with the top-level named module unit name (e.g. "GMFD"), not the GMF submodule
// name (e.g. "GMFD.<global>").  Otherwise query mode cannot resolve the module
// unit and spuriously reports module-missing.

// RUN: rm -rf %t
// RUN: mkdir -p %t
// RUN: split-file %s %t

// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/gmf-decl-v1.cppm -o %t/GMFD.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=GMFD=%t/GMFD.pcm %t/gmf-decl-user.cpp -emit-obj -o %t/gmf-decl-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/gmf-decl.snapshot.json
// RUN: FileCheck %s --check-prefix=CHECK-SNAPSHOT < %t/gmf-decl.snapshot.json
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/gmf-decl.snapshot.json -fmodule-file=GMFD=%t/GMFD.pcm %t/query-dummy.cpp | FileCheck %s --check-prefix=CHECK-NO-REBUILD

// The snapshot must NOT contain any "<global>" suffix in module_unit fields.
// CHECK-SNAPSHOT:      "decl_deps": [
// CHECK-SNAPSHOT-NOT: "<global>"
// CHECK-SNAPSHOT:        "module_unit": "GMFD"
// CHECK-SNAPSHOT:      ],

// CHECK-NO-REBUILD:      "needs_rebuild": false
// CHECK-NO-REBUILD:      "reasons": []

//--- gmf-decl-v1.cppm
module;
struct GMFStruct {
  int x;
};
inline int gmf_inline_var = 42;
export module GMFD;
export GMFStruct make_gmf_struct() { return {42}; }
export int use_gmf_inline_var() { return gmf_inline_var; }

//--- gmf-decl-user.cpp
import GMFD;
int use_gmf_decl() {
  return make_gmf_struct().x + use_gmf_inline_var();
}

//--- query-dummy.cpp
int dummy();
