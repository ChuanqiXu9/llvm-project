// REQUIRES: x86-registered-target
// RUN: split-file %s %t
// RUN: %python %S/Inputs/module-rebuild-query-cases.py %clang %t

//--- expect.json
{
  "qualified_local_using": {"rebuild": false, "same_ir": true},
  "qualified_local_hiding": {"rebuild": false, "same_ir": true},
  "pointer_base_cast": {"decl_kind": "function"},
  "pointer_delete": {"decl_kind": "function"},
  "pointer_arithmetic": {"decl_kind": "function"},
  "hidden_friend": {
    "rebuild": false,
    "same_ir": true
  },
  "qualified_hiding": {
    "rebuild": false,
    "same_ir": true
  },
  "class_spec_unused": {
    "rebuild": false,
    "same_ir": true
  },
  "pointer_type_in_body": {
    "rebuild": false,
    "same_ir": true
  },
  "pointer_sizeof": {
    "old_ir": "ret i32 4",
    "new_ir": "ret i32 8"
  },
  "pointer_trait": {
    "old_ir": "ret i1 true",
    "new_ir": "ret i1 false"
  },
  "qualified_using_visible": {},
  "unqualified_using_hidden": {"rebuild": false, "same_ir": true},
  "associated_friend_added": {
    "old_ir": "ret i32 1",
    "new_ir": "ret i32 2"
  },
  "selected_specialization": {
    "old_ir": "ret i32 4",
    "new_ir": "ret i32 8"
  },
  "unused_partial": {
    "rebuild": false,
    "same_ir": true
  },
  "selected_partial": {
    "old_ir": "ret i32 4",
    "new_ir": "ret i32 8"
  }
}

//--- hidden_friend/old.cppm
export module M;
export struct A {}; export struct B { friend int choose(B); }; export int choose(A);

//--- hidden_friend/new.cppm
export module M;
export struct A {}; export struct B { friend int choose(B); friend int choose(B, int); }; export int choose(A);

//--- hidden_friend/user.cpp
import M;
int use(A a) { return choose(a); }

//--- qualified_hiding/old.cppm
export module M;
export namespace inner { int choose(double); } export namespace outer { using namespace inner; int choose(int); }

//--- qualified_hiding/new.cppm
export module M;
export namespace inner { int choose(double); int choose(float); } export namespace outer { using namespace inner; int choose(int); }

//--- qualified_hiding/user.cpp
import M;
int use() { return outer::choose(1); }

//--- class_spec_unused/old.cppm
export module M;
export template<class T> struct R { int x; }; export template<> struct R<double> { int x; };

//--- class_spec_unused/new.cppm
export module M;
export template<class T> struct R { int x; }; export template<> struct R<double> { long x; };

//--- class_spec_unused/user.cpp
import M;
int use() { return sizeof(R<int>); }

//--- pointer_type_in_body/old.cppm
export module M;
export struct R { int x; }; export inline int f() { R *p = nullptr; return p == nullptr; }

//--- pointer_type_in_body/new.cppm
export module M;
export struct R { long x; }; export inline int f() { R *p = nullptr; return p == nullptr; }

//--- pointer_type_in_body/user.cpp
import M;
int use() { return f(); }

//--- pointer_sizeof/old.cppm
export module M;
export struct R { int x; }; export inline int f() { return sizeof(R); }

//--- pointer_sizeof/new.cppm
export module M;
export struct R { long x; }; export inline int f() { return sizeof(R); }

//--- pointer_sizeof/user.cpp
import M;
int use() { return f(); }

//--- pointer_trait/old.cppm
export module M;
export struct R {}; export constexpr bool f() { return __is_empty(R); }

//--- pointer_trait/new.cppm
export module M;
export struct R { int x; }; export constexpr bool f() { return __is_empty(R); }

//--- pointer_trait/user.cpp
import M;
bool use() { constexpr bool b=f(); return b; }

//--- qualified_using_visible/old.cppm
export module M;
export namespace inner { int choose(long); } export namespace outer { using namespace inner; }

//--- qualified_using_visible/new.cppm
export module M;
export namespace inner { int choose(long); int choose(int); } export namespace outer { using namespace inner; }

//--- qualified_using_visible/user.cpp
import M;
int use() { return outer::choose(1); }

