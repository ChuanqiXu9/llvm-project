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
    p = subprocess.run(common + args, text=True, capture_output=True)
    assert p.returncode == 0, p.stdout + p.stderr
    return p.stdout

def module(name, text, suffix, imports=[]):
    source = root / (name + suffix + '.cppm')
    pcm = root / (name + suffix + '.pcm')
    source.write_text('export module ' + name + ';\n' + text)
    run(imports + ['-emit-module-interface', str(source), '-o', str(pcm)])
    return '-fmodule-file=' + name + '=' + str(pcm)

a = module('A', 'export struct Base {};', 'old')
b = module('B', 'export import A;\nexport struct Derived : Base {};', 'old', [a])
user = root / 'user.cpp'
user.write_text('import B;\ntemplate<class T> constexpr bool has=requires { T::vvvvv; };'
                'bool use() { return has<Derived>; }')
snapshot = root / 'old.json'
run([a, b, '-emit-llvm', str(user), '-o', str(root/'old.ll'),
     '-ftu-snapshot-format=json', '-ftu-snapshot-output='+str(snapshot)])
data = json.loads(snapshot.read_text())
lookups = [d for d in data['decl_deps'] if d['kind'] == 'member_lookup']
assert any(d['member_lookup']['record_module'] == 'B' and
           d['member_lookup']['name'] == 'vvvvv' for d in lookups), data
assert len({(d['identity'], d['module_unit'], d['kind']) for d in lookups}) == len(lookups)
hints = root / 'unchanged.json'
hints.write_text(json.dumps({'version': 1, 'unchanged_modules': ['B']}))

def query(modules, expected, path=snapshot, hints_path=None):
    for reasons in [[], ['-fmodule-rebuild-query-reasons']]:
        args = modules + reasons + ['-query-module-rebuild-info',
                '-fmodule-rebuild-query-snapshot='+str(path), str(user)]
        if hints_path:
            args += ['-fmodule-rebuild-query-unchanged-modules='+str(hints_path)]
        result = json.loads(run(args))
        assert result['needs_rebuild'] == expected, result
    return result

query([a, b], False)
a_other = module('A', 'export struct Base { static constexpr int other=43; };', 'other')
a_found = module('A', 'export struct Base { static constexpr int vvvvv=43; };', 'found')
# An unchanged anchor BMI cannot waive observations of names in its bases.
for hint in [None, hints]:
    query([a_other, b], False, hints_path=hint)
    result = query([a_found, b], True, hints_path=hint)
    assert any(r.get('decl_kind') == 'member_lookup' for r in result['reasons']), result

# A clean middle BMI and reuse of the old middle BMI agree for unrelated names.
b_other = module('B', 'export import A;\nexport struct Derived : Base {};', 'other', [a_other])
for middle, suffix in [(b, 'reuse'), (b_other, 'clean')]:
    run([a_other, middle, '-emit-llvm', str(user), '-o', str(root/(suffix+'.ll'))])
assert (root/'reuse.ll').read_text() == (root/'clean.ll').read_text()

# Strict parsing: malformed recipes, wrong identity and wrong physical owner
# must fail closed in both query modes, including with unchanged hints.
lookup_index = next(i for i,d in enumerate(data['decl_deps']) if d['kind']=='member_lookup')
for field, value in [('record_identity', 'bad'), ('record_module', 'A'),
                     ('name', ''), ('operator', 1000), ('lookup_kind', -1),
                     ('unknown', True)]:
    malformed = copy.deepcopy(data)
    malformed['decl_deps'][lookup_index]['member_lookup'][field] = value
    path = root/'malformed.json'
    path.write_text(json.dumps(malformed))
    result = query([a,b], True, path)
    assert result['reasons'][0]['detail'] == 'snapshot-load-failed', result

# A missing current lookup class is failure, not a valid empty lookup result.
a_empty = module('A', '', 'empty')
b_empty = module('B', 'export import A;', 'empty', [a_empty])
query([a_empty, b_empty], True)

# The intermediate producer serializes its subobject-derived type properties,
# even when it only defines Box and emits no uses of Box's special members.
b_box = module('BoxModule', 'export import A;\nexport struct Box { Base b; };', 'old', [a])
box_snapshot = root/'box.json'
run([a, '-emit-module-interface', str(root/'BoxModuleold.cppm'),
     '-o', str(root/'BoxModuleold.pcm'), '-ftu-snapshot-format=json', '-ftu-snapshot-output='+str(box_snapshot)])
query([a], False, box_snapshot)
query([a_other], False, box_snapshot)
a_dtor = module('A', 'export struct Base { ~Base() {} };', 'dtor')
result = query([a_dtor], True, box_snapshot)
assert any(r.get('decl_kind') == 'class_property' for r in result['reasons']), result
