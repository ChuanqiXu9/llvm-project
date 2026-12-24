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
for name, body in [
    ('sizeof_comma', 'return sizeof((*p, 1));'),
    ('noexcept_deref', 'return noexcept(*p);'),
    ('discarded_deref', 'if constexpr (false) { (void)*p; } return 1;'),
]:
    tail = 'export inline int f(R *p) { ' + body + ' }'
    case(name, 'export struct R { int x; }; ' + tail,
         'export struct R { long x; }; ' + tail,
         'int use(R *p) { return f(p); }', unchanged)

for name, body in [
    ('sizeof_cast', 'return sizeof(static_cast<B*>(p));'),
    ('noexcept_cast', 'return noexcept(static_cast<B*>(p));'),
    ('noexcept_reference_cast', 'return noexcept(static_cast<B&>(*p));'),
    ('decltype_cast', 'decltype(static_cast<B*>(p)) q = nullptr; return q == nullptr;'),
    ('discarded_cast', 'if constexpr (false) { (void)static_cast<B*>(p); } return 1;'),
]:
    tail = 'export struct R : B { int y; }; export inline int f(R *p) { ' + body + ' }'
    case(name, 'export struct B { int x; }; ' + tail,
         'export struct B { long x; }; ' + tail,
         'int use(R *p) { return f(p); }', unchanged)

# sizeof's result and actual base conversions still consume object layout.
tail = 'export inline int f(R *p) { return sizeof(*p); }'
case('sizeof_object', 'export struct R { int x; }; ' + tail,
     'export struct R { long x; }; ' + tail,
     'int use(R *p) { return f(p); }',
     {'old_ir': 'ret i32 4', 'new_ir': 'ret i32 8'})
tail = ('export struct B { int x; }; export struct R : Pad, B {}; '
        'export inline B *f(R *p) { (void)sizeof(static_cast<B*>(p)); '
        'return static_cast<B*>(p); }')
case('evaluated_cast_after_sizeof', 'struct Pad { int x; }; ' + tail,
     'struct Pad { long x; }; ' + tail,
     'B *use(R *p) { return f(p); }',
     {'old_ir': 'getelementptr.*i64 4', 'new_ir': 'getelementptr.*i64 8'})

# Only the field type's ordinary member API changes, including templates and
# deeply nested array elements. Its layout and special-member semantics don't.
for name, old, new in [
    ('method_signature', 'int f();', 'long f();'),
    ('added_method', '', 'int f();'),
    ('member_template', 'template<class T> int f();', 'template<class T> long f();'),
]:
    tail = 'export struct Middle { Inner i[2]; }; export struct Outer { Middle m; };'
    case(name, 'struct Inner { int x; ' + old + ' }; ' + tail,
         'struct Inner { int x; ' + new + ' }; ' + tail,
         'int use() { return sizeof(Outer); }', unchanged)

# Retain nested layout, ABI field classification and implicit special members.
tail = 'export struct Outer { Inner i[2]; };'
case('field_layout', 'struct Inner { int x; }; ' + tail,
     'struct Inner { long x; }; ' + tail,
     'int use() { return sizeof(Outer); }',
     {'old_ir': 'ret i32 8', 'new_ir': 'ret i32 16'})
case('field_triviality', 'struct Inner { int x; }; ' + tail,
     'struct Inner { int x; ~Inner() {} }; ' + tail,
     'bool use() { return __is_trivially_copyable(Outer); }',
     {'old_ir': 'ret i1 true', 'new_ir': 'ret i1 false'})
case('field_constructor', 'struct Inner { int x; }; ' + tail,
     'struct Inner { int x; Inner() = delete; }; ' + tail,
     'bool use() { return __is_constructible(Outer); }',
     {'old_ir': 'ret i1 true', 'new_ir': 'ret i1 false'})
case('field_assignment', 'struct Inner { int x; }; ' + tail,
     'struct Inner { int x; Inner &operator=(const Inner &) = delete; }; ' + tail,
     'bool use() { return __is_assignable(Outer&, const Outer&); }',
     {'old_ir': 'ret i1 true', 'new_ir': 'ret i1 false'})
tail = 'export struct Outer { Inner i; }; export void sink(Outer);'
case('field_abi', 'struct Inner { float x; }; ' + tail,
     'struct Inner { int x; }; ' + tail,
     'void use(Outer o) { sink(o); }',
     {'old_ir': 'define.*float', 'new_ir': 'define.*i32'})
# Bases retain their full member interface for inherited member lookup.
case('inherited_method', 'export struct B { int f(); }; export struct R : B {};',
     'export struct B { long f(); }; export struct R : B {};',
     'int use(R *p) { return sizeof(p->f()); }',
     {'old_ir': 'ret i32 4', 'new_ir': 'ret i32 8'})

# A weak field observation must not suppress the same type's stronger base
# dependency when the containing record inherits it as well.
case('field_and_base',
     'export struct B { int f(); }; export struct R : B { B b; };',
     'export struct B { long f(); }; export struct R : B { B b; };',
     'int use(R *p) { return sizeof(p->f()); }',
     {'old_ir': 'ret i32 4', 'new_ir': 'ret i32 8'})

for scoped in ['', 'class ']:
    name = 'scoped' if scoped else 'unscoped'
    old = 'export struct R { enum ' + scoped + 'E { a=1 }; int x; };'
    new = 'export struct R { enum ' + scoped + 'E { a=2 }; int x; };'
    case(name + '_unused_value', old, new,
         'int use() { return sizeof(R); }', unchanged)
    case(name + '_used_value', old, new,
         'int use() { return int(R::E::a); }',
         {'old_ir': 'ret i32 1', 'new_ir': 'ret i32 2'})
    tail = 'export inline int f() { return int(R::E::a); }'
    case(name + '_transitive_value', old + tail, new + tail,
         'int use() { return f(); }',
         {'old_ir': 'ret i32 1', 'new_ir': 'ret i32 2'})

# Enclosing lookup must still notice unscoped enumerator presence and access.
case('enumerator_presence', 'export struct R { enum E { a }; };',
     'export struct R { enum E { a, b }; };',
     'template<class T> concept HasB = requires { T::b; }; '
     'bool use() { return HasB<R>; }',
     {'old_ir': 'ret i1 false', 'new_ir': 'ret i1 true'})
case('scoped_enumerator_presence', 'export struct R { enum class E { a }; };',
     'export struct R { enum class E { a, b }; };',
     'template<class T> concept HasB = requires { T::E::b; }; '
     'bool use() { return HasB<R>; }',
     {'old_ir': 'ret i1 false', 'new_ir': 'ret i1 true'})
case('enum_access', 'export struct R { enum E { a }; };',
     'export struct R { private: enum E { a }; };',
     'template<class T> concept HasE = requires { typename T::E; }; '
     'bool use() { return HasE<R>; }',
     {'old_ir': 'ret i1 true', 'new_ir': 'ret i1 false'})

(root / 'expect.json').write_text(json.dumps(expect))
subprocess.run([sys.executable, checker, clang, str(root)], check=True)
