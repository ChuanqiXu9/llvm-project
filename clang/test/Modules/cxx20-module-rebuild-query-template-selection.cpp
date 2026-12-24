// REQUIRES: x86-registered-target
// RUN: split-file %s %t
// RUN: %python %t/test.py %clang %t

//--- test.py
from pathlib import Path
import json
import os
import subprocess
import sys

clang, directory = sys.argv[1:]
r = Path(directory)
common = [clang, '-cc1', '-triple', 'x86_64-unknown-linux-gnu', '-std=c++20',
          '-fmodules-embed-all-files']


def run(args):
    p = subprocess.run(common + args, capture_output=True, text=True)
    assert p.returncode == 0, (args, p.stdout, p.stderr)
    return p.stdout


header = ('template<class T> struct Box {};\n'
          'template<class T> struct Box<T*>;\n'
          'template<class T> struct Box<T*> { friend constexpr int pick(Box,T){return 1;} };\n'
          'template<class T> inline constexpr int value=0;\n'
          'template<class T> inline constexpr int value<T* > = 1;\n')
use = 'int use(){constexpr int n=pick(Box<int*>{},1);return n;}'
varuse = 'int use(){return value<int*>;}'
explicit = 'template<> struct Box<int*> {friend constexpr int pick(Box,int){return 3;}};'
cases = [
    ('unchanged', header, '', use, False, 1),
    ('unrelated_instance', header, 'static_assert(sizeof(Box<short*>)>0);',
     use, False, 1),
    ('friend_body', header.replace('return 1', 'return 2'), '', use, True, 2),
    ('friend_candidate', header.replace('friend constexpr',
     'friend int pick(Box, const T*); friend constexpr'), '', use, True, 1),
    ('selected_friend', header.replace('friend constexpr',
     'friend constexpr int pick(Box,long){return 4;} friend constexpr'), '',
     use.replace('>{},1)', '>{},1L)'), True, 4),
    ('selected_explicit', header, explicit, use, True, 3),
    ('unrelated_explicit', header,
     explicit.replace('int*', 'char*').replace('Box,int', 'Box,char'), use, False, 1),
    ('variable_partial', header.replace('value<T* > = 1', 'value<T* > = 2'), '',
     varuse, True, 2),
    ('variable_explicit', header, 'template<> inline constexpr int value<int*> = 3;',
     varuse, True, 3),
    ('variable_unrelated', header, 'template<> inline constexpr int value<char*> = 3;',
     varuse, False, 1),
]


def compile_and_query(folder, source, imports, version, value, expected, hints=[]):
    snapshot = folder / 'old.json'
    ir = folder / (version + '.ll')
    run(imports + [str(source), '-emit-llvm', '-o', str(ir),
                   '-ftu-snapshot-format=json', '-ftu-snapshot-output=' + str(folder / (version + '.json'))])
    assert 'ret i32 ' + str(value) in ir.read_text(), ir.read_text()
    if version == 'old':
        data = json.loads(snapshot.read_text())
        assert any(d['kind'] == 'template_selection' for d in data['decl_deps'])
        # Force replay instead of using the unchanged input-closure proof.
        data.pop('lookup_inputs', None)
        snapshot.write_text(json.dumps(data))
    for reasons in [[], ['-fmodule-rebuild-query-reasons']]:
        result = json.loads(run(imports + hints + reasons + [str(source),
            '-query-module-rebuild-info',
            '-fmodule-rebuild-query-snapshot=' + str(snapshot)]))
        assert result['needs_rebuild'] == expected, (
            folder.name, version, reasons, result)
        if reasons and expected:
            assert all(r['kind'] != 'query-error' for r in result['reasons'])


