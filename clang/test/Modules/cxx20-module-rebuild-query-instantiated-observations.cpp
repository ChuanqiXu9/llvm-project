// REQUIRES: x86-registered-target
// RUN: split-file %s %t
// RUN: %python %t/test.py %clang %t %S/Inputs/module-rebuild-query-cases.py

//--- test.py
import json
from pathlib import Path
import subprocess
import sys

clang, directory, checker = sys.argv[1:]
root = Path(directory)
expect = {}

def case(name, old, new, user, expected):
    path = root / name
    path.mkdir(exist_ok=True)
    (path / 'old.cppm').write_text('export module M;\n' + old + '\n')
    (path / 'new.cppm').write_text('export module M;\n' + new + '\n')
    (path / 'user.cpp').write_text('import M;\n' + user + '\n')
    expect[name] = expected

unchanged = {'rebuild': False, 'same_ir': True}
values = {'old_ir': 'ret i32 1', 'new_ir': 'ret i32 2'}
false_true = {'old_ir': 'ret i1 false', 'new_ir': 'ret i1 true'}
true_false = {'old_ir': 'ret i1 true', 'new_ir': 'ret i1 false'}
old = 'export struct R { enum E { a=1 }; };'
new = 'export struct R { enum E { a=2 }; };'
for name, template, call in [
    ('enum_value', 'template<class T> constexpr int f(){return T::a;}', 'f<R>()'),
    ('enum_default', 'template<class T,int N=T::a> constexpr int f(){return N;}', 'f<R>()'),
    ('enum_scoped_name', 'template<class T> constexpr int f(){return int(T::E::a);}', 'f<R>()'),
]:
    user = 'int use(){return ' + call + ';}'
    case(name + '_local', old, new, template + user, values)
    case(name + '_imported', old + 'export ' + template,
         new + 'export ' + template, user, values)
    tail = template + 'export constexpr int g(){return ' + call + ';}'
    case(name + '_transitive', old.replace('export ', '') + tail,
         new.replace('export ', '') + tail, 'int use(){return g();}', values)
case('unused_enum', old, new, 'int use(){return sizeof(R);}', unchanged)
case('enum_constant_in_noexcept', old, new,
     'template<int N> void f() noexcept(N==1);'
     'template<class T> bool g(){return noexcept(f<T::a>());}'
     'bool use(){return g<R>();}', true_false)
case('enum_unevaluated_template', old, new,
     'template<class T> int f(){return noexcept(T::a);} int use(){return f<R>();}',
     unchanged)

# The category observation has its own table entry, so neither layout nor
# complete-type/member interfaces are needed for a consumer-side trait.
for trait, result in [('__is_union', false_true), ('__is_class', true_false)]:
    old = 'export struct R { int x; };'
    new = 'export union R { int x; };'
    case(trait + '_direct', old, new,
         'bool use(){return ' + trait + '(R);}',
         dict(result, decl_kind='type_category'))
    template = 'template<class T> constexpr bool f(){return ' + trait + '(T);}'
    case(trait + '_local_template', old, new,
         template + 'bool use(){return f<R>();}', result)
    case(trait + '_imported_template', old + 'export ' + template,
         new + 'export ' + template, 'bool use(){return f<R>();}', result)
    tail = template + 'export constexpr bool g(){return f<R>();}'
    case(trait + '_private_template', old.replace('export ', '') + tail,
         new.replace('export ', '') + tail, 'bool use(){return g();}', result)
    for suffix in ['layout', 'member_interface']:
        updated = ('export struct R { long x; };' if suffix == 'layout'
                   else 'export struct R { int x; long unused(); };')
        case(trait + '_' + suffix, old, updated,
             'bool use(){return ' + trait + '(R);}', unchanged)
        case(trait + '_' + suffix + '_template', old + 'export ' + template,
             updated + 'export ' + template,
             'bool use(){return f<R>();}', unchanged)
