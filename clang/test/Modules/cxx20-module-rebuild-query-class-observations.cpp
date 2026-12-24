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
    p = root / name
    p.mkdir(exist_ok=True)
    for version, text in [('old', old), ('new', new)]:
        (p / (version + '.cppm')).write_text('export module M;\n' + text + '\n')
    (p / 'user.cpp').write_text('import M;\n' + user + '\n')
    expect[name] = expected

unchanged = {'rebuild': False, 'same_ir': True}
for suffix, addition in [('constant', 'static constexpr int vvvvv=43;'),
                         ('method', 'int unrelated() const;'),
                         ('static_method', 'static int unrelated();'),
                         ('method_template', 'template<class U> int unrelated(U);')]:
    for use, text in [
        ('size', 'int use() { return sizeof(T); }'),
        ('field', 'int use(T *p) { return p->x; }'),
        ('method', 'int use(T *p) { return p->read(); }'),
        ('static', 'int use() { return T::value; }'),
        ('static_call', 'int use() { return T::get(); }'),
        ('outer', 'struct Outer { T t; }; int use() { return sizeof(Outer); }'),
        ('pointer', 'T *use(T *p) { return p; }'),
    ]:
        start = ('export struct T { int x; static constexpr int value=7; '
                 'inline int read() const { return x; } '
                 'static inline int get() { return value; } ')
        case(suffix+'_'+use, start+'};', start+addition+'};', text, unchanged)

has = ('template<class U> constexpr bool has=requires { U::vvvvv; }; '
       'bool use() { return has<T>; }')
case('absent_present', 'export struct T { int x; };',
     'export struct T { int x; static constexpr int vvvvv=43; };', has,
     {'old_ir': 'ret i1 false', 'new_ir': 'ret i1 true', 'decl_kind': 'member_lookup'})
case('absent_unrelated', 'export struct T { int x; };',
     'export struct T { int x; static constexpr int other=43; };', has, unchanged)
case('access', 'export struct T { static int vvvvv; };',
     'export struct T { private: static int vvvvv; };', has,
     {'old_ir': 'ret i1 true', 'new_ir': 'ret i1 false', 'decl_kind': 'member_lookup'})
case('deleted', 'export struct T { static int vvvvv; };',
     'export struct T {};', has,
     {'old_ir': 'ret i1 true', 'new_ir': 'ret i1 false'})
case('hidden', 'export struct B { static int vvvvv; }; export struct T : B {};',
     'export struct B { static int vvvvv; }; export struct T : B { private: int vvvvv; };', has,
     {'old_ir': 'ret i1 true', 'new_ir': 'ret i1 false'})
case('ambiguous', 'struct B { static int vvvvv; }; struct C {}; export struct T : B,C {};',
     'struct B { static int vvvvv; }; struct C { static int vvvvv; }; export struct T : B,C {};', has,
     {'old_ir': 'ret i1 true', 'new_ir': 'ret i1 false'})
case('overload', 'export struct T { static constexpr int f(long) { return 1; } };',
     'export struct T { static constexpr int f(long) { return 1; } '
     'static constexpr int f(int) { return 2; } };',
     'int use() { return T::f(1); }', {'rebuild': True})
case('static_no_layout', 'export struct T { int x; static constexpr int value=7; };',
     'export struct T { long x; static constexpr int value=7; };',
     'int use() { return T::value; }', unchanged)
case('static_call_no_layout', 'export struct T { int x; static inline int f() { return 7; } };',
     'export struct T { long x; static inline int f() { return 7; } };',
     'int use() { return T::f(); }', unchanged)
for name, old, new, trait in [
    ('aggregate', 'int x;', 'int x; T() {}', '__is_aggregate(T)'),
    ('trivial', 'int x;', 'int x; ~T() {}', '__is_trivially_copyable(T)'),
    ('abstract', 'virtual void f();', 'virtual void f()=0;', '__is_abstract(T)'),
    ('constructible', 'int x;', 'int x; T()=delete;', '__is_constructible(T)'),
]:
    case(name, 'export struct T {'+old+'};', 'export struct T {'+new+'};',
         'bool use() { return '+trait+'; }', {'rebuild': True})
case('layout', 'export struct T { int x; };', 'export struct T { long x; };',
     'int use() { return sizeof(T); }',
     {'old_ir': 'ret i32 4', 'new_ir': 'ret i32 8', 'decl_kind': 'class_layout'})
