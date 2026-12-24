// REQUIRES: x86-registered-target
// RUN: split-file %s %t
// RUN: %python %t/test.py %clang %t

//--- test.py
import json
from pathlib import Path
import re
import subprocess
import sys

clang, directory = sys.argv[1:]
root = Path(directory)
common = [clang, '-cc1', '-triple', 'x86_64-unknown-linux-gnu', '-std=c++20',
          '-fmodules-embed-all-files']

def run(args):
    result = subprocess.run(common + args, capture_output=True, text=True)
    assert result.returncode == 0, result.stderr
    return result

source, pcm = root / 'M.cppm', root / 'M.pcm'
source.write_text('export module M;\nexport int f();\n' + ''.join(
    'export namespace N' + str(i) + ' {}\n' for i in range(32)))
run(['-emit-module-interface', str(source), '-o', str(pcm)])
flags = ['-fmodule-file=M=' + str(pcm)]
user, snapshot = root / 'user.cpp', root / 'snapshot.json'
visits = []
observations = []
for count, separate_functions in [(1, False), (256, False), (256, True)]:
    if separate_functions:
        body = ''.join('int use_' + str(i) + '() { return f(); }\n'
                       for i in range(count))
    else:
        body = ('int use() { int x=0;\n' + 'x += f();\n' * count +
                'return x; }\n')
    user.write_text('import M;\n' + ''.join(
        'using namespace N' + str(i) + ';\n' for i in range(32)) +
        body)
    result = run(flags + [str(user), '-fsyntax-only', '-print-stats',
                         '-ftu-snapshot-format=json', '-ftu-snapshot-output=' + str(snapshot)])
    match = re.search(r'(\d+) scope visits expanding function lookups',
                      result.stderr)
    assert match, result.stderr
    visits.append(int(match[1]))
    observations.append(json.loads(snapshot.read_text())['decl_deps'])
    result = run(flags + [str(user), '-query-module-rebuild-info',
                          '-fmodule-rebuild-query-snapshot=' + str(snapshot)])
    assert not json.loads(result.stdout)['needs_rebuild'], result.stdout
# Repeated calls, including the later AST walk, reuse the expanded lookup graph.
assert visits[0] > 0, visits
assert all(v == visits[0] for v in visits), visits
assert all(d == observations[0] for d in observations), observations
# ExportDecl must use the same ordinary expansion as its enclosing namespace:
# one ordinary root recipe and one direct recipe for each local using path.
lookups = [d['lookup'] for d in observations[0] if d['kind'] == 'overload_name']
assert len(lookups) == 33, lookups
assert sum(not l.get('direct_only', False) for l in lookups) == 1, lookups

# A same-name declaration must still invalidate every cached scope for that
# name, and a new using-directive must invalidate the lookup graph.
for added, expected in [('int unrelated();', 1),
                        ('int f(int);', 2),
                        ('using namespace N0;', 3)]:
    user.write_text('import M;\nint before() { return f(); }\n' + added +
                    '\nint after() { return f(); }\n')
    result = run(flags + [str(user), '-fsyntax-only', '-print-stats',
                         '-ftu-snapshot-format=json', '-ftu-snapshot-output=' + str(snapshot)])
    match = re.search(r'(\d+) scope visits expanding function lookups',
                      result.stderr)
    assert match, result.stderr
    # Adding a directive also visits its nominated namespace on the second use.
    assert int(match[1]) == expected, (added, match[1])
    result = run(flags + [str(user), '-query-module-rebuild-info',
                          '-fmodule-rebuild-query-snapshot=' + str(snapshot)])
    assert not json.loads(result.stdout)['needs_rebuild'], result.stdout

# Qualified lookup through consumer-local directives also expands a graph.
# Repeated calls must reuse the expansion, including across function bodies.
source.write_text('export module M; export namespace Base { int f(); }\n')
run(['-emit-module-interface', str(source), '-o', str(pcm)])
prefix = 'import M;\n' + ''.join(
    'namespace N' + str(i) + ' { using namespace Base; }\n' for i in range(32))
