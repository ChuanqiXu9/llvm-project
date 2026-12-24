// Hints must never hide invalid input, missing modules, cycles or orphan deps.
// RUN: split-file %s %t
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/A.cppm -o %t/A.pcm
//
// A trusted hint is not a substitute for a module mapping or an existing file.
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons \
// RUN:   -fmodule-rebuild-query-snapshot=%t/snapshot.json \
// RUN:   -fmodule-rebuild-query-unchanged-modules=%t/a.json %t/query.cpp \
// RUN:   | FileCheck %s --check-prefix=MISSING-MAPPING
// RUN: not %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons \
// RUN:   -fmodule-rebuild-query-snapshot=%t/snapshot.json \
// RUN:   -fmodule-rebuild-query-unchanged-modules=%t/a.json \
// RUN:   -fmodule-file=A=%t/absent.pcm %t/query.cpp 2>&1 \
// RUN:   | FileCheck %s --check-prefix=MISSING-FILE
// RUN: not %clang_cc1 -std=c++20 -query-module-rebuild-info \
// RUN:   -fmodule-rebuild-query-snapshot=%t/snapshot.json \
// RUN:   -fmodule-rebuild-query-unchanged-modules=%t/a.json \
// RUN:   -fmodule-file=A=%t/absent.pcm %t/query.cpp 2>&1 \
// RUN:   | FileCheck %s --check-prefix=REBUILD
//
// Persisted cycle sentinels cannot be waived by unchanged module contents.
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons \
// RUN:   -fmodule-rebuild-query-snapshot=%t/cycle.json \
// RUN:   -fmodule-rebuild-query-unchanged-modules=%t/a.json \
// RUN:   -fmodule-file=A=%t/A.pcm %t/query.cpp | FileCheck %s --check-prefix=CYCLE
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info \
// RUN:   -fmodule-rebuild-query-snapshot=%t/cycle.json \
// RUN:   -fmodule-rebuild-query-unchanged-modules=%t/a.json \
// RUN:   -fmodule-file=A=%t/A.pcm %t/query.cpp | FileCheck %s --check-prefix=REBUILD
//
// An unchanged module cannot satisfy dependencies owned by an unlisted module.
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons \
// RUN:   -fmodule-rebuild-query-snapshot=%t/orphan.json \
// RUN:   -fmodule-rebuild-query-unchanged-modules=%t/a.json \
// RUN:   -fmodule-file=A=%t/A.pcm %t/query.cpp | FileCheck %s --check-prefix=ORPHAN
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info \
// RUN:   -fmodule-rebuild-query-snapshot=%t/orphan.json \
// RUN:   -fmodule-rebuild-query-unchanged-modules=%t/a.json \
// RUN:   -fmodule-file=A=%t/A.pcm %t/query.cpp | FileCheck %s --check-prefix=REBUILD
//
// Reject malformed, unreadable, unsupported and out-of-snapshot hint files.
// RUN: %python %t/check-invalid.py %t %clang_cc1
//
// MISSING-MAPPING: "needs_rebuild": true
// MISSING-MAPPING: "kind": "module-missing"
// MISSING-MAPPING: "detail": "module-file-not-found-for:A"
// MISSING-FILE: "needs_rebuild": true
// MISSING-FILE: "detail": "prebuilt-module-load-failed"
// REBUILD: "needs_rebuild": true
// REBUILD-NOT: "reasons"
// CYCLE: "needs_rebuild": true
// CYCLE: "kind": "decl-impact-cycle"
// ORPHAN: "needs_rebuild": true
// ORPHAN: "kind": "module-missing"
// ORPHAN-NEXT: "module_unit": "Z"

//--- A.cppm
export module A;

//--- query.cpp
int dummy;

//--- a.json
{"version":1,"unchanged_modules":["A"]}

//--- snapshot.json
{"version":2,"serialized_asts":[],"modules":[{"name":"A"}],"decl_deps":[],"macro_deps":[]}

//--- cycle.json
{"version":2,"serialized_asts":[],"modules":[{"name":"A"}],
 "decl_deps":[{"module_unit":"A","identity":"0x1","impact":"0xffffffffffffffff","kind":"class_layout","source":"ast"}],
 "macro_deps":[]}

//--- orphan.json
{"version":2,"serialized_asts":[],"modules":[{"name":"A"}],
 "decl_deps":[{"module_unit":"Z","identity":"0x1","impact":"0x1","kind":"var", "source":"sema"}],
 "macro_deps":[{"module_unit":"Z","identity":"M","impact":"0x0"}]}

//--- check-invalid.py
import json
import pathlib
import subprocess
import sys

root = pathlib.Path(sys.argv[1])
cc1 = sys.argv[2:]
invalid_inputs = [
    "{", "[]", "null", "{}",
    '{"version":2,"unchanged_modules":["A"]}',
    '{"version":"1","unchanged_modules":["A"]}',
    '{"version":1}',
    '{"version":1,"unchanged_modules":"A"}',
    '{"version":1,"unchanged_modules":[1]}',
    '{"version":1,"unchanged_modules":[null]}',
    '{"version":1,"unchanged_modules":[""]}',
    '{"version":1,"unchanged_modules":["A","NewImport"]}',
    None,  # Unreadable path.
]
for index, contents in enumerate(invalid_inputs):
    hint = root / ("invalid-%d.json" % index)
    if contents is not None:
        hint.write_text(contents)
    for reasons in (False, True):
        result = subprocess.run(cc1 + [
            "-std=c++20", "-query-module-rebuild-info",
            "-fmodule-rebuild-query-snapshot=" + str(root / "snapshot.json"),
            "-fmodule-rebuild-query-unchanged-modules=" + str(hint),
            "-fmodule-file=A=" + str(root / "A.pcm"),
            str(root / "query.cpp"),
        ] + (["-fmodule-rebuild-query-reasons"] if reasons else []),
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        assert result.returncode == 0, result.stderr
        actual = json.loads(result.stdout)
        expected = {"version": 1, "needs_rebuild": True}
        if reasons:
            expected["reasons"] = [{"kind": "query-error", "display_name": "",
                                    "detail": "unchanged-modules-load-failed"}]
        assert actual == expected, (contents, actual, result.stderr)
