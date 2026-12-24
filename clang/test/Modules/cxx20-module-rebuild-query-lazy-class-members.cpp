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


def case(name, old, new, user, rebuild):
    cases.append((name, old, new, user, rebuild))


enum = 'export enum State : int { Ready, Running };'
case('enum_unchanged', enum, enum,
     'bool use() { return __is_trivially_copyable(State); }', False)
case('enum_underlying', enum, enum.replace(': int', ': long'),
     'int use() { return sizeof(State); } '
     'bool trait() { return __is_trivially_copyable(State); }', True)
case('enum_becomes_class', enum,
     'export struct State { ~State() {} };',
     'bool use() { return __is_trivially_copyable(State); }', True)

auto = ('export template<class T> struct Base { '
        'auto f() const { return 1; } }; '
        'export struct Derived : Base<Derived> {};')
call = 'int use(Derived &x) { return x.f(); }'
decltype = ('using R = decltype(((Derived*)nullptr)->f()); '
            'int use() { return sizeof(R); }')
requires = ('template<class T> concept IntResult = requires(T &x) { '
            'requires __is_same(decltype(x.f()), int); }; '
            'bool use() { return IntResult<Derived>; }')
for name, user in [('call', call), ('decltype', decltype), ('requires', requires)]:
    case('auto_' + name, auto, auto, user, False)
    case('auto_return_' + name, auto, auto.replace('return 1;', 'return 1.0;'),
         user, True)
    case('auto_unused_' + name, auto,
         auto.replace('auto f()', 'static const int unused = 43; auto f()'),
         user, False)

helper = ('export int helper(int); export template<class T> struct Base { '
          'auto f() const { return helper(T{}); } }; '
          'export struct Derived : Base<int> {};')
case('auto_helper', helper, helper.replace('int helper', 'double helper'),
     decltype, True)
case('auto_helper_overload', helper,
     helper.replace('helper(int);', 'helper(long); double helper(int);'),
     decltype, True)
adl = ('export namespace N { struct Arg {}; int helper(Arg); } '
       'export template<class T> struct Base { '
       'auto f() const { return helper(T{}); } }; '
       'export struct Derived : Base<N::Arg> {};')
case('auto_adl_helper', adl, adl.replace('int helper', 'double helper'),
     decltype, True)
reference = ('export template<class T> struct Base { '
             'T value; decltype(auto) f() { return (value); } }; '
             'export struct Derived : Base<int> {};')
case('decltype_auto', reference, reference,
     'bool use() { return __is_same(decltype(((Derived*)nullptr)->f()), int&); }',
     False)
case('decltype_auto_reference', reference,
     reference.replace('return (value);', 'return value;'),
     'bool use() { return __is_same(decltype(((Derived*)nullptr)->f()), int&); }',
     True)
specialized_auto = ('export template<class T> struct Base { '
                    'auto f() { return 1; } }; '
                    'template<> auto Base<int>::f() { return 1.0; } '
                    'export struct Derived : Base<int> {};')
case('auto_specialization', specialized_auto, specialized_auto, decltype, False)
case('auto_specialization_return', specialized_auto,
     specialized_auto.replace('return 1.0;', 'return 1;'), decltype, True)
free_auto = ('export template<class T> auto f(T value) { return value; }')
case('auto_function_template', free_auto, free_auto,
     'int use() { return sizeof(decltype(f(1))); }', False)
case('auto_function_template_return', free_auto,
     free_auto.replace('return value;', 'return double(value);'),
     'int use() { return sizeof(decltype(f(1))); }', True)
recursive_auto = ('export template<class T> auto f(T value) { '
                  'if (!value) return 1; return value * f(value - 1); }')
case('auto_recursive', recursive_auto, recursive_auto,
     'int use() { return f(3); }', False)
case('auto_recursive_body', recursive_auto,
     recursive_auto.replace('return 1;', 'return 2;'),
     'int use() { return f(3); }', True)
recursive_member = ('export template<class T> struct Base { '
                    'auto f(int n) const { if (!n) return 1; return n * f(n-1); } }; '
                    'export struct Derived : Base<int> {};')
case('auto_recursive_member', recursive_member, recursive_member,
     'int use(Derived &x) { return x.f(3); }', False)
