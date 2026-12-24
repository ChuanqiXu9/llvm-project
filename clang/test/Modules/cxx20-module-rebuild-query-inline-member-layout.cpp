// Test that body-visible member functions carry their enclosing class layout
// in their DeclImpact hash.

// RUN: rm -rf %t
// RUN: mkdir -p %t
// RUN: split-file %s %t

// An explicitly inline member is body-visible even in a named module purview.
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/inline-member-v1.cppm -o %t/INLINE_MEMBER.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=INLINE_MEMBER=%t/INLINE_MEMBER.pcm %t/inline-member-user.cpp -emit-obj -o %t/inline-member-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/inline-member.snapshot.json
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/inline-member-v2.cppm -o %t/INLINE_MEMBER-v2.pcm
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/inline-member.snapshot.json -fmodule-file=INLINE_MEMBER=%t/INLINE_MEMBER-v2.pcm %t/query-dummy.cpp | FileCheck %s --check-prefix=CHECK-INLINE-MEMBER

// A class-body definition in a named module purview is not implicitly inline.
// The function impact stays unchanged, but the caller's reference and this
// pointer carry layout-dependent dereferenceable attributes.
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/non-inline-member-v1.cppm -o %t/NON_INLINE_MEMBER.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=NON_INLINE_MEMBER=%t/NON_INLINE_MEMBER.pcm %t/non-inline-member-user.cpp -emit-obj -o %t/non-inline-member-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/non-inline-member.snapshot.json
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/non-inline-member-v2.cppm -o %t/NON_INLINE_MEMBER-v2.pcm
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/non-inline-member.snapshot.json -fmodule-file=NON_INLINE_MEMBER=%t/NON_INLINE_MEMBER-v2.pcm %t/query-dummy.cpp | FileCheck %s --check-prefix=CHECK-NON-INLINE-MEMBER

// An implicitly instantiated function template also has a body visible to the
// consumer, without requiring the inline specifier.
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/member-template-v1.cppm -o %t/MEMBER_TEMPLATE.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=MEMBER_TEMPLATE=%t/MEMBER_TEMPLATE.pcm %t/member-template-user.cpp -emit-obj -o %t/member-template-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/member-template.snapshot.json
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/member-template-v2.cppm -o %t/MEMBER_TEMPLATE-v2.pcm
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/member-template.snapshot.json -fmodule-file=MEMBER_TEMPLATE=%t/MEMBER_TEMPLATE-v2.pcm %t/query-dummy.cpp | FileCheck %s --check-prefix=CHECK-MEMBER-TEMPLATE

// A free function-template pattern is also body-visible even though it is not
// implicitly inline in a named module purview.
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/function-template-v1.cppm -o %t/FUNCTION_TEMPLATE.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=FUNCTION_TEMPLATE=%t/FUNCTION_TEMPLATE.pcm %t/function-template-user.cpp -emit-obj -o %t/function-template-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/function-template.snapshot.json
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/function-template-v2.cppm -o %t/FUNCTION_TEMPLATE-v2.pcm
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/function-template.snapshot.json -fmodule-file=FUNCTION_TEMPLATE=%t/FUNCTION_TEMPLATE-v2.pcm %t/query-dummy.cpp | FileCheck %s --check-prefix=CHECK-FUNCTION-TEMPLATE

// A non-template member of a class template supplies its body to implicit
// class-template instantiations and must follow the same rule.
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/class-template-member-v1.cppm -o %t/CLASS_TEMPLATE_MEMBER.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=CLASS_TEMPLATE_MEMBER=%t/CLASS_TEMPLATE_MEMBER.pcm %t/class-template-member-user.cpp -emit-obj -o %t/class-template-member-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/class-template-member.snapshot.json
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/class-template-member-v2.cppm -o %t/CLASS_TEMPLATE_MEMBER-v2.pcm
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/class-template-member.snapshot.json -fmodule-file=CLASS_TEMPLATE_MEMBER=%t/CLASS_TEMPLATE_MEMBER-v2.pcm %t/query-dummy.cpp | FileCheck %s --check-prefix=CHECK-CLASS-TEMPLATE-MEMBER

// A body-visible function also depends on the layout of another class whose
// member it references.
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/referenced-member-v1.cppm -o %t/REFERENCED_MEMBER.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=REFERENCED_MEMBER=%t/REFERENCED_MEMBER.pcm %t/referenced-member-user.cpp -emit-obj -o %t/referenced-member-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/referenced-member.snapshot.json
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/referenced-member-v2.cppm -o %t/REFERENCED_MEMBER-v2.pcm
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/referenced-member.snapshot.json -fmodule-file=REFERENCED_MEMBER=%t/REFERENCED_MEMBER-v2.pcm %t/query-dummy.cpp | FileCheck %s --check-prefix=CHECK-REFERENCED-MEMBER

// CHECK-INLINE-MEMBER:      "needs_rebuild": true
// CHECK-INLINE-MEMBER:      "kind": "decl-impact-changed"
// CHECK-INLINE-MEMBER:      "decl_kind": "function"
// CHECK-INLINE-MEMBER:      "display_name": "Owner::read()"
// CHECK-INLINE-MEMBER:      "detail": "function-impact-changed"

