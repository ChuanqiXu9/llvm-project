// REQUIRES: x86-registered-target
// RUN: split-file %s %t
// RUN: %python %t/check.py %t %clang_cc1

//--- check.py
import json
from pathlib import Path
import subprocess
import sys

directory, *cc1 = sys.argv[1:]
root = Path(directory)

def run(*args):
    return subprocess.run(cc1 + ['-std=c++20', '-triple', 'x86_64-unknown-linux-gnu',
                                 *args], cwd=root, check=True, text=True,
                          stdout=subprocess.PIPE).stdout

def build(declarations):
    (root / 'M.cppm').write_text('export module M;\n' + declarations)
    run(emit, 'M.cppm', '-o', 'M.pcm')

def compile_user(i, value, snapshot=False):
    name = 'use' + str(i)
    options = ['-ftu-snapshot-format=json', '-ftu-snapshot-output=' +
               name + '.json'] if snapshot else []
    run('-fmodule-file=M=M.pcm', name + '.cpp', '-emit-llvm', '-o', name + '.ll',
        *options)
    assert f'ret i32 {value}\n' in (root / (name + '.ll')).read_text()

def query(i, expected):
    name = 'use' + str(i)
    for options in [[], ['-fmodule-rebuild-query-reasons']]:
        answer = json.loads(run('-fmodule-file=M=M.pcm', name + '.cpp',
                                '-query-module-rebuild-info', *options,
                                '-fmodule-rebuild-query-snapshot=' + name + '.json'))
        assert answer['needs_rebuild'] == expected, (emit, name, answer,
                                                     (root / 'M.cppm').read_text())

pairs = [
    ('void()', 'void() noexcept'),
    ('void(int)', 'void(int, ...)'),
    ('void() &', 'void() &&'),
    ('_BitInt(7)', '_BitInt(13)'),
    ('_BitInt(7)', 'unsigned _BitInt(7)'),
    ('_Atomic(int)', '_Atomic(long)'),
    ('_Atomic(A::T)', '_Atomic(B::T)'),
]
scopes = 'export namespace A { struct T {}; } export namespace B { struct T {}; }\n'

for emit in ['-emit-module-interface', '-emit-reduced-module-interface']:
    for types in [None, *pairs]:
        if types is None:
            primary = 'export template<class T> inline constexpr int v = 0;\n'
            defs = ['export template<class T> requires(sizeof(T)' + cond +
                    ') inline constexpr int v<T> = ' for cond in ['==1', '>1']]
            exprs = ['v<char>', 'v<int>']
        else:
            primary = scopes + 'export template<class T> constexpr int f();\n'
            defs = ['export template<> constexpr int f<' + t + '>() { return '
                    for t in types]
            exprs = ['f<' + t + '>()' for t in types]
        for i, expr in enumerate(exprs):
            (root / f'use{i}.cpp').write_text(
                'import M;\nint use() { constexpr int n = ' + expr + '; return n; }')
        for version, (left, right, reverse) in enumerate(
                [(1, 1, False), (1, 1, True), (2, 1, False), (1, 3, False)]):
            tail = '; }' if types else ';'
            body = [d + str(n) + tail for d, n in zip(defs, [left, right])]
            if reverse and types == ('void()', 'void() noexcept'):
                body[0] = body[0].replace('void()>', 'void() noexcept(false)>')
                body[1] = body[1].replace('noexcept>', 'noexcept(true)>')
            build(primary + '\n'.join(reversed(body) if reverse else body))
            for i, n in enumerate([left, right]):
                compile_user(i, n, snapshot=(version == 0))
                query(i, n != 1)

    # A failed requirement has no selected overload to depend on. Its lookup
    # fingerprint must still observe a change to a nested parameter type.
    for first, second in [('void(*)()', 'void(*)() noexcept'),
                          ('void(*)(int)', 'void(*)(int, ...)'),
                          ('void(A::T::*)() &', 'void(A::T::*)() &&'),
                          ('A::T*', 'B::T*'),
                          ('_Atomic(A::T)*', '_Atomic(B::T)*'),
                          ('_BitInt(7)*', '_BitInt(13)*')]:
        (root / 'use0.cpp').write_text(
            'import M;\ntemplate<class T> constexpr bool accepts = requires(T x) { take(x); };'
            'int use() { return accepts<' + first + '>; }')
        for i, t in enumerate([second, first]):
            build(scopes + 'export void take(' + t + ');')
            compile_user(0, i, snapshot=(i == 0))
            query(0, i != 0)

    (root / 'use0.cpp').write_text(
        'import M;\ntemplate<class T> concept HasTake = requires(T x) { take(x); };'
        'int use() { return HasTake<int>; }')
    for i, declarations in enumerate(['', 'export void other(int);',
                                      'export void take(int);']):
        build(declarations)
        compile_user(0, int(i == 2), snapshot=(i == 0))
        query(0, i == 2)

    (root / 'use0.cpp').write_text(
        'import M;\nnamespace N { template<class T> concept HasTake = '
        'requires(T x) { take(x); }; } int use() { return N::HasTake<int>; }')
    rejected = 'export namespace N { inline int take(int*) { return 1; } }'
    for i, declarations in enumerate([rejected,
                                      rejected.replace('return 1', 'return 2'),
                                      rejected + ' export void take(int);',
                                      rejected + ' export namespace N { void take(int); }']):
        build(declarations)
        compile_user(0, int(i == 3), snapshot=(i == 0))
        query(0, i == 3)
