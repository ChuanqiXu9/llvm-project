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


for reduced in [False, True]:
    folder = root / ('reduced' if reduced else 'full')
    folder.mkdir(exist_ok=True)
    emit = '-emit-reduced-module-interface' if reduced else '-emit-module-interface'

    def module(name, text, version, imports=[]):
        source = folder / (name + version + '.cppm')
        pcm = source.with_suffix('.pcm')
        snapshot = source.with_suffix('.json')
        source.write_text('export module M:' + name + ';\n' + text)
        run(imports + [emit, str(source), '-o', str(pcm),
                       '-ftu-snapshot-format=json', '-ftu-snapshot-output=' + str(snapshot)])
        data = json.loads(snapshot.read_text())
        assert all(d['impact'] != '0xffffffffffffffff' for d in data['decl_deps']), data
        return '-fmodule-file=M:' + name + '=' + str(pcm), snapshot

    def query(imports, snapshot, expected):
        for reasons in [[], ['-fmodule-rebuild-query-reasons']]:
            result = json.loads(run(imports + reasons + ['-query-module-rebuild-info',
                '-fmodule-rebuild-query-snapshot=' + str(snapshot), str(folder/'user.cpp')]))
            assert result['needs_rebuild'] == expected, result

    (folder/'user.cpp').write_text('')
    prefix = ('export template<class T> struct Atomic { T value; }; '
              'export void declared_only(Atomic<int>&); '
              'export template<class T> struct LocalTemplate; '
              'export struct Local; ')
    a, _ = module('a', prefix + 'export struct Base { int x; };', 'old')
    a_unused, _ = module('a', prefix + 'export struct Base { int x; static const int unused=43; };', 'unused')
    a_found, _ = module('a', prefix + 'export struct Base { int x; static int observed; };', 'found')
    a_layout, _ = module('a', prefix + 'export struct Base { long x; };', 'layout')
    a_property, _ = module('a', prefix + 'export struct Base { int x; ~Base() {} };', 'property')
    body = ('export import :a;\n'
            'export template<class T> struct LocalTemplate : Base { '
            'int read() { return this->x; } }; '
            'export struct Local : Base { int read() { return x; } '
            'template<class T> static constexpr bool has=requires { T::observed; }; '
            'static constexpr bool value=has<Local>; }; '
            'export struct Box { Atomic<int> atomic; LocalTemplate<int> local; };')
    b, snapshot = module('b', body, 'old', [a])
    # Local definitions must not become observations of the upstream forward
    # declarations. An imported incomplete Atomic<int> cache entry must instead
    # observe its instantiation pattern, which actually has a definition.
    query([a], snapshot, False)
    query([a_unused], snapshot, False)
    query([a_found], snapshot, True)
    query([a_layout], snapshot, True)
    query([a_property], snapshot, True)

    user = folder/'consumer.cpp'
    user.write_text('export module M;\nimport :b;\nint use(Local *p, LocalTemplate<int> *q) { '
                    'return p->read() + q->read() + sizeof(Box) + '
                    '__is_trivially_copyable(Local); }')
    consumer = folder/'consumer.json'
    run([a, b, '-emit-llvm', str(user), '-o', str(folder/'consumer.ll'),
         '-ftu-snapshot-format=json', '-ftu-snapshot-output=' + str(consumer)])
    data = json.loads(consumer.read_text())
    assert all(d['impact'] != '0xffffffffffffffff' for d in data['decl_deps']), data
    assert any(d['kind'] == 'class_property' and d['display_name'] == 'Local'
               and d['module_unit'] == 'M:b' for d in data['decl_deps']), data
    query([a, b], consumer, False)
    query([a_unused, b], consumer, False)
    b_property, _ = module('b', body, 'property', [a_property])
    query([a_property, b_property], consumer, True)

    # A local redeclaration can add defaults or an explicit specialization to
    # an imported function template. Query has only the imported interfaces;
    # local additions must not change the stored imported candidate summary.
    functions = ('export template<class T> int f(T); export int g(int); '
                 'export struct Callable { template<class T> int invoke(T); };')
    fa, _ = module('functions', functions, 'old')
    fb, fsnapshot = module('function_user', 'import :functions;\n'
        'template<class T> int f(T) { return 1; } '
        'template<> int f(int) { return 2; } int g(int = 1); '
        'template<class T> int Callable::invoke(T) { return 3; } '
        'int use(Callable *p) { return f(1) + f(1L) + g() + p->invoke(1); }', 'old', [fa])
    query([fa], fsnapshot, False)
    fa_overload, _ = module('functions', functions + ' export int f(long);', 'overload')
    query([fa_overload], fsnapshot, True)

    # Canonical dependent array types retain an expression from the first
    # equivalent type seen by ASTContext. The compile AST seeds it with a
    # differently named NTTP; the query AST has no such local declaration.
    array_api = ('export struct ArrayCall { template<class T, int Size> '
                 'void operator()(T (&)[Size]); };')
    array_module, _ = module('arrays', array_api, 'old')
    array_user, array_snapshot = module('array_user', 'import :arrays;\n'
        'template<class U, int Different> void seed(U (&)[Different]); '
        'void use(ArrayCall &f, int (&a)[2]) { f(a); }', 'old', [array_module])
    query([array_module], array_snapshot, False)
    # Normalizing NTTP names must retain the bound expression itself.
    array_changed, _ = module('arrays', array_api.replace('[Size]', '[Size+1]'), 'changed')
    query([array_changed], array_snapshot, True)
