// RUN: rm -rf %t
// RUN: mkdir -p %t
// RUN: not %clang_cc1 -std=c++20 -fsyntax-only %s -ftu-snapshot-format=json -ftu-snapshot-output=%t/missing/out.json 2>&1 | FileCheck %s

// CHECK: error: unable to open output file '{{.*}}/missing/out.json'

int x;
