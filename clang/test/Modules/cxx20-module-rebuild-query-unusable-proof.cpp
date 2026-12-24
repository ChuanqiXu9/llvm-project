// REQUIRES: x86-registered-target
// RUN: split-file %s %t
// RUN: %python %t/test.py %clang %t

//--- test.py
import json
from pathlib import Path
import subprocess
import sys

clang, directory = sys.argv[1:]
root = Path(directory)
common = [clang, '-cc1', '-std=c++20', '-triple', 'x86_64-unknown-linux-gnu',
          '-fmodules-embed-all-files']

def run(args):
    p = subprocess.run(common + args, capture_output=True, text=True)
    assert p.returncode == 0, (args, p.stdout, p.stderr)
    return p

for reduced in [False, True]:
    def module(name, body):
        source = root / (name + '.cppm')
        source.write_text('export module ' + name + ';\n' + body)
        pcm = source.with_suffix('.pcm')
        run([str(source), '-o', str(pcm),
             '-emit-reduced-module-interface' if reduced else '-emit-module-interface'])
        if name == 'A':
            # Exercise the large-input path with harmless trailing padding.
            pcm.write_bytes(pcm.read_bytes() + b'\0' * (4 * 1024 * 1024))
        return '-fmodule-file=' + name + '=' + str(pcm)

    for encoding in ['json', 'bitstream']:
        a = module('A', 'export namespace N { int pick(...); }\n'
                       'export namespace Other { int pick(...); int next(...); }\n'
                       'export struct ARecord {};')
        b = module('B', 'export struct BRecord {};')
        user = root / 'use.cpp'
        user.write_text('import A;\nimport B;\nint use() { '
                        'return N::pick(1) + Other::pick(2) + Other::next(3); }')
        snapshot = root / 'use.snapshot'
        run([a, b, str(user), '-emit-llvm', '-o', str(root / 'use.ll'),
             '-ftu-snapshot-format=' + encoding,
             '-ftu-snapshot-output=' + str(snapshot)])
        if encoding == 'json':
            proof = json.loads(snapshot.read_text())['lookup_inputs']
            # Distinct names and qualifiers share the same full-closure scope.
            assert proof['scopes'] == [[0, 1]], proof
            assert len(proof['observations']) >= 3, proof
            assert all(o['scope'] == 0 for o in proof['observations']), proof

        def query(expected, compared, hints=None):
            trace = root / 'query-trace.json'
            result = run([a, b, str(user), '-query-module-rebuild-info',
                          '-fmodule-rebuild-query-snapshot=' + str(snapshot),
                          '-ftime-trace=' + str(trace), '-ftime-trace-granularity=0'] +
                         (['-fmodule-rebuild-query-unchanged-modules=' + str(hints)]
                          if hints else []))
            assert json.loads(result.stdout)['needs_rebuild'] == expected, result.stdout
            events = json.loads(trace.read_text())['traceEvents']
            used = any(e['name'] == 'Compare Snapshot Lookup Signatures' for e in events)
            assert used == compared, (used, compared, events)

        # Equal signatures alone must not bypass the content proof.
        query(False, True)
        # Different bytes defeat a closure-wide proof, but do not imply that
        # the TU must be rebuilt: replay still finds the same overload.
        b = module('B', 'export struct OtherRecord {};')
        query(False, True)
        # Trusted per-module hints retain the original composed-proof path.
        hints = root / 'hints.json'
        hints.write_text(json.dumps(dict(version=1, unchanged_modules=['A'])))
        query(False, False, hints)
        # Adding a better candidate must still be detected by semantic replay.
        b = module('B', 'export struct OtherRecord {};\n'
                       'export namespace N { int pick(int); }')
        query(True, True)
