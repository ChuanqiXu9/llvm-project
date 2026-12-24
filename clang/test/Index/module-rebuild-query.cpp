// REQUIRES: x86-registered-target
// RUN: rm -rf %t
// RUN: split-file %s %t
// RUN: %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions \
// RUN:   --precompile %t/M.cppm -o %t/M.pcm
// RUN: %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions \
// RUN:   -fmodule-file=M=%t/M.pcm -c %t/use.cpp -o %t/use.o \
// RUN:   -ftu-snapshot-output=%t/default.json
// RUN: %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions \
// RUN:   -fmodule-file=M=%t/M.pcm -c %t/use.cpp -o %t/use.o \
// RUN:   -ftu-snapshot-format=bitstream -ftu-snapshot-output=%t/explicit.bits
// RUN: %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions \
// RUN:   -fmodule-file=M=%t/M.pcm -c %t/use.cpp -o %t/use.o \
// RUN:   -ftu-snapshot-format=json -ftu-snapshot-output=%t/use.json
// RUN: %python -c "from pathlib import Path; assert Path(r'%t/default.json').read_bytes().startswith(b'CTUS')"
// RUN: c-index-test -query-module-rebuild default.json %t --module=M=M.pcm -- \
// RUN:   %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions -c use.cpp \
// RUN:   | FileCheck %s --check-prefix=NO-REBUILD
// RUN: c-index-test -query-module-rebuild explicit.bits %t --reasons --module=M=M.pcm -- \
// RUN:   %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions -c use.cpp \
// RUN:   | FileCheck %s --check-prefix=NO-REBUILD
// RUN: c-index-test -query-module-rebuild use.json %t --reasons --module=M=M.pcm -- \
// RUN:   %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions -c use.cpp \
// RUN:   | FileCheck %s --check-prefix=NO-REBUILD
// RUN: c-index-test -query-module-rebuild default.json %t --module=M=M.pcm --unchanged=M --unchanged=M -- \
// RUN:   %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions -c use.cpp \
// RUN:   | FileCheck %s --check-prefix=NO-REBUILD
// RUN: not c-index-test -query-module-rebuild use.json %t --reasons --unchanged=M --module=M=missing.pcm -- \
// RUN:   %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions -c use.cpp \
// RUN:   2>&1 | FileCheck %s --check-prefix=MISSING-PCM

// RUN: %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions -DCHANGED \
// RUN:   --precompile %t/M.cppm -o %t/M=changed.pcm
// RUN: c-index-test -query-module-rebuild default.json %t --reasons --module=M=M=changed.pcm -- \
// RUN:   %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions \
// RUN:   -fmodule-file=M=M.pcm -fprebuilt-module-path=. -c use.cpp > %t/default.result
// RUN: FileCheck %s --check-prefix=CHANGED < %t/default.result
// RUN: c-index-test -query-module-rebuild use.json %t --reasons --module=M=M=changed.pcm -- \
// RUN:   %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions \
// RUN:   -fmodule-file=M=M.pcm -fprebuilt-module-path=. -c use.cpp > %t/json.result
// RUN: diff %t/default.result %t/json.result
// RUN: %python -c "import json; from pathlib import Path; p = Path(r'%t'); (p / 'overlay.json').write_text(json.dumps({'version': 0, 'roots': [{'type': 'file', 'name': str(p / 'M.pcm'), 'external-contents': str(p / 'M=changed.pcm')}]}))"
// RUN: c-index-test -query-module-rebuild use.json %t --reasons --module=M=M.pcm -- \
// RUN:   %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions \
// RUN:   -ivfsoverlay %t/overlay.json -c use.cpp | FileCheck %s --check-prefix=CHANGED
// RUN: c-index-test -query-module-rebuild explicit.bits %t --module=M=M=changed.pcm -- \
// RUN:   %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions -c use.cpp \
// RUN:   | FileCheck %s --check-prefix=REBUILD
// RUN: not c-index-test -query-module-rebuild default.json %t --reasons -- \
// RUN:   %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions \
// RUN:   -fmodule-file=M=M.pcm -fprebuilt-module-path=. -c use.cpp \
// RUN:   > %t/unmapped.result 2> %t/unmapped.error
// RUN: FileCheck %s --check-prefix=UNMAPPED < %t/unmapped.result
// RUN: FileCheck %s --check-prefix=UNMAPPED-ERROR < %t/unmapped.error

