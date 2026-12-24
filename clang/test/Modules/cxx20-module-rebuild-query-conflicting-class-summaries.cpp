// REQUIRES: x86-registered-target
// RUN: split-file %s %t
// RUN: %python %t/test.py %clang %t

// Constrained partials with the same argument pattern need distinct identities.
// Otherwise different class summaries collide and poison an unchanged query
// with a cycle sentinel (including libc++'s __iterator_traits legacy summary).

//--- test.py
import json
from itertools import product
from pathlib import Path
import subprocess
import sys

clang, directory = sys.argv[1:]
root = Path(directory)
common = [clang, '-cc1', '-std=c++20', '-triple', 'x86_64-unknown-linux-gnu',
          '-fmodules-embed-all-files']


def run(args):
    p = subprocess.run(common + list(map(str, args)), capture_output=True, text=True)
    assert p.returncode == 0, (args, p.stdout, p.stderr)
    return p.stdout


prefix = '''export module M;
export template<class T> concept Small = sizeof(T) == 1;
export template<class T> concept Large = sizeof(T) > 1;
export template<class T> struct C {
  using value_type = short;
  static int value() { return 0; }
};
'''

for reduced in [False, True]:
    for abbreviated, namespaced in product([False, True], repeat=2):
        folder = root / f'{reduced}-{abbreviated}-{namespaced}'
        folder.mkdir(exist_ok=True)
        source = folder / 'M.cppm'
        pcm = folder / 'M.pcm'
        emit = '-emit-reduced-module-interface' if reduced else '-emit-module-interface'
        imports = ['-fmodule-file=M=' + str(pcm)]
        hints = folder / 'unchanged.json'
        hints.write_text(json.dumps({'version': 1, 'unchanged_modules': ['M']}))

        def partial(constraint, body, final=False):
            if namespaced:
                constraint = {'Small': 'N::C', 'Large': 'O::C'}[constraint]
            head = (f'template<{constraint} T>' if abbreviated else
                    f'template<class T> requires {constraint}<T>')
            return (f'export {head} struct C<T> ' + ('final ' if final else '') +
                    '{ ' + body + ' };\n')

        small_body = 'using value_type = int; static int value() { return 1; }'
        large_body = 'using value_type = long; static int value() { return 2; }'
        small = partial('Small', small_body)
        large = partial('Large', large_body, final=True)
        consumers = {
            'property': 'bool use() { return __is_final(C<char>); }',
            'member': 'int use() { return sizeof(C<char>::value_type); }',
            'body': 'int use() { return C<char>::value(); }',
        }

        def build(text):
            current_prefix = prefix
            if namespaced:
                current_prefix = current_prefix.replace(
                    'export template<class T> concept Small = sizeof(T) == 1;',
                    'export namespace N { template<class T> concept C = sizeof(T) == 1; }'
                ).replace(
                    'export template<class T> concept Large = sizeof(T) > 1;',
                    'export namespace O { template<class T> concept C = sizeof(T) > 1; }')
            source.write_text(current_prefix + text)
            run([emit, source, '-o', pcm])

        build(small + large)
        for name, text in consumers.items():
            consumer = folder / (name + '.cpp')
            snapshot = folder / (name + '.json')
            consumer.write_text('import M;\n' + text)
            run(imports + ['-emit-llvm', consumer, '-o', folder / (name + '.ll'),
                           '-ftu-snapshot-format=json',
                           '-ftu-snapshot-output=' + str(snapshot)])
            data = json.loads(snapshot.read_text())
            assert all(int(d['impact'], 16) != (1 << 64) - 1
                       for d in data['decl_deps']), (name, data)
            if name == 'member':
                assert any(d['kind'] == 'legacy_record'
                           for d in data['decl_deps']), data

        # Reuse the old snapshots. A fresh compile confirms the semantic effect
        # of each change independently of the query result.
        cases = [
            ('unchanged', small + large, False, False, 4, 1),
            ('reordered', large + '// moved declaration\n' + small, False, False, 4, 1),
            ('unselected_definition', small + partial('Large', small_body),
             False, False, 4, 1),
            ('selected_definition',
             partial('Small', large_body, final=True) + large, True, True, 8, 2),
            ('selection_changed', partial('Large', small_body) +
             partial('Small', large_body, final=True), True, True, 8, 2),
            ('selected_removed', large, True, False, 2, 0),
        ]
        for label, text, rebuild, is_final, size, value in cases:
            build(text)
            expected_ir = {'property': 'ret i1 ' + str(is_final).lower(),
                           'member': 'ret i32 ' + str(size),
                           'body': 'ret i32 ' + str(value)}
            for name in consumers:
                consumer = folder / (name + '.cpp')
                snapshot = folder / (name + '.json')
                ir = folder / (label + '-' + name + '.ll')
                run(imports + ['-emit-llvm', consumer, '-o', ir])
                assert expected_ir[name] in ir.read_text(), (label, name, ir.read_text())
                options = [[], ['-fmodule-rebuild-query-reasons']]
                if label == 'unchanged':
                    # Hints are trusted only when the provider really is unchanged.
                    hint = '-fmodule-rebuild-query-unchanged-modules=' + str(hints)
                    options += [[hint], [hint, '-fmodule-rebuild-query-reasons']]
                for extra in options:
                    result = json.loads(run(imports + extra + [consumer,
                        '-query-module-rebuild-info',
                        '-fmodule-rebuild-query-snapshot=' + str(snapshot)]))
                    assert result['needs_rebuild'] == rebuild, (
                        reduced, abbreviated, label, name, result)
                    assert all(r['kind'] != 'decl-impact-cycle'
                               for r in result.get('reasons', [])), result
