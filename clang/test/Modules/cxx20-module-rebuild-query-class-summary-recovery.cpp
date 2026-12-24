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


def case(name, old, new, user, rebuild, header='', before_import=''):
    cases.append((name, old, new, user, rebuild, header, before_import))


# The target synthesizes __va_list_tag locally even when its constructors are
# imported. No provider table entry is required for this builtin's properties.
va = 'export inline void f(){ __builtin_va_list ap; }'
va_use = 'void use(){ __builtin_va_list ap; f(); }'
case('builtin_va_list', va, va, va_use, False)
case('builtin_unrelated', va, va + ' export constexpr int unused=43;', va_use, False)
case('builtin_used_body', va, va.replace('ap;', 'ap; int x=1;'), va_use, True)

# Member template declarations can be cached without their definitions in an
# instantiated outer class. Keep the primary/partial/member-specialization
# dependencies when recovering the original provider declaration.
outer = ('export template<class T> struct Outer { '
         'template<class U> struct Inner { static constexpr int value=1; }; }; '
         'export Outer<int> anchor;')
use = 'int use(){return Outer<int>::Inner<int>::value;}'
case('member_template', outer, outer, use, False)
case('member_template_value', outer, outer.replace('value=1', 'value=2'), use, True)
partial = ('export template<class T> struct Outer { '
           'template<class U, bool B> struct Inner; '
           'template<class U> struct Inner<U,true> { static constexpr int value=1; }; '
           'template<class U> struct Inner<U,false> { static constexpr int value=2; }; }; '
           'export Outer<int> anchor;')
partial_use = 'int use(){return Outer<int>::Inner<int,true>::value;}'
case('member_partial', partial, partial, partial_use, False)
case('member_partial_value', partial, partial.replace('value=1', 'value=3'), partial_use, True)
specialized = (outer + ' template<> template<class U> '
               'struct Outer<int>::Inner { static constexpr int value=3; };')
# Avoid instantiating the outer before declaring the member specialization.
specialized = specialized.replace('export Outer<int> anchor;', '')
case('member_specialized', specialized, specialized, use, False)
case('member_specialized_value', specialized,
     specialized.replace('value=3', 'value=4'), use, True)

# Merge a textual definition with imported declarations. Keep dependencies on
# imported members, including a selected partial whose canonical node is local.
hdr = 'template<class T> struct A { T value; };'
merged = ('module;\n#include "decls.h"\nexport module M; '
          'export inline A<int> copy(const A<int>& a){ return a; }')
case('merged_header', merged, merged, 'A<int> use(const A<int>& a){return copy(a);}', False, hdr)
case('merged_header_body', merged, merged.replace('return a;', 'return A<int>{7};'),
     'A<int> use(const A<int>& a){return copy(a);}', True, hdr)
hdr_partial = partial.split('export Outer<int> anchor;')[0].removeprefix('export ')
merged_partial = ('module;\n#include "decls.h"\nexport module M; '
                  'export Outer<int> anchor;')
case('merged_partial', merged_partial, merged_partial, partial_use, False, hdr_partial)

# These reproduce the provider/consumer merge order from Holo. Export-all
# imports the header entities; the consumer has already parsed their canonical
# declarations locally, while the instantiated member templates are cached in M.
export_header = 'module;\n#include "decls.h"\nexport module M; '
merged_early = export_header + 'export inline A<int> copy(const A<int>& a){return a;}'
case('merged_local_instance', merged_early, merged_early,
     'A<int> use(const A<int>& a){return a;}', False, hdr,
     'static_assert(sizeof(A<int>) > 0);\n')
box_header = ('template<class T> struct Box { template<class U> struct Enable { '
              'static constexpr bool value=sizeof(T)==sizeof(U); }; };')
box_module = export_header + 'export Box<int> anchor;'
box_user = 'static_assert(Box<int>::Enable<int>::value);'
case('cached_member_template_header', box_module, box_module, box_user, False, box_header)
case('cached_member_template_unrelated', box_module,
     box_module + ' export int unrelated;', box_user, False, box_header)
partial_header = box_header.replace('template<class U> struct Enable {',
    'template<class U, bool B=true> struct Enable; '
    'template<class U> struct Enable<U,true> {')
