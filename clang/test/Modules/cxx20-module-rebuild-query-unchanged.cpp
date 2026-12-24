// Trusted unchanged modules avoid both direct and recursive PCM reads.
// RUN: split-file %s %t
// RUN: %clang_cc1 -std=c++20 -emit-module-interface \
// RUN:   %t/A.cppm -o %t/A.pcm
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/B.cppm \
// RUN:   -fmodule-file=A=%t/A.pcm -o %t/B.pcm
// RUN: %clang_cc1 -std=c++20 -emit-obj \
// RUN:   -fmodule-file=A=%t/A.pcm -fmodule-file=B=%t/B.pcm \
// RUN:   %t/use.cpp -o %t/use.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/use.json
// Table-only snapshots retain the lightweight reader / unchanged-module fast path.
// RUN: %python -c "import json; p='%t/use.json'; s=json.load(open(p)); s['decl_deps']=[d for d in s['decl_deps'] if not d['kind'].startswith('overload_')]; json.dump(s,open(p,'w'))"
//
// No flag and an empty list retain the same results and module loads.
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -Rmodule-import \
// RUN:   -fmodule-rebuild-query-snapshot=%t/use.json -fmodule-rebuild-query-reasons \
// RUN:   -fprebuilt-module-path=%t %t/query.cpp > %t/baseline.json 2> %t/baseline.loads
// RUN: FileCheck %s --check-prefix=UNCHANGED < %t/baseline.json
// RUN: FileCheck %s --check-prefix=BOTH < %t/baseline.loads
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -Rmodule-import \
// RUN:   -fmodule-rebuild-query-snapshot=%t/use.json -fmodule-rebuild-query-reasons \
// RUN:   -fmodule-rebuild-query-unchanged-modules=%t/empty.json \
// RUN:   -fprebuilt-module-path=%t %t/query.cpp > %t/empty-result.json 2> %t/empty.loads
// RUN: diff %t/baseline.json %t/empty-result.json
// RUN: diff %t/baseline.loads %t/empty.loads
//
// A is skipped even when recursively imported by B. Duplicate hints are OK.
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -Rmodule-import \
// RUN:   -fmodule-rebuild-query-snapshot=%t/use.json -fmodule-rebuild-query-reasons \
// RUN:   -fmodule-rebuild-query-unchanged-modules=%t/a.json \
// RUN:   -fmodule-file=A=%t/A.pcm -fmodule-file=B=%t/B.pcm \
// RUN:   %t/query.cpp > %t/a-result.json 2> %t/a.loads
// RUN: diff %t/baseline.json %t/a-result.json
// RUN: FileCheck %s --check-prefix=ONLY-B < %t/a.loads
//
// An all-unchanged query does not read any PCM, in either output mode.
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -Rmodule-import \
// RUN:   -fmodule-rebuild-query-snapshot=%t/use.json -fmodule-rebuild-query-reasons \
// RUN:   -fmodule-rebuild-query-unchanged-modules=%t/all.json \
// RUN:   -fprebuilt-module-path=%t %t/query.cpp 2>&1 \
// RUN:   | FileCheck %s --check-prefixes=UNCHANGED,NO-LOADS
// RUN: %clang_cc1 -std=c++20 -fmodules -query-module-rebuild-info -Rmodule-import \
// RUN:   -fmodule-rebuild-query-snapshot=%t/use.json \
// RUN:   -fmodule-rebuild-query-unchanged-modules=%t/all.json \
// RUN:   -fprebuilt-module-path=%t %t/query.cpp 2>&1 \
// RUN:   | FileCheck %s --check-prefixes=BOOLEAN-UNCHANGED,NO-LOADS
//
// An all-unchanged query can finish without PCM reads even with a PCH reader.
// RUN: %clang_cc1 -std=c++20 -x c++-header -emit-pch %t/prefix.h -o %t/prefix.pch
// RUN: %clang_cc1 -std=c++20 -include-pch %t/prefix.pch -query-module-rebuild-info \
// RUN:   -Rmodule-import -fmodule-rebuild-query-snapshot=%t/use.json \
// RUN:   -fmodule-rebuild-query-unchanged-modules=%t/all.json -fmodule-rebuild-query-reasons \
// RUN:   -fprebuilt-module-path=%t %t/query.cpp > %t/pch-result.json 2> %t/pch.loads
// RUN: diff %t/baseline.json %t/pch-result.json
// RUN: count 0 < %t/pch.loads
//
// Ordinary compilation never consumes the hint file or skips imported ASTs.
// RUN: %clang_cc1 -std=c++20 -fsyntax-only \
// RUN:   -fmodule-rebuild-query-unchanged-modules=%t/nonexistent.json \
// RUN:   -fprebuilt-module-path=%t %t/use.cpp
//
// Partitions use their full names and the usual prebuilt-path spelling. This
// hint sorts after the importer, so it must be installed before the first load.
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/P-part.cppm -o %t/P-part.pcm
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/P.cppm \
// RUN:   -fprebuilt-module-path=%t -o %t/P.pcm
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -Rmodule-import \
// RUN:   -fmodule-rebuild-query-snapshot=%t/partition-snapshot.json \
// RUN:   -fmodule-rebuild-query-unchanged-modules=%t/partition-hint.json \
// RUN:   -fprebuilt-module-path=%t %t/query.cpp > %t/partition-result.json 2> %t/partition.loads
// RUN: FileCheck %s --check-prefix=BOOLEAN-UNCHANGED < %t/partition-result.json
// RUN: FileCheck %s --check-prefix=PARTITION < %t/partition.loads
//
// TU -> B -> A: B remains byte-identical, but changed A must still be checked.
// RUN: %clang_cc1 -std=c++20 -DCHANGED -emit-module-interface \
// RUN:   %t/A.cppm -o %t/A-new.pcm
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -Rmodule-import \
// RUN:   -fmodule-rebuild-query-snapshot=%t/use.json -fmodule-rebuild-query-reasons \
// RUN:   -fmodule-rebuild-query-unchanged-modules=%t/b.json \
// RUN:   -fmodule-file=A=%t/A-new.pcm -fmodule-file=B=%t/B.pcm \
// RUN:   %t/query.cpp > %t/b-result.json 2> %t/b.loads
// RUN: FileCheck %s --check-prefix=CHANGED < %t/b-result.json
// RUN: FileCheck %s --check-prefix=ONLY-A < %t/b.loads
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons \
// RUN:   -fmodule-rebuild-query-snapshot=%t/use.json \
// RUN:   -fmodule-file=A=%t/A-new.pcm -fmodule-file=B=%t/B.pcm \
// RUN:   %t/query.cpp > %t/changed-baseline.json
// RUN: diff %t/changed-baseline.json %t/b-result.json
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info \
// RUN:   -fmodule-rebuild-query-snapshot=%t/use.json \
// RUN:   -fmodule-rebuild-query-unchanged-modules=%t/b.json \
// RUN:   -fmodule-file=A=%t/A-new.pcm -fmodule-file=B=%t/B.pcm %t/query.cpp \
// RUN:   | FileCheck %s --check-prefix=REBUILD
//
// A changed module's new imports, absent from the snapshot, are still loaded.
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/C.cppm -o %t/C.pcm
// RUN: %clang_cc1 -std=c++20 -DNEW_IMPORT -emit-module-interface %t/B.cppm \
// RUN:   -fmodule-file=A=%t/A.pcm -fmodule-file=C=%t/C.pcm -o %t/B-new.pcm
// RUN: not %clang_cc1 -std=c++20 -query-module-rebuild-info \
// RUN:   -fmodule-rebuild-query-snapshot=%t/use.json -fmodule-rebuild-query-reasons \
// RUN:   -fmodule-rebuild-query-unchanged-modules=%t/a.json \
// RUN:   -fmodule-file=A=%t/A.pcm -fmodule-file=B=%t/B-new.pcm %t/query.cpp 2>&1 \
// RUN:   | FileCheck %s --check-prefix=NEW-IMPORT-MISSING
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -Rmodule-import \
// RUN:   -fmodule-rebuild-query-snapshot=%t/use.json -fmodule-rebuild-query-reasons \
// RUN:   -fmodule-rebuild-query-unchanged-modules=%t/a.json \
// RUN:   -fmodule-file=A=%t/A.pcm -fmodule-file=B=%t/B-new.pcm \
// RUN:   -fmodule-file=C=%t/C.pcm %t/query.cpp > %t/new-result.json 2> %t/new.loads
// RUN: FileCheck %s --check-prefix=UNCHANGED < %t/new-result.json
// RUN: FileCheck %s --check-prefix=NEW-IMPORT < %t/new.loads
//
// Driver forwards the optional interface without changing the module mapping.
// RUN: %clang -### -std=c++20 -c %t/query.cpp \
// RUN:   -fmodule-rebuild-query-snapshot=%t/use.json \
// RUN:   -fmodule-rebuild-query-unchanged-modules=%t/all.json \
// RUN:   -fmodule-file=A=%t/A.pcm 2>&1 | FileCheck %s --check-prefix=DRIVER
//
// NO-LOADS-NOT: importing module
// UNCHANGED: "needs_rebuild": false
// UNCHANGED: "reasons": []
// BOOLEAN-UNCHANGED: "needs_rebuild": false
// BOOLEAN-UNCHANGED-NOT: "reasons"
// NO-LOADS-NOT: importing module
// REBUILD: "needs_rebuild": true
// BOTH-DAG: importing module 'A'
// BOTH-DAG: importing module 'B'
// ONLY-B-NOT: importing module
// ONLY-B: importing module 'B'
// ONLY-B-NOT: importing module
// ONLY-A-NOT: importing module
// ONLY-A: importing module 'A'
// ONLY-A-NOT: importing module
// CHANGED: "needs_rebuild": true
// CHANGED: "kind": "decl-impact-changed"
// CHANGED: "module_unit": "A"
// NEW-IMPORT-MISSING: failed to find module file for module 'C'
// NEW-IMPORT-MISSING: "needs_rebuild": true
// NEW-IMPORT: importing module 'B'
// NEW-IMPORT-NOT: importing module 'A'
// NEW-IMPORT: importing module 'C'
// NEW-IMPORT-NOT: importing module 'A'
// DRIVER: "-fmodule-file=A={{.*}}A.pcm"
// DRIVER-SAME: "-fmodule-rebuild-query-unchanged-modules={{.*}}all.json"
// PARTITION-NOT: importing module
// PARTITION: importing module 'P'
// PARTITION-NOT: importing module