for name, expr in [
    ('unevaluated_category', 'noexcept(__is_union(R))'),
    ('unused_category_value', 'sizeof(__is_union(R)) > 0'),
    ('pointer_trait', '__is_pointer(R)'),
    ('same_trait', '__is_same(R, R)'),
]:
    case(name, 'export struct R { int x; };', 'export union R { int x; };',
         'bool use(){return ' + expr + ';}', unchanged)
old = 'export struct R { int x; };'
new = 'export struct R final { int x; };'
case('final_direct', old, new, 'bool use(){return __is_final(R);}', false_true)
tail = 'export constexpr bool f(){return __is_final(R);}'
case('final_transitive', old + tail, new + tail,
     'bool use(){return f();}', false_true)
case('final_base', old, new,
     'struct D:R{}; int use(){return sizeof(D);}',
     {'new_error': "base 'R' is marked 'final'"})
case('final_pointer_only', old, new, 'R *use(R *p){return p;}', unchanged)
case('final_field_only', old + 'export struct Outer { R r; };',
     new + 'export struct Outer { R r; };',
     'int use(){return sizeof(Outer);}', unchanged)

has_n = ('template<class T> concept HasN=requires{typename T::template N<int>;};'
         'bool use(){return HasN<R>;}')
for name, before, after, nested in [
    ('requires_clause', '', '', 'template<class T> requires(sizeof(T)>LIMIT) struct N{};'),
    ('requires_concept', 'template<class T> concept C=sizeof(T)>1;',
     'template<class T> concept C=sizeof(T)>8;', 'template<class T> requires C<T> struct N{};'),
    ('constrained_parameter', 'template<class T> concept C=sizeof(T)>1;',
     'template<class T> concept C=sizeof(T)>8;', 'template<C T> struct N{};'),
    ('requires_constant', 'constexpr int limit=1;', 'constexpr int limit=8;',
     'template<class T> requires(sizeof(T)>limit) struct N{};'),
]:
    case(name, before + 'export struct R{' + nested.replace('LIMIT', '1') + '};',
         after + 'export struct R{' + nested.replace('LIMIT', '8') + '};',
         has_n, true_false)
case('field_nested_constraint',
     'struct R{template<class T> requires(sizeof(T)>1) struct N{};};'
     'export struct Outer{R r;};',
     'struct R{template<class T> requires(sizeof(T)>8) struct N{};};'
     'export struct Outer{R r;};',
     'int use(){return sizeof(Outer);}', unchanged)
case('unused_nested_layout',
     'export struct R{template<class T> requires(sizeof(T)>1) struct N{int x;};};',
     'export struct R{template<class T> requires(sizeof(T)>1) struct N{long x;};};',
     has_n, unchanged)

# The resolved-specialization walk must not depend on unrelated cached uses.
case('unused_specialization',
     'template<class T> constexpr int f(){return sizeof(T);} export constexpr int g(){return f<int>();}',
     'template<class T> constexpr int f(){return sizeof(T);} static_assert(f<long>()==8); export constexpr int g(){return f<int>();}',
     'int use(){return g();}', unchanged)

(root / 'expect.json').write_text(json.dumps(expect))
subprocess.run([sys.executable, checker, clang, str(root)], check=True)

# Category-only queries stay on the lightweight table path in both modes.
path = root / '__is_union_direct'
data = json.loads((path / 'old.json').read_text())
assert [d['kind'] for d in data['decl_deps']] == ['type_category']
for version in ['old', 'new']:
    for reasons in [[], ['-fmodule-rebuild-query-reasons']]:
        args = [clang, '-cc1', '-std=c++20', '-fmodules-embed-all-files',
                '-triple', 'x86_64-unknown-linux-gnu', '-query-module-rebuild-info',
                '-fmodule-file=M=' + str(path / (version + '-M.pcm')),
                '-fmodule-rebuild-query-snapshot=' + str(path / 'old.json'),
                '-print-stats', str(path / 'user.cpp')] + reasons
        result = subprocess.run(args, capture_output=True, text=True)
        assert result.returncode == 0, result.stderr
        assert json.loads(result.stdout)['needs_rebuild'] == (version == 'new')
        assert '0 loaded SLocEntries allocated' in result.stderr, result.stderr
