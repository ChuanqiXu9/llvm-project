// REQUIRES: x86-registered-target
// RUN: split-file %s %t
// RUN: %python %t/test.py %clang %t

//--- test.py
import json
from itertools import product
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


for reduced, encoding, mixed in product([False, True], ['json', 'bitstream'],
                                        [False, True]):
    def module(name, body, imports=()):
        source = root / (name + '.cppm')
        pcm = source.with_suffix('.pcm')
        source.write_text('export module ' + name + ';\n' + body)
        run(list(imports) + [str(source), '-o', str(pcm),
            '-emit-reduced-module-interface' if reduced else '-emit-module-interface'])
        # Both providers exceed the cost threshold, including when A is hinted.
        pcm.write_bytes(pcm.read_bytes() + b'\0' * (4 * 1024 * 1024))
        return '-fmodule-file=' + name + '=' + str(pcm)

    a = module('A', 'export template<class T> inline constexpr int v=1; '
               'export template<class T> inline constexpr int w=1; '
               'export template<class T> inline constexpr int x=1; '
               'export namespace N { constexpr int pick(...) { return 0; } }')
    b = module('B', 'import A;\nexport struct Record {};', [a])
    user, snapshot = root / 'use.cpp', root / 'use.snapshot'
    user.write_text('import A;\nimport B;\nint use() { constexpr int n = '
                    'v<int> + w<int> + x<int>' +
                    (' + N::pick(1)' if mixed else '') + '; return n; }')
    run([a, b, str(user), '-emit-llvm', '-o', str(root / 'original.ll'),
         '-ftu-snapshot-format=' + encoding,
         '-ftu-snapshot-output=' + str(snapshot)])
    if encoding == 'json':
        proof = json.loads(snapshot.read_text())['lookup_inputs']
        assert len(proof['selections']) > 2, proof
        assert bool(proof['observations']) == mixed, proof
    hints = root / 'hints.json'
    hints.write_text(json.dumps(dict(version=1, unchanged_modules=['A'])))

    cases = [
        (None, 3),  # Reuse the exact original PCMs, without rebuilding providers.
        ('', 3),
        ('export struct Unrelated {};', 3),
        ('export template<> inline constexpr int v<char> = 2;', 3),
        ('export template<> inline constexpr int v<int> = 2;', 4),
        ('export namespace N { constexpr int pick(int) { return 5; } }',
         8 if mixed else 3),
    ]
    for addition, value in cases:
        if addition is not None:
            b = module('B', 'import A;\nexport struct Record {}; ' + addition, [a])
        ir = root / 'current.ll'
        run([a, b, str(user), '-emit-llvm', '-o', str(ir)])
        assert 'ret i32 ' + str(value) in ir.read_text(), ir.read_text()
        for hinted, reasons in product([False, True], repeat=2):
            trace = root / 'query-trace.json'
            result = run([a, b, str(user), '-query-module-rebuild-info',
                          '-fmodule-rebuild-query-snapshot=' + str(snapshot),
                          '-ftime-trace=' + str(trace), '-ftime-trace-granularity=0'] +
                         (['-fmodule-rebuild-query-unchanged-modules=' + str(hints)]
                          if hinted else []) +
                         (['-fmodule-rebuild-query-reasons'] if reasons else []))
            assert json.loads(result.stdout)['needs_rebuild'] == (value != 3), (
                reduced, encoding, mixed, hinted, reasons, addition, result.stdout)
            events = json.loads(trace.read_text())['traceEvents']
            compared = any(e['name'] == 'Compare Template Selections' for e in events)
            if addition is None:
                # Exact unchanged mixed inputs use byte proofs directly. A hint
                # can omit A from the reader, so its signature is unavailable.
                assert compared == (not mixed or hinted), events
            elif not mixed or value != 3:
                assert compared, events
