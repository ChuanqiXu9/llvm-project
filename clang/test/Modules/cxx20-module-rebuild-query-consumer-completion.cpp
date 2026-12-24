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
common = [clang, '-cc1', '-triple', 'x86_64-unknown-linux-gnu', '-std=c++20',
          '-fmodules-embed-all-files']


def run(args):
    p = subprocess.run(common + args, text=True, capture_output=True)
    assert p.returncode == 0, p.stdout + p.stderr
    return p.stdout


cases = []


def case(name, old, new, user, rebuild, kind, prefix='import M;\n'):
    cases.append((name, old, new, user, rebuild, kind, prefix))


# The BMI contains Box<int>, but only the consumer completes its definition.
# Its ADL recipe must name the selected pattern, even for dependent friends.
box = ('export template<class T> struct Box; '
       'export template<class T> int f(Box<T>); '
       'export template<class T> struct Box { '
       'template<class U> friend int f(Box<U>); }; '
       'export Box<int>* anchor;')
use = 'int use(){return f(Box<int>{});}'
case('cached_adl', box, box, use, False, 'overload_name')
case('cached_adl_unused', box,
     box.replace('struct Box {', 'struct Box { static const int unused=43;'),
     use, False, 'overload_name')
case('cached_adl_candidate_added', box,
     box.replace('struct Box {', 'struct Box { friend int f(Box);'),
     use, True, 'overload_name')

dependent = ('export template<class T> struct Box { '
             'friend int f(Box, T) {return 1;} }; '
             'export Box<int>* anchor;')
dependent_use = 'int use(){return f(Box<int>{}, 1);}'
case('dependent_friend', dependent, dependent, dependent_use, False, 'overload_name')
case('dependent_friend_signature', dependent,
     dependent.replace('f(Box, T)', 'f(Box, const T&)'),
     dependent_use, True, 'overload_name')
case('dependent_friend_body', dependent,
     dependent.replace('return 1', 'return 2'),
     dependent_use, True, 'overload_name')
case('dependent_friend_unused', dependent,
     dependent.replace('struct Box {', 'struct Box { static const int unused=43;'),
     dependent_use, False, 'overload_name')

# Select a partial specialization; the primary deliberately has no friends.
partial = ('export template<class T> struct Box {}; '
           'export template<class T> struct Box<T*> { '
           'friend int f(Box, T) {return 1;} }; '
           'export Box<int*>* anchor;')
partial_use = 'int use(){return f(Box<int*>{}, 1);}'
case('partial_friend', partial, partial, partial_use, False, 'overload_name')
case('partial_friend_signature', partial,
     partial.replace('f(Box, T)', 'f(Box, const T&)'),
     partial_use, True, 'overload_name')
case('partial_friend_candidate_added', partial,
     partial.replace('struct Box<T*> {',
                     'struct Box<T*> { friend int f(Box, const T&);'),
     partial_use, True, 'overload_name')
case('unused_primary_friend', partial,
     partial.replace('struct Box {};',
                     'struct Box { friend int f(Box, T); };'),
     partial_use, False, 'overload_name')
case('partial_friend_unused', partial,
     partial.replace('struct Box<T*> {',
                     'struct Box<T*> { static const int unused=43;'),
     partial_use, False, 'overload_name')
case('explicit_specialization_added', dependent,
     dependent.replace('export Box<int>* anchor;',
                       'export template<> struct Box<int> { '
                       'friend int f(Box, int) {return 2;} }; '
                       'export Box<int>* anchor;'),
     dependent_use, True, 'overload_name')
case('partial_specialization_added', dependent,
     dependent.replace('export Box<int>* anchor;',
                       'export template<class T> struct Box<T*> { '
                       'friend int f(Box, T*) {return 2;} }; '
                       'export Box<int*>* anchor;'),
     'int use(){return f(Box<int*>{}, (int*)0);}', True, 'overload_name')
explicit = ('export template<class T> struct Box {}; '
            'export template<> struct Box<int> { '
            'friend inline int f(Box) {return 1;} };')