// Both modes stop at the first input preventing reuse, so a failed load sorting
// before M hides M's enum change, and the only reason reported is for that input.
// Use actual imports and non-sentinel impacts, not a fabricated cycle snapshot.
// RUN: %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions \
// RUN:   --precompile %t/A.cppm -o %t/A.pcm
// RUN: %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions \
// RUN:   --precompile %t/Z.cppm -o %t/Z.pcm
// RUN: %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions \
// RUN:   -fmodule-file=A=%t/A.pcm -fmodule-file=M=%t/M.pcm -fmodule-file=Z=%t/Z.pcm \
// RUN:   -c %t/multi.cpp -o %t/multi.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/multi.json
// RUN: %python -c "import json; d = json.load(open(r'%t/multi.json')); assert {m['name'] for m in d['modules']} == {'A', 'M', 'Z'}; assert all(int(dep['impact'], 16) != 2**64 - 1 for dep in d['decl_deps'])"
// RUN: c-index-test -query-module-rebuild multi.json %t --reasons \
// RUN:   --module=A=A.pcm --module=M=M.pcm --module=Z=Z.pcm -- \
// RUN:   %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions -c multi.cpp \
// RUN:   | FileCheck %s --check-prefix=NO-REBUILD

// Unmapped A sorts before M; unmapped Z sorts after it.
// RUN: not c-index-test -query-module-rebuild multi.json %t --module=M=M=changed.pcm --module=Z=Z.pcm -- \
// RUN:   %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions -c multi.cpp \
// RUN:   2>&1 | FileCheck %s --check-prefix=UNKNOWN
// RUN: not c-index-test -query-module-rebuild multi.json %t --reasons --module=M=M=changed.pcm --module=Z=Z.pcm -- \
// RUN:   %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions -c multi.cpp \
// RUN:   2>&1 | FileCheck %s --check-prefixes=A-MISSING,A-UNMAPPED
// RUN: c-index-test -query-module-rebuild multi.json %t --module=A=A.pcm --module=M=M=changed.pcm -- \
// RUN:   %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions -c multi.cpp \
// RUN:   2>&1 | FileCheck %s --check-prefix=REBUILD
// RUN: c-index-test -query-module-rebuild multi.json %t --reasons --module=A=A.pcm --module=M=M=changed.pcm -- \
// RUN:   %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions -c multi.cpp \
// RUN:   2>&1 | FileCheck %s --check-prefix=CHANGED

// Repeat both orders with explicitly mapped missing and invalid PCM files.
// RUN: not c-index-test -query-module-rebuild multi.json %t \
// RUN:   --module=A=missing.pcm --module=M=M=changed.pcm --module=Z=Z.pcm -- \
// RUN:   %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions -c multi.cpp \
// RUN:   2>&1 | FileCheck %s --check-prefix=UNKNOWN
// RUN: not c-index-test -query-module-rebuild multi.json %t --reasons \
// RUN:   --module=A=missing.pcm --module=M=M=changed.pcm --module=Z=Z.pcm -- \
// RUN:   %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions -c multi.cpp \
// RUN:   2>&1 | FileCheck %s --check-prefixes=A-MISSING,A-LOAD-FAILED
// RUN: c-index-test -query-module-rebuild multi.json %t \
// RUN:   --module=A=A.pcm --module=M=M=changed.pcm --module=Z=missing.pcm -- \
// RUN:   %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions -c multi.cpp \
// RUN:   2>&1 | FileCheck %s --check-prefix=REBUILD
// RUN: c-index-test -query-module-rebuild multi.json %t --reasons \
// RUN:   --module=A=A.pcm --module=M=M=changed.pcm --module=Z=missing.pcm -- \
// RUN:   %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions -c multi.cpp \
// RUN:   2>&1 | FileCheck %s --check-prefix=CHANGED
// RUN: not c-index-test -query-module-rebuild multi.json %t \
// RUN:   --module=A=invalid.pcm --module=M=M=changed.pcm --module=Z=Z.pcm -- \
// RUN:   %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions -c multi.cpp \
// RUN:   2>&1 | FileCheck %s --check-prefix=UNKNOWN
// RUN: not c-index-test -query-module-rebuild multi.json %t --reasons \
// RUN:   --module=A=invalid.pcm --module=M=M=changed.pcm --module=Z=Z.pcm -- \
// RUN:   %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions -c multi.cpp \
// RUN:   2>&1 | FileCheck %s --check-prefixes=A-MISSING,A-LOAD-FAILED
// RUN: c-index-test -query-module-rebuild multi.json %t \
// RUN:   --module=A=A.pcm --module=M=M=changed.pcm --module=Z=invalid.pcm -- \
// RUN:   %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions -c multi.cpp \
// RUN:   2>&1 | FileCheck %s --check-prefix=REBUILD
// RUN: c-index-test -query-module-rebuild multi.json %t --reasons \
// RUN:   --module=A=A.pcm --module=M=M=changed.pcm --module=Z=invalid.pcm -- \
// RUN:   %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions -c multi.cpp \
// RUN:   2>&1 | FileCheck %s --check-prefix=CHANGED

