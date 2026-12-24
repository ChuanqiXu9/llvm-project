// REQUIRES: x86-registered-target
// RUN: split-file %s %t
// RUN: %python %t/check.py %t %clang_cc1

//--- traits.cppm
export module M;
export template<class T> struct Traits { using type = int; };
template<class T> concept HasType = requires { typename Traits<T>::type; };
template<class T> concept Enabled = sizeof(T) >= 1;
export template<class T> requires (HasType<T> && Enabled<T>)
struct Traits<T *> { using type = char; };

//--- traits.cpp
import M;
int use() { return sizeof(Traits<int *>::type); }

//--- overload.cppm
export module M;
constexpr int leaf() { return 1; }
template<class T> constexpr int right(T);
export template<class T> constexpr int left(T x)
  requires requires { right(x); }
{ return right(x); }

template<class T> constexpr int right(T x) {
  return x ? left(x - 1) : leaf();
}

//--- overload.cpp
import M;
int use() { constexpr int result = left(2); return result; }

//--- common.h
template<class T> constexpr int greater(T);
template<class T> constexpr int less(T t) requires requires { greater(t); }
{ return greater(t); }
template<class T> constexpr int greater(T t) {
  return t ? less(t - 1) + 1 : 1;
}
struct Key {
  int value;
  Key(int n) : value(less(n)) {}
};

//--- merged.cppm
export module M;
import A;
import B;
export inline const Key key(2);

//--- merged.cpp
import M;
int use() { return key.value; }

//--- check.py
import json
from pathlib import Path
import subprocess
import sys

root = Path(sys.argv[1])
cc = sys.argv[2:] + ['-std=c++20', '-triple', 'x86_64-unknown-linux-gnu']

def run(*args):
    return subprocess.run(cc + list(args), cwd=root, check=True,
                          stdout=subprocess.PIPE, text=True).stdout

for emit in ['-emit-module-interface', '-emit-reduced-module-interface']:
    imports = []
    for name in ['A', 'B']:
        # Two independent GMFs supply the same definitions to M.
        (root / (name + '.cppm')).write_text(
            'module;\n#include "common.h"\n'
            'export module ' + name + ';\n'
            'export using ::Key;\n')
        run(emit, name + '.cppm', '-o', name + '.pcm')
        imports.append('-fmodule-file=' + name + '=' + name + '.pcm')

    for case, before, after, value in [
        ('traits', '>= 1', '< 1', 4),
        ('overload', 'return 1;', 'return 2;', 2),
        ('merged', 'key(2)', 'key(3)', None),
    ]:
        deps = imports if case == 'merged' else []
        args = deps + ['-fmodule-file=M=M.pcm', case + '.cpp']
        module = (root / (case + '.cppm')).read_text()
        for index, body in enumerate([module, module + '\nint unrelated();\n',
                                      module.replace(before, after)]):
            (root / 'M.cppm').write_text(body)
            run(emit, 'M.cppm', '-o', 'M.pcm', *deps)
            save = ['-ftu-snapshot-format=json', '-ftu-snapshot-output=old.json']
            ir = run(*args, '-emit-llvm', '-o', '-', *(save if index == 0 else []))
            if value is not None:
                assert 'ret i32 %d\n' % (value if index == 2 else 1) in ir, ir
            if index == 0:
                snapshot = json.loads((root / 'old.json').read_text())
                if case == 'traits':
                    assert any(d['kind'] == 'template_selection'
                               for d in snapshot['decl_deps']), snapshot
                # Exercise replay independently of the byte-equality fast path.
                snapshot.pop('lookup_inputs', None)
                (root / 'replay.json').write_text(json.dumps(snapshot))
            for path in ['old.json', 'replay.json']:
                result = json.loads(run(*args, '-query-module-rebuild-info',
                                        '-fmodule-rebuild-query-reasons',
                                        '-fmodule-rebuild-query-snapshot=' + path))
                assert result['needs_rebuild'] == (index == 2), (case, index, result)
                assert bool(result['reasons']) == (index == 2), (case, index, result)
                assert all(r['kind'] not in ('query-error', 'decl-impact-cycle',
                                             'template-selection-unavailable')
                           for r in result['reasons']), result
