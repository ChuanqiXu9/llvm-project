// REQUIRES: x86-registered-target
// RUN: split-file %s %t
// RUN: %python %t/check.py %t %clang_cc1

//--- A.cppm
export module M:A;
export struct Base {};
export struct Derived;
export template<class T> struct Box;
export void declared(Box<int> *);

//--- B.cppm
export module M:B;
export import :A;

//--- probe.cpp
export module M;
import :B;
namespace std { class type_info; }
const std::type_info &info() { return typeid(Derived *); }
int use() {
  return __is_convertible(Derived *, Base *) +
         __is_convertible(Box<int> *, Base *);
}

//--- overloads.cppm
export module M;
namespace types {
using narrow = unsigned;
using wide = unsigned long;
export struct X {};
struct Y {};
}
namespace api {
using types::narrow;
using types::wide;
using types::X;
using types::Y;
}
export constexpr int value(api::narrow) { return 1; }
export constexpr int value(api::wide) { return 2; }
export template<class T> constexpr int call(int (T::*)()) { return 3; }
export template<class T> constexpr int call(int (T::*)() noexcept) { return 4; }
template<bool B> struct Enable {};
template<> struct Enable<true> { using type = int; };
template<class T, class U> constexpr bool same = __is_same(T, U);
export template<class T, typename Enable<same<api::X, T>>::type = 0>
constexpr int pick() { return 5; }
export template<class T, typename Enable<same<api::Y, T>>::type = 0>
constexpr int pick() { return 6; }
export using types::X;

//--- use.cpp
import M;
struct C { int method() noexcept; };
int use() {
  constexpr int result = value(0u) + call(&C::method) + pick<X>();
  return result;
}

//--- dependency.h
template<class T> int helper(T);

//--- textual.cppm
module;
#include "dependency.h"
export module M;
export template<class T> int f(T t) noexcept(noexcept(helper(t)));

//--- textual.cpp
#include "dependency.h"
import M;
int use() { return noexcept(f(1)); }

//--- partials.cppm
export module M;
export namespace A { template<class> struct Array {}; }
export namespace B { template<class> struct Array {}; }
export template<class> struct Trait;
export template<class T> struct Trait<A::Array<T>> { int field; };
export template<class T> struct Trait<B::Array<T>> final { char field; };

//--- partials.cpp
import M;
int use() { return __is_final(Trait<A::Array<int>>); }

//--- check.py
import json
from pathlib import Path
import subprocess
import sys

root = Path(sys.argv[1])
cc = sys.argv[2:] + ['-std=c++20', '-triple', 'x86_64-unknown-linux-gnu']

def run(*args):
    return subprocess.run(cc + list(args), cwd=root, check=True,
                          text=True, stdout=subprocess.PIPE).stdout

def check(args, expected, initial=False, rebuild=False, rtti_flags=None):
    flags = ['-ftu-snapshot-format=json', '-ftu-snapshot-output=old.json']
    ir = run(*args, '-emit-llvm', '-o', '-', *(flags if initial else []))
    assert 'ret i32 %d\n' % expected in ir, ir
    if rtti_flags is not None:
        # Itanium __pointer_type_info records incomplete pointees with bit 3.
        assert 'i32 %d, ptr @_ZTIW1M7Derived' % rtti_flags in ir, ir
    if initial:
        data = json.loads((root / 'old.json').read_text())
        assert not any(int(d['impact'], 16) == 2**64 - 1
                       for d in data['decl_deps']), data
    result = json.loads(run(*args, '-query-module-rebuild-info',
                            '-fmodule-rebuild-query-reasons',
                            '-fmodule-rebuild-query-snapshot=old.json'))
    assert result['needs_rebuild'] == rebuild, result
    assert all(d['kind'] not in ('decl-impact-cycle', 'query-error',
                                 'template-selection-unavailable')
               for d in result['reasons']), result

for emit in ['-emit-module-interface', '-emit-reduced-module-interface']:
    run(emit, 'A.cppm', '-o', 'A.pcm')
    a = '-fmodule-file=M:A=A.pcm'
    for i, (change, value) in enumerate([
        ('', 0), ('struct Unused {};', 0), ('struct Derived : Base {};', 1),
        ('template<class T> struct Box : Base {};', 1)
    ]):
        (root / 'provider.cppm').write_text((root / 'B.cppm').read_text() + change)
        run(emit, a, 'provider.cppm', '-o', 'B.pcm')
        check([a, '-fmodule-file=M:B=B.pcm', 'probe.cpp'], value,
              initial=i == 0, rebuild=value != 0, rtti_flags=0 if i == 2 else 8)

    original = (root / 'overloads.cppm').read_text()
    for change, expected in [(0, 10), (2, 10), (1, 19), (4, 16), (5, 15)]:
        body = original.replace('return %d;' % change, 'return 10;')
        (root / 'provider.cppm').write_text(body)
        run(emit, 'provider.cppm', '-o', 'M.pcm')
        check(['-fmodule-file=M=M.pcm', 'use.cpp'], expected,
              initial=change == 0, rebuild=expected != 10)

    for name, old, new in [
        ('textual', 'noexcept(helper(t))', 'true'),
        ('partials', '>> { int', '>> final { int'),
    ]:
        original = (root / (name + '.cppm')).read_text()
        for i, body in enumerate([original, original + '\nint unrelated();\n',
                                  original.replace(old, new)]):
            (root / 'provider.cppm').write_text(body)
            run(emit, 'provider.cppm', '-o', 'M.pcm')
            check(['-fmodule-file=M=M.pcm', name + '.cpp'], int(i == 2),
                  initial=i == 0, rebuild=i == 2)