// Without M's enum change, a missing peer is only Unknown in either mode.
// RUN: not c-index-test -query-module-rebuild multi.json %t \
// RUN:   --module=A=missing.pcm --module=M=M.pcm --module=Z=Z.pcm -- \
// RUN:   %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions -c multi.cpp \
// RUN:   2>&1 | FileCheck %s --check-prefix=UNKNOWN
// RUN: not c-index-test -query-module-rebuild multi.json %t --reasons \
// RUN:   --module=A=missing.pcm --module=M=M.pcm --module=Z=Z.pcm -- \
// RUN:   %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions -c multi.cpp \
// RUN:   2>&1 | FileCheck %s --check-prefix=MISSING-PCM
// RUN: not c-index-test -query-module-rebuild multi.json %t \
// RUN:   --module=A=A.pcm --module=M=M.pcm --module=Z=missing.pcm -- \
// RUN:   %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions -c multi.cpp \
// RUN:   2>&1 | FileCheck %s --check-prefix=UNKNOWN
// RUN: not c-index-test -query-module-rebuild multi.json %t --reasons \
// RUN:   --module=A=A.pcm --module=M=M.pcm --module=Z=missing.pcm -- \
// RUN:   %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions -c multi.cpp \
// RUN:   2>&1 | FileCheck %s --check-prefix=MISSING-PCM

// RUN: %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions \
// RUN:   --precompile %t/P-part.cppm -fmodule-file=M=%t/M.pcm -o %t/P-part.pcm
// RUN: %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions \
// RUN:   --precompile %t/P.cppm -fmodule-file=M=%t/M.pcm \
// RUN:   -fmodule-file=P:part=%t/P-part.pcm -o %t/P.pcm
// RUN: %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions \
// RUN:   -fmodule-file=M=%t/M.pcm -fmodule-file=P:part=%t/P-part.pcm \
// RUN:   -fmodule-file=P=%t/P.pcm -c %t/partition.cpp -o %t/partition.o \
// RUN:   -ftu-snapshot-output=%t/partition.bits
// RUN: c-index-test -query-module-rebuild partition.bits %t --reasons \
// RUN:   --module=M=M.pcm --module=P:part=P-part.pcm --module=P=P.pcm -- \
// RUN:   %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions -c partition.cpp \
// RUN:   | FileCheck %s --check-prefix=NO-REBUILD
// RUN: c-index-test -query-module-rebuild partition.bits %t --reasons \
// RUN:   --module=M=M=changed.pcm --module=P:part=P-part.pcm --module=P=P.pcm \
// RUN:   --unchanged=P --unchanged=P:part -- \
// RUN:   %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions -c partition.cpp \
// RUN:   | FileCheck %s --check-prefix=CHANGED

// RUN: %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions \
// RUN:   --precompile %t/Lookup.cppm -o %t/Lookup.pcm
// RUN: %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions \
// RUN:   -fmodule-file=Lookup=%t/Lookup.pcm -c %t/lookup.cpp -o %t/lookup.o \
// RUN:   -ftu-snapshot-output=%t/lookup.bits
// RUN: %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions -DADDED_OVERLOAD \
// RUN:   --precompile %t/Lookup.cppm -o %t/Lookup-new.pcm
// RUN: c-index-test -query-module-rebuild lookup.bits %t --module=Lookup=Lookup.pcm -- \
// RUN:   %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions -c lookup.cpp \
// RUN:   | FileCheck %s --check-prefix=NO-REBUILD
// RUN: c-index-test -query-module-rebuild lookup.bits %t --module=Lookup=Lookup-new.pcm -- \
// RUN:   %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions -c lookup.cpp \
// RUN:   | FileCheck %s --check-prefix=REBUILD
// RUN: c-index-test -query-module-rebuild lookup.bits %t --reasons --module=Lookup=Lookup-new.pcm -- \
// RUN:   %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions -c lookup.cpp \
// RUN:   | FileCheck %s --check-prefix=LOOKUP