case('explicit_friend', explicit, explicit, use, False, 'overload_name')
case('explicit_friend_candidate_added', explicit,
     explicit.replace('struct Box<int> {',
                      'struct Box<int> { friend int f(Box, int=0){return 2;}'),
     use, True, 'overload_name')
case('explicit_friend_body', explicit,
     explicit.replace('return 1', 'return 2'), use, True, 'overload_name')

# A local out-of-line definition must not change the provider lookup result.
nested = 'export struct A { struct B; };'
nested_use = 'struct A::B {int x;}; A::B b;'
case('local_nested', nested, nested, nested_use, False, 'member_lookup', 'module M;\n')
case('local_nested_unused', nested,
     nested.replace('struct A {', 'struct A { static const int unused=43;'),
     nested_use, False, 'member_lookup', 'module M;\n')
case('local_nested_access', nested,
     nested.replace('struct B;', 'private: struct B;'),
     nested_use, True, 'member_lookup', 'module M;\n')
case('provider_completes_nested', nested,
     nested.replace('struct B;', 'struct B {int x;};'),
     nested_use, True, 'member_lookup', 'module M;\n')
complete = 'export struct A { struct B {int x;}; };'
case('provider_nested', complete, complete, 'A::B b;', False, 'member_lookup')
case('provider_nested_layout', complete,
     complete.replace('int x', 'long x'), 'A::B b;', True, 'member_lookup')
case('provider_nested_removed', complete, nested,
     'A::B b;', True, 'member_lookup')

# A textual definition can be canonical while the BMI supplies the same
# definition. Preserve imported definitions across that merge as well.
header = 'struct A { struct B {int x;}; };'
merged = ('module;\n#include "decls.h"\nexport module M; '
          'export struct C : A {};')
case('merged_nested_definition', merged, merged, 'C::B b;', False,
     'member_lookup', '#include "decls.h"\nimport M;\n')

friend_header = ('template<class T> struct Box { '
                 'friend int f(Box,T){return 1;} };')
merged_friend = ('module;\n' + friend_header + '\nexport module M; '
                 'export Box<int>* anchor;')
friend_prefix = friend_header + '\nimport M;\n'
case('merged_friend', merged_friend, merged_friend, dependent_use, False,
     'overload_name', friend_prefix)
case('merged_friend_specialization', merged_friend,
     merged_friend.replace('export Box<int>* anchor;',
                           'template<> struct Box<int> { '
                           'friend int f(Box,int){return 2;} }; '
                           'export Box<int>* anchor;'),
     dependent_use, True, 'overload_name', friend_prefix)

for reduced in [False, True]:
    emit = '-emit-reduced-module-interface' if reduced else '-emit-module-interface'
    for name, old, new, user, rebuild, kind, prefix in cases:
        print('Checking', name, 'reduced', reduced, flush=True)
        folder = root / (name + ('-reduced' if reduced else '-full'))
        folder.mkdir(exist_ok=True)
        source = folder / 'user.cpp'
        source.write_text(prefix + user)
        (folder / 'decls.h').write_text(header)
        snapshot = folder / 'user.json'
        for version, text in [('old', old), ('new', new)]:
            module = folder / (version + '.cppm')
            module.write_text(text if text.startswith('module;') else
                              'export module M;\n' + text)
            pcm = module.with_suffix('.pcm')
            run([emit, str(module), '-o', str(pcm)])
            imports = ['-fmodule-file=M=' + str(pcm)]
            if version == 'old':
                run(imports + [str(source), '-emit-llvm', '-o',
                               str(folder / 'user.ll'),
                               '-ftu-snapshot-format=json', '-ftu-snapshot-output=' + str(snapshot)])
                data = json.loads(snapshot.read_text())
                assert any(d['kind'] == kind for d in data['decl_deps']), (name, data)
                assert all(d['impact'] != '0xffffffffffffffff'
                           for d in data['decl_deps']), (name, data)
            for reasons in [[], ['-fmodule-rebuild-query-reasons']]:
                result = json.loads(run(imports + reasons + [str(source),
                    '-query-module-rebuild-info',
                    '-fmodule-rebuild-query-snapshot=' + str(snapshot)]))
                assert result['needs_rebuild'] == (version == 'new' and rebuild), (
                    name, version, reduced, result)
