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


# Sema promotes reachable global allocation functions when processing new or
# delete. Query mode neither performs that promotion nor creates implicit
# declarations. Only explicit provider declarations contribute to lookup.
alloc_use = ('int* use(){return new int;} void destroy(int*p){delete p;} '
             'int* array(){return new int[2];} void destroy_array(int*p){delete[] p;}')
implicit_alloc = 'export inline int* anchor(){return new int;}'
explicit_alloc = ('void* operator new(__SIZE_TYPE__); '
                  'void operator delete(void*) noexcept; '
                  'void* operator new[](__SIZE_TYPE__); '
                  'void operator delete[](void*) noexcept;')
for name, module in [
    ('implicit', implicit_alloc),
    ('explicit', 'export extern "C++" {'+explicit_alloc+'}'),
    ('mixed', implicit_alloc+' export extern "C++" {'+explicit_alloc+'}'),
    ('reachable', 'module;\n'+explicit_alloc+'\nexport module M;\n'+implicit_alloc),
]:
    case('allocation_'+name, module, module, alloc_use, False, 'overload_name')
reachable_alloc = 'module;\n'+explicit_alloc+'\nexport module M;\n'+implicit_alloc
placement_alloc = ('export extern "C++" {'+explicit_alloc+
                   ' void* operator new(__SIZE_TYPE__, void*);}')
case('allocation_exception_spec', placement_alloc,
     placement_alloc.replace('operator new(__SIZE_TYPE__, void*);',
                             'operator new(__SIZE_TYPE__, void*) noexcept;'),
     alloc_use, True, 'overload_name')
case('allocation_explicit_removed', reachable_alloc, implicit_alloc,
     alloc_use, True, 'overload_name')
case('allocation_placement_added', 'export extern "C++" {'+explicit_alloc+'}',
     'export extern "C++" {'+explicit_alloc+' void* operator new(__SIZE_TYPE__, void*);}',
     alloc_use, True, 'overload_name')
case('allocation_hidden_placement_added', reachable_alloc,
     reachable_alloc.replace('export module M;',
                            'void* operator new(__SIZE_TYPE__, void*);\nexport module M;'),
     alloc_use, False, 'overload_name')

# A cached specialization can lazily deserialize a visible friend template
# redeclaration. That friend does not export the namespace's hidden overload.
friend_redecl = '''module;
namespace N {
template<class T> struct A {
  template<class U, class V> friend bool operator==(const A<U>&, const A<V>&);
};
template<class U, class V> bool operator==(const A<U>&, const A<V>&) {return true;}
}
export module M;
export namespace N {enum E {e}; bool operator==(E, E);}
export using N::A;
export A<int> anchor;
'''
friend_use = ('bool compare(){return anchor == anchor;} '
              'bool use(){return N::e == N::e;}')
case('cached_friend_namespace_visibility', friend_redecl, friend_redecl,
     friend_use, False, 'overload_name')
case('cached_friend_namespace_visible_overload', friend_redecl,
     friend_redecl+' export namespace N {bool operator==(E, int);}',
     friend_use, True, 'overload_name')

# Completing an enum in a cached class instance must not change the member
# lookup fingerprint. Its selected enum pattern still protects real changes.
enum = ('export template<class T> struct A {enum class State {x=1,y=2};}; '
        'export A<int> anchor;')
enum_use = 'int use(){return static_cast<int>(A<int>::State::x);}'
case('cached_enum', enum, enum, enum_use, False, 'member_lookup')
case('cached_enum_unused', enum,
     enum.replace('struct A {', 'struct A {static const int unused=43;'),
     enum_use, False, 'member_lookup')
case('enum_value', enum, enum.replace('x=1', 'x=7'), enum_use, True, 'member_lookup')
case('enum_scopedness', enum, enum.replace('enum class', 'enum'),
     enum_use, True, 'member_lookup')
