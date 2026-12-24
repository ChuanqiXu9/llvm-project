// Snapshot finalization completes redeclaration chains lazily. Diagnostics
// emitted while merging those declarations still need a live diagnostic client.
// RUN: split-file %s %t
// RUN: %clang_cc1 -std=c++20 -Wdecls-in-multiple-modules \
// RUN:   -emit-module-interface %t/sec.cppm -o %t/sec.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=sec_like=%t/sec.pcm \
// RUN:   -emit-obj %t/consumer.cpp -o %t/consumer.o \
// RUN:   -ftu-snapshot-format=json -ftu-snapshot-output=%t/snap.json 2>&1 | FileCheck %s
// RUN: %clang_cc1 -std=c++20 -fmodule-file=sec_like=%t/sec.pcm \
// RUN:   -fsyntax-only %t/consumer.cpp \
// RUN:   -ftu-snapshot-format=json -ftu-snapshot-output=%t/syntax.json 2>&1 | FileCheck %s
// RUN: %python -c "import json; json.load(open('%t/snap.json')); json.load(open('%t/syntax.json'))"
//
// CHECK: warning: declaration 'HoloAuthInfo' is detected to be defined in multiple module units
// CHECK: note: also found

//--- sec.cppm
export module sec_like;
extern "C" {
struct HoloAuthInfo { char token[1024]; char key[256]; };
int HoloAuth(struct HoloAuthInfo *, char *);
}

//--- consumer.cpp
module;
extern "C" {
struct HoloAuthInfo { char token[1024]; char key[256]; };
extern int HoloAuth(struct HoloAuthInfo *, char *);
}
export module consumer_mod;
import sec_like;
