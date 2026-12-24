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
    result = subprocess.run(common + args, capture_output=True, text=True)
    assert result.returncode == 0, (args, result.stdout, result.stderr)
    return result


cases = [
    ('old', '', False),
    ('unchanged', '', False),
    ('unrelated', 'int unrelated_added();', False),
    ('overload', 'int pick(double);', True),
    # Qualified lookup finds direct declarations and ignores the directive.
    ('using_directive',
     'namespace Extra {int pick(double);} using namespace Extra;', False),
    ('using_declaration',
     'namespace Extra {int pick(double);} using Extra::pick;', True),
    ('member', '', True),
]

for reduced in [False, True]:
    folder = root / ('reduced' if reduced else 'full')
    folder.mkdir(exist_ok=True)
    emit = '-emit-reduced-module-interface' if reduced else '-emit-module-interface'
    user = folder / 'user.cpp'
    user.write_text(''.join('import M%d;\n' % i for i in range(7)) +
                    'int use(){return N::pick(1);}\n'
                    'template<class T> constexpr bool has = requires {T::new_member;};\n'
                    'bool member(){return has<N::Record>;}\n')
    snapshot = folder / 'snapshot.json'
    for version, added, expected in cases:
        # More than MaxTables modules contribute to the same namespace. Sparse
        # lookup must union every provider, including the last one's additions.
        imports = []
        for i in range(7):
            source = folder / (version + 'M%d.cppm' % i)
            pcm = source.with_suffix('.pcm')
            decls = ('int pick(int); struct Record {};' if i == 0 else
                     'struct Tag%d {}; int pick(Tag%d);' % (i, i))
            if i == 0 and version == 'member':
                decls = decls.replace('struct Record {}',
                                      'struct Record {static const int new_member=1;}')
            if i == 6:
                decls += added
            source.write_text('export module M%d;\nexport namespace N {%s}\n' %
                              (i, decls))
            run([emit, str(source), '-o', str(pcm)])
            imports.append('-fmodule-file=M%d=' % i + str(pcm))
        if version == 'old':
            run(imports + [str(user), '-emit-llvm', '-o', str(folder / 'user.ll'),
                           '-ftu-snapshot-format=json', '-ftu-snapshot-output=' + str(snapshot)])
            # Exercise actual lookup replay even for unchanged inputs.
            data = json.loads(snapshot.read_text())
            data.pop('lookup_inputs', None)
            snapshot.write_text(json.dumps(data))
        for reasons in [[], ['-fmodule-rebuild-query-reasons']]:
            result = json.loads(run(imports + [str(user),
                '-query-module-rebuild-info',
                '-fmodule-rebuild-query-snapshot=' + str(snapshot)] + reasons).stdout)
            assert result['needs_rebuild'] == expected, (
                reduced, version, reasons, result)
