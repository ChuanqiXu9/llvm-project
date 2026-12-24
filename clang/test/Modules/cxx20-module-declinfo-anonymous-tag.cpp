// Test that anonymous tags named by typedefs have distinct DeclInfo identities.
// A wrapper PCM serializes both the TypedefDecl and its underlying anonymous
// tag. The latter must not resolve to a different typedef's tag in the reader.

// RUN: rm -rf %t
// RUN: mkdir -p %t
// RUN: split-file %s %t

// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/sys.cppm -o %t/Sys.pcm
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/wrapper.cppm -fmodule-file=Sys=%t/Sys.pcm -o %t/Wrapper.pcm
// RUN: %clang_cc1 -std=c++20 -fsyntax-only %t/use.cpp -fmodule-file=Sys=%t/Sys.pcm -fmodule-file=Wrapper=%t/Wrapper.pcm

//--- sys.cppm
module;

typedef union {
  long align;
  char bytes[16];
} mutex_t;

typedef union {
  int align;
  char bytes[4];
} barrierattr_t;

export module Sys;
export using ::mutex_t;
export using ::barrierattr_t;

//--- wrapper.cppm
export module Wrapper;
import Sys;

export void take_mutex(mutex_t *);

//--- use.cpp
import Sys;
import Wrapper;

void use() {
  mutex_t M{};
  take_mutex(&M);
}
