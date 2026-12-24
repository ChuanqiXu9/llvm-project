// Snapshot finalization completes redeclaration chains lazily. Diagnostics
// emitted while merging those declarations still need a live diagnostic client.
// RUN: split-file %s %t
// RUN: %clang_cc1 -std=c++20 -Wdecls-in-multiple-modules \
// RUN:   -emit-module-interface %t/provider.cppm -o %t/provider.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=provider_mod=%t/provider.pcm \
// RUN:   -emit-obj %t/consumer.cpp -o %t/consumer.o \
// RUN:   -ftu-snapshot-format=json -ftu-snapshot-output=%t/snap.json 2>&1 | FileCheck %s
// RUN: %clang_cc1 -std=c++20 -fmodule-file=provider_mod=%t/provider.pcm \
// RUN:   -fsyntax-only %t/consumer.cpp \
// RUN:   -ftu-snapshot-format=json -ftu-snapshot-output=%t/syntax.json 2>&1 | FileCheck %s
// RUN: %python -c "import json; json.load(open('%t/snap.json')); json.load(open('%t/syntax.json'))"
//
// CHECK: warning: declaration 'RecordInfo' is detected to be defined in multiple module units
// CHECK: note: also found

//--- provider.cppm
export module provider_mod;
extern "C" {
struct RecordInfo { char data[1024]; char tag[256]; };
int check_record(struct RecordInfo *, char *);
}

//--- consumer.cpp
module;
extern "C" {
struct RecordInfo { char data[1024]; char tag[256]; };
extern int check_record(struct RecordInfo *, char *);
}
export module consumer_mod;
import provider_mod;