//--- A.cppm
export module A;
#ifdef CHANGED
export inline constexpr int VALUE = 8;
export struct Base { long long value; };
#else
export inline constexpr int VALUE = 7;
export struct Base { int value; };
#endif
export inline int a() { return VALUE; }

//--- B.cppm
export module B;
export import A;
#ifdef NEW_IMPORT
import C;
#endif
export inline int read(Base b) { return b.value; }

//--- C.cppm
export module C;

//--- use.cpp
import B;
static_assert(VALUE == 7);
int use() { Base b{7}; return read(b) + a(); }

//--- query.cpp
int dummy;

//--- prefix.h
struct Prefix {};

//--- empty.json
{"version":1,"unchanged_modules":[]}

//--- a.json
{"version":1,"unchanged_modules":["A","A"]}

//--- b.json
{"version":1,"unchanged_modules":["B"]}

//--- all.json
{"version":1,"unchanged_modules":["A","B"]}

//--- P-part.cppm
export module P:part;
export int part();

//--- P.cppm
export module P;
export import :part;

//--- partition-snapshot.json
{"version":2,"serialized_asts":[],"modules":[{"name":"P"},{"name":"P:part"}],"decl_deps":[],"macro_deps":[]}

//--- partition-hint.json
{"version":1,"unchanged_modules":["P:part"]}
