// REQUIRES: x86-registered-target
// RUN: split-file %s %t
//
// 1. Re-export removed (`export import B;` -> `import B;`) with variable-only
//    dependency must trigger rebuild even on the table-only fast path.
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/reexport-B.cppm -o %t/RB.pcm
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/reexport-A-v1.cppm -fmodule-file=RB=%t/RB.pcm -o %t/RA-v1.pcm
// RUN: %clang_cc1 -std=c++20 -emit-obj %t/reexport-user.cpp -fmodule-file=RA=%t/RA-v1.pcm -fmodule-file=RB=%t/RB.pcm -o %t/reexport-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/reexport-user.json
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/reexport-A-v2.cppm -fmodule-file=RB=%t/RB.pcm -o %t/RA-v2.pcm
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/reexport-user.json -fmodule-file=RA=%t/RA-v2.pcm -fmodule-file=RB=%t/RB.pcm %t/dummy.cpp | FileCheck %s --check-prefix=REEXPORT-REMOVED
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-snapshot=%t/reexport-user.json -fmodule-file=RA=%t/RA-v2.pcm -fmodule-file=RB=%t/RB.pcm %t/dummy.cpp | FileCheck %s --check-prefix=REBUILD-TRUE
//
// 2. Re-export added (`import B;` -> `export import B;`) exposes a better
//    overload in B and must trigger rebuild.
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/add-reexport-B.cppm -o %t/ARB.pcm
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/add-reexport-A-v1.cppm -fmodule-file=ARB=%t/ARB.pcm -o %t/ARA-v1.pcm
// RUN: %clang_cc1 -std=c++20 -emit-obj %t/add-reexport-user.cpp -fmodule-file=ARA=%t/ARA-v1.pcm -fmodule-file=ARB=%t/ARB.pcm -o %t/add-reexport-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/add-reexport-user.json
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/add-reexport-A-v2.cppm -fmodule-file=ARB=%t/ARB.pcm -o %t/ARA-v2.pcm
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-snapshot=%t/add-reexport-user.json -fmodule-file=ARA=%t/ARA-v2.pcm -fmodule-file=ARB=%t/ARB.pcm %t/dummy.cpp | FileCheck %s --check-prefix=REBUILD-TRUE
//
// 3. Cross-partition default argument value change must trigger rebuild.
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/part-P.cppm -o %t/PartMod-P.pcm
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/part-M-v1.cppm -fmodule-file=PartMod:P=%t/PartMod-P.pcm -o %t/PartMod-v1.pcm
// RUN: %clang_cc1 -std=c++20 -emit-obj %t/part-user.cpp -fmodule-file=PartMod=%t/PartMod-v1.pcm -fmodule-file=PartMod:P=%t/PartMod-P.pcm -o %t/part-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/part-user.json
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/part-M-v2.cppm -fmodule-file=PartMod:P=%t/PartMod-P.pcm -o %t/PartMod-v2.pcm
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-snapshot=%t/part-user.json -fmodule-file=PartMod=%t/PartMod-v2.pcm -fmodule-file=PartMod:P=%t/PartMod-P.pcm %t/dummy.cpp | FileCheck %s --check-prefix=REBUILD-TRUE
//
// 5. Serialized PCM whose upstream drops a transitive import must rebuild so
//    MODULE_OFFSET_MAP stays consistent.
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/ser-X.cppm -o %t/SX.pcm
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/ser-A-v1.cppm -fmodule-file=SX=%t/SX.pcm -o %t/SA-v1.pcm
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/ser-B.cppm -fmodule-file=SA=%t/SA-v1.pcm -fmodule-file=SX=%t/SX.pcm -o %t/SB.pcm -ftu-snapshot-format=json -ftu-snapshot-output=%t/SB.json
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/ser-A-v2.cppm -o %t/SA-v2.pcm
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/SB.json -fmodule-file=SA=%t/SA-v2.pcm -fmodule-file=SX=%t/SX.pcm %t/dummy.cpp | FileCheck %s --check-prefix=SER-IMPORT-REMOVED
//
// 6. Shrinking comments (SLoc space) in an upstream PCM must not crash when a
//    reused mid-tier PCM is imported downstream.
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/sloc-A-v1.cppm -o %t/SLA-v1.pcm
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/sloc-B.cppm -fmodule-file=SLA=%t/SLA-v1.pcm -o %t/SLB.pcm -ftu-snapshot-format=json -ftu-snapshot-output=%t/SLB.json
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/sloc-A-v2.cppm -o %t/SLA-v2.pcm
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-snapshot=%t/SLB.json -fmodule-file=SLA=%t/SLA-v2.pcm %t/dummy.cpp | FileCheck %s --check-prefix=REBUILD-FALSE
// RUN: %clang_cc1 -std=c++20 -fsyntax-only %t/sloc-C.cpp -fmodule-file=SLB=%t/SLB.pcm -fmodule-file=SLA=%t/SLA-v2.pcm
//
// REBUILD-TRUE: "needs_rebuild": true
// REBUILD-FALSE: "needs_rebuild": false
// REEXPORT-REMOVED: "needs_rebuild": true
// REEXPORT-REMOVED: "kind": "module-visibility-changed"
// REEXPORT-REMOVED: "detail": "reexport-removed"
// TRANSITIVE-MACRO: "needs_rebuild": true
// TRANSITIVE-MACRO: "kind": "macro-impact-changed"
// TRANSITIVE-MACRO: "detail": "transitive-macro-export-added"
// SER-IMPORT-REMOVED: "needs_rebuild": true
// SER-IMPORT-REMOVED: "kind": "serialized-import-removed"

