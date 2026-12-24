// REQUIRES: x86-registered-target
// RUN: split-file %s %t
// RUN: %python %t/check.py %t %clang_cc1

//--- check.py
import json
from pathlib import Path
import subprocess
import sys

root = Path(sys.argv[1])
cc1 = sys.argv[2:] + ['-std=c++20', '-triple', 'x86_64-unknown-linux-gnu',
                      '-fenable-matrix']

def run(*args):
    return subprocess.run(cc1 + list(args), cwd=root, check=True,
                          text=True, stdout=subprocess.PIPE).stdout

def check(old, new, user, expect_change=True):
    (root / 'use.cpp').write_text(user)
    for emit in ['-emit-module-interface', '-emit-reduced-module-interface']:
        for i, module in enumerate([old, '// moved\n' + old, new]):
            (root / 'M.cppm').write_text(module)
            run(emit, 'M.cppm', '-o', 'M.pcm')
            args = ['-fmodule-file=M=M.pcm', 'use.cpp']
            save = ['-ftu-snapshot-format=json', '-ftu-snapshot-output=old.json']
            ir = run(*args, '-emit-llvm', '-o', '-', *(save if i == 0 else []))
            changed = i == 2 and expect_change
            assert f'ret i32 {int(changed)}\n' in ir, (module, ir)
            if i == 0:
                # Exercise AST replay even when the PCM bytes have not changed.
                snapshot = json.loads((root / 'old.json').read_text())
                snapshot.pop('lookup_inputs', None)
                (root / 'replay.json').write_text(json.dumps(snapshot))
            for name in ['old.json', 'replay.json']:
                for flags in [[], ['-fmodule-rebuild-query-reasons']]:
                    result = json.loads(run(*args, '-query-module-rebuild-info',
                                            '-fmodule-rebuild-query-snapshot=' + name,
                                            *flags))
                    assert result['needs_rebuild'] == changed, (emit, module, name, result)
                    if flags and changed:
                        assert all(r['kind'] not in ('query-error', 'decl-impact-cycle')
                                   for r in result['reasons']), result

interface = 'export module M;\n'
requires_call = ('template<class T> concept Accepts = requires(T a) { take(a); };'
                 'int use() { return Accepts<Arg>; }')

# Parsing an equivalent dependent noexcept before importing M can change which
# function type is canonical. The exception specification still matters.
module = interface + 'export template<class T> void take() noexcept(sizeof(T)>0) {}'
check(module, module.replace('>0', '==0'),
      'template<class T> void other() noexcept(sizeof(T)>0) {}\n'
      'import M;\nint use() { take<int>(); return !noexcept(take<int>()); }')

# Substitution into an alias argument can fail even when the resulting type
# is independent of that argument.
arg = 'struct Arg { using good = int; };'
module = (interface + 'export template<class> using Void = void;'
          'export template<class T> Void<typename T::bad> take(T);')
check(module, module.replace('::bad', '::good'), 'import M;\n' + arg + requires_call)
# Only a private alias definition changes. Exercise both an alias used as a
# discarded argument and a chain of definitions behind the candidate's name.
for aliases, signature in [
    ('template<class T> using Helper = typename T::bad;',
     'Void<Helper<T>> take(T);'),
    ('template<class T> using Ret = Void<typename T::bad>;'
     'template<class T> using R = Ret<T>;', 'R<T> take(T);'),
]:
    module = (interface + 'template<class> using Void = void;' + aliases +
              'export template<class T> ' + signature)
    check(module, module.replace('::bad', '::good'), 'import M;\n' + arg + requires_call)
module = (interface + 'template<class T> using Helper = typename T::bad;'
          'export template<class T, class = Helper<T>> void take(T);')
check(module, module.replace('::bad', '::good'), 'import M;\n' + arg + requires_call)
module = (interface + 'export template<class> using Int = int;'
          'export template<class> struct W { template<class U>'
          ' void take(U, Int<typename U::bad>); };')
check(module, module.replace('::bad', '::good'), 'import M;\n' + arg +
      'template<class T> concept Accepts = requires(W<int> w, T a) { w.take(a, 1); };'
      'int use() { return Accepts<Arg>; }')