// Replay a valid negative member lookup after removing its owning classes.
// Filtering out ordinary class deps isolates unavailable lookup from the
// definite decl-missing changes those other deps would independently report.
// RUN: %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions \
// RUN:   --precompile %t/MemberBase.cppm -o %t/MemberBase.pcm
// RUN: %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions \
// RUN:   --precompile %t/MemberDerived.cppm -fmodule-file=MemberBase=%t/MemberBase.pcm -o %t/MemberDerived.pcm
// RUN: %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions \
// RUN:   -fmodule-file=MemberBase=%t/MemberBase.pcm -fmodule-file=MemberDerived=%t/MemberDerived.pcm \
// RUN:   -c %t/member.cpp -o %t/member.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/member.json
// RUN: %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions \
// RUN:   -fmodule-file=MemberBase=%t/MemberBase.pcm -fmodule-file=MemberDerived=%t/MemberDerived.pcm \
// RUN:   -fmodule-file=M=%t/M.pcm -c %t/member-enum.cpp -o %t/member-enum.o \
// RUN:   -ftu-snapshot-format=json -ftu-snapshot-output=%t/member-enum.json
// RUN: %python %t/filter-member.py %t
// RUN: %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions -DREMOVED_OWNER \
// RUN:   --precompile %t/MemberBase.cppm -o %t/MemberBase-empty.pcm
// RUN: %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions -DREMOVED_OWNER \
// RUN:   --precompile %t/MemberDerived.cppm -fmodule-file=MemberBase=%t/MemberBase-empty.pcm -o %t/MemberDerived-empty.pcm

// The generated recipe is valid and its original impact is not a sentinel.
// RUN: c-index-test -query-module-rebuild member-filtered.json %t \
// RUN:   --module=MemberBase=MemberBase.pcm --module=MemberDerived=MemberDerived.pcm -- \
// RUN:   %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions -c member.cpp \
// RUN:   | FileCheck %s --check-prefix=NO-REBUILD
// RUN: c-index-test -query-module-rebuild member-filtered.json %t --reasons \
// RUN:   --module=MemberBase=MemberBase.pcm --module=MemberDerived=MemberDerived.pcm -- \
// RUN:   %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions -c member.cpp \
// RUN:   | FileCheck %s --check-prefix=NO-REBUILD
// RUN: not c-index-test -query-module-rebuild member-filtered.json %t \
// RUN:   --module=MemberBase=MemberBase-empty.pcm --module=MemberDerived=MemberDerived-empty.pcm -- \
// RUN:   %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions -c member.cpp \
// RUN:   2>&1 | FileCheck %s --check-prefix=UNKNOWN
// RUN: not c-index-test -query-module-rebuild member-filtered.json %t --reasons \
// RUN:   --module=MemberBase=MemberBase-empty.pcm --module=MemberDerived=MemberDerived-empty.pcm -- \
// RUN:   %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions -c member.cpp \
// RUN:   2>&1 | FileCheck %s --check-prefixes=MEMBER-UNKNOWN,MEMBER-UNAVAILABLE

// M's enum change is found before the replayed member lookup is attempted, so
// the query stops with only that reason.
// RUN: c-index-test -query-module-rebuild member-enum-filtered.json %t \
// RUN:   --module=MemberBase=MemberBase-empty.pcm --module=MemberDerived=MemberDerived-empty.pcm \
// RUN:   --module=M=M=changed.pcm -- \
// RUN:   %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions -c member-enum.cpp \
// RUN:   2>&1 | FileCheck %s --check-prefix=REBUILD
// RUN: c-index-test -query-module-rebuild member-enum-filtered.json %t --reasons \
// RUN:   --module=MemberBase=MemberBase-empty.pcm --module=MemberDerived=MemberDerived-empty.pcm \
// RUN:   --module=M=M=changed.pcm -- \
// RUN:   %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions -c member-enum.cpp \
// RUN:   2>&1 | FileCheck %s --check-prefix=CHANGED

// RUN: %clang -target i386-unknown-linux-gnu -std=c++20 -fno-exceptions \
// RUN:   --precompile %t/M.cppm -o %t/M32.pcm
// RUN: %clang -target i386-unknown-linux-gnu -std=c++20 -fno-exceptions \
// RUN:   -fmodule-file=M=%t/M32.pcm -c %t/use.cpp -o %t/use32.o \
// RUN:   -ftu-snapshot-output=%t/use32.bits
// RUN: c-index-test -query-module-rebuild use32.bits %t --module=M=M32.pcm -- \
// RUN:   i386-unknown-linux-gnu-clang++ -std=c++20 -fno-exceptions -c use.cpp \
// RUN:   | FileCheck %s --check-prefix=NO-REBUILD

