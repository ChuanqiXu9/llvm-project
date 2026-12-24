// Boolean queries stop on a proven rebuild; reasons queries retain all checks.
// RUN: split-file %s %t
// RUN: %clang_cc1 -std=c++20 -emit-module-interface \
// RUN:   %t/A.cppm -o %t/A.pcm
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/C.cppm -o %t/C.pcm
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/B.cppm \
// RUN:   -fmodule-file=C=%t/C.pcm -o %t/B.pcm
//
// A missing declaration stops the boolean query before opening the bad Z PCM.
// Input lists are deliberately unsorted and contain duplicate entries.
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -Rmodule-import \
// RUN:   -fmodule-rebuild-query-snapshot=%t/decl.json \
// RUN:   -fmodule-file=A=%t/A.pcm -fmodule-file=Z=%t/bad.pcm %t/query.cpp \
// RUN:   > %t/decl-result.json 2> %t/decl-loads.txt
// RUN: FileCheck %s --check-prefix=REBUILD < %t/decl-result.json
// RUN: FileCheck %s --check-prefix=ONLY-A < %t/decl-loads.txt
//
// Macro changes also stop before Z; equality fallback declarations do not.
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info \
// RUN:   -fmodule-rebuild-query-snapshot=%t/macro.json \
// RUN:   -fmodule-file=A=%t/A.pcm -fmodule-file=Z=%t/bad.pcm %t/query.cpp \
// RUN:   | FileCheck %s --check-prefix=REBUILD
// RUN: not %clang_cc1 -std=c++20 -query-module-rebuild-info \
// RUN:   -fmodule-rebuild-query-snapshot=%t/unchanged.json \
// RUN:   -fmodule-file=A=%t/A.pcm -fmodule-file=Z=%t/bad.pcm %t/query.cpp \
// RUN:   > %t/unchanged-result.json 2> %t/unchanged-errors.txt
// RUN: FileCheck %s --check-prefix=REBUILD < %t/unchanged-result.json
// RUN: FileCheck %s --check-prefix=BAD-PCM < %t/unchanged-errors.txt
//
// Full reasons still load Z and report module failures before decl and macro
// reasons. A load failure after A must not invalidate the loaded-module index.
// RUN: not %clang_cc1 -std=c++20 -query-module-rebuild-info \
// RUN:   -fmodule-rebuild-query-snapshot=%t/decl.json -fmodule-rebuild-query-reasons \
// RUN:   -fmodule-file=A=%t/A.pcm -fmodule-file=Z=%t/bad.pcm %t/query.cpp \
// RUN:   > %t/reasons.json 2> %t/reasons-errors.txt
// RUN: FileCheck %s --check-prefix=REASONS < %t/reasons.json
// RUN: FileCheck %s --check-prefix=BAD-PCM < %t/reasons-errors.txt
//
// A cycle sentinel already proves rebuild, without opening even the first PCM.
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info \
// RUN:   -fmodule-rebuild-query-snapshot=%t/cycle.json \
// RUN:   -fmodule-file=A=%t/bad.pcm %t/query.cpp \
// RUN:   | FileCheck %s --check-prefix=REBUILD
//
// Recursively loaded C is indexed, and must not be imported a second time.
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -Rmodule-import \
// RUN:   -fmodule-rebuild-query-snapshot=%t/transitive.json \
// RUN:   -fmodule-file=B=%t/B.pcm -fmodule-file=C=%t/C.pcm %t/query.cpp \
// RUN:   > %t/transitive-result.json 2> %t/transitive-loads.txt
// RUN: FileCheck %s --check-prefix=UNCHANGED < %t/transitive-result.json
// RUN: FileCheck %s --check-prefix=LOAD-C < %t/transitive-loads.txt
//
// Being loaded is not sufficient: a dep's owner must be in snapshot.modules.
// Cover orphan deps both before and after the listed modules in sorted order.
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info \
// RUN:   -fmodule-rebuild-query-snapshot=%t/orphan-decl.json \
// RUN:   -fmodule-file=B=%t/B.pcm -fmodule-file=C=%t/C.pcm %t/query.cpp \
// RUN:   | FileCheck %s --check-prefix=REBUILD
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons \
// RUN:   -fmodule-rebuild-query-snapshot=%t/orphan-decl.json \
// RUN:   -fmodule-file=B=%t/B.pcm -fmodule-file=C=%t/C.pcm %t/query.cpp \
// RUN:   | FileCheck %s --check-prefix=ORPHAN
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info \
// RUN:   -fmodule-rebuild-query-snapshot=%t/orphan-macro.json \
// RUN:   -fmodule-file=B=%t/bad.pcm %t/query.cpp \
// RUN:   | FileCheck %s --check-prefix=REBUILD
//
// Persisted dependencies are final: query never filters them based on source.
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info \
// RUN:   -fmodule-rebuild-query-snapshot=%t/weak-record.json \
// RUN:   -fmodule-file=A=%t/A.pcm %t/query.cpp \
// RUN:   | FileCheck %s --check-prefix=REBUILD
//
// REBUILD: "needs_rebuild": true
// REBUILD-NOT: "reasons"
// UNCHANGED: "needs_rebuild": false
// ONLY-A-NOT: importing module
// ONLY-A: importing module 'A'
// ONLY-A-NOT: importing module
// ONLY-A-NOT: error:
// BAD-PCM: error:
// BAD-PCM-SAME: bad.pcm
// REASONS: "needs_rebuild": true
// REASONS: "kind": "module-missing"
// REASONS-NEXT: "module_unit": "Z"
// REASONS: "detail": "prebuilt-module-load-failed"
// REASONS: "kind": "decl-missing"
// REASONS-NEXT: "module_unit": "A"
// REASONS: "kind": "macro-missing"
// REASONS-NEXT: "module_unit": "A"
// REASONS-NOT: "kind":
// LOAD-C-NOT: importing module 'C'
// LOAD-C: importing module 'C'
// LOAD-C-NOT: importing module 'C'
// ORPHAN: "needs_rebuild": true
// ORPHAN: "kind": "module-missing"
// ORPHAN-NEXT: "module_unit": "C"

