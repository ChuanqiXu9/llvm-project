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


# B caches an instance of a class defined in M's global module fragment.
# Loading that instance also loads visible friend redeclarations, although
# the namespace declarations of get remain hidden. A using-declaration must
# expose its target independently of whether those friends have been loaded.
base = '''module;
namespace impl {
template<class T> struct A;
template<class T> int get(A<T>);
template<class T> struct A {
  template<class U> friend int get(A<U>);
};
}
export module M;
export namespace api {using impl::A; using impl::get;}
'''
use = 'int use(){return api::get(anchor);}'
cases = []


def case(name, old, new, user=use, rebuild=False):
    cases.append((name, old, new, user, rebuild))


case('cached_friend', base, base)
case('cached_friend_unqualified', base, base,
     'namespace api {int use(){return get(anchor);}}')
case('cached_friend_unused_member', base,
     base.replace('struct A {', 'struct A {static const int unused=43;'))
case('target_return_type', base, base.replace('int get(', 'long get('),
     rebuild=True)
case('using_removed', base, base.replace('using impl::get;', ''), rebuild=True)
case('overload_added_before_using', base,
     base.replace('export module M;',
                  'namespace impl {int get(A<int>);}\nexport module M;'),
     rebuild=True)
case('specialization_added', base,
     base + 'extern "C++" {template<> int impl::get<int>(impl::A<int>);}',
     rebuild=True)
defined = base.replace('template<class T> int get(A<T>);',
                       'template<class T> int get(A<T>) {return 1;}')
case('target_body', defined, defined.replace('return 1', 'return 2'),
     rebuild=True)
case('local_using', base, base,
     'namespace local {using api::get; int use(){return get(anchor);}}')
chain = base + 'export namespace other {using api::get;}'
case('using_chain', chain, chain, use.replace('api::get', 'other::get'))
case('using_chain_overload', chain,
     chain.replace('export module M;',
                   'namespace impl {int get(A<int>);}\nexport module M;'),
     use.replace('api::get', 'other::get'), True)
case('using_chain_removed', chain, chain.replace('using api::get;', ''),
     use.replace('api::get', 'other::get'), True)
repeated = base + 'export namespace other {using impl::get;}'
case('repeated_binding', repeated, repeated,
     'using namespace api; using namespace other; int use(){return get(anchor);}')

# A non-template target has no friends to accidentally make it visible.
# Its unselected overload must still contribute through an exported using.
plain = '''module;
namespace impl {int get(long);}
export module M;
export namespace api {using impl::get;}
'''
case('non_template', plain, plain, 'int use(){return api::get(1);}')
case('non_template_overload', plain,
     plain.replace('int get(long);', 'int get(long); int get(int);'),
     'int use(){return api::get(1);}', True)
# A using-declaration captures the overloads available at its declaration,
# not all later namespace overloads. Do not replay it as a namespace lookup.
case('overload_added_after_using', plain,
     plain + 'extern "C++" {namespace impl {int get(int);}}',
     'int use(){return api::get(1);}')
case('non_template_using_removed', plain, plain.replace('using impl::get;', ''),
     'int use(){return api::get(1);}', True)
case('unselected_target', plain,
     plain.replace('int get(long);', 'double get(long);'),
     'namespace api {int get(int x){return x;} int use(){return get(1);}}', True)

for reduced in [False, True]:
    emit = '-emit-reduced-module-interface' if reduced else '-emit-module-interface'
    for name, old, new, user, rebuild in cases:
        print('Checking', name, 'reduced', reduced, flush=True)
        folder = root / (name + ('-reduced' if reduced else '-full'))
        folder.mkdir(exist_ok=True)
        source = folder / 'user.cpp'
        source.write_text('import B;\n' + user)
        snapshot = folder / 'user.json'
        for version, text in [('old', old), ('new', new)]:
            module = folder / (version + 'M.cppm')
            module.write_text(text)
            pcm = module.with_suffix('.pcm')
            run([emit, str(module), '-o', str(pcm)])
            imports = ['-fmodule-file=M=' + str(pcm)]
            cache = folder / (version + 'B.cppm')
            cache.write_text('export module B;\nexport import M;\n' +
                             ('export api::A<int> anchor;' if 'struct A' in text else ''))
            run(imports + [emit, str(cache), '-o', str(cache.with_suffix('.pcm'))])
            imports += ['-fmodule-file=B=' + str(cache.with_suffix('.pcm'))]
            if version == 'old':
                run(imports + [str(source), '-emit-llvm', '-o',
                               str(folder / 'user.ll'),
                               '-ftu-snapshot-format=json', '-ftu-snapshot-output=' + str(snapshot)])
                deps = json.loads(snapshot.read_text())['decl_deps']
                assert any(d['kind'] == 'overload_name' for d in deps), (name, deps)
                assert all(d['impact'] != '0xffffffffffffffff' for d in deps), (name, deps)
            for reasons in [[], ['-fmodule-rebuild-query-reasons']]:
                result = json.loads(run(imports + reasons + [str(source),
                    '-query-module-rebuild-info',
                    '-fmodule-rebuild-query-snapshot=' + str(snapshot)]))
                assert result['needs_rebuild'] == (version == 'new' and rebuild), (
                    name, version, reduced, result)
