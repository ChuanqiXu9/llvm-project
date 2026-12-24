// Verify that unnamed records embedded in declarators have distinct DeclInfo
// identities. The named declarators distinguish the two inner records even
// though both contain fields named `header` and `data`.

// RUN: rm -rf %t
// RUN: mkdir -p %t
// RUN: split-file %s %t

// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/a.cppm -fmodules-reduced-bmi -o %t/A.pcm
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/b.cppm -fmodule-file=A=%t/A.pcm -fmodules-reduced-bmi -o %t/B.pcm
// RUN: %clang_cc1 -std=c++20 -emit-obj %t/use.cpp -fmodule-file=A=%t/A.pcm -fmodule-file=B=%t/B.pcm -o %t/use.o

//--- a.cppm
export module A;

export union Storage {
  struct {
    unsigned header;
    char data[1];
  } plain;
  struct {
    unsigned header;
    unsigned raw_size;
    char data[1];
  } compressed;
};

//--- b.cppm
export module B;
import A;

export template <class T> constexpr char *plain_data(T pointer) {
  return ((Storage *)pointer)->plain.data;
}

export template <class T> constexpr char *compressed_data(T pointer) {
  return ((Storage *)pointer)->compressed.data;
}

//--- use.cpp
import A;
import B;

constexpr bool read_data() {
  Storage plain_storage{{0, {'x'}}};
  Storage compressed_storage{};
  compressed_storage.compressed.data[0] = 'y';
  return *plain_data(&plain_storage) == 'x' &&
         *compressed_data(&compressed_storage) == 'y';
}

static_assert(read_data());
