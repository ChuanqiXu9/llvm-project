// RUN: split-file %s %t
// RUN: %python %t/check.py %t %clang_cc1

// Instantiating a template with two unnamed local records must preserve the
// declarators that distinguish their class ABI summaries (fmt's enter_state
// and parse_presentation_type have this shape).

//--- M.cppm
export module M;
enum class State { start, end };
export template<class T> constexpr int parse(T t) {
  struct {
    State current = State::start;
    constexpr void operator()(State s) { current = s; }
  } enter_state;
  struct {
    T &value;
#ifdef GROW
    char extra[32];
#endif
    constexpr int operator()() { return value; }
  } parse_value{t};
  enter_state(State::end);
  return sizeof(enter_state) + sizeof(parse_value) + parse_value();
}
export inline int warmup() { return parse(1); }

//--- use.cpp
import M;
int use() { return parse(1); }

//--- check.py
import json
import subprocess
import sys
from pathlib import Path

directory, *cc1 = sys.argv[1:]
root = Path(directory)
pcm = root / 'M.pcm'
snapshot = root / 'use.json'

def run(*args):
    return subprocess.check_output([*cc1, '-std=c++20', *args], text=True)

for emit in ['-emit-module-interface', '-emit-reduced-module-interface']:
    run(emit, root / 'M.cppm', '-o', pcm)
    use = ['-fmodule-file=M=' + str(pcm), root / 'use.cpp']
    run(*use, '-emit-llvm', '-o', root / 'use.ll', '-ftu-snapshot-format=json',
        '-ftu-snapshot-output=' + str(snapshot))
    abi = [d for d in json.loads(snapshot.read_text())['decl_deps']
           if d['kind'] == 'class_abi']
    assert len({d['identity'] for d in abi}) == 2, abi
    assert all(int(d['impact'], 16) != (1 << 64) - 1 for d in abi), abi

    query = [*use, '-query-module-rebuild-info',
             '-fmodule-rebuild-query-snapshot=' + str(snapshot)]
    for changed in [False, True]:
        if changed:
            run(emit, '-DGROW', root / 'M.cppm', '-o', pcm)
        assert json.loads(run(*query))['needs_rebuild'] == changed
        result = json.loads(run(*query, '-fmodule-rebuild-query-reasons'))
        assert result['needs_rebuild'] == changed, result
        reasons = result['reasons']
        assert all(r['kind'] != 'decl-impact-cycle' for r in reasons), reasons
        if changed:
            assert any(r['kind'] == 'decl-impact-changed' and
                       r['decl_kind'] == 'class_abi' for r in reasons), reasons
