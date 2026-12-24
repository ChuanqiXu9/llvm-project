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
common = [clang, '-std=c++20', '-fno-exceptions', '-target', 'x86_64-unknown-linux-gnu']

def run(args, success=True):
    p = subprocess.run(common + args, capture_output=True, text=True)
    assert (p.returncode == 0) == success, (args, p.stdout, p.stderr)
    return p

bad = run(['-fsyntax-only', str(root/'use.cpp'),
           '-ftu-snapshot-format=invalid'], success=False)
assert 'invalid' in bad.stderr and 'ftu-snapshot-format' in bad.stderr
for reduced in [False, True]:
    pcm = root/'A.pcm'
    module = root/'A.cppm'
    module.write_text('export module A;\nexport int pick(...);\n'
                      'export template<class T> struct Box { static constexpr int n=1; };\n')
    imports = ['-fmodule-file=A='+str(pcm)]
    def build_module():
        run(['--precompile-reduced-bmi' if reduced else '--precompile',
             str(module), '-o', str(pcm)])
    build_module()
    paths = []
    # Both flags are forwarded by the driver, with last-option-wins semantics.
    # A .json suffix must not override the default binary format.
    for name, options, is_json in [
        ('default.json', [], False),
        ('explicit.data', ['-ftu-snapshot-format=bitstream'], False),
        ('text.data', ['-ftu-snapshot-format=json'], True),
        ('last.data', ['-ftu-snapshot-format=bitstream', '-ftu-snapshot-format=json'], True),
    ]:
        path = root/name
        run(imports + options + ['-c', str(root/'use.cpp'), '-o', str(root/'use.o'),
                                '-ftu-snapshot-output='+str(path)])
        if is_json:
            assert json.loads(path.read_text())['lookup_inputs']['version'] == 3
        else:
            assert path.read_bytes().startswith(b'CTUS')
        paths.append(path)
    assert paths[0].read_bytes() == paths[1].read_bytes()
    hints = root/'unchanged.json'
    hints.write_text(json.dumps(dict(version=1, unchanged_modules=['A'])))
    def query(path, unchanged=False, reasons=False):
        return run(imports + ['-query-module-rebuild-info', str(root/'use.cpp'),
                             '-fmodule-rebuild-query-snapshot='+str(path),
                             '-Rmodule-import', '-Xclang', '-print-stats'] +
                   (['-fmodule-rebuild-query-unchanged-modules='+str(hints)] if unchanged else []) +
                   (['-fmodule-rebuild-query-reasons'] if reasons else []))
    for unchanged in [False, True]:
        for reasons in [False, True]:
            for path in paths:
                p = query(path, unchanged, reasons)
                assert not json.loads(p.stdout)['needs_rebuild'], p.stdout
                assert '0 loaded SLocEntries allocated' in p.stderr, p.stderr
                if unchanged:
                    assert 'importing module' not in p.stderr, p.stderr
    original = paths[0].read_bytes()
    broken = root/'broken'
    for data in [original[:4], original[:len(original)//2], original[:-1],
                 original + b'\0\0\0\0', original.replace(b'pick', b'pock', 1)]:
        assert data != original
        broken.write_bytes(data)
        assert json.loads(query(broken, True).stdout)['needs_rebuild']
    module.write_text('export module A;\nexport int pick(int);\n'
                      'export template<class T> struct Box { static constexpr int n=1; };\n')
    build_module()
    results = [json.loads(query(path, reasons=True).stdout) for path in paths]
    assert all(r == results[0] and r['needs_rebuild'] for r in results), results

//--- use.cpp
import A;
int use() { return pick(1) + Box<int>::n; }