case('enum_underlying_type', enum,
     enum.replace('State {', 'State : unsigned long {'),
     enum_use, True, 'member_lookup')
partial = ('export template<class T> struct A {}; '
           'export template<class T> struct A<T*> {enum class State {x=1,y=2};}; '
           'export A<int*> anchor;')
partial_use = enum_use.replace('A<int>', 'A<int*>')
case('partial_enum', partial, partial, partial_use, False, 'member_lookup')
case('partial_enum_value', partial, partial.replace('x=1', 'x=7'),
     partial_use, True, 'member_lookup')
special = ('export template<class T> struct A {enum class State {x=1,y=2};}; '
           'template<> enum class A<int>::State {x=3,y=4}; '
           'export A<int> anchor;')
case('specialized_enum', special, special, enum_use, False, 'member_lookup')
case('specialized_enum_value', special, special.replace('x=3', 'x=7'),
     enum_use, True, 'member_lookup')
case('specialized_enum_unused_primary', special, special.replace('x=1', 'x=7'),
     enum_use, False, 'member_lookup')

dependent_enum = ('export struct Value {static constexpr int value=1;}; '
                  'export template<class T> struct A {enum class State {x=T::value};}; '
                  'export A<Value> anchor;')
case('enum_dependent_value', dependent_enum,
     dependent_enum.replace('value=1', 'value=7'),
     enum_use.replace('A<int>', 'A<Value>'), True, 'member_lookup')

# The specialization list can point at the consumer definition rather than
# the imported declaration. Compare the imported interface on both sides.
primary = ('export struct A {template<class T> static T f(T);}; '
           'template<class T> T A::f(T x){return x;}')
spec = primary + ' template<> int A::f<int>(int);'
spec_use = 'template<> int A::f<int>(int x){return x;} int use(){return A::f(1);}'
case('local_specialization_definition', spec, spec, spec_use, False,
     'member_lookup', 'module M;\n')
case('specialization_removed', spec, primary, spec_use, True,
     'member_lookup', 'module M;\n')
case('specialization_added', spec, spec+' template<> float A::f<float>(float);',
     spec_use, True, 'member_lookup', 'module M;\n')
case('specialization_deleted', spec,
     spec.replace('template<> int A::f<int>(int);',
                  'template<> int A::f<int>(int) = delete;'),
     spec_use, True, 'member_lookup', 'module M;\n')
case('consumer_only_specialization', primary, primary, spec_use, False,
     'member_lookup', 'module M;\n')

c = 'export extern "C" int f(int);'
c_use = 'namespace N {extern "C" int f(int); int use(){return f(1);}}'
case('local_c_binding', c, c, c_use, False, 'overload_name')
case('local_c_binding_qualified', c, c,
     c_use.replace('return f(1)', 'return N::f(1)'), False, 'overload_name')
case('local_c_binding_directive', c, c,
     'namespace N {extern "C" int f(int);} using namespace N; '
     'int use(){return f(1);}', False, 'overload_name')
case('local_c_binding_using', c, c,
     'namespace N {extern "C" int f(int);} namespace U {using N::f; '
     'int use(){return f(1);}}', False, 'overload_name')
case('local_c_binding_signature', c, c.replace('int f(int)', 'long f(int)'),
     c_use, True, 'overload_name')
case('local_c_binding_removed', c, 'export int unrelated;',
     c_use, True, 'overload_name')
case('local_c_binding_global_overload', c, c+' export int f(double);',
     c_use, False, 'overload_name')
case('local_c_binding_local_overload', c,
     c+' export namespace N {int f(double);}',
     c_use, True, 'overload_name')
case('local_c_binding_unselected', c, c.replace('int f(int)', 'long f(int)'),
     'namespace N {extern "C" int f(int); double f(double x){return x;} '
     'double use(){return f(1.0);}}', True, 'overload_name')
