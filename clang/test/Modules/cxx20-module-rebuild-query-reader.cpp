// Impact queries validate the module graph without initializing AST state.
// In particular, even modules with source locations, macro tokens, and imported
// declaration updates must not allocate loaded source-location entries.
//
// RUN: split-file %s %t
// RUN: %clang_cc1 -std=c++20 -emit-module-interface \
// RUN:   %t/A.cppm -o %t/A.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=A=%t/A.pcm -emit-module-interface \
// RUN:   %t/B.cppm -o %t/B.pcm
// RUN: %clang_cc1 -std=c++20 \
// RUN:   -fmodule-file=A=%t/A.pcm -fmodule-file=B=%t/B.pcm \
// RUN:   -emit-obj %t/use.cpp -o %t/use.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/use.json
// Table-only snapshots retain the lightweight reader / unchanged-module fast path.
// RUN: %python -c "import json; p='%t/use.json'; s=json.load(open(p)); s['decl_deps']=[d for d in s['decl_deps'] if not d['kind'].startswith('overload_')]; json.dump(s,open(p,'w'))"
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info \
// RUN:   -fmodule-rebuild-query-snapshot=%t/use.json -fmodule-rebuild-query-reasons \
// RUN:   -fmodule-file=A=%t/A.pcm -fmodule-file=B=%t/B.pcm -print-stats \
// RUN:   %t/query.cpp > %t/result.json 2> %t/stats.txt
// RUN: FileCheck %s --check-prefix=UNCHANGED < %t/result.json
// RUN: FileCheck %s --check-prefix=STATS < %t/stats.txt
//
// -fmodules creates the reader before the query action starts. It must still
// select the lightweight mode.
// RUN: %clang_cc1 -std=c++20 -fmodules -query-module-rebuild-info \
// RUN:   -fmodule-rebuild-query-snapshot=%t/use.json -fmodule-rebuild-query-reasons \
// RUN:   -fmodule-file=A=%t/A.pcm -fmodule-file=B=%t/B.pcm -print-stats \
// RUN:   %t/query.cpp > %t/modules-result.json 2> %t/modules-stats.txt
// RUN: FileCheck %s --check-prefix=UNCHANGED < %t/modules-result.json
// RUN: FileCheck %s --check-prefix=STATS < %t/modules-stats.txt
//
// An existing full reader, such as one created by a PCH, must not be converted
// to query-only mode after loading AST state.
// RUN: %clang_cc1 -std=c++20 -x c++-header -emit-pch %t/prefix.h -o %t/prefix.pch
// RUN: %clang_cc1 -std=c++20 -include-pch %t/prefix.pch -query-module-rebuild-info \
// RUN:   -fmodule-rebuild-query-snapshot=%t/use.json -fmodule-rebuild-query-reasons \
// RUN:   -fmodule-file=A=%t/A.pcm -fmodule-file=B=%t/B.pcm \
// RUN:   %t/query.cpp | FileCheck %s --check-prefix=UNCHANGED
//
// Declaration changes are still read from the defining module's impact table.
// RUN: %clang_cc1 -std=c++20 -DCHANGED \
// RUN:   -emit-module-interface %t/A.cppm -o %t/A-new.pcm
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info \
// RUN:   -fmodule-rebuild-query-snapshot=%t/use.json -fmodule-rebuild-query-reasons \
// RUN:   -fmodule-file=A=%t/A-new.pcm -fmodule-file=B=%t/B.pcm \
// RUN:   %t/query.cpp | FileCheck %s --check-prefix=CHANGED
//
// The control-block import graph must still be checked, even if the snapshot
// has no entity dependencies and lists only the importing module.
// RUN: not %clang_cc1 -std=c++20 -query-module-rebuild-info \
// RUN:   -fmodule-rebuild-query-snapshot=%t/only-b.json -fmodule-rebuild-query-reasons \
// RUN:   -fmodule-file=B=%t/B.pcm %t/query.cpp 2>&1 \
// RUN:   | FileCheck %s --check-prefix=LOAD-FAILED
//
// Query mode must not bypass configuration validation.
// RUN: not %clang_cc1 -std=c++20 -fwchar-type=short -query-module-rebuild-info \
// RUN:   -fmodule-rebuild-query-snapshot=%t/use.json -fmodule-rebuild-query-reasons \
// RUN:   -fmodule-file=A=%t/A.pcm -fmodule-file=B=%t/B.pcm \
// RUN:   %t/query.cpp 2>&1 | FileCheck %s --check-prefix=LOAD-FAILED
//
// An empty module need not contain either impact table.
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/Empty.cppm -o %t/Empty.pcm
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info \
// RUN:   -fmodule-rebuild-query-snapshot=%t/empty.json -fmodule-rebuild-query-reasons \
// RUN:   -fmodule-file=Empty=%t/Empty.pcm %t/query.cpp \
// RUN:   | FileCheck %s --check-prefix=UNCHANGED
//
// UNCHANGED: "needs_rebuild": false
// UNCHANGED: "reasons": []
// STATS: {{^}}0 loaded SLocEntries allocated
// CHANGED: "needs_rebuild": true
// CHANGED: "kind": "decl-impact-changed"
// CHANGED: "module_unit": "A"
// LOAD-FAILED: "needs_rebuild": true
// LOAD-FAILED: "detail": "prebuilt-module-load-failed"

//--- A.cppm
export module A;
#ifdef CHANGED
export inline constexpr int VALUE = 8;
#else
export inline constexpr int VALUE = 7;
#endif
export struct Base {
  int value = 7;
};

//--- B.cppm
export module B;
export import A;
export inline int read() {
  Base b;
  return b.value;
}

//--- use.cpp
import B;
static_assert(VALUE == 7);
int use() { return read(); }

//--- query.cpp
int dummy;

//--- prefix.h
struct Prefix {};

//--- only-b.json
{"version":2,"serialized_asts":[],"modules": [{"name": "B"}], "decl_deps": [], "macro_deps": []}

//--- Empty.cppm
export module Empty;

//--- empty.json
{"version":2,"serialized_asts":[],"modules": [{"name": "Empty"}], "decl_deps": [], "macro_deps": []}
