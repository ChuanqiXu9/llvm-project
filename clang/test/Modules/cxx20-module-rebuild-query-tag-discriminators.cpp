// RUN: split-file %s %t
// RUN: %python %t/check.py %t %clang_cc1

//--- M.cppm
export module M;

// Internal non-inline functions need no ABI mangling numbers for their tags.
static int local() {
  int result;
  { struct R { char x; }; R r{}; result = sizeof(r); }
  { struct R { char x[N]; }; R r{}; result += sizeof(r); }
  return result;
}
export inline int call_local() { return local(); }

export inline auto make_local() {
  { typedef struct { int x; } R; R r{}; }
  typedef struct { char x[N]; } R;
  return R{};
}

export template<class T> struct Members {
  struct { char x; } a[2];
  struct { T x[N]; } b[2];
  struct { char x; } *p;
  typedef struct { T x[N]; } *Ptr;
  Ptr q;
  union { char first; };
  union { T second[N]; };
  union { int : 1; };
  union { long : 9; };
  enum : int {} e;
  enum : int {} f;
};
export inline Members<char> force() { return {}; }

//--- member.cpp
import M;
int use(Members<char> &h) {
  auto instance = force();
  auto p = *h.p;
  auto q = *h.q;
  return sizeof(p) + sizeof(q) + sizeof(h.a[0]) + sizeof(h.b[0]) +
         sizeof(instance.first) + sizeof(h.second) + sizeof(h.e) + sizeof(h.f);
}

//--- local.cpp
import M;
int use() { return call_local(); }

//--- B.cppm
export module B;
import M;
export template<class T> struct Box { T value; };
export inline auto make_box() { return Box<decltype(make_local())>{}; }

//--- box.cpp
import B;
int use() { return sizeof(make_box().value.x); }

//--- check.py
import json
from pathlib import Path
import subprocess
import sys

directory, *cc1 = sys.argv[1:]
root = Path(directory)

def run(*args):
    return subprocess.check_output([*cc1, '-std=c++20', *args], cwd=root,
                                   text=True)

imports = ['-fmodule-file=M=M.pcm', '-fmodule-file=B=B.pcm']
for emit in ['-emit-module-interface', '-emit-reduced-module-interface']:
    for n in [3, 7]:
        define = f'-DN={n}'
        run(emit, define, 'M.cppm', '-o', 'M.pcm')
        run(emit, imports[0], 'B.cppm', '-o', 'B.pcm')
        for name in ['local', 'member', 'box']:
            # Always query the snapshot taken with N=3.
            use = [name + '.cpp', *imports]
            snapshot = name + '.json'
            output = ['-emit-llvm', '-o', name + '.ll']
            if n == 3:
                output += ['-ftu-snapshot-format=json',
                           '-ftu-snapshot-output=' + snapshot]
            run(*use, *output)
            if name == 'box':
                assert f'ret i32 {n}' in (root / 'box.ll').read_text()
            deps = json.loads((root / snapshot).read_text())['decl_deps']
            assert all(int(d['impact'], 16) != (1 << 64) - 1 for d in deps), deps
            if name == 'local':
                abi = [d for d in deps if d['kind'] == 'class_abi']
                assert len({d['identity'] for d in abi}) == 2, abi
            if name == 'member':
                # The enclosing class, four unnamed records and four unions.
                abi = [d for d in deps if d['kind'] == 'class_abi']
                assert len({d['identity'] for d in abi}) == 9, abi
                # Both empty enums appear in the pattern and specialization.
                enums = [d for d in deps if d['kind'] == 'enum']
                assert len({d['identity'] for d in enums}) == 4, enums
            for options in [[], ['-fmodule-rebuild-query-reasons']]:
                result = json.loads(run(*use, *options, '-query-module-rebuild-info',
                                        '-fmodule-rebuild-query-snapshot=' + snapshot))
                assert result['needs_rebuild'] == (n != 3), (emit, name, n, result)
                assert all(r['kind'] != 'decl-impact-cycle'
                           for r in result.get('reasons', [])), result
