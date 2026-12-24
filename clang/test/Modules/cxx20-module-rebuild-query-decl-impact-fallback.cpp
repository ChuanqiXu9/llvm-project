// Test that query mode does not spuriously report decl-missing when a decl
// is not in the DeclImpact table but the snapshot used DeclIdentity as the
// fallback impact value.  ParmVarDecls and local variables inside inline
// function bodies are common examples of decls that may not have a dedicated
// DeclImpact table entry.

// RUN: rm -rf %t
// RUN: mkdir -p %t
// RUN: split-file %s %t

// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/inline-fn-v1.cppm -o %t/IFN.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=IFN=%t/IFN.pcm %t/inline-fn-user.cpp -emit-obj -o %t/inline-fn-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/inline-fn.snapshot.json
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/inline-fn.snapshot.json -fmodule-file=IFN=%t/IFN.pcm %t/query-dummy.cpp | FileCheck %s --check-prefix=CHECK-NO-REBUILD

// CHECK-NO-REBUILD:      "needs_rebuild": false
// CHECK-NO-REBUILD:      "reasons": []

//--- inline-fn-v1.cppm
export module IFN;
export inline int compute(int param, int multiplier) {
  int local = param * multiplier;
  return local + 1;
}

//--- inline-fn-user.cpp
import IFN;
int use_inline_fn() {
  return compute(10, 20);
}

//--- query-dummy.cpp
int dummy();
