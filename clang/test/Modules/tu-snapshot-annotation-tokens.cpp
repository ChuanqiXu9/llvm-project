// RUN: %clang_cc1 -triple x86_64-unknown-linux-gnu -std=c++20 -fsyntax-only -ftu-snapshot-format=json -ftu-snapshot-output=%t.json %s
// RUN: FileCheck %s < %t.json

// Tentative parsing of this initializer replays an annotated C++ scope token.
// Snapshot macro tracking must not interpret its semantic data as an
// IdentifierInfo. This used to crash even without any imported modules.
enum class E { v };
struct S {
  constexpr S(E) {}
  static const S s;
};
inline constexpr S S::s(E::v);

// CHECK: "tu": "{{.*}}tu-snapshot-annotation-tokens.cpp"
