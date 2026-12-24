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


def case(name, old, new, user, rebuild, prefix=''):
    cases.append((name, old, new, user, rebuild, prefix))


# Passing {} completes the specialization in the consumer. Lookup replay sees
# only the declaration in the PCM, but the parameter denotes the same type.
gmf = ('module;\ntemplate<class T> struct Wrap { T value; };\n'
       'export module M;\nexport struct Obj { int call(Wrap<long>); };')
gmf_use = 'int use(Obj &s) { return s.call({}); }'
case('gmf_parameter_comment', gmf, gmf + '\n// comment only', gmf_use, False)
case('gmf_parameter_type', gmf, gmf.replace('Wrap<long>', 'Wrap<int>'),
     gmf_use, True)

# The textual forward declaration and the imported definition of A::Data
# have the same scope even though only the latter is inside extern "C".
linkage = ('module;\nextern "C" { namespace A { struct Data {}; } }\n'
           'namespace B { struct Data {}; }\nexport module M;\n'
           'export struct Obj { int call(A::Data*); };')
forward = 'namespace A { struct Data; }\n'
linkage_use = 'int use(Obj &s) { return s.call(nullptr); }'
case('linkage_block_comment', linkage, linkage + '\n// comment only',
     linkage_use, False, forward)
case('linkage_block_namespace', linkage, linkage.replace('A::Data*', 'B::Data*'),
     linkage_use, True, forward)

# Imported types keep their module attachment even when a textual forward
# declaration was seen first. Reopening the namespace does not attach it.
decls = 'namespace A { struct Data {}; template<class> struct Wrap {}; }'
api = 'export struct Obj { int call(A::Data*, A::Wrap<int>*); };'
named = 'module;\nexport module M;\nexport ' + decls + '\n' + api
global_types = 'module;\n' + decls + '\nexport module M;\n' + api
forward = 'namespace A { struct Data; template<class> struct Wrap; }\n'
owner_use = 'int use(Obj &s) { return s.call(nullptr, nullptr); }'
case('merged_type_owner', named, named + '\n// comment only', owner_use,
     False, forward)
case('changed_type_owner', global_types, named, owner_use, True, forward)

# Names of template parameters are not part of an overload interface.
for label, declaration in [
    ('type', 'template<class T> int f();'),
    ('value', 'template<int N> int f();'),
    ('template', 'template<template<class> class T> int f();')]:
    user = {'type': 'int use(){ return sizeof(decltype(f<int>())); }',
            'value': 'int use(){ return sizeof(decltype(f<1>())); }',
            'template': 'template<class> struct X {}; int use(){ return sizeof(decltype(f<X>())); }'}[label]
    old = 'export ' + declaration
    new = old.replace('T', 'U') if label != 'value' else old.replace('N', 'K')
    case('parameter_name_' + label, old, new, user, False)

base = ('export template<class T> struct Base {}; export struct Other {}; '
        'export constexpr bool check = __is_base_of(Base<Other>, Other);')
base_use = 'bool use(){return __is_base_of(Base<Other>, Other);}'
case('incomplete_base', base, base, base_use, False)
case('base_added', base,
     base.replace('struct Other {}', 'struct Other : Base<Other> {}'), base_use, True)
case('virtual_incomplete_base', base, base,
     base_use.replace('__is_base_of', '__builtin_is_virtual_base_of'), False)
virtual = 'export struct Base {}; export struct Other : Base {};'
case('virtual_base_added', virtual, virtual.replace(': Base', ': virtual Base'),
     'bool use(){return __builtin_is_virtual_base_of(Base,Other);}', True)
case('base_same_incomplete', 'export struct A;', 'export struct A;',
     'bool use(){return __is_base_of(A,A);}', False)
case('base_becomes_union', 'export struct A {};', 'export union A {};',
     'bool use(){return __is_base_of(A,A);}', True)

static = ('export template<class T> struct A { static const A yes; int x; }; '
          'template<class T> const A<T> A<T>::yes{1}; '
          'export struct D : A<int> {};')
static_use = 'int use(){return D::yes.x;}'
case('static_definition', static, static, static_use, False)
case('static_initializer', static, static.replace('yes{1}', 'yes{2}'), static_use, True)
case('static_type', static, static.replace('int x', 'long x'), static_use, True)

noexcept = ('export template<class T> struct A { '
            'int f() noexcept(sizeof(T)>0) {return 1;} }; '
            'export struct D : A<int> {};')
for name, user in [('call', 'int use(D &d){return d.f();}'),
                   ('trait', 'bool use(D &d){return noexcept(d.f());}')]:
    case('noexcept_' + name, noexcept, noexcept, user, False)
    case('noexcept_change_' + name, noexcept,
         noexcept.replace('sizeof(T)>0', 'sizeof(T)==0'), user, True)
    case('noexcept_unused_' + name, noexcept,
         noexcept.replace('struct A {', 'struct A { static const int unused=43;'),
         user, False)
flag = ('export inline constexpr bool flag = true; '
        'export template<class T> struct A { void f() noexcept(flag) {} }; '
        'export struct D : A<int> {};')
