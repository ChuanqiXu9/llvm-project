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

def case(name, old, new, body, expected, user='int use(){return f(nullptr);}'):
    path = root / name
    path.mkdir(exist_ok=True)
    for version, record in [('old', old), ('new', new)]:
        (path / (version + '.cppm')).write_text(
            'export module M;\nexport struct R{' + record + '};\n' +
            'export inline int f(R *p){' + body + '}\n')
    (path / 'user.cpp').write_text('import M;\n' + user + '\n')
    expect[name] = expected

unchanged = {'rebuild': False, 'same_ir': True}
for name, body in [
    ('discarded_local', 'if constexpr(false){R r;} return 1;'),
    ('discarded_array', 'if constexpr(false){R r[3];} return 1;'),
    ('discarded_new', 'if constexpr(false){(void)new R;} return 1;'),
    ('discarded_delete', 'if constexpr(false){delete p;} return 1;'),
    ('noexcept_new', 'return noexcept(new R);'),
    ('noexcept_delete', 'return noexcept(delete p);'),
    ('sizeof_new', 'return sizeof(new R);'),
    ('decltype_new', 'decltype(new R) q=nullptr; return q==nullptr;'),
]:
    case(name, 'int x;', 'long x;', body, unchanged)
    case(name + '_nontrivial', 'int x; R() noexcept{} ~R() noexcept{}',
         'long x; R() noexcept{} ~R() noexcept{}', body, unchanged)

case('evaluated_local', 'int x;', 'long x;', 'R r; return sizeof(r);',
     {'old_ir': 'ret i32 4', 'new_ir': 'ret i32 8'})
case('evaluated_new', 'int x;', 'long x;', '(void)new R; return 1;',
     {'old_ir': 'call.*_Znwm.*i64.*4', 'new_ir': 'call.*_Znwm.*i64.*8'})
case('evaluated_delete', 'int x;', 'long x;', 'delete p; return 1;', {})
case('delete_exception', '~R() noexcept{}', '~R() noexcept(false){}',
     'return noexcept(delete p);', {'old_ir': 'ret i32 1', 'new_ir': 'ret i32 0'})
case('discarded_constructor_interface', 'R() noexcept{}', 'R() noexcept(false){}',
     'if constexpr(false){R r;} return 1;', {})
case('discarded_destructor_interface', '~R() noexcept{}', '~R() noexcept(false){}',
     'if constexpr(false){R r;} return 1;', {})
allocation = 'static void *operator new(decltype(sizeof(0))) noexcept;'
case('new_exception', allocation + 'R() noexcept{}',
     allocation + 'R() noexcept(false){}', 'return noexcept(new R);',
     {'old_ir': 'ret i32 1', 'new_ir': 'ret i32 0'})
# The array bound is evaluated inside noexcept, and still uses R's layout.
case('nested_constant_evaluation', 'int x;', 'long x;',
     'return noexcept(new int[sizeof(R)]);', {})

(root / 'expect.json').write_text(json.dumps(expect))
subprocess.run([sys.executable, checker, clang, str(root)], check=True)
