// REQUIRES: x86-registered-target
// RUN: split-file %s %t
// RUN: %python %t/check.py %t %clang_cc1

//--- M.cppm
export module M;
export namespace A { enum E { e = 1 }; inline int x; }
export namespace B { enum E { e = 1 }; inline int x; }
export struct Host { enum { a = 1 }; enum { b = 1 }; };
export struct Key { int n; };
export struct Ptrs { int *p[3]; };
export union Choice { int a; int b; };
export struct Member { int x, y; };
export struct Field { int Member::*p; };
export constexpr auto address(bool first) {
  if (first) { static constexpr int v = 1; return &v; }
  static constexpr int v = 2;
  return &v;
}

export template<auto...> constexpr int f() { return 1; }
#if FIRST_FUNC
export template<> constexpr int f<FIRST>() { return X; }
#endif
#if SECOND_FUNC
export template<> constexpr int f<SECOND>() { return Y; }
#endif
export template<auto...> struct S { char data[1]; };
export template<auto...> inline constexpr int v = 1;
#if EXPLICIT
export template<> struct S<FIRST> { char data[X]; };
export template<> inline constexpr int v<FIRST> = X;
#endif
export template<> struct S<SECOND> { char data[Y]; };
export template<> inline constexpr int v<SECOND> = Y;

//--- check.py
import json
from pathlib import Path
import subprocess
import sys

directory, *cc1 = sys.argv[1:]
root = Path(directory)
common = cc1 + ['-std=c++23', '-triple', 'x86_64-unknown-linux-gnu']
pairs = [
    ('(int*)nullptr', '(long*)nullptr'),
    ('A::e', 'B::e'),
    ('Host::a', 'Host::b'),
    ('char(1)', '(signed char)1'),
    ('Key{1}', 'Key{2}'),
    ('Ptrs{{&A::x}}', 'Ptrs{{&B::x,nullptr,nullptr}}'),
    ('Choice{.a=1}', 'Choice{.b=1}'),
    ('Field{&Member::x}', 'Field{&Member::y}'),
    ('address(true)', 'address(false)'),
    ('1', '2'),
]

def run(*args):
    return subprocess.run(common + list(args), cwd=root, check=True,
                          stdout=subprocess.PIPE, text=True).stdout

for emit in ['-emit-module-interface', '-emit-reduced-module-interface']:
    for first, second in pairs:
        def provider(x, y, explicit, first_func=1, second_func=1):
            run(emit, 'M.cppm', '-DFIRST=' + first, '-DSECOND=' + second,
                '-DX=' + str(x), '-DY=' + str(y), '-DEXPLICIT=' + str(explicit),
                '-DFIRST_FUNC=' + str(first_func), '-DSECOND_FUNC=' + str(second_func),
                '-o', 'M.pcm')

        def compile_user(source, snapshot=False):
            args = ['-ftu-snapshot-format=json', '-ftu-snapshot-output=' +
                    source + '.json'] if snapshot else []
            run('-fmodule-file=M=M.pcm', source, '-emit-llvm', '-o', source + '.ll',
                *args)
            return (root / (source + '.ll')).read_text()

        for initially_explicit in [0, 1]:
            provider(1, 1, initially_explicit)
            consumers = []
            for i, arg in enumerate([first, second]):
                for kind, expr in [('function', f'f<{arg}>()'),
                                   ('class', f'sizeof(S<{arg}>)'),
                                   ('variable', f'v<{arg}>')]:
                    source = f'{kind}{i}.cpp'
                    (root / source).write_text(
                        f'import M;\nint use() {{ constexpr int n = {expr}; return n; }}')
                    assert 'ret i32 1' in compile_user(source, snapshot=True)
                    consumers.append((source, i))
            for x, y, explicit in [(1, 1, initially_explicit), (2, 1, 1),
                                   (1, 3, initially_explicit)]:
                provider(x, y, explicit)
                for source, i in consumers:
                    expected = (x, y)[i]
                    result = json.loads(run(
                        '-fmodule-file=M=M.pcm', source, '-query-module-rebuild-info',
                        '-fmodule-rebuild-query-reasons',
                        '-fmodule-rebuild-query-snapshot=' + source + '.json'))
                    assert result['needs_rebuild'] == (expected != 1), (
                        emit, first, second, source, x, y, initially_explicit, result)
                    assert f'ret i32 {expected}' in compile_user(source)

        # Switch which explicit function specialization is reachable while
        # keeping the number of candidates and the primary body constant.
        provider(1, 1, 1, first_func=0)
        compile_user('function0.cpp', snapshot=True)
        provider(2, 1, 1, second_func=0)
        assert 'ret i32 2' in compile_user('function0.cpp')
        result = json.loads(run('-fmodule-file=M=M.pcm', 'function0.cpp',
                                '-query-module-rebuild-info',
                                '-fmodule-rebuild-query-snapshot=function0.cpp.json'))
        assert result['needs_rebuild'], (emit, first, second, result)

    # Independent GMF copies of a static in the same inline function denote
    # the same object, whichever provider is imported first.
    for name in ['P', 'Q']:
        run(emit, name + '.cppm', '-o', name + '.pcm')
    imports = ['-fmodule-file=P=P.pcm', '-fmodule-file=Q=Q.pcm']
    for order in ['PQ', 'QP']:
        source = order + '.cpp'
        (root / source).write_text(
            f'import {order[0]};\nimport {order[1]};\nint use() {{ return sizeof(X<ptr()>); }}')
        run(*imports, source, '-emit-llvm', '-o', source + '.ll',
            '-ftu-snapshot-format=json', '-ftu-snapshot-output=' + source + '.json')
        assert 'ret i32 1' in (root / (source + '.ll')).read_text()
    run(emit, 'Q.cppm', '-DADD', '-o', 'Q.pcm')
    for order in ['PQ', 'QP']:
        source = order + '.cpp'
        result = json.loads(run(*imports, source, '-query-module-rebuild-info',
                                '-fmodule-rebuild-query-snapshot=' + source + '.json'))
        run(*imports, source, '-emit-llvm', '-o', source + '.ll')
        assert 'ret i32 2' in (root / (source + '.ll')).read_text()
        assert result['needs_rebuild'], (emit, order, result)

    # A selection sentinel may also denote an incompatible provider index.
    # Exercise the stored-snapshot path independently of the active schema.
    snapshot = json.loads((root / 'PQ.cpp.json').read_text())
    selection = next(dep for dep in snapshot['decl_deps']
                     if dep['kind'] == 'template_selection')
    selection['impact'] = '0xffffffffffffffff'
    snapshot.pop('lookup_inputs', None)
    (root / 'missing-index.json').write_text(json.dumps(snapshot))
    result = json.loads(run(*imports, 'PQ.cpp', '-query-module-rebuild-info',
                            '-fmodule-rebuild-query-reasons',
                            '-fmodule-rebuild-query-snapshot=missing-index.json'))
    assert result['needs_rebuild'] and any(
        reason['kind'] == 'template-selection-unavailable' for reason in result['reasons']), result

//--- common.h
constexpr auto ptr() { static constexpr int n = 1; return &n; }
template<auto> struct X { char x[1]; };

//--- P.cppm
module;
#include "common.h"
export module P;
export using ::ptr;
export using ::X;

//--- Q.cppm
module;
#include "common.h"
#ifdef ADD
template<> struct X<ptr()> { char x[2]; };
#endif
export module Q;
export using ::ptr;
export using ::X;