// RUN: not c-index-test -query-module-rebuild missing.snapshot %t -- \
// RUN:   %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions -c use.cpp \
// RUN:   > %t/missing.result 2> %t/missing.error
// RUN: FileCheck %s --check-prefix=UNKNOWN < %t/missing.result
// RUN: FileCheck %s --check-prefix=MISSING-ERROR < %t/missing.error
// RUN: not c-index-test -query-module-rebuild invalid.json %t --reasons --module=M=M.pcm -- \
// RUN:   %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions -c use.cpp \
// RUN:   > %t/invalid.result 2> %t/invalid.error
// RUN: FileCheck %s --check-prefix=SNAPSHOT-ERROR < %t/invalid.result
// RUN: FileCheck %s --check-prefix=JSON-ERROR < %t/invalid.error
// RUN: not c-index-test -query-module-rebuild future.json %t --reasons -- \
// RUN:   %clang -target x86_64-unknown-linux-gnu -std=c++20 -fno-exceptions -c use.cpp \
// RUN:   > %t/future.result 2> %t/future.error
// RUN: FileCheck %s --check-prefix=VERSION < %t/future.result
// RUN: FileCheck %s --check-prefix=VERSION-ERROR < %t/future.error
// RUN: not c-index-test -query-module-rebuild default.json %t --module=M=M.pcm \
// RUN:   --unchanged=M --module=broken -- %clang -c use.cpp \
// RUN:   > %t/argument.result 2> %t/argument.error
// RUN: FileCheck %s --check-prefix=UNKNOWN < %t/argument.result
// RUN: FileCheck %s --check-prefix=MAPPING-ERROR < %t/argument.error
// RUN: not c-index-test -query-module-rebuild default.json %t --module==M.pcm -- %clang -c use.cpp \
// RUN:   2>&1 | FileCheck %s --check-prefix=MAPPING-ERROR
// RUN: not c-index-test -query-module-rebuild default.json %t --module=M= -- %clang -c use.cpp \
// RUN:   2>&1 | FileCheck %s --check-prefix=MAPPING-ERROR
// RUN: not c-index-test -query-module-rebuild default.json %t --module=M=M.pcm --unchanged= -- %clang -c use.cpp \
// RUN:   2>&1 | FileCheck %s --check-prefix=UNCHANGED-ERROR
// RUN: not c-index-test -query-module-rebuild default.json %t --module=M=M.pcm --reasons \
// RUN:   2>&1 | FileCheck %s --check-prefix=ARGUMENT-ERROR
// RUN: not c-index-test -query-module-rebuild default.json %t --module=M=M.pcm -- \
// RUN:   2>&1 | FileCheck %s --check-prefix=ARGUMENT-ERROR
// RUN: not c-index-test -query-module-rebuild default.json %t --module=M=M.pcm --bogus -- %clang -c use.cpp \
// RUN:   2>&1 | FileCheck %s --check-prefix=OPTION-ERROR