case('noexcept_constant', flag, flag.replace('flag = true', 'flag = false'),
     'bool use(D &d){return noexcept(d.f());}', True)
dependent_flag = ('export struct Value { static constexpr bool flag = true; }; '
                  'export template<class T> struct A { void f() noexcept(T::flag) {} }; '
                  'export struct D : A<Value> {};')
case('noexcept_dependent_constant', dependent_flag,
     dependent_flag.replace('flag = true', 'flag = false'),
     'bool use(D &d){return noexcept(d.f());}', True)

# Failed requires-expressions declare implicit operations without evaluating
# their exception specifications. The consumer then uses those cached decls.
copy = ('export struct A { int x; }; '
        'template<class T> concept Q = requires { T(nullptr); }; '
        'static_assert(!Q<A>);')
case('implicit_copy', copy, copy, 'A use(const A &a){return a;}', False)
assignment = ('export struct A { int x; }; '
              'template<class T> concept Q = requires(T a) { a=nullptr; }; '
              'static_assert(!Q<A>);')
case('implicit_assignment', assignment, assignment,
     'void use(A &a,A &b){a=static_cast<A&&>(b);}', False)
member = ('export struct Inner { Inner &operator=(Inner&&) noexcept; }; '
          'export struct A { Inner x; }; '
          'template<class T> concept Q = requires(T a) { a=nullptr; }; '
          'static_assert(!Q<A>);')
case('implicit_assignment_exception', member,
     member.replace('noexcept;', 'noexcept(false);'),
     'bool use(A &a,A &b){return noexcept(a=static_cast<A&&>(b));}', True)
destructor = ('export struct Inner { ~Inner() noexcept; }; '
              'export struct A { ~A(); Inner x; };')
case('destructor', destructor, destructor, 'void use(A *a){delete a;}', False)
case('destructor_exception', destructor,
     destructor.replace('noexcept;', 'noexcept(false);'),
     'bool use(A &a){return noexcept(a.~A());}', True)

instance = ('export template<class T> struct A { int f(){return 1;} }; '
            'export struct D : A<int> {};')
instance_use = 'template struct A<int>; int use(D &a){return a.f();}'
case('explicit_instantiation', instance, instance, instance_use, False)
case('explicit_instantiation_body', instance,
     instance.replace('return 1', 'return 2'), instance_use, True)
case('explicit_instantiation_unused', instance,
     instance.replace('struct A {', 'struct A { static const int unused=43;'),
     instance_use, False)

cached_noexcept = (
    'export struct Value { static constexpr bool flag=true; }; '
    'export template<class T> struct B { B() noexcept(T::flag) {} }; '
    'export constexpr bool anchor = noexcept(B<Value>()); '
    'export struct A { B<Value> b; };')
case('cached_subobject_exception', cached_noexcept,
     cached_noexcept.replace('flag=true', 'flag=false'),
     'bool use(){return noexcept(A());}', True)

comparison = ('export struct Value { bool operator==(const Value&) const noexcept; }; '
              'export struct A { Value value; '
              'friend bool operator==(const A&,const A&) = default; };')
case('defaulted_friend_comparison', comparison, comparison,
     'bool use(A &a,A &b){return a==b;}', False)
case('defaulted_friend_comparison_exception', comparison,
     comparison.replace('noexcept;', 'noexcept(false);'),
     'bool use(A &a,A &b){return noexcept(a==b);}', True)

# A header declaration can be canonical even though an imported redeclaration
# of the same function also contributes to lookup. The source header is fixed
# while the module changes; new imported overloads must remain observable.
header = ('namespace N { template<class T> struct A { '
          'template<class U> friend bool operator==(const A<U>&, const U*); }; }')
merged = ('module;\n#include "decls.h"\nexport module M; '
          'export bool anchor(N::A<int> a){return a==(int*)0;}')
merged_use = 'bool use(N::A<int> a){return a==(int*)0;}'
case('merged_header', merged, merged, merged_use, False,
     '#include "decls.h"\n')
case('merged_header_overload', merged,
     merged + ' export namespace N { bool operator==(const A<int>&,int*); }',
     merged_use, True, '#include "decls.h"\n')
visibility = ('export template<class T> int f(T); '
              'template<class T> int f(T){return 1;}')
case('exported_redeclaration', visibility, visibility,
     'int use(){return f(1);}', False)
case('exported_redeclaration_overload', visibility,
     visibility + ' export int f(int);', 'int use(){return f(1);}', True)

for reduced in [False, True]:
    emit = '-emit-reduced-module-interface' if reduced else '-emit-module-interface'
    for name, old, new, user, rebuild, prefix in cases:
        print('Checking', name, 'reduced', reduced, flush=True)
        folder = root / (name + ('-reduced' if reduced else '-full'))
        folder.mkdir(exist_ok=True)
        source = folder / 'user.cpp'
        source.write_text(prefix + 'import M;\n' + user)
        (folder / 'decls.h').write_text(header)
        snapshot = folder / 'user.json'
        for version, text in [('old', old), ('new', new)]:
            module = folder / (version + '.cppm')
            module.write_text(text if text.startswith('module;') else
                              'export module M;\n' + text)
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