prefix += 'namespace Root { ' + ''.join(
    'using namespace N' + str(i) + '; ' for i in range(32)) + '}\n'
visits, observations = [], []
for count, separate_functions in [(1, False), (256, False), (256, True)]:
    if separate_functions:
        body = ''.join('int use_' + str(i) + '() { return Root::f(); }\n'
                       for i in range(count))
    else:
        body = 'int use() { int x=0;\n' + 'x += Root::f();\n' * count + 'return x; }\n'
    user.write_text(prefix + body)
    result = run(flags + [str(user), '-fsyntax-only', '-print-stats',
                         '-ftu-snapshot-format=json', '-ftu-snapshot-output=' + str(snapshot)])
    match = re.search(r'(\d+) scope visits expanding function lookups', result.stderr)
    assert match, result.stderr
    visits.append(int(match[1]))
    observations.append(json.loads(snapshot.read_text())['decl_deps'])
    result = run(flags + [str(user), '-query-module-rebuild-info',
                          '-fmodule-rebuild-query-snapshot=' + str(snapshot)])
    assert not json.loads(result.stdout)['needs_rebuild'], result.stdout
assert visits[0] == 34, visits
assert all(v == visits[0] for v in visits), visits
assert all(d == observations[0] for d in observations), observations

# A same-name declaration or new directive invalidates qualified expansions;
# unrelated names retain the cache. A direct candidate then hides directives.
for added, expected in [('namespace Root { int unrelated(); }', 34),
                        ('namespace Base { int f(int); }', 68),
                        ('namespace Root { using namespace Base; }', 68),
                        ('namespace Root { int f(); }', 35)]:
    user.write_text(prefix + 'int before() { return Root::f(); }\n' + added +
                    '\nint after() { return Root::f(); }\n')
    result = run(flags + [str(user), '-fsyntax-only', '-print-stats',
                         '-ftu-snapshot-format=json', '-ftu-snapshot-output=' + str(snapshot)])
    match = re.search(r'(\d+) scope visits expanding function lookups', result.stderr)
    assert match and int(match[1]) == expected, (added, match[1] if match else result.stderr)
    result = run(flags + [str(user), '-query-module-rebuild-info',
                          '-fmodule-rebuild-query-snapshot=' + str(snapshot)])
    assert not json.loads(result.stdout)['needs_rebuild'], result.stdout

# A later import can supply a better qualified candidate, so it must also
# invalidate cached expansions for every namespace in the recipe.
source.write_text('export module M; export namespace Base { int f(double); }\n')
run(['-emit-module-interface', str(source), '-o', str(pcm)])
other_source, other_pcm = root / 'N.cppm', root / 'N.pcm'
other_source.write_text('export module N; export namespace Base { int f(int); }\n')
run(['-emit-module-interface', str(other_source), '-o', str(other_pcm)])
flags += ['-fmodule-file=N=' + str(other_pcm)]
user.write_text(prefix + 'int before() { return Root::f(1); }\nimport N;\n'
                'int after() { return Root::f(1); }\n')
result = run(flags + [str(user), '-emit-llvm', '-o', str(root / 'user.ll'),
                     '-print-stats', '-ftu-snapshot-format=json', '-ftu-snapshot-output=' + str(snapshot)])
match = re.search(r'(\d+) scope visits expanding function lookups', result.stderr)
assert match and int(match[1]) == 68, result.stderr
ir = (root / 'user.ll').read_text()
assert re.search(r'call.*fEd', ir) and re.search(r'call.*fEi', ir), ir
result = run(flags + [str(user), '-query-module-rebuild-info',
                      '-fmodule-rebuild-query-snapshot=' + str(snapshot)])
assert not json.loads(result.stdout)['needs_rebuild'], result.stdout
