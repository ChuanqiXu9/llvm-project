# Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
# See https://llvm.org/LICENSE.txt for license information.
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Check rebuild decisions against actual compilation of split-file cases."""

import json
from pathlib import Path
import re
import subprocess
import sys


clang, directory = sys.argv[1:3]
standard = sys.argv[3] if len(sys.argv) > 3 else "c++20"
root = Path(directory)
common = [
    clang, "-cc1", "-triple", "x86_64-unknown-linux-gnu", "-std=" + standard,
    "-fmodules-embed-all-files",
]


def invoke(arguments, success=True):
    result = subprocess.run(common + arguments, capture_output=True, text=True)
    assert (result.returncode == 0) == success, (
        " ".join(common + arguments) + "\n" + result.stdout + result.stderr
    )
    return result


for name, expected in json.loads((root / "expect.json").read_text()).items():
    case = root / name
    print("Checking", name, flush=True)
    user = case / ("user.cppm" if (case / "user.cppm").exists() else "user.cpp")
    for version in ["old", "new"]:
        modules = []
        # A second module exercises absence of candidates in other imports.
        for module in ["M", "N"]:
            source = case / (version + ("" if module == "M" else "-N") + ".cppm")
            if not source.exists():
                continue
            pcm = case / (version + "-" + module + ".pcm")
            invoke(["-emit-module-interface", str(source), "-o", str(pcm)])
            modules.append("-fmodule-file=" + module + "=" + str(pcm))
        snapshot = case / (version + ".json")
        ir = case / (version + ".ll")
        failure = version == "new" and "new_error" in expected
        result = invoke(modules + [str(user), "-emit-llvm", "-o", str(ir),
                                   "-ftu-snapshot-format=json", "-ftu-snapshot-output=" + str(snapshot)],
                        success=not failure)
        if failure:
            assert expected["new_error"] in result.stderr, result.stderr
        else:
            pattern = expected.get(version + "_ir")
            if pattern:
                assert re.search(pattern, ir.read_text()), (name, ir.read_text())
            assert json.loads(snapshot.read_text())["version"] == 2
            binary = case / (version + ".bin")
            invoke(modules + [str(user), "-emit-llvm", "-o", str(ir),
                              "-ftu-snapshot-output=" + str(binary)])
            assert binary.read_bytes().startswith(b"CTUS")

        # Check the original snapshot against both the original and rebuilt
        # BMIs, in boolean mode and in diagnostic mode. An unchanged baseline
        # must be reusable; an actual semantic change must invalidate it.
        for reasons in [[], ["-fmodule-rebuild-query-reasons"]]:
            result = invoke(modules + reasons + [
                "-query-module-rebuild-info",
                "-fmodule-rebuild-query-snapshot=" + str(case / "old.json"),
                str(user),
            ])
            query = json.loads(result.stdout)
            binary_result = invoke(modules + reasons + [
                "-query-module-rebuild-info",
                "-fmodule-rebuild-query-snapshot=" + str(case / "old.bin"),
                str(user),
            ])
            assert json.loads(binary_result.stdout) == query, (
                name, query, binary_result.stdout)
            needs_rebuild = version == "new" and expected.get("rebuild", True)
            assert query["needs_rebuild"] == needs_rebuild, (name, query)
            if reasons and needs_rebuild and "decl_kind" in expected:
                kinds = expected["decl_kind"]
                if isinstance(kinds, str):
                    kinds = [kinds]
                assert any(reason.get("decl_kind") in kinds
                           for reason in query["reasons"]), (name, query)

    if expected.get("same_ir"):
        assert (case / "old.ll").read_text() == (case / "new.ll").read_text(), name

print("All rebuild decisions matched the compilation results.")