// A direct declaration in outer hides names introduced at the common ancestor
// of outer and inner (the global namespace), even for unqualified lookup.
//--- unqualified_using_hidden/old.cppm
export module M;
export namespace inner { int choose(long); } export namespace outer { using namespace inner; int choose(double); }

//--- unqualified_using_hidden/new.cppm
export module M;
export namespace inner { int choose(long); int choose(int); } export namespace outer { using namespace inner; int choose(double); }

//--- unqualified_using_hidden/user.cpp
import M;
namespace outer { int use() { return choose(1L); } }

//--- associated_friend_added/old.cppm
export module M;
export struct A {}; export constexpr int choose(void*) { return 1; }

//--- associated_friend_added/new.cppm
export module M;
export struct A { friend constexpr int choose(A*) { return 2; } }; export constexpr int choose(void*) { return 1; }

//--- associated_friend_added/user.cpp
import M;
int use() { constexpr int v = choose((A*)nullptr); return v; }

//--- selected_specialization/old.cppm
export module M;
export template<class T> struct R { int x; }; export template<> struct R<int> { int x; };

//--- selected_specialization/new.cppm
export module M;
export template<class T> struct R { int x; }; export template<> struct R<int> { long x; };

//--- selected_specialization/user.cpp
import M;
int use() { return sizeof(R<int>); }

//--- unused_partial/old.cppm
export module M;
export template<class T> struct R { int x; }; export template<class T> struct R<T*> { int x; };

//--- unused_partial/new.cppm
export module M;
export template<class T> struct R { int x; }; export template<class T> struct R<T*> { long x; };

//--- unused_partial/user.cpp
import M;
int use() { return sizeof(R<int>); }

//--- selected_partial/old.cppm
export module M;
export template<class T> struct R { int x; }; export template<class T> struct R<T*> { int x; };

//--- selected_partial/new.cppm
export module M;
export template<class T> struct R { int x; }; export template<class T> struct R<T*> { long x; };

//--- selected_partial/user.cpp
import M;
int use() { return sizeof(R<int*>); }

//--- qualified_local_using/old.cppm
export module M;
export namespace inner { int choose(double); }
export namespace outer { int choose(int); }
//--- qualified_local_using/new.cppm
export module M;
export namespace inner { int choose(double); int choose(float); }
export namespace outer { int choose(int); }
//--- qualified_local_using/user.cpp
import M;
namespace outer { using namespace inner; }
int use() { return outer::choose(1); }

//--- qualified_local_hiding/old.cppm
export module M;
export namespace inner { int choose(double); }
export namespace outer { using namespace inner; }
//--- qualified_local_hiding/new.cppm
export module M;
export namespace inner { int choose(double); int choose(float); }
export namespace outer { using namespace inner; }
//--- qualified_local_hiding/user.cpp
import M;
namespace outer { int choose(int) { return 1; } }
int use() { return outer::choose(1); }

//--- pointer_arithmetic/old.cppm
export module M;
struct R { int x; };
export inline long step(void *raw) {
  R *p = (R *)raw;
  return (char *)(p + 1) - (char *)p;
}
//--- pointer_arithmetic/new.cppm
export module M;
struct R { long x; };
export inline long step(void *raw) {
  R *p = (R *)raw;
  return (char *)(p + 1) - (char *)p;
}
//--- pointer_arithmetic/user.cpp
import M;
long use(void *p) { return step(p); }

//--- pointer_base_cast/old.cppm
export module M;
struct Left { int x; };
struct Base { int x; };
struct R : Left, Base {};
export inline void *convert(void *raw) { return static_cast<Base *>((R *)raw); }
//--- pointer_base_cast/new.cppm
export module M;
struct Left { long x; };
struct Base { int x; };
struct R : Left, Base {};
export inline void *convert(void *raw) { return static_cast<Base *>((R *)raw); }
//--- pointer_base_cast/user.cpp
import M;
void *use(void *p) { return convert(p); }

//--- pointer_delete/old.cppm
export module M;
void sink(int);
struct R { inline ~R() { sink(1); } };
export inline void destroy(void *raw) { delete (R *)raw; }
//--- pointer_delete/new.cppm
export module M;
void sink(int);
struct R { inline ~R() { sink(2); } };
export inline void destroy(void *raw) { delete (R *)raw; }
//--- pointer_delete/user.cpp
import M;
void use(void *p) { destroy(p); }
