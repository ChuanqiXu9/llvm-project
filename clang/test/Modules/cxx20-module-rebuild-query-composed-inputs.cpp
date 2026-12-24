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
common = [clang, '-cc1', '-std=c++20', '-triple', 'x86_64-unknown-linux-gnu',
          '-fmodules-embed-all-files']

def run(args):
    p = subprocess.run(common + args, capture_output=True, text=True)
    assert p.returncode == 0, (args, p.stdout, p.stderr)
    return p

def module(name, body, imports=(), reduced=False):
    source = root / (name + '.cppm')
    source.write_text('export module ' + name + ';\n' + body)
    pcm = source.with_suffix('.pcm')
    run(list(imports) + [str(source), '-o', str(pcm),
        '-emit-reduced-module-interface' if reduced else '-emit-module-interface'])
    return '-fmodule-file=' + name + '=' + str(pcm)

for reduced in [False, True]:
    a = module('A', 'export namespace N { int pick(...); }\n'
               'export template<class T> struct Box { static constexpr int n=1; };\n'
               'export struct Record { int member; };', reduced=reduced)
    b = module('B', 'export int unrelated();', reduced=reduced)
    user, snapshot, hints = root / 'use.cpp', root / 'snapshot.json', root / 'hints.json'
    user.write_text('import A;\nimport B;\n'
                    'int use(Record r) { return N::pick(1) + Box<int>::n + r.member; }')
    run([a, b, str(user), '-emit-llvm', '-o', str(root / 'use.ll'),
         '-ftu-snapshot-format=json', '-ftu-snapshot-output=' + str(snapshot)])
    original = json.loads(snapshot.read_text())
    proof = original['lookup_inputs']
    assert proof['version'] == 3 and proof['selections'] and proof['observations']
    assert any(d['kind'] == 'member_lookup' for d in original['decl_deps'])
    hints.write_text(json.dumps(dict(version=1, unchanged_modules=['A'])))

    def query(expected=False, ast=False, skip_a=True, use_hints=True):
        p = run([a, b, str(user), '-query-module-rebuild-info', '-Rmodule-import',
                 '-print-stats', '-fmodule-rebuild-query-snapshot=' + str(snapshot)] +
                (['-fmodule-rebuild-query-unchanged-modules=' + str(hints)] if use_hints else []))
        assert json.loads(p.stdout)['needs_rebuild'] == expected, (p.stdout, p.stderr)
        if not ast:
            assert '0 loaded SLocEntries allocated' in p.stderr, p.stderr
        else:
            assert '0 loaded SLocEntries allocated' not in p.stderr, p.stderr
        if skip_a:
            assert "importing module 'A'" not in p.stderr, p.stderr
        return p

    # Per-module byte proofs compose with hints; no global all-unchanged branch.
    query()
    # Both inputs can be hinted even though the snapshot has global selections.
    hints.write_text(json.dumps(dict(version=1, unchanged_modules=['A', 'B'])))
    assert 'importing module' not in query().stderr
    hints.write_text(json.dumps(dict(version=1, unchanged_modules=['A'])))

    # A real byte/API change in an irrelevant provider does not require AST
    # lookup. Test with and without external hints, in both BMI formats.
    b = module('B', 'export int another_unrelated();', reduced=reduced)
    query()
    query(skip_a=False, use_hints=False)

    # A previously absent candidate must invalidate even when the old winner
    # and all of its providers are unchanged. This needs semantic AST replay.
    b = module('B', 'export namespace N { int pick(int); }', reduced=reduced)
    query(expected=True, ast=True, skip_a=False)

    # A using-directive can introduce candidates without declaring pick in B.
    # Imported-declaration updates and structural effects cannot be pruned by
    # absence of the observed name from a local name index.
    b = module('B', 'export namespace Other { int pick(int); }\n'
               'export namespace N { using namespace Other; }', reduced=reduced)
    # Qualified lookup already finds N::pick, so this directive does not add
    # a candidate. It still requires the conservative AST check.
    query(ast=True, skip_a=False)
    b = module('B', 'export namespace Other { int pick(int); }\n'
               'export namespace N { using Other::pick; }', reduced=reduced)
    query(expected=True, ast=True, skip_a=False)

    # Corrupted optimization metadata must fall back, not waive observations.
    b = module('B', 'export int another_unrelated();', reduced=reduced)
    for field in ['modules', 'selections', 'scopes', 'observations']:
        bad = copy.deepcopy(original)
        bad['lookup_inputs'][field] = []
        snapshot.write_text(json.dumps(bad))
        query(ast=True, skip_a=False)
    snapshot.write_text(json.dumps(original))

    # Selection contributions combine unchanged A with B's changed table. A
    # new specialization is found before constructing the full AST reader.
    b = module('B', 'import A;\nexport int unrelated();', [a], reduced)
    run([a, b, str(user), '-emit-llvm', '-o', str(root / 'use.ll'),
         '-ftu-snapshot-format=json', '-ftu-snapshot-output=' + str(snapshot)])
    b = module('B', 'import A;\nexport template<> struct Box<int> {'
               'static constexpr int n=2; };', [a], reduced)
    query(expected=True)

    # Adding an unrelated specialization changes B's bytes but not this
    # argument-specific selection. Other complex lookup checks may still use
    # ASTs; they must continue to agree with the no-hint result.
    b = module('B', 'import A;\nexport template<> struct Box<char> {'
               'static constexpr int n=2; };', [a], reduced)
    query(ast=True, skip_a=False)
    query(ast=True, skip_a=False, use_hints=False)

    # An unchanged derived-class owner cannot waive changes in its base.
    b = module('B', 'export struct Base {};', reduced=reduced)
    a = module('A', 'import B;\nexport struct Derived : Base {};', [b], reduced)
    user.write_text('import A;\nimport B;\n'
                    'template<class T> constexpr bool has = requires { T::value; };\n'
                    'bool use() { return has<Derived>; }')
    run([a, b, str(user), '-emit-llvm', '-o', str(root / 'use.ll'),
         '-ftu-snapshot-format=json', '-ftu-snapshot-output=' + str(snapshot)])
    b = module('B', 'export struct Base { static constexpr int value=1; };',
               reduced=reduced)
    for extra in [[], ['-fmodule-rebuild-query-unchanged-modules=' + str(hints)]]:
        p = run([a, b, str(user), '-query-module-rebuild-info',
                 '-fmodule-rebuild-query-snapshot=' + str(snapshot)] + extra)
        assert json.loads(p.stdout)['needs_rebuild'], p.stdout

