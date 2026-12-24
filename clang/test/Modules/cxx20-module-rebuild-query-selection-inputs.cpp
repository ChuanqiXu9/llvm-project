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


for reduced in [False, True]:
    for encoding, large in product(['json', 'bitstream'], [False, True]):
        def module(name, body, imports=()):
            source = root / (name + '.cppm')
            source.write_text('export module ' + name + ';\n' + body)
            pcm = source.with_suffix('.pcm')
            run(list(imports) + [str(source), '-o', str(pcm),
                '-emit-reduced-module-interface' if reduced
                else '-emit-module-interface'])
            if name == 'A' and large:
                # Harmless padding crosses the hashing cost threshold without
                # requiring thousands of unrelated declarations in this test.
                pcm.write_bytes(pcm.read_bytes() + b'\0' * (4 * 1024 * 1024))
            return '-fmodule-file=' + name + '=' + str(pcm)

        a = module('A', 'export template<class T> inline constexpr int value=1;')
        b = module('B', 'import A;\nexport struct Unrelated {};', [a])
        user = root / 'use.cpp'
        user.write_text('import A;\nimport B;\nint use() { return value<int>; }')
        snapshot = root / 'use.snapshot'
        run([a, b, str(user), '-emit-llvm', '-o', str(root / 'use.ll'),
             '-ftu-snapshot-format=' + encoding,
             '-ftu-snapshot-output=' + str(snapshot)])
        if encoding == 'json':
            data = json.loads(snapshot.read_text())
            assert len(data['lookup_inputs']['selections']) == 2, data
            assert not data['lookup_inputs']['observations'], data

        def query(expected, fast=True, hints=None, path=snapshot):
            trace = root / 'query-trace.json'
            p = run([a, b, str(user), '-query-module-rebuild-info',
                     '-fmodule-rebuild-query-snapshot=' + str(path),
                     '-ftime-trace=' + str(trace), '-ftime-trace-granularity=0'] +
                    (['-fmodule-rebuild-query-unchanged-modules=' + str(hints)]
                     if hints else []))
            assert json.loads(p.stdout)['needs_rebuild'] == expected, p.stdout
            events = json.loads(trace.read_text())['traceEvents']
            # The event measures an attempted comparison, even if a missing
            # schema or cycle later forces fallback. These providers have
            # valid selection indices, so the size threshold determines whether comparison is attempted.
            used = any(e['name'] == 'Compare Template Selections'
                       for e in events)
            assert used == (fast and large), (used, fast, large, p.stdout)
            # Independently compile the consumer against the current modules:
            # the query must detect exactly the tested changes to its value.
            ir = root / 'current.ll'
            run([a, b, str(user), '-emit-llvm', '-o', str(ir)])
            assert ('ret i32 1' not in ir.read_text()) == expected, ir.read_text()

        query(False)
        # A stale binding must not enable the new comparison path.
        if encoding == 'json':
            bad = json.loads(snapshot.read_text())
            bad['lookup_inputs']['contents'] = '0' * 64
            path = root / 'bad.json'
            path.write_text(json.dumps(bad))
            query(False, False, path=path)

        b = module('B', 'import A;\nexport struct ChangedUnrelated {};', [a])
        query(False)
        # Keep composed proofs when hints can avoid opening a provider.
        hints = root / 'hints.json'
        hints.write_text(json.dumps(dict(version=1, unchanged_modules=['A'])))
        query(False, False, hints)
        # Previously absent explicit and partial specializations must still
        # invalidate the query, including additions in an imported provider.
        b = module('B', 'import A;\n'
                   'export template<> inline constexpr int value<char> = 2;', [a])
        query(False)
        b = module('B', 'import A;\n'
                   'export template<> inline constexpr int value<int> = 2;', [a])
        query(True)
        query(True, False, hints)
        b = module('B', 'import A;\nexport template<class T> requires(sizeof(T)==4) '
                   'inline constexpr int value<T> = 3;', [a])
        query(True)
        b = module('B', 'import A;', [a])
        query(False)