for reduced in [False, True]:
    emit = '-emit-reduced-module-interface' if reduced else '-emit-module-interface'
    for reverse in [False, True]:
        for name, newheader, addition, user, expected, newvalue in cases:
            folder = r / f'{name}-{reduced}-{reverse}'
            folder.mkdir(exist_ok=True)
            source = folder / 'user.cpp'
            source.write_text(('import N;\nimport M;' if reverse else
                               'import M;\nimport N;') + '\n' + user)
            for version in ['old', 'new']:
                imports = []
                h = folder / (version + '.h')
                h.write_text(header if version == 'old' else newheader)
                for m in ['M', 'N']:
                    module = folder / (version + m + '.cppm')
                    pcm = module.with_suffix('.pcm')
                    # Merge GMF declarations from two independent providers.
                    # Concrete instances and partial redeclarations are in
                    # separate specialization tables.
                    extra = addition if version == 'new' and m == 'N' else ''
                    argument = 'double' if m == 'M' else 'float'
                    module.write_text(
                        'module;\n#include "' +
                        h.name + '"\n' + extra + '\nexport module ' + m + ';\n' +
                        'export using ::Box;\nexport using ::value;\n' +
                        'static_assert(sizeof(Box<' + argument + '*>)>0);')
                    run([emit, str(module), '-o', str(pcm)])
                    imports.append('-fmodule-file=' + m + '=' + str(pcm))
                compile_and_query(folder, source, imports, version,
                                  1 if version == 'old' else newvalue,
                                  version == 'new' and expected)

    # Specializations added by a downstream BMI have an imported primary
    # template. They must contribute even when their primary has no local ID.
    additions = [
        ('explicit', explicit, use, True),
        ('unrelated', explicit.replace('int*', 'char*').replace('Box,int', 'Box,char'),
         use, False),
        ('partial', 'template<class T> requires(sizeof(T)==4) struct Box<T*> {'
         'friend constexpr int pick(Box,T){return 3;} };', use, True),
        ('var_explicit', 'template<> inline constexpr int value<int*> = 3;',
         varuse, True),
        ('var_unrelated', 'template<> inline constexpr int value<char*> = 3;',
         varuse, False),
        ('var_partial', 'template<class T> requires(sizeof(T)==4) '
         'inline constexpr int value<T*> = 3;', varuse, True),
    ]
    for name, addition, user, expected in additions:
        folder = r / f'imported-{name}-{reduced}'
        folder.mkdir(exist_ok=True)
        source = folder / 'user.cpp'
        source.write_text('import M;\nimport N;\n' + user)
        primary = folder / 'M.cppm'
        primary.write_text('export module M;\nexport {\n' + header + '}')
        mpcm = primary.with_suffix('.pcm')
        run([emit, str(primary), '-o', str(mpcm)])
        hints = folder / 'hints.json'
        hints.write_text(json.dumps({'version': 1, 'unchanged_modules': ['M']}))
        for version in ['old', 'new']:
            module = folder / (version + '.cppm')
            pcm = module.with_suffix('.pcm')
            module.write_text('export module N;\nimport M;\n' +
                              ('export ' + addition if version == 'new' else ''))
            imports = ['-fmodule-file=M=' + str(mpcm)]
            run(imports + [emit, str(module), '-o', str(pcm)])
            imports.append('-fmodule-file=N=' + str(pcm))
            compile_and_query(folder, source, imports, version,
                              3 if version == 'new' and expected else 1,
                              version == 'new' and expected,
                              ['-fmodule-rebuild-query-unchanged-modules=' + str(hints)])

    # Cached implicit variables still depend on the selected initializer
    # pattern. Explicit variables instead depend on their own definition.
    cached = header + 'inline constexpr int anchor=value<int*>;'
    explicit_var = header + 'template<> inline constexpr int value<int*> = 1;'
    constrained = header.replace('template<class T> inline constexpr int value<T* >',
        'template<class T> requires(sizeof(T)>=4) inline constexpr int value<T* >')
    variable_cases = [
        ('cached_unchanged', cached, cached, 1),
        ('cached_partial', cached, cached.replace('value<T* > = 1', 'value<T* > = 2'), 2),
        ('explicit_value', explicit_var,
         explicit_var.replace('value<int*> = 1', 'value<int*> = 2'), 2),
        ('partial_constraint', constrained,
         constrained.replace('sizeof(T)>=4', 'sizeof(T)>=8'), 0),
    ]
    for name, old, new, value in variable_cases:
        folder = r / f'variable-{name}-{reduced}'
        folder.mkdir(exist_ok=True)
        source = folder / 'user.cpp'
        source.write_text('import M;\n' + varuse)
        for version, text in [('old', old), ('new', new)]:
            module = folder / (version + '.cppm')
            pcm = module.with_suffix('.pcm')
            module.write_text('export module M;\nexport {\n' + text + '}')
            run([emit, str(module), '-o', str(pcm)])
            compile_and_query(folder, source, ['-fmodule-file=M=' + str(pcm)],
                              version, 1 if version == 'old' else value,
                              version == 'new' and value != 1)