//--- A.cppm
export module A;
#define VALUE 42
export int a();

//--- B.cppm
export module B;
import C;

//--- C.cppm
export module C;

//--- query.cpp
int dummy;

//--- bad.pcm
not a PCM

//--- decl.json
{"version":2,"serialized_asts":[],"modules":[{"name":"Z"},{"name":"A"},{"name":"A"}],
 "decl_deps":[
   {"module_unit":"A","identity":"0x2","impact":"0x2","kind":"var", "source":"sema"},
   {"module_unit":"A","identity":"0x1","impact":"0x2","kind":"var", "source":"sema"},
   {"module_unit":"A","identity":"0x1","impact":"0x2","kind":"var", "source":"sema"}],
 "macro_deps":[{"module_unit":"A","identity":"VALUE","impact":"0x1"}]}

//--- macro.json
{"version":2,"serialized_asts":[],"modules":[{"name":"A"},{"name":"Z"}],"decl_deps":[],
 "macro_deps":[{"module_unit":"A","identity":"VALUE","impact":"0x1"}]}

//--- unchanged.json
{"version":2,"serialized_asts":[],"modules":[{"name":"A"},{"name":"Z"}],
 "decl_deps":[{"module_unit":"A","identity":"0x1","impact":"0x1","kind":"var", "source":"sema"}],
 "macro_deps":[]}

//--- cycle.json
{"version":2,"serialized_asts":[],"modules":[{"name":"A"}],
 "decl_deps":[{"module_unit":"A","identity":"0x1","impact":"0xffffffffffffffff","kind":"class_layout","source":"ast"}],
 "macro_deps":[]}

//--- transitive.json
{"version":2,"serialized_asts":[],"modules":[{"name":"B"},{"name":"C"}],"decl_deps":[],"macro_deps":[]}

//--- orphan-decl.json
{"version":2,"serialized_asts":[],"modules":[{"name":"B"}],
 "decl_deps":[{"module_unit":"C","identity":"0x1","impact":"0x1","kind":"var", "source":"sema"}],
 "macro_deps":[]}

//--- orphan-macro.json
{"version":2,"serialized_asts":[],"modules":[{"name":"B"}],"decl_deps":[],
 "macro_deps":[{"module_unit":"A","identity":"VALUE","impact":"0x0"}]}

//--- weak-record.json
{"version":2,"serialized_asts":[],"modules":[{"name":"A"}],
 "decl_deps":[
   {"module_unit":"A","identity":"0x1","impact":"0x2","kind":"class_layout","source":"ast"},
   {"module_unit":"A","identity":"0x2","impact":"0x2","kind":"var", "source":"sema"}],
 "macro_deps":[]}