# Seed forms the same dependent type before M is imported. AST replay sees
# only Ptr, so the substitution of Del into the trait has a different owner.
# Changing the actual substitution requirement must still affect viability.
(root / 'input.h').write_text('''
template<bool, class T = void> struct Enable {};
template<class T> struct Enable<true, T> { using type = T; };
template<bool B> using If = typename Enable<B>::type;
template<class D, class U> struct Trait {
  static constexpr bool value = false, other = true;
};
struct Del {};
''')
pattern = '''template<class T, class D> struct Ptr {
  template<class U> using Can = If<Trait<D &, U &&>::value>;
  template<class U, class = Can<U>> void take(U);
};
'''
module = ('module;\n#include "input.h"\n' + interface + 'export ' + pattern +
          'export using P = Ptr<int, Del>; static_assert(sizeof(P));')
user = ('#include "input.h"\n' + pattern.replace('Ptr', 'Seed') +
        'static_assert(sizeof(Seed<long, Del>));\nimport M;\n'
        'template<class T> concept Accepts = requires(T &p) { p.take(1); };'
        'int use() { return Accepts<P>; }')
check(module, module.replace('::value', '::other'), user)

# The forward declaration and the imported definition denote the same type.
gmf = 'module; extern "C" { namespace N { struct X { int n; }; } }\n' + interface
for primary, specialization, use in [
    ('template<class> constexpr int v = 0;',
     'template<> constexpr int v<N::X> = 1;', 'v<N::X>'),
    ('template<class> struct Box { static constexpr int v = 0; };',
     'template<> struct Box<N::X> { static constexpr int v = 1; };', 'Box<N::X>::v'),
]:
    module = gmf + 'export ' + primary
    check(module, module + ' export ' + specialization,
          'namespace N { struct X; }\nimport M;\nint use() { return ' + use + '; }')

# The same value or template is a specialization argument on both sides of
# the import, even when only the module sees its definition.
for definition, forward, param, argument in [
    ('int x;', 'extern int x;', 'auto', '&x'),
    ('int x(long) {return 0;}', 'int x(const long);', 'auto', '&x'),
    ('template<class> struct x {};', 'template<class> struct x;',
     'template<class> class', 'x'),
]:
    (root / 'input.h').write_text('namespace N {' + definition + '}')
    module = ('module;\n#include "input.h"\n' + interface + 'export using N::x;'
              'export template<' + param + '> struct Box { char a[1]; };')
    user = ('namespace N {' + forward + '}\nimport M;\nint use() {'
            'return sizeof(Box<' + argument + '>) - 1; }')
    check(module, module + ' export template<> struct Box<' + argument +
          '> { char a[2]; };', user)

# These function addresses have identical types, names and declaration
# contexts. Their template arguments distinguish them.
(root / 'input.h').write_text('namespace N { template<int> int x() { return 0; } }')
module = ('module;\n#include "input.h"\n' + interface + 'export using N::x;'
          'export template<auto> struct Box { char a[1]; };')
user = ('namespace N { template<int> int x(); }\nimport M;\nint use() {'
        'return sizeof(Box<&x<0>>) - 1; }')
check(module, module + ' export template<> struct Box<&x<1>>'
      ' { char a[2]; };', user, expect_change=False)

for storage in ['export inline', 'static']:
    module = (interface + f'{storage} constexpr auto a = []{{}};'
              f'{storage} constexpr auto b = []{{}}; export using A = decltype(a);'
              'export void take(decltype(b)*);')
    check(module, module.replace('decltype(b)', 'decltype(a)'),
          'import M;\nusing Arg = A*;' + requires_call)

def matrix_type(element, rows, cols):
    return f'{element} __attribute__((matrix_type({rows},{cols})))'

target = matrix_type('int', 2, 2)
for other in [matrix_type('int', 3, 2), matrix_type('int', 2, 3),
              matrix_type('float', 2, 2)]:
    module = interface + 'using Mat = ' + other + '; export void take(Mat*);'
    check(module, module.replace(other, target),
          'import M;\nusing Mat2 = ' + target + '; using Arg = Mat2*;' + requires_call)
