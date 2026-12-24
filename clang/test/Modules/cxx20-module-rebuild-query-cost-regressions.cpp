// REQUIRES: x86-registered-target
// RUN: split-file %s %t
// RUN: %python %t/test.py %clang %t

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

def module(name, body, imports=[]):
    source = root / (name + '.cppm')
    source.write_text('export module ' + name + ';\n' + body)
    pcm = root / (name + '.pcm')
    run(imports + ['-emit-module-interface', str(source), '-o', str(pcm)])
    return '-fmodule-file=' + name + '=' + str(pcm)

user, snapshot = root / 'user.cpp', root / 'snapshot.json'

# A changed ordinary dependency must short-circuit before the full AST reader
# is created, including an unchanged transitive import of the changed module.
z = module('Z', 'export int unused();')
a = module('A', 'import Z;\nexport inline int chosen() { return 1; }', [z])
original_a_source = (root / 'A.cppm').read_bytes()
original_a_pcm = (root / 'A.pcm').read_bytes()
user.write_text('import A;\nint use() { return chosen(); }')
run([a, z, str(user), '-emit-llvm', '-o', str(root / 'old.ll'),
     '-ftu-snapshot-format=json', '-ftu-snapshot-output=' + str(snapshot)])
data = json.loads(snapshot.read_text())
assert any(d['kind'].startswith('overload') for d in data['decl_deps'])
hints = root / 'hints.json'
hints.write_text(json.dumps({'version': 1, 'unchanged_modules': ['Z']}))
a = module('A', 'import Z;\nexport inline int chosen() { return 2; }', [z])
args = [a, z, str(user), '-query-module-rebuild-info', '-Rmodule-import',
        '-fmodule-rebuild-query-snapshot=' + str(snapshot),
        '-fmodule-rebuild-query-unchanged-modules=' + str(hints)]
p = run(args + ['-print-stats'])
assert json.loads(p.stdout)['needs_rebuild']
assert "importing module 'Z'" not in p.stderr, p.stderr
assert '0 loaded SLocEntries allocated' in p.stderr, p.stderr
# Diagnostic mode still performs overload comparisons with a full reader.
p = run(args + ['-fmodule-rebuild-query-reasons'])
assert json.loads(p.stdout)['needs_rebuild']
assert "importing module 'Z'" in p.stderr, p.stderr
assert p.stderr.count("importing module 'A'") == 2, p.stderr
assert p.stderr.count("importing module 'Z'") == 1, p.stderr
# Byte-identical unhinted inputs compose with hints without loading Z.
# Restore the original bytes: this tests query cost, not whether recompiling
# identical source produces a byte-identical PCM in every compiler build.
(root / 'A.cppm').write_bytes(original_a_source)
(root / 'A.pcm').write_bytes(original_a_pcm)
p = run(args)
assert not json.loads(p.stdout)['needs_rebuild'], p.stdout
assert "importing module 'Z'" not in p.stderr, p.stderr
# Reasons queries also compose the evidence, including the -fmodules path
# where frontend setup creates the reader before ExecuteAction.
for extra in [[], ['-fmodules']]:
    p = run(args + ['-fmodule-rebuild-query-reasons'] + extra)
    assert not json.loads(p.stdout)['needs_rebuild'], p.stdout
    assert p.stderr.count("importing module 'A'") == 1, p.stderr
    assert "importing module 'Z'" not in p.stderr, p.stderr

# Standard C++20 named modules do not export macros, so snapshots omit macro
# absence tracking for plain modules.
plain = module('Plain', '#define UNUSED 1\nexport int plain();')
user.write_text('import Plain;\n' +
                ''.join('int local_' + str(i) + ';\n' for i in range(1000)) +
                '#if defined(UNUSED) || MISSING\n#error unexpected macro\n#endif\n')
run([plain, str(user), '-emit-llvm', '-o', str(root / 'plain.ll'),
     '-ftu-snapshot-format=json', '-ftu-snapshot-output=' + str(snapshot)])
data = json.loads(snapshot.read_text())
assert data['modules'] == [{'name': 'Plain', 'no_exported_macros': True}], data
assert data['macro_deps'] == [], data
assert 'macro_absences' not in data, data
assert 'macro_scopes' not in data, data
assert 'macro_modules' not in data, data
p = run([plain, str(user), '-query-module-rebuild-info',
         '-fmodule-rebuild-query-snapshot=' + str(snapshot)])
assert not json.loads(p.stdout)['needs_rebuild'], p.stdout

# Reject a malformed module-level observation before taking query fast paths.
invalid = copy.deepcopy(data)
invalid['modules'][0]['no_exported_macros'] = 'true'
snapshot.write_text(json.dumps(invalid))
p = run([plain, str(user), '-query-module-rebuild-info',
         '-fmodule-rebuild-query-reasons',
         '-fmodule-rebuild-query-snapshot=' + str(snapshot)])
assert json.loads(p.stdout)['reasons'][0]['detail'] == 'snapshot-load-failed'