# Opaque providers contribute their complete import closure to every name.
# A transparent provider outside that closure contributes only matching names;
# sharing the opaque closure must not omit either kind of contribution.
base = module('Base', 'export int f(); export int g();')
opaque = module('Opaque', 'export import Base;\nexport struct Marker {};', [base])
extra = module('Extra', 'export int f(int);')
unrelated = module('Unrelated', 'export int unused();')
flags = [base, opaque, extra, unrelated]
user.write_text('import Opaque;\nimport Extra;\nimport Unrelated;\n'
                'int use() { return f() + g(); }')
run(flags + [str(user), '-emit-llvm', '-o', str(root / 'use.ll'),
             '-ftu-snapshot-format=json', '-ftu-snapshot-output=' + str(snapshot)])
data = json.loads(snapshot.read_text())
proof = data['lookup_inputs']
names = [m['name'] for m in data['modules']]
for name, expected in [('f', {'Base', 'Opaque', 'Extra'}),
                       ('g', {'Base', 'Opaque'})]:
    observations = [o for o in proof['observations'] if o['name'] == name]
    assert observations, proof
    for o in observations:
        assert {names[i] for i in proof['scopes'][o['scope']]} == expected, o
for reasons in [[], ['-fmodule-rebuild-query-reasons']]:
    p = run(flags + [str(user), '-query-module-rebuild-info',
                    '-fmodule-rebuild-query-snapshot=' + str(snapshot)] + reasons)
    assert not json.loads(p.stdout)['needs_rebuild'], p.stdout
module('Extra', 'export int f(int); export int g(int);')
hints.write_text(json.dumps(dict(version=1,
                                unchanged_modules=['Base', 'Opaque', 'Unrelated'])))
for options in [[], ['-fmodule-rebuild-query-reasons'],
                ['-fmodule-rebuild-query-unchanged-modules=' + str(hints)]]:
    p = run(flags + [str(user), '-query-module-rebuild-info',
                    '-fmodule-rebuild-query-snapshot=' + str(snapshot)] + options)
    assert json.loads(p.stdout)['needs_rebuild'], p.stdout

# When opaque providers cover every module, all observed names share the full
# scope. An unchanged provider must not hide a new candidate in another one.
for reduced in [False, True]:
    left = module('Left', 'export struct L {}; export int first(); '
                  'export int second();', reduced=reduced)
    right = module('Right', 'export struct R {};', reduced=reduced)
    user.write_text('import Left;\nimport Right;\n'
                    'int use() { return first() + second(); }')
    flags = [left, right]
    run(flags + [str(user), '-emit-llvm', '-o', str(root / 'use.ll'),
                 '-ftu-snapshot-format=json', '-ftu-snapshot-output=' + str(snapshot)])
    data = json.loads(snapshot.read_text())
    proof = data['lookup_inputs']
    names = [m['name'] for m in data['modules']]
    for name in ['first', 'second']:
        observations = [o for o in proof['observations'] if o['name'] == name]
        assert observations, proof
        for o in observations:
            assert {names[i] for i in proof['scopes'][o['scope']]} == {'Left', 'Right'}
    hints.write_text(json.dumps(dict(version=1, unchanged_modules=['Left'])))
    for changed in [False, True]:
        if changed:
            module('Right', 'export struct R {}; export int second(int);', reduced=reduced)
        for options in [[], ['-fmodule-rebuild-query-reasons'],
                        ['-fmodule-rebuild-query-unchanged-modules=' + str(hints)]]:
            p = run(flags + [str(user), '-query-module-rebuild-info',
                            '-fmodule-rebuild-query-snapshot=' + str(snapshot)] + options)
            assert json.loads(p.stdout)['needs_rebuild'] == changed, p.stdout
