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
    assert p.returncode == 0, p.stdout + p.stderr
    return p

def module(name, suffix, text, imports=()):
    source = root / (name + suffix + '.cppm')
    pcm = root / (name + suffix + '.pcm')
    source.write_text('export module ' + name + ';\n' + text)
    run(list(imports) + ['-emit-module-interface', str(source), '-o', str(pcm)])
    return '-fmodule-file=' + name + '=' + str(pcm), pcm

old_text = 'export namespace N { struct Base {}; struct Derived : Base {}; int pick(...); }'
a, apcm = module('A', 'old', old_text)
# Harmless trailing bytes let us change contents without changing the embedded
# signature or file size. A signature match alone must never establish equality.
padding = b'lookup-input-proof-trailer'
apcm.write_bytes(apcm.read_bytes() + padding)
b, bpcm = module('B', 'old', 'export import A;', [a])
user = root / 'user.cpp'
user.write_text('import B;\nusing namespace N; '
                'template<class T> constexpr bool has = requires { T::value; }; '
                'bool use() { return has<Derived>; } int call() { return pick(1); }')
snapshot = root / 'snapshot.json'
run([a, b, '-emit-llvm', str(user), '-o', str(root / 'user.ll'),
     '-ftu-snapshot-format=json', '-ftu-snapshot-output=' + str(snapshot)])
data = json.loads(snapshot.read_text())
assert data['lookup_inputs']['version'] == 3, data
assert len(data['lookup_inputs']['contents']) == 64, data

# Observe loading without adding a test-only compiler option. Fast boolean
# queries import each PCM once; full replay constructs a second reader.
def query(modules, expected, full=False, path=snapshot, reasons=False):
    args = list(modules) + ['-query-module-rebuild-info', '-Rmodule-import',
                           '-fmodule-rebuild-query-snapshot=' + str(path), str(user)]
    if reasons:
        args += ['-fmodule-rebuild-query-reasons']
    p = run(args)
    result = json.loads(p.stdout)
    assert result['needs_rebuild'] == expected, (result, p.stderr)
    imports = p.stderr.count("importing module 'A' from")
    assert imports == (2 if full else 1), p.stderr
    return result

query([a, b], False)
# Reasons can use the same proof when no observation changed.
query([a, b], False, reasons=True)

# Bazel moves the snapshot and output PCM out of the compile sandbox. The
# lookup proof must survive relocation, but still validate the PCM contents.
interface = root / 'C.cppm'
interface.write_text('export module C;\nimport A;\n'
                     'export inline int call() { return N::pick(1); }')
for fmt in ['json', 'bitstream']:
    moved = root / (fmt + '-moved')
    moved.mkdir(exist_ok=True)
    run([a, '-emit-module-interface', str(interface),
         '-o', str(root / 'C.pcm'), '-ftu-snapshot-format=' + fmt,
         '-ftu-snapshot-output=' + str(root / 'C.snapshot')])
    (root / 'C.pcm').replace(moved / 'C.pcm')
    (root / 'C.snapshot').replace(moved / 'snapshot')
    query([a], False, path=moved / 'snapshot')
    query([a], False, path=moved / 'snapshot', reasons=True)
    (moved / 'C.pcm').write_bytes(b'corrupt')
    result = query([a], True, path=moved / 'snapshot', reasons=True)
    assert any(r['kind'] == 'query-error' for r in result['reasons']), result

# Old snapshots and unusable proofs fall back, rather than waiving observations.
for proof in [None, {}, {'version': 99, **{k: v for k, v in data['lookup_inputs'].items()
                                      if k != 'version'}},
              {'version': 1, 'signatures': data['lookup_inputs']['signatures'],
               'contents': data['lookup_inputs']['contents']},
              {**data['lookup_inputs'], 'contents': 'invalid'},
              {**data['lookup_inputs'], 'signatures': '0' * 64},
              {**data['lookup_inputs'], 'contents': '0' * 64}]:
    changed = copy.deepcopy(data)
    changed.pop('lookup_inputs')
    if proof is not None:
        changed['lookup_inputs'] = proof
    path = root / 'fallback.json'
    path.write_text(json.dumps(changed))
    query([a, b], False, full=True, path=path)

# The proof is bound to recipes and impacts, not just the module list.
changed = copy.deepcopy(data)
dep = next(d for d in changed['decl_deps'] if d['kind'] == 'member_lookup')
dep['impact'] = hex(int(dep['impact'], 16) ^ 1)
path = root / 'edited.json'
path.write_text(json.dumps(changed))
query([a, b], True, full=True, path=path)
query([a, b], True, full=True, path=path, reasons=True)

# Canonical normalization is shared by proof production and verification.
reordered = copy.deepcopy(data)
reordered['modules'].reverse()
reordered['decl_deps'].reverse()
path = root / 'reordered.json'
path.write_text(json.dumps(reordered))
query([a, b], False, path=path)

# Persisted cycles still stop before opening any PCM, even with an old proof.
cycle = copy.deepcopy(data)
cycle['decl_deps'][0]['impact'] = '0xffffffffffffffff'
path = root / 'cycle.json'
path.write_text(json.dumps(cycle))
p = run([a, b, '-query-module-rebuild-info', '-Rmodule-import',
         '-fmodule-rebuild-query-snapshot=' + str(path), str(user)])
assert json.loads(p.stdout)['needs_rebuild']
assert 'importing module' not in p.stderr, p.stderr

# Same size and embedded signature, different bytes: perform full replay.
original = apcm.read_bytes()
apcm.write_bytes(original[:-1] + b'X')
query([a, b], False, full=True)
apcm.write_bytes(original)
query([a, b], False)

# Unrelated changes still fall back, while genuinely changed lookup inputs must
# invalidate. In particular the unchanged Derived owner cannot waive its base.
for suffix, text, expected in [
    ('unrelated', old_text.replace('struct Base {}',
                                  'struct Base { static constexpr int other = 1; }'), False),
    ('member', old_text.replace('struct Base {}',
                               'struct Base { static constexpr int value = 1; }'), True),
    ('overload', old_text.replace('int pick(...);',
                                 'int pick(...); int pick(int);'), True),
]:
    current, _ = module('A', suffix, text)
    query([current, b], expected, full=True)
    query([current, b], expected, full=True, reasons=True)

# A new recursively imported module cannot be omitted from the proof's closure.
c, _ = module('C', 'new', 'export int unrelated();')
new_b, _ = module('B', 'new', 'export import A;\nimport C;', [a, c])
query([a, new_b, c], False, full=True)
query([a, new_b, c], False, full=True, reasons=True)

# PCH inputs are outside this proof protocol. They must not be silently omitted
# when recording the closure, even if every named module has a usable buffer.
prefix, pch = root / 'prefix.h', root / 'prefix.pch'
prefix.write_text('import B;')
run([a, b, '-x', 'c++-header', '-emit-pch', str(prefix), '-o', str(pch)])
pch_snapshot = root / 'pch.json'
run([a, b, '-include-pch', str(pch), '-emit-llvm', str(user),
     '-o', str(root / 'pch.ll'), '-ftu-snapshot-format=json', '-ftu-snapshot-output=' + str(pch_snapshot)])
assert 'lookup_inputs' not in json.loads(pch_snapshot.read_text())