case('local_c_binding_local_default', c, c,
     c_use.replace('int f(int);', 'int f(int=1);').replace('f(1)', 'f()'),
     False, 'overload_name')
hiding = (c+' export namespace Other {int f(double);} '
          'export namespace N {using namespace Other;}')
for qualified in [False, True]:
    user = c_use.replace('return f(1)', 'return N::f(1)') if qualified else c_use
    case('local_c_binding_hiding_'+str(qualified), hiding,
         hiding.replace('int f(double);', 'int f(double); int f(int);'),
         user, False, 'overload_name')

for reduced in [False, True]:
    emit = '-emit-reduced-module-interface' if reduced else '-emit-module-interface'
    for name, old, new, user, rebuild, kind, prefix in cases:
        print('Checking', name, 'reduced', reduced, flush=True)
        folder = root / (name + ('-reduced' if reduced else '-full'))
        folder.mkdir(exist_ok=True)
        source = folder / 'user.cpp'
        source.write_text(prefix + user)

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
                if name.startswith('local_c_binding'):
                    assert any(d.get('lookup', {}).get('binding_identity')
                               for d in data['decl_deps']), (name, data)
                assert all(d['impact'] != '0xffffffffffffffff'
                           for d in data['decl_deps']), (name, data)
            for reasons in [[], ['-fmodule-rebuild-query-reasons']]:
                result = json.loads(run(imports + reasons + [str(source),
                    '-query-module-rebuild-info',
                    '-fmodule-rebuild-query-snapshot=' + str(snapshot)]))
                assert result['needs_rebuild'] == (version == 'new' and rebuild), (
                    name, version, reduced, result)


# Force the non-exported redeclaration to be deserialized by constant
# evaluation before lookup sees the exported one. Query mode loads the
# exported partition first. Neither canonical choice may change visibility.
for reduced in [False, True]:
    emit = '-emit-reduced-module-interface' if reduced else '-emit-module-interface'
    for order in ['ZA', 'AZ']:
        for change in ['unchanged', 'unused', 'overload', 'remove_export']:
            folder = root / ('visibility-'+order+'-'+change+'-'+str(reduced))
            folder.mkdir(exist_ok=True)
            source = folder / 'user.cpp'
            source.write_text('module M:User;\nimport :'+order[0]+';\nimport :'+order[1]+
                              ';\nconstexpr auto ptr = anchor();\n'
                              'namespace N {int use(){return f();}}')
            snapshot = folder / 'user.json'
            for version in ['old', 'new']:
                modules = {'Z': 'module M:Z;\nnamespace N {int f();}\n'
                                'constexpr auto anchor(){return &N::f;}',
                           'A': 'export module M:A;\nexport namespace N {int f();}'}
                if version == 'new':
                    if change == 'unused':
                        modules['A'] += ' export int unused;'
                    if change == 'overload':
                        modules['A'] += ' export namespace N {int f(int);}'
                    if change == 'remove_export':
                        modules['A'] = modules['A'].replace('export namespace', 'namespace')
                imports = []
                for name, text in modules.items():
                    module = folder / (version+name+'.cppm')
                    module.write_text(text)
                    pcm = module.with_suffix('.pcm')
                    run([emit, str(module), '-o', str(pcm)])
                    imports.append('-fmodule-file=M:'+name+'='+str(pcm))
                if version == 'old':
                    run(imports+[str(source), '-emit-llvm', '-o', str(folder/'user.ll'),
                                 '-ftu-snapshot-format=json', '-ftu-snapshot-output='+str(snapshot)])
                for reasons in [[], ['-fmodule-rebuild-query-reasons']]:
                    result = json.loads(run(imports+reasons+[str(source),
                        '-query-module-rebuild-info',
                        '-fmodule-rebuild-query-snapshot='+str(snapshot)]))
                    assert result['needs_rebuild'] == (
                        version == 'new' and change in ['overload', 'remove_export']), (
                        'visibility', reduced, order, change, version, result)
