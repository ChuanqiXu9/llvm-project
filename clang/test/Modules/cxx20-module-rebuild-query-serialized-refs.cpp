// REQUIRES: x86-registered-target
// RUN: split-file %s %t
// RUN: %python %t/test.py %clang %t

//--- test.py
import copy
import json
from pathlib import Path
import struct
import subprocess
import sys

clang, directory = sys.argv[1:]
root = Path(directory).resolve()
common = [clang, '-cc1', '-triple', 'x86_64-unknown-linux-gnu', '-std=c++20',
          '-fmodules-embed-all-files']

def run(args, success=True):
    p = subprocess.run(common + list(map(str, args)), cwd=root,
                       capture_output=True, text=True)
    assert (p.returncode == 0) == success, (args, p.stdout, p.stderr)
    return p

def write(name, text):
    p = root / name
    p.write_text(text)
    return p

def build(name, stem, body, imports=(), flags=(), snapshot=False, gmf=False):
    prefix = 'module;\n#include "f.h"\n' if gmf else ''
    src = write(stem + '.cppm', prefix + 'export module ' + name + ';\n' + body)
    pcm = root / (stem + '.pcm')
    extra = ['-ftu-snapshot-format=json', '-ftu-snapshot-output=' + stem + '.json'] if snapshot else []
    action = '-emit-reduced-module-interface' if flags else '-emit-module-interface'
    run([action, src, '-o', pcm, *imports, *flags, *extra])
    return '-fmodule-file=' + name + '=' + str(pcm)

def query(data, imports, expected, kind=None, hints=None):
    write('query.json', json.dumps(data))
    extra = []
    if hints is not None:
        write('hints.json', json.dumps({'version': 1, 'unchanged_modules': hints}))
        extra = ['-fmodule-rebuild-query-unchanged-modules=hints.json']
    for reasons in [[], ['-fmodule-rebuild-query-reasons']]:
        result = run(['-query-module-rebuild-info',
                      '-fmodule-rebuild-query-snapshot=query.json',
                      *imports, *extra, *reasons, 'query.cpp'])
        value = json.loads(result.stdout)
        assert value['needs_rebuild'] == expected, value
        if reasons and kind:
            assert any(r['kind'] == kind for r in value['reasons']), value