//--- dummy.cpp
int dummy;

//--- reexport-B.cppm
export module RB;
export constexpr int val = 42;

//--- reexport-A-v1.cppm
export module RA;
export import RB;

//--- reexport-A-v2.cppm
export module RA;
import RB;

//--- reexport-user.cpp
import RA;
int use() { return val; }

//--- add-reexport-B.cppm
export module ARB;
export int pick(int) { return 2; }

//--- add-reexport-A-v1.cppm
export module ARA;
import ARB;
export int pick(long) { return 1; }

//--- add-reexport-A-v2.cppm
export module ARA;
export import ARB;
export int pick(long) { return 1; }

//--- add-reexport-user.cpp
import ARA;
int use() { return pick(1); }

//--- mac-D.cppm
export module MD;
#define HIDDEN_MACRO 99

//--- mac-A-v1.cppm
export module MA;
export int ok() { return 1; }

//--- mac-A-v2.cppm
export module MA;
import MD;
export int ok() { return 1; }

//--- mac-user.cpp
import MA;
#ifdef HIDDEN_MACRO
int use() { return HIDDEN_MACRO; }
#else
int use() { return ok(); }
#endif

//--- part-P.cppm
export module PartMod:P;
export int def_fn(int x);

//--- part-M-v1.cppm
export module PartMod;
export import :P;
export int def_fn(int x = 1);

//--- part-M-v2.cppm
export module PartMod;
export import :P;
export int def_fn(int x = 2);

//--- part-user.cpp
import PartMod;
int use() { return def_fn(); }

//--- ser-X.cppm
export module SX;
export int sx_unused() { return 0; }

//--- ser-A-v1.cppm
export module SA;
import SX;
export int sa_fn() { return 1; }

//--- ser-A-v2.cppm
export module SA;
export int sa_fn() { return 1; }

//--- ser-B.cppm
export module SB;
import SA;
export int sb_fn() { return sa_fn(); }

//--- sloc-A-v1.cppm
// A very long comment block to inflate the SourceLocation space in SLA-v1.pcm.
// 0123456789012345678901234567890123456789012345678901234567890123456789012345
// 0123456789012345678901234567890123456789012345678901234567890123456789012345
// 0123456789012345678901234567890123456789012345678901234567890123456789012345
// 0123456789012345678901234567890123456789012345678901234567890123456789012345
export module SLA;
export int a_val() { return 7; }

//--- sloc-A-v2.cppm
export module SLA;
export int a_val() { return 7; }

//--- sloc-B.cppm
export module SLB;
import SLA;
export int b_val() { return a_val(); }

//--- sloc-C.cpp
import SLB;
int c_val() { return b_val(); }
