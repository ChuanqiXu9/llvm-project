// REQUIRES: x86-registered-target
// RUN: split-file %s %t
// RUN: %python %t/test.py %clang %t

//--- test.py
import json
from pathlib import Path
import subprocess
import sys

clang, directory = sys.argv[1:]
root = Path(directory)
common = [clang, '-cc1', '-triple', 'x86_64-unknown-linux-gnu', '-std=c++20',
          '-fmodules-embed-all-files']


def run(args):
    p = subprocess.run(common + args, text=True, capture_output=True)
    assert p.returncode == 0, p.stdout + p.stderr
    return p.stdout


header = '''
namespace lib { inline namespace v1 {
template<class T> struct Text;
using text = Text<char>;
using other = Text<char>;
template<class T> struct __attribute__((preferred_name(text))) Text { T data; };
template<class T> struct Box {
  struct Inner {
    T* pos;
    template<class U> static constexpr bool check() { return true; }
  };
};
}}
'''
provider = '''
export inline auto f(lib::Box<lib::text>::Inner& a) {
  static_assert(lib::Box<lib::text>::Inner::check<int>());
  return a.pos;
}
export inline auto g(lib::Box<lib::Box<lib::text>>::Inner& a) { return a.pos; }
'''
# The consumer obtains preferred_name from the textual header and attaches it
# when completing Text<char>. Named-module BMIs deliberately omit the attribute,
# so query sees Text<char> where ordinary diagnostics would print lib::text.
consumer = '''
#include "decls.h"
import M;
lib::text complete;
auto use(lib::Box<lib::text>::Inner& a) {
  static_assert(lib::Box<lib::text>::Inner::check<int>());
  return a.pos;
}
auto nested(lib::Box<lib::Box<lib::text>>::Inner& a) { return a.pos; }
'''
cases = [
    ('same', header, False),
    ('remove', header.replace('__attribute__((preferred_name(text)))', ''), False),
    ('rename', header.replace('preferred_name(text)', 'preferred_name(other)'), False),
    ('unused_static', header.replace('T* pos;', 'T* pos; static constexpr int unused=43;'), False),
    ('field_type', header.replace('T* pos;', 'const T* pos;'), True),
    ('function_parameter', header.replace('check()', 'check(int=0)'), True),
]

for reduced in [False, True]:
    folder = root / ('reduced' if reduced else 'full')
    folder.mkdir(exist_ok=True)
    emit = '-emit-reduced-module-interface' if reduced else '-emit-module-interface'
    source = folder / 'user.cpp'
    source.write_text(consumer)
    snapshot = folder / 'snapshot.json'
    module = folder / 'm.cppm'
    module.write_text('module;\n'
                      '#include "decls.h"\nexport module M;\n' + provider)
    for name, text, expected in cases:
        (folder / 'decls.h').write_text(text)
        pcm = folder / (name + '.pcm')
        run([emit, str(module), '-o', str(pcm)])
        imports = ['-fmodule-file=M=' + str(pcm)]
        if name == 'same':
            run(imports + [str(source), '-emit-llvm', '-o', str(folder / 'user.ll'),
                           '-ftu-snapshot-format=json', '-ftu-snapshot-output=' + str(snapshot)])
            data = json.loads(snapshot.read_text())
            assert all(d['impact'] != '0xffffffffffffffff'
                       for d in data['decl_deps']), data
            for kind in ['overload_set', 'member_lookup']:
                assert any(d['kind'] == kind for d in data['decl_deps']), data
        for reasons in [[], ['-fmodule-rebuild-query-reasons']]:
            result = json.loads(run(imports + reasons + [str(source),
                '-query-module-rebuild-info',
                '-fmodule-rebuild-query-snapshot=' + str(snapshot)]))
            assert result['needs_rebuild'] == expected, (name, reduced, result)
            if reasons and not expected:
                assert result['reasons'] == [], (name, reduced, result)
