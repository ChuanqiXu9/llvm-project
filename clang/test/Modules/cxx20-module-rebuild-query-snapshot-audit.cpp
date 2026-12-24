// RUN: split-file %s %t
// RUN: %python %t/test.py %clang %t
// REQUIRES: x86-registered-target

//--- test.py
import copy
import json
from pathlib import Path
import subprocess
import sys

clang, directory = sys.argv[1:]
root = Path(directory)
common = [clang, '-cc1', '-triple', 'x86_64-unknown-linux-gnu', '-std=c++20',
          '-fmodules-embed-all-files']
def run(args):
    p = subprocess.run(common + args, capture_output=True, text=True)
    assert p.returncode == 0, (args, p.stdout, p.stderr)
    return p

def module(name, source, tag):
    src, pcm = root / (tag + '.cppm'), root / (tag + '.pcm')
    src.write_text('export module ' + name + ';\n' + source)
    run(['-emit-module-interface', str(src), '-o', str(pcm)])
    return '-fmodule-file=' + name + '=' + str(pcm)

m = module('M', 'export inline int f(long) { return 1; }', 'm')
n = module('N', '', 'n')
empty = [module('E' + str(i), '', 'e' + str(i)) for i in range(12)]
user, snapshot = root / 'user.cpp', root / 'snapshot.json'
user.write_text('import M;\nimport N;\n' +
                ''.join('import E' + str(i) + ';\n' for i in range(12)) +
                'int use() { return f(1); }\n' +
                ''.join('int local' + str(i) + ';\n' for i in range(100)))
run([m, n] + empty + ['-emit-llvm', str(user), '-o', str(root / 'old.ll'),
                     '-ftu-snapshot-format=json', '-ftu-snapshot-output=' + str(snapshot)])
data = json.loads(snapshot.read_text())
assert len(data['modules']) == 14
assert not data['macro_deps']
assert 'macro_absences' not in data
assert all(d['module_unit'] == '' and 'lookup' in d
           for d in data['decl_deps'] if d['kind'] == 'overload_name')

def query(flags, path=snapshot, extra=[]):
    return run(flags + extra + ['-query-module-rebuild-info', str(user),
                              '-fmodule-rebuild-query-snapshot=' + str(path)])

# All trusted hints bypass PCM reads, even with overload dependencies.
hints = root / 'hints.json'
hints.write_text(json.dumps({'version': 1, 'unchanged_modules':
                             [m['name'] for m in data['modules']]}))
for reasons in [[], ['-fmodule-rebuild-query-reasons']]:
    p = query([m, n] + empty, extra=reasons + ['-Rmodule-import',
              '-fmodule-rebuild-query-unchanged-modules=' + str(hints)])
    assert not json.loads(p.stdout)['needs_rebuild'], p.stdout
    assert 'remark: importing module' not in p.stderr, p.stderr

# A cheap declaration mismatch returns before loading an unrelated bad PCM.
user.write_text('import M;\nimport N;\nint use() { return f(1); }')
run([m, n, '-emit-llvm', str(user), '-o', str(root / 'before.ll'),
     '-ftu-snapshot-format=json', '-ftu-snapshot-output=' + str(root / 'before.json')])
changed = module('M', 'export inline int f(long) { return 9; }', 'changed')
bad = root / 'bad.pcm'
bad.write_text('invalid PCM')
p = query([changed, '-fmodule-file=N=' + str(bad)], root / 'before.json',
          ['-Rmodule-import'])
assert json.loads(p.stdout)['needs_rebuild']
assert "importing module 'N'" not in p.stderr, p.stderr

# Malformed snapshots cannot silently become an empty dependency set.
valid = {'version': 2, 'serialized_asts': [], 'modules': [], 'decl_deps': [], 'macro_deps': []}
invalid = [{'version': 1}]
for version in [-1, 4294967297, '1']:
    invalid.append(dict(valid, version=version))
for key in ['modules', 'decl_deps', 'macro_deps']:
    for value in [None, {}, 1, 'bad']:
        d = copy.deepcopy(valid)
        d[key] = value
        invalid.append(d)
    d = copy.deepcopy(valid)
    del d[key]
    invalid.append(d)
for dep in [{}, {'identity': 'bad', 'impact': 'bad'},
            {'identity': '0x1', 'impact': '0x1', 'module_unit': 'M',
             'kind': 'function', 'source': 'unknown'}]:
    d = copy.deepcopy(valid)
    d['decl_deps'] = [dep]
    invalid.append(d)
d = copy.deepcopy(valid)
d.update(macro_scopes=[['missing']], macro_absences=[])
invalid.append(d)
d = copy.deepcopy(valid)
d.update(macro_scopes=[], macro_absences=[{'identity': 'X', 'scope': 0,
                                         'kind': 'expansion'}])
invalid.append(d)
for i, contents in enumerate(invalid):
    path = root / ('invalid-' + str(i) + '.json')
    path.write_text(json.dumps(contents))
    p = query([], path, ['-fmodule-rebuild-query-reasons'])
    result = json.loads(p.stdout)
    assert result['needs_rebuild'], (contents, result)
    assert result['reasons'][0]['detail'] == 'snapshot-load-failed', result