write('query.cpp', '')
write('f.h', 'int f();')
for suffix, flags in [('full', []), ('reduced', ['-fmodules-reduced-bmi'])]:
    a = build('P:A', suffix + '-a', 'export using ::f;', flags=flags, gmf=True)
    b = build('P:B', suffix + '-b', '', flags=flags)
    p = build('P', suffix + '-p',
              'export import :A;\nexport import :B;\n'
              'export inline int call() { return f(); }', [a, b], flags, True)
    original = json.loads((root / (suffix + '-p.json')).read_text())
    assert original['version'] == 2
    assert len(original['serialized_asts']) == 1
    artifact = original['serialized_asts'][0]
    assert artifact['path'] == suffix + '-p.pcm'
    binary = (root / artifact['path']).read_bytes()
    blob = binary[artifact['offset']:artifact['offset'] + artifact['size']]
    schema, groups = struct.unpack_from('<II', blob)
    assert schema == 1 and groups > 0
    query(original, [a, b], False)
    # No dependency PCM may be opened when all providers are trusted unchanged,
    # including snapshots with overload replay recipes. The output still exists.
    bogus = write('bogus.pcm', 'must not be imported')
    query(original, ['-fmodule-file=P:A=' + str(bogus),
                     '-fmodule-file=P:B=' + str(bogus)], False,
          hints=['P:A', 'P:B'])

    # Isolate the serialized-reference guard from semantic observations and
    # lookup replay: these are real references emitted by the writer, even
    # when no corresponding semantic dependency was collected.
    isolated = copy.deepcopy(original)
    isolated['decl_deps'] = []
    isolated.pop('lookup_inputs', None)
    query(isolated, [a, b], False)
    query(isolated, [a, b], False, hints=['P:A', 'P:B'])

    empty_a = build('P:A', suffix + '-empty-a', '', flags=flags)
    # A proof cannot waive reference checks for changed providers. A stale
    # binding (here caused by editing the dependency list) must also fall back
    # to checking actual references, even if the recorded provider hashes match.
    query(original, [empty_a, b], True)
    stale_proof = copy.deepcopy(original)
    stale_proof['decl_deps'] = []
    query(stale_proof, [a, b], False)
    query(stale_proof, [empty_a, b], True, 'serialized-decl-missing')
    query(isolated, [empty_a, b], True, 'serialized-decl-missing')
    query(isolated, [empty_a, b], True, 'serialized-decl-missing', hints=['P:B'])
    # Reusing this exact old PCM really does fail to resolve its reference.
    use = write('use.cpp', 'import P;\nint use() { return call(); }')
    failed = run(['-emit-llvm', use, '-o', root / 'use.ll', p, empty_a, b], False)
    assert 'Failed to find DeclInfo with hash' in failed.stderr, failed.stderr

    # A header function supplied by another GMF must remain resolvable; its
    # hash must not encode which partition happened to supply the header copy.
    moved_b = build('P:B', suffix + '-moved-b', 'export using ::f;', flags=flags, gmf=True)
    query(isolated, [empty_a, moved_b], False)
    run(['-emit-llvm', use, '-o', root / 'use.ll', p, empty_a, moved_b])

    # Even trusted unchanged-provider hints cannot waive artifact validation.
    for field, value in [('contents', '0' * 64), ('offset', len(binary)),
                         ('size', len(binary) + 1), ('path', 'missing.pcm')]:
        bad = copy.deepcopy(isolated)
        bad['serialized_asts'][0][field] = value
        query(bad, [a, b], True, 'query-error', hints=['P:A', 'P:B'])
    bad = copy.deepcopy(isolated)
    bad.pop('serialized_asts')
    query(bad, [a, b], True, 'query-error', hints=['P:A', 'P:B'])
    bad = copy.deepcopy(isolated)
    bad['version'] = 1
    query(bad, [a, b], True, hints=['P:A', 'P:B'])
    artifact_path = root / artifact['path']
    artifact_path.write_bytes(binary[:-1])
    query(original, [a, b], True, 'query-error')
    query(isolated, [a, b], True, 'query-error', hints=['P:A', 'P:B'])
    artifact_path.write_bytes(binary)
    lower = copy.deepcopy(isolated)
    lower['serialized_asts'][0]['contents'] = artifact['contents'].lower()
    query(lower, [a, b], False)

# A single frontend invocation may emit both full and reduced PCM outputs.
a = build('M', 'dual-m', 'export int f();')
source = write('dual.cppm', 'export module Dual;\nimport M;\n'
               'export inline int call() { return f(); }')
run(['-emit-module-interface', source, '-o', 'dual-full.pcm',
     '-fmodules-reduced-bmi', '-fmodule-output=dual-reduced.pcm', a,
     '-ftu-snapshot-format=json', '-ftu-snapshot-output=dual.json'])
dual = json.loads((root / 'dual.json').read_text())
assert {x['path'] for x in dual['serialized_asts']} == {
    'dual-full.pcm', 'dual-reduced.pcm'}
query(dual, [a], False)
for index in range(2):
    bad = copy.deepcopy(dual)
    bad['serialized_asts'][index]['contents'] = '0' * 64
    query(bad, [a], True, 'query-error')

# Code generation plus -fmodule-output emits a single reduced BMI artifact.
run(['-emit-obj', source, '-o', 'dual.o', '-fmodules-reduced-bmi',
     '-fmodule-output=codegen.pcm', a, '-ftu-snapshot-format=json', '-ftu-snapshot-output=codegen.json'])
codegen = json.loads((root / 'codegen.json').read_text())
assert len(codegen['serialized_asts']) == 1
query(codegen, [a], False)
print('Serialized references checked in full, reduced and codegen PCMs.')