# The exact Holo pattern: an explicit empty-pack specialization and wrappers.
for use, text in [('size', 'int use() { return sizeof(T<>); }'),
                  ('outer', 'int use() { return sizeof(Outer); }'),
                  ('field', 'int use(T<> *p) { return p->x; }'),
                  ('requires', 'template<class U> constexpr bool has=requires { U::vvvvv; }; '
                   'bool use() { return has<T<>>; }')]:
    start='export template<class...> struct T; export template<> struct T<> { int x; '
    tail='}; export struct Outer { T<> t; };'
    case('specialization_'+use, start+tail,
         start+'static constexpr int vvvvv=43;'+tail, text,
         {'old_ir': 'ret i1 false', 'new_ir': 'ret i1 true'} if use=='requires' else unchanged)
# Negative lookup in a producer's template must reach the eventual consumer.
tail=('export template<class U> constexpr bool f() { return requires { U::vvvvv; }; }')
case('template_negative', 'export struct T {}; '+tail,
     'export struct T { static int vvvvv; }; '+tail,
     'bool use() { return f<T>(); }', {'rebuild': True})
tail = ('template<class U> constexpr bool has=requires { U::vvvvv; }; '
        'export constexpr bool f() { return has<T>; }')
case('transitive_negative', 'struct T {}; '+tail,
     'struct T { static int vvvvv; }; '+tail,
     'bool use() { return f(); }', {'rebuild': True})


tail = 'export template<class B> struct Derived : B {};'
case('dependent_base_absence', 'export struct Base {}; '+tail,
     'export struct Base { static int vvvvv; }; '+tail,
     'template<class U> constexpr bool has=requires { U::vvvvv; }; '
     'bool use() { return has<Derived<Base>>; }',
     {'old_ir': 'ret i1 false', 'new_ir': 'ret i1 true'})
case('local_base_absence', 'export struct Base {};',
     'export struct Base { static int vvvvv; };',
     'struct Derived : Base {}; template<class U> constexpr bool has=requires { U::vvvvv; }; '
     'bool use() { return has<Derived>; }',
     {'old_ir': 'ret i1 false', 'new_ir': 'ret i1 true'})
start = ('struct B1 { static constexpr int x=1; }; '
         'struct B2 { static constexpr int x=2; }; export struct T : B1,B2 { using ')
case('using_path', start+'B1::x; };', start+'B2::x; };',
     'int use() { return T::x; }', {'old_ir': 'ret i32 1', 'new_ir': 'ret i32 2'})
start = ('export namespace A { struct Access; } namespace B { struct Access; } '
         'export struct T { private: static int vvvvv; friend struct ')
tail = ('::Access; }; export namespace A { struct Access { '
        'template<class U> static constexpr bool has() { return requires { U::vvvvv; }; } }; }')
case('friend_scope', start+'A'+tail, start+'B'+tail,
     'bool use() { return A::Access::has<T>(); }',
     {'old_ir': 'ret i1 true', 'new_ir': 'ret i1 false'})

case('virtual_slot', 'export struct T { virtual int f(); };',
     'export struct T { virtual int before(); virtual int f(); };',
     'int use(T *p) { return p->f(); }', {'rebuild': True, 'decl_kind': 'class_abi'})
case('virtual_member_pointer', 'export struct T { virtual int f(); };',
     'export struct T { virtual int before(); virtual int f(); };',
     'auto use() { return &T::f; }', {'rebuild': True, 'decl_kind': 'class_abi'})
case('trivial_abi', 'export struct T { T(const T&); ~T(); int x; };',
     'export struct __attribute__((trivial_abi)) T { T(const T&); ~T(); int x; };',
     'int use(T t) { return t.x; }', {'rebuild': True, 'decl_kind': 'class_abi'})
case('construct_unrelated', 'export struct T { int x=7; };',
     'export struct T { int x=7; int unrelated(); };',
     'int use() { T t; return t.x; }', unchanged)

case('local_subobject_trait', 'export struct T { int x; };',
     'export struct T { int x; ~T() {} };',
     'struct Outer { T t; }; bool use() { return __is_trivially_copyable(Outer); }',
     {'old_ir': 'ret i1 true', 'new_ir': 'ret i1 false', 'decl_kind': 'class_property'})

(root/'expect.json').write_text(json.dumps(expect))
subprocess.run([sys.executable, checker, clang, str(root)], check=True)