// CHECK-NON-INLINE-MEMBER:      "needs_rebuild": true
// CHECK-NON-INLINE-MEMBER-NOT:  "decl_kind": "function"
// CHECK-NON-INLINE-MEMBER:      "decl_kind": "class_layout"
// CHECK-NON-INLINE-MEMBER:      "display_name": "Owner"
// CHECK-NON-INLINE-MEMBER:      "source": "codegen"
// CHECK-NON-INLINE-MEMBER:      "detail": "class_layout-impact-changed"
// CHECK-NON-INLINE-MEMBER-NOT:  "decl_kind": "function"

// CHECK-MEMBER-TEMPLATE:      "needs_rebuild": true
// CHECK-MEMBER-TEMPLATE:      "kind": "decl-impact-changed"
// CHECK-MEMBER-TEMPLATE:      "decl_kind": "function"
// CHECK-MEMBER-TEMPLATE:      "display_name": "Owner::read()"
// CHECK-MEMBER-TEMPLATE:      "detail": "function-impact-changed"

// CHECK-FUNCTION-TEMPLATE:      "needs_rebuild": true
// CHECK-FUNCTION-TEMPLATE:      "kind": "decl-impact-changed"
// CHECK-FUNCTION-TEMPLATE:      "decl_kind": "function"
// CHECK-FUNCTION-TEMPLATE:      "detail": "function-impact-changed"

// CHECK-CLASS-TEMPLATE-MEMBER:      "needs_rebuild": true
// CHECK-CLASS-TEMPLATE-MEMBER:      "kind": "decl-impact-changed"
// CHECK-CLASS-TEMPLATE-MEMBER:      "decl_kind": "function"
// CHECK-CLASS-TEMPLATE-MEMBER:      "detail": "function-impact-changed"

// CHECK-REFERENCED-MEMBER:      "needs_rebuild": true
// CHECK-REFERENCED-MEMBER:      "kind": "decl-impact-changed"
// CHECK-REFERENCED-MEMBER:      "decl_kind": "function"
// CHECK-REFERENCED-MEMBER:      "display_name": "Owner::read(const Other &)"
// CHECK-REFERENCED-MEMBER:      "detail": "function-impact-changed"

//--- inline-member-v1.cppm
export module INLINE_MEMBER;
export struct Owner {
  int prefix;
  int value;
  inline int read() const { return value; }
};

//--- inline-member-v2.cppm
export module INLINE_MEMBER;
export struct Owner {
  int prefix;
  int inserted;
  int value;
  inline int read() const { return value; }
};

//--- inline-member-user.cpp
import INLINE_MEMBER;
int read_owner(const Owner &owner) { return owner.read(); }

//--- non-inline-member-v1.cppm
export module NON_INLINE_MEMBER;
export struct Owner {
  int prefix;
  int value;
  int read() const { return value; }
};

//--- non-inline-member-v2.cppm
export module NON_INLINE_MEMBER;
export struct Owner {
  int prefix;
  int inserted;
  int value;
  int read() const { return value; }
};

//--- non-inline-member-user.cpp
import NON_INLINE_MEMBER;
int read_owner(const Owner &owner) { return owner.read(); }

//--- member-template-v1.cppm
export module MEMBER_TEMPLATE;
export struct Owner {
  int prefix;
  int value;

  template <class T> T read() const { return static_cast<T>(value); }
};

//--- member-template-v2.cppm
export module MEMBER_TEMPLATE;
export struct Owner {
  int prefix;
  int inserted;
  int value;

  template <class T> T read() const { return static_cast<T>(value); }
};

//--- member-template-user.cpp
import MEMBER_TEMPLATE;
int read_owner(const Owner &owner) { return owner.read<int>(); }

//--- function-template-v1.cppm
export module FUNCTION_TEMPLATE;
export template <class T> int read(T) { return 1; }

//--- function-template-v2.cppm
export module FUNCTION_TEMPLATE;
export template <class T> int read(T) { return 2; }

//--- function-template-user.cpp
import FUNCTION_TEMPLATE;
int read_value() { return read(0); }

//--- class-template-member-v1.cppm
export module CLASS_TEMPLATE_MEMBER;
export template <class T> struct Owner {
  int read() const { return 1; }
};

//--- class-template-member-v2.cppm
export module CLASS_TEMPLATE_MEMBER;
export template <class T> struct Owner {
  int read() const { return 2; }
};

//--- class-template-member-user.cpp
import CLASS_TEMPLATE_MEMBER;
int read_owner(const Owner<int> &owner) { return owner.read(); }

//--- referenced-member-v1.cppm
export module REFERENCED_MEMBER;
export struct Other {
  int prefix;
  int value;
};
export struct Owner {
  inline int read(const Other &other) const { return other.value; }
};

//--- referenced-member-v2.cppm
export module REFERENCED_MEMBER;
export struct Other {
  int prefix;
  int inserted;
  int value;
};
export struct Owner {
  inline int read(const Other &other) const { return other.value; }
};

//--- referenced-member-user.cpp
import REFERENCED_MEMBER;
int read_owner(const Owner &owner, const Other &other) {
  return owner.read(other);
}

//--- query-dummy.cpp
int dummy();