// NO-REBUILD: result: no-rebuild
// NO-REBUILD-NOT: reason:
// REBUILD: result: rebuild
// REBUILD-NOT: reason:
// CHANGED: result: rebuild
// CHANGED: reason:
// CHANGED-NEXT: kind: decl-impact-changed
// CHANGED-NEXT: module: M
// CHANGED-NEXT: identity: 0x{{[0-9a-fA-F]+}}
// CHANGED-NEXT: decl-kind: enum
// CHANGED-NEXT: display-name: E
// CHANGED-NEXT: source: sema
// CHANGED-NEXT: detail: enum-impact-changed
// CHANGED-NOT: reason:
// LOOKUP: result: rebuild
// LOOKUP: kind: decl-impact-changed
// LOOKUP: decl-kind: [[LOOKUP_KIND:overload_(set|name)]]
// LOOKUP: detail: [[LOOKUP_KIND]]-impact-changed
// UNMAPPED: result: unknown
// UNMAPPED: kind: module-missing
// UNMAPPED-NEXT: module: M
// UNMAPPED: detail: module-file-not-found-for:M
// UNMAPPED-ERROR: module-file-not-found-for:M
// UNKNOWN: result: unknown
// UNKNOWN-NOT: reason:
// MISSING-ERROR: failed to read snapshot file
// MISSING-PCM: result: unknown
// MISSING-PCM: kind: module-missing
// MISSING-PCM: detail: prebuilt-module-load-failed
// SNAPSHOT-ERROR: result: unknown
// SNAPSHOT-ERROR: kind: query-error
// SNAPSHOT-ERROR: detail: snapshot-load-failed
// JSON-ERROR: failed to parse snapshot JSON
// VERSION: result: unknown
// VERSION: kind: snapshot-version-mismatch
// VERSION: detail: snapshot-version-unsupported
// VERSION-ERROR: snapshot-version-unsupported
// MAPPING-ERROR: invalid module mapping:
// UNCHANGED-ERROR: empty unchanged module name
// ARGUMENT-ERROR: expected <snapshot> <working-directory>
// OPTION-ERROR: unknown rebuild query option: --bogus
// A-MISSING: result: unknown
// A-MISSING-NEXT: reason:
// A-MISSING-NEXT: kind: module-missing
// A-MISSING-NEXT: module: A
// A-UNMAPPED: detail: module-file-not-found-for:A
// A-LOAD-FAILED: detail: prebuilt-module-load-failed
// A-MISSING-NOT: reason:
// MEMBER-UNKNOWN: result: unknown
// MEMBER-UNAVAILABLE: kind: query-error
// MEMBER-UNAVAILABLE-NEXT: module: MemberDerived
// MEMBER-UNAVAILABLE-NEXT: identity: 0x{{[0-9a-fA-F]+}}
// MEMBER-UNAVAILABLE-NEXT: decl-kind: member_lookup
// MEMBER-UNAVAILABLE-NEXT: display-name: Derived::vvvvv
// MEMBER-UNAVAILABLE-NEXT: source: sema
// MEMBER-UNAVAILABLE-NEXT: detail: member-lookup-unavailable

//--- M.cppm
export module M;
#ifdef CHANGED
export enum E { Value = 3 };
#else
export enum E { Value = 2 };
#endif

//--- use.cpp
import M;
int use() { return Value; }

//--- P-part.cppm
export module P:part;
export import M;

//--- P.cppm
export module P;
export import :part;

//--- partition.cpp
import P;
int use() { return Value; }

//--- Lookup.cppm
export module Lookup;
export int pick(long);
#ifdef ADDED_OVERLOAD
export int pick(int);
#endif

//--- lookup.cpp
import Lookup;
int use() { return pick(1); }

//--- invalid.json
not valid JSON

//--- future.json
{"version":999,"serialized_asts":[],"modules":[],"decl_deps":[],"macro_deps":[]}

//--- A.cppm
export module A;

//--- Z.cppm
export module Z;

//--- multi.cpp
import A;
import M;
import Z;
int use() { return Value; }

//--- invalid.pcm
not a PCM file

//--- MemberBase.cppm
export module MemberBase;
#ifndef REMOVED_OWNER
export struct Base {};
#endif

//--- MemberDerived.cppm
export module MemberDerived;
export import MemberBase;
#ifndef REMOVED_OWNER
export struct Derived : Base {};
#endif

//--- member.cpp
import MemberDerived;
template<class T> constexpr bool has = requires { T::vvvvv; };
bool use() { return has<Derived>; }

//--- member-enum.cpp
import M;
#include "member.cpp"
int enum_use() { return Value; }

//--- filter-member.py
import json
from pathlib import Path
import sys

root = Path(sys.argv[1])
for name, with_enum in [('member', False), ('member-enum', True)]:
    data = json.loads((root / (name + '.json')).read_text())
    members = [d for d in data['decl_deps'] if d['kind'] == 'member_lookup']
    assert any(d['member_lookup']['record_module'] == 'MemberDerived' and
               d['member_lookup']['name'] == 'vvvvv' for d in members), data
    enums = [d for d in data['decl_deps']
             if d['module_unit'] == 'M' and d['kind'] == 'enum']
    assert bool(enums) == with_enum, data
    # Keep the generated recipe, identity and impact intact. In particular, the
    # prior impact must not already force Rebuild through the cycle sentinel.
    data['decl_deps'] = members + enums
    assert all(int(d['impact'], 16) != 2**64 - 1 for d in data['decl_deps']), data
    # Force actual replay rather than accepting an unchanged-input proof, and
    # discard proof indices referring to the unfiltered dependency list.
    data.pop('lookup_inputs', None)
    (root / (name + '-filtered.json')).write_text(json.dumps(data))