case('cached_partial_header', box_module, box_module, box_user, False, partial_header)
case('cached_partial_unrelated', box_module,
     box_module + ' export int unrelated;', box_user, False, partial_header)

for reduced in [False, True]:
    emit = '-emit-reduced-module-interface' if reduced else '-emit-module-interface'
    for name, old, new, user, rebuild, header, before_import in cases:
        print('Checking', name, 'reduced', reduced, flush=True)
        folder = root / (name + ('-reduced' if reduced else '-full'))
        folder.mkdir(exist_ok=True)
        source = folder / 'user.cpp'
        prefix = '#include "decls.h"\n' if header else ''
        source.write_text(prefix + before_import + 'import M;\n' + user)
        (folder / 'decls.h').write_text(header)
        snapshot = folder / 'user.json'
        for version, text in [('old', old), ('new', new)]:
            module = folder / (version + '.cppm')
            module.write_text(text if text.startswith(('module;', '#pragma')) else
                              'export module M;\n' + text)
            pcm = module.with_suffix('.pcm')
            run([emit, str(module), '-o', str(pcm)])
            imports = ['-fmodule-file=M=' + str(pcm)]
            if version == 'old':
                run(imports + [str(source), '-emit-llvm', '-o', str(folder / 'user.ll'),
                               '-ftu-snapshot-format=json', '-ftu-snapshot-output=' + str(snapshot)])
                data = json.loads(snapshot.read_text())
                assert all(d['impact'] != '0xffffffffffffffff'
                           for d in data['decl_deps']), (name, data)
            for reasons in [[], ['-fmodule-rebuild-query-reasons']]:
                result = json.loads(run(imports + reasons + [str(source),
                    '-query-module-rebuild-info',
                    '-fmodule-rebuild-query-snapshot=' + str(snapshot)]))
                assert result['needs_rebuild'] == (version == 'new' and rebuild), (
                    name, version, reduced, result)

# Distinct BMIs can cache different operation states for the same header class.
# A local canonical declaration and the query's imported definition must observe
# the same set of provider summaries, independent of import order.
for reduced in [False, True]:
    folder = root / ('merged-copies-reduced' if reduced else 'merged-copies-full')
    folder.mkdir(exist_ok=True)
    emit = '-emit-reduced-module-interface' if reduced else '-emit-module-interface'
    (folder / 'decls.h').write_text(
        'template<class T> struct A { T value; A()=default; '
        'A(const A&)=default; A& operator=(const A&)=default; };')

    def provider(name, body, label):
        source = folder / (label + '.cppm')
        pcm = source.with_suffix('.pcm')
        source.write_text('module;\n'
                          '#include "decls.h"\nexport module ' + name + ';\n' + body)
        run([emit, str(source), '-o', str(pcm)])
        return '-fmodule-file=' + name + '=' + str(pcm)

    p = provider('P', 'export inline void f(A<int>& a,const A<int>& b){a=b;}', 'p')
    q = provider('Q', 'export A<int> copy(const A<int>& a){return a;}', 'q')
    changed_p = provider('P', 'export inline void f(A<int>& a,const A<int>& b){a.value=b.value+1;}', 'changed-p')
    for order in ['PQ', 'QP']:
        source = folder / (order + '.cpp')
        snapshot = source.with_suffix('.json')
        source.write_text('#include "decls.h"\nstatic_assert(sizeof(A<int>)>0);\n' +
                          ''.join('import ' + name + ';\n' for name in order) +
                          'void use(A<int>& a,const A<int>& b){a=b; f(a,b);}')
        run([p, q, str(source), '-emit-llvm', '-o', str(source.with_suffix('.ll')),
             '-ftu-snapshot-format=json', '-ftu-snapshot-output=' + str(snapshot)])
        data = json.loads(snapshot.read_text())
        assert all(d['impact'] != '0xffffffffffffffff' for d in data['decl_deps']), data
        for imports, expected in [([p, q], False), ([changed_p, q], True)]:
            for reasons in [[], ['-fmodule-rebuild-query-reasons']]:
                result = json.loads(run(imports + reasons + [str(source),
                    '-query-module-rebuild-info',
                    '-fmodule-rebuild-query-snapshot=' + str(snapshot)]))
                assert result['needs_rebuild'] == expected, (order, reduced, result)