conversion = ('export template<class T> struct A { '
              'operator auto() { return T(1); } };')
case('auto_conversion', conversion, conversion,
     'int use(A<int> x) { return x; }', False)
case('auto_conversion_type', conversion,
     conversion.replace('return T(1);', 'return (void*)0;'),
     'bool use() { return __is_convertible(A<int>, int); }', True)
explicit_function = ('export template<class T> auto f(T) { return 1; } '
                     'template<> auto f(int) { return 1.0; }')
case('auto_function_specialization_return', explicit_function,
     explicit_function.replace('return 1.0;', 'return 1;'),
     'int use() { return sizeof(decltype(f(1))); }', True)

config = ('export template<class T> struct Base { '
          'struct Config { int value; }; }; '
          'export struct Derived : Base<int> {};')
field = 'int use(Derived::Config &x) { return x.value; }'
size = 'int use() { return sizeof(Derived::Config); }'
pointer = 'void use(Derived::Config *) {}'
for name, user in [('field', field), ('size', size), ('pointer', pointer)]:
    case('nested_' + name, config, config, user, False)
    case('nested_unused_' + name, config,
         config.replace('struct Base {', 'struct Base { static const int unused=43;'),
         user, False)
    case('nested_layout_' + name, config,
         config.replace('int value;', 'long value;'), user, name != 'pointer')

specialization = ('export template<class T> struct Base { '
                  'struct Config { int value; }; }; '
                  'template<> struct Base<int>::Config { long value; }; '
                  'export struct Derived : Base<int> {};')
case('nested_specialization', specialization, specialization, size, False)
case('nested_specialization_layout', specialization,
     specialization.replace('long value;', 'int value;'), size, True)
incomplete = ('export template<class T> struct Base { struct Config; }; '
              'export struct Derived : Base<int> {};')
complete = ('template<class T> constexpr bool complete = requires { sizeof(T); }; '
            'bool use() { return complete<Derived::Config>; }')
case('nested_definition_added', incomplete, config, complete, True)
dependent = ('export struct Value { int field; }; '
             'export template<class T> struct Base { struct Config { T value; }; }; '
             'export struct Derived : Base<Value> {};')
case('nested_substituted_layout', dependent,
     dependent.replace('int field;', 'long field;'), size, True)
partial = ('export template<class T> struct Base { struct Config { int value; }; }; '
           'export template<class T> struct Base<T*> { struct Config { long value; }; }; '
           'export struct Derived : Base<int*> {};')
case('nested_partial_specialization', partial, partial, size, False)
case('nested_partial_specialization_layout', partial,
     partial.replace('long value;', 'int value;'), size, True)

for reduced in [False, True]:
    emit = '-emit-reduced-module-interface' if reduced else '-emit-module-interface'
    for name, old, new, user, rebuild in cases:
        print('Checking', name, 'reduced', reduced, flush=True)
        folder = root / (name + ('-reduced' if reduced else '-full'))
        folder.mkdir(exist_ok=True)
        source = folder / 'user.cpp'
        source.write_text('import M;\n' + user)
        snapshot = folder / 'user.json'
        for version, text in [('old', old), ('new', new)]:
            module = folder / (version + '.cppm')
            module.write_text('export module M;\n' + text)
            pcm = module.with_suffix('.pcm')
            run([emit, str(module), '-o', str(pcm)])
            imports = ['-fmodule-file=M=' + str(pcm)]
            run(imports + [str(source), '-emit-llvm', '-o',
                           str(folder / (version + '.ll')),
                           '-ftu-snapshot-format=json', '-ftu-snapshot-output=' + str(
                               snapshot if version == 'old' else folder / 'new.json')])
            data = json.loads(snapshot.read_text())
            assert all(d['impact'] != '0xffffffffffffffff'
                       for d in data['decl_deps']), (name, data)
            for reasons in [[], ['-fmodule-rebuild-query-reasons']]:
                result = json.loads(run(imports + reasons + [str(source),
                    '-query-module-rebuild-info',
                    '-fmodule-rebuild-query-snapshot=' + str(snapshot)]))
                assert result['needs_rebuild'] == (version == 'new' and rebuild), (
                    name, version, reduced, result)
