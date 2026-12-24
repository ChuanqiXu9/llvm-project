// Consumer-context lookup must not expand into lookup names x imported modules.
// RUN: split-file %s %t
// RUN: %python %t/test.py %clang %t
// REQUIRES: x86-registered-target

//--- test.py
import json
from pathlib import Path
import subprocess
import sys

clang, directory = sys.argv[1:]
root = Path(directory)
common = [clang, '-cc1', '-triple', 'x86_64-unknown-linux-gnu', '-std=c++20',
          '-fmodules-embed-all-files']

def run(args):
    result = subprocess.run(common + args, capture_output=True, text=True)
    assert result.returncode == 0, (args, result.stdout, result.stderr)
    return result.stdout

def module(name, source, tag):
    src = root / (tag + '.cppm')
    pcm = root / (tag + '.pcm')
    src.write_text('export module ' + name + ';\n' + source)
    run(['-emit-module-interface', str(src), '-o', str(pcm)])
    return '-fmodule-file=' + name + '=' + str(pcm)

m = module('M', 'export namespace A { inline int f(long) { return 1; } }', 'm')
n = module('N', '', 'n')
empty = [module('E' + str(i), '', 'e' + str(i)) for i in range(12)]
user = root / 'user.cpp'
user.write_text('import M;\nimport N;\n' +
                ''.join('import E' + str(i) + ';\n' for i in range(12)) +
                # Local/textual calls used to create empty rows in every BMI.
                ''.join('int local' + str(i) + '() { return 0; }\n' for i in range(40)) +
                'int use() { return A::f(1) + A::f(2)' +
                ''.join(' + local' + str(i) + '()' for i in range(40)) + '; }')
snapshot = root / 'old.json'
run([m, n] + empty + ['-emit-llvm', str(user), '-o', str(root / 'old.ll'),
                     '-ftu-snapshot-format=json', '-ftu-snapshot-output=' + str(snapshot)])
data = json.loads(snapshot.read_text())
assert data['version'] == 2
lookups = [d for d in data['decl_deps'] if d['kind'] == 'overload_set']
assert len(lookups) == 1, lookups
anchor = lookups[0]
assert anchor['module_unit'] == 'M'
assert any(d['kind'] == 'function' and d['identity'] == anchor['identity']
           for d in data['decl_deps']), data
assert len([d for d in data['decl_deps'] if d['kind'] == 'overload_name']) == 40
assert len(json.dumps(data['decl_deps'])) < 15000, data['decl_deps']
hints = root / 'unchanged.json'
hints.write_text(json.dumps({'version': 1, 'unchanged_modules': ['M']}))

def query(modules, expected, path=snapshot):
    for reasons in [[], ['-fmodule-rebuild-query-reasons']]:
        # Hints are trusted: never claim M is unchanged when replacing M.
        options = [[], ['-fmodule-rebuild-query-unchanged-modules=' + str(hints)]] if modules[0] == m else [[]]
        for unchanged in options:
            result = json.loads(run(modules + empty + reasons + unchanged + [
                '-fmodules', '-query-module-rebuild-info', str(user),
                '-fmodule-rebuild-query-snapshot=' + str(path)]))
            assert result['needs_rebuild'] == expected, result
            if reasons and expected and path == snapshot:
                assert any(r.get('decl_kind') == 'overload_set'
                           for r in result['reasons']), result

query([m, n], False)
# N previously contributed no candidate. M's unchanged hint cannot skip lookup.
added = module('N', 'export namespace A { inline int f(int) { return 2; } }', 'added')
query([m, added], True)
# A non-exported or unrelated overload does not enter A::f's candidate set.
private = module('N', 'namespace A { int f(int) { return 2; } }', 'private')
query([m, private], False)
unrelated = module('N', 'export namespace B { int f(int) { return 2; } }', 'unrelated')
query([m, unrelated], False)
# Changing a non-selected candidate's body leaves the aggregate unchanged.
other = module('N', 'export namespace A { inline int f(double) { return 2; } }', 'other')
user.write_text('import M;\nimport N;\nint use() { return A::f(1L); }')
body_snapshot = root / 'body.json'
run([m, other] + ['-emit-llvm', str(user), '-o', str(root / 'body.ll'),
                 '-ftu-snapshot-format=json', '-ftu-snapshot-output=' + str(body_snapshot)])
changed_body = module('N', 'export namespace A { inline int f(double) { return 99; } }', 'body')
query([m, changed_body], False, body_snapshot)
query([m, n], True, body_snapshot)
# A changed selected body remains covered by the ordinary declaration dep.
selected_body = module('M', 'export namespace A { inline int f(long) { return 9; } }', 'selected')
query([selected_body, other], True, body_snapshot)
