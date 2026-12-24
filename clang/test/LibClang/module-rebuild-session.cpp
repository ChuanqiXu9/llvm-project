// REQUIRES: system-linux, enable_shared, x86-registered-target
// RUN: split-file %s %t
// RUN: %python %t/query.py %clang %libclang

//--- use.cpp
import M;
int use() { return pick(1); }

//--- query.py
import ctypes as c
import os
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import subprocess
import sys

clang, library = sys.argv[1:]
lib = c.CDLL(library)
root = Path(__file__).resolve().parent
os.chdir(root)

class Module(c.Structure):
    _fields_ = [('name', c.c_char_p), ('path', c.c_char_p)]

class Options(c.Structure):
    _fields_ = [('size', c.c_uint), ('snapshot', c.c_char_p),
                ('cwd', c.c_char_p), ('argv', c.POINTER(c.c_char_p)),
                ('argc', c.c_uint), ('modules', c.POINTER(Module)),
                ('count', c.c_uint), ('unchanged', c.POINTER(c.c_char_p)),
                ('num_unchanged', c.c_uint)]

create = lib.clang_ModuleRebuildSession_create
create.argtypes = [c.c_uint]
create.restype = c.c_void_p
dispose = lib.clang_ModuleRebuildSession_dispose
dispose.argtypes = [c.c_void_p]
dispose.restype = None
query = lib.clang_ModuleRebuildSession_query
plain = lib.clang_queryModuleRebuild
plain.argtypes = [c.POINTER(Options), c.c_char_p, c.c_size_t, c.c_void_p]
query.argtypes = [c.c_void_p] + plain.argtypes

flags = [clang, '-target', 'x86_64-unknown-linux-gnu', '-std=c++20']
args = flags + ['-c', 'use.cpp']
argv = (c.c_char_p * len(args))(*map(os.fsencode, args))
module = Module(b'M', b'M.pcm')
opts = Options(c.sizeof(Options), b'use.snapshot', os.fsencode(root),
               argv, len(args), c.pointer(module), 1, None, 0)

def build(name):
    Path('M.cppm').write_text('export module M; export int pick(...); '
                              'export int miss(...); export int ' + name + '(int);')
    subprocess.run(flags + ['--precompile', 'M.cppm', '-o', 'M.pcm'], check=True)
    return Path('M.pcm').read_bytes()

# Keep the existing pick(...) declaration intact. Adding pick(int) requires
# replaying overload resolution even though the original callee is unchanged.
old, new = build('miss'), build('pick')
size = max(len(old), len(new))
pcm = Path('M.pcm')
pcm.write_bytes(old.ljust(size, b'\0'))
subprocess.run(args + ['-fmodule-file=M=M.pcm', '-o', 'use.o',
                       '-ftu-snapshot-output=use.snapshot'], check=True)
original = pcm.stat()

session = create(0)
assert session
rebuild, reuse = 1, 2

def check(expected):
    error = c.create_string_buffer(512)
    params = (c.byref(opts), error, len(error), None)
    assert plain(*params) == expected, error.value
    assert query(session, *params) == expected, error.value

try:
    with ThreadPoolExecutor(max_workers=4) as pool:
        for data, expected in [(old, reuse), (new, rebuild), (old, reuse)]:
            pcm.write_bytes(data.ljust(size, b'\0'))
            os.utime(pcm, ns=(original.st_atime_ns, original.st_mtime_ns))
            current = pcm.stat()
            assert current.st_ino == original.st_ino
            assert current.st_size == original.st_size
            assert current.st_mtime_ns == original.st_mtime_ns
            list(pool.map(check, [expected] * 8))
finally:
    dispose(session)
