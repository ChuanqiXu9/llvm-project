// REQUIRES: x86-registered-target
// RUN: split-file %s %t
// RUN: %python %t/check.py %t %clang_cc1

//--- values.cppm
export module M;
using Hidden = void() EXCEPTION_SPEC;
export using Callback = Hidden;
export extern Hidden *global_cb;
export template<class> inline Hidden *var_cb = nullptr;
export struct S {
  using Type = Hidden;
  static Hidden *static_cb;
  Hidden *field;
};

//--- constraints.cppm
export module M;
export template<class T> struct X {
  constexpr int check() const { return METHOD_VALUE; }
  X() requires (GUARD) = default;
};
export struct Probe { constexpr bool flag() const { return FLAG; } };
export template<class T> concept Enabled = ((T{}.*&T::flag)());

//--- check.py
import json
from pathlib import Path
import subprocess
import sys

root = Path(sys.argv[1])
cc1 = sys.argv[2:] + ['-std=c++20', '-triple', 'x86_64-unknown-linux-gnu']

def run(*args):
    return subprocess.run(cc1 + list(args), cwd=root, check=True, text=True,
                          stdout=subprocess.PIPE).stdout

def build(source):
    (root / 'M.cppm').write_text(source)
    run(emit, 'M.cppm', '-o', 'M.pcm')

def check(name, source, value, *, baseline=False, rebuild=False):
    tu = name + '.cpp'
    (root / tu).write_text('import M;\n' + source)
    args = ['-fmodule-file=M=M.pcm', tu]
    snapshot = name + '.json'
    save = ['-ftu-snapshot-format=json', '-ftu-snapshot-output=' + snapshot]
    ir = run(*args, '-emit-llvm', '-O1', '-o', '-', *(save if baseline else []))
    assert f'ret i32 {value}\n' in ir, (name, ir)
    for flags in [[], ['-fmodule-rebuild-query-reasons']]:
        result = json.loads(run(*args, '-query-module-rebuild-info', *flags,
                                '-fmodule-rebuild-query-snapshot=' + snapshot))
        assert result['needs_rebuild'] == rebuild, (emit, name, result)
        if flags and not rebuild:
            assert result['reasons'] == [], (name, result)

for emit in ['-emit-module-interface', '-emit-reduced-module-interface']:
    values = (root / 'values.cppm').read_text()
    for i, spec in enumerate(['', 'noexcept(false)', 'noexcept']):
        build(values.replace('EXCEPTION_SPEC', spec))
        for name, ty in [('alias', 'Callback*'), ('nested_alias', 'S::Type*'),
                         ('global', 'decltype(global_cb)'), ('var', 'decltype(var_cb<int>)'),
                         ('static', 'decltype(S::static_cb)'), ('field', 'decltype(S::field)')]:
            check(name, 'int use() { return __is_same(' + ty + ', void(*)() noexcept); }',
                  int(i == 2), baseline=i == 0, rebuild=i == 2)
        check('binding', 'int use(S &s) { auto &[cb] = s; return noexcept(cb()); }',
              int(i == 2), baseline=i == 0, rebuild=i == 2)
        check('aggregate', 'template<class T> concept CanInit = requires(void (*p)()) { T{p}; };'
              'int use() { return CanInit<S>; }', int(i != 2), baseline=i == 0, rebuild=i == 2)
        check('pointer', 'int use(S *) { return 1; }', 1, baseline=i == 0)

    constraints = (root / 'constraints.cppm').read_text()
    for order in ['&X::check OP nullptr', 'nullptr OP &X::check']:
        for i, (op, method, flag) in enumerate([('!=', 1, 'false'), ('!=', 2, 'true'),
                                                ('==', 1, 'false')]):
            build(constraints.replace('GUARD', order.replace('OP', op))
                  .replace('METHOD_VALUE', str(method)).replace('FLAG', flag))
            if i != 1:
                check('construct', 'int use() { return __is_constructible(X<int>); }',
                      int(i != 2), baseline=i == 0, rebuild=i == 2)
            if i != 2:
                check('call', 'int use() { return X<int>{}.check(); }', method,
                      baseline=i == 0, rebuild=i == 1)
            check('pointer_call', 'int use() { return Enabled<Probe>; }',
                  int(i == 1), baseline=i == 0, rebuild=i == 1)

    # Forming the address of a constexpr method can instantiate its body.
    # Preserve the consumer's dependency even when it only asks about the ctor.
    build(constraints.replace('GUARD', 'nullptr != &X::check')
          .replace('return METHOD_VALUE;', 'static_assert(sizeof(T) == 0); return 1;')
          .replace('FLAG', 'false'))
    args = ['-fmodule-file=M=M.pcm', 'construct.cpp']
    result = json.loads(run(*args, '-query-module-rebuild-info',
                            '-fmodule-rebuild-query-snapshot=construct.json',
                            '-fmodule-rebuild-query-reasons'))
    assert result['needs_rebuild'] and any(r['kind'] == 'decl-impact-changed'
                                           for r in result['reasons']), result
    failed = subprocess.run(cc1 + args + ['-fsyntax-only'], cwd=root,
                            text=True, stderr=subprocess.PIPE)
    assert failed.returncode and 'static assertion failed' in failed.stderr
