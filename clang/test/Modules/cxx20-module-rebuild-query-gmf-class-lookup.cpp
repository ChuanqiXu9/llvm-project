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


# Equivalent header declarations can be deserialized from different physical
# BMIs in the compile and query ASTs. Only named-module attachment is part of
# their semantic scope; global-module provenance must not change lookup.
for reduced in [False, True]:
    folder = root / ('reduced' if reduced else 'full')
    folder.mkdir(exist_ok=True)
    emit = '-emit-reduced-module-interface' if reduced else '-emit-module-interface'
    user = folder/'user.cpp'
    user.write_text('import B;\nimport A;\n'
                    'template<class T> int size(T*) { return sizeof(typename T::type); } '
                    'int use() { return make_B()->get()+make_A()->get()+'
                    'size(make_B())+size(make_A()); }')
    snapshot = folder/'old.json'
    for version, member, alias in [('old', '', 'int'),
                                   ('unused', 'static const int unused=43;', 'int'),
                                   ('changed', '', 'long')]:
        (folder/'shared.h').write_text('template<class T> struct X { using type=' + alias +
                                      '; T get() { return 1; } ' + member + ' };')
        modules = []
        for name in ['A', 'B']:
            source = folder/(name+'.cppm')
            source.write_text('module;\n#include "shared.h"\nexport module ' + name +
                              ';\nexport X<int>* make_' + name +
                              '(); int force=sizeof(X<int>);')
            pcm = folder/(name+version+'.pcm')
            run([emit, str(source), '-o', str(pcm)])
            modules.append('-fmodule-file=' + name + '=' + str(pcm))
        if version == 'old':
            run(modules + ['-emit-llvm', str(user), '-o', str(folder/'old.ll'),
                            '-ftu-snapshot-format=json', '-ftu-snapshot-output=' + str(snapshot)])
            data = json.loads(snapshot.read_text())
            assert any(d['kind'] == 'member_lookup' for d in data['decl_deps']), data
        # Test lazy imports and an eagerly loaded copy of the common header.
        for eager in [[], ['-fmodule-file=' + str(folder/('A'+version+'.pcm'))]]:
            for reasons in [[], ['-fmodule-rebuild-query-reasons']]:
                result = json.loads(run(modules + eager + reasons + [
                    '-query-module-rebuild-info',
                    '-fmodule-rebuild-query-snapshot=' + str(snapshot), str(user)]))
                assert result['needs_rebuild'] == (version == 'changed'), result
                if version == 'changed' and reasons:
                    assert any(r.get('decl_kind') == 'member_lookup'
                               for r in result['reasons']), result
