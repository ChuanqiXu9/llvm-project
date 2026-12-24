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

# Equivalent export spellings must preserve ordinary lookup hiding. ExportDecl
# is transparent, including when nested inside an extern-C linkage context.
for spelling, decl in [
    ('declaration', 'namespace B { export int f(int); }'),
    ('namespace', 'export namespace B { int f(int); }'),
    ('linkage', 'namespace B { export extern "C" { int f(int); } }'),
]:
    case('hidden_' + spelling,
         'export namespace A { int f(double); } ' + decl,
         'export namespace A { int f(double); int f(int); } ' + decl,
         'namespace B { using namespace A; int use() { return f(1); } }',
         {'rebuild': False, 'same_ir': True})

# A candidate in an inner nominated namespace still participates. Normalizing
# ExportDecl must not suppress the direct observation of that local using path.
case('inner_candidate',
     'namespace B { export int f(double); export namespace A {} }',
     'namespace B { export int f(double); export namespace A { int f(int); } }',
     'namespace B { using namespace A; int use() { return f(1); } }',
     {'old_ir': 'call.*fEd', 'new_ir': 'call.*fEi',
      'decl_kind': 'overload_name'})

# Unexecuted builtin pointer arithmetic needs type validity, not a layout
# dependency. Exercise binary, compound-assignment and unary operators.
for name, body in [
    ('discarded_increment', 'if constexpr (false) { ++p; } return 1;'),
    ('discarded_add', 'if constexpr (false) { p += 1; } return 1;'),
    ('noexcept_add', 'return noexcept(p + 1);'),
    ('noexcept_decrement', 'return noexcept(--p);'),
    ('sizeof_difference', 'return sizeof(p - p);'),
    ('decltype_increment', 'decltype(++p) q = p; return q == p;'),
]:
    tail = 'export inline int f(R *p) { ' + body + ' }'
    case(name, 'struct R { int x; }; ' + tail,
         'struct R { long x; }; ' + tail,
         'int use() { return f(nullptr); }',
         {'rebuild': False, 'same_ir': True})

# Evaluated arithmetic, including a use after an unevaluated observation, must
# retain its function impact. Do not let the earlier observation mark R seen.
for name, body in [
    ('evaluated_increment', 'return ++p;'),
    ('evaluated_add', 'return p + 1;'),
    ('evaluated_after_noexcept', '(void)noexcept(p + 1); return p + 1;'),
    ('selected_increment', 'if constexpr (true) { ++p; } return p;'),
]:
    tail = 'export inline R *f(R *p) { ' + body + ' }'
    case(name, 'export struct R { int x; }; ' + tail,
         'export struct R { long x; }; ' + tail,
         'R *use(R *p) { return f(p); }',
         {'decl_kind': 'function',
          'old_ir': 'getelementptr .*?i64 4',
          'new_ir': 'getelementptr .*?i64 8'})

# Constant-evaluated array bounds inside an unevaluated operand still depend
# on layout even though surrounding pointer arithmetic does not execute.
tail = 'export inline int f(R *p) { return sizeof(int[sizeof(R)]) + sizeof(p+1); }'
case('evaluated_bound', 'struct R { int x; }; ' + tail,
     'struct R { long x; }; ' + tail, 'int use() { return f(nullptr); }',
     {'decl_kind': 'function', 'old_ir': 'ret i32 24', 'new_ir': 'ret i32 40'})

# Skipping builtin pointer layout must not skip the called operand's interface.
case('noexcept_operand_interface',
     'struct R { int x; }; R *make() noexcept; '
     'export constexpr bool f() { return noexcept(make() + 1); }',
     'struct R { int x; }; R *make() noexcept(false); '
     'export constexpr bool f() { return noexcept(make() + 1); }',
     'bool use() { return f(); }',
     {'decl_kind': 'function', 'old_ir': 'ret i1 true', 'new_ir': 'ret i1 false'})

(root / 'expect.json').write_text(json.dumps(expect))
subprocess.run([sys.executable, checker, clang, str(root)], check=True)
