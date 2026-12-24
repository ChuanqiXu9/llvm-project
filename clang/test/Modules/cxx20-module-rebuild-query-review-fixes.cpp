// REQUIRES: x86-registered-target
// RUN: split-file %s %t
// RUN: %python %S/Inputs/module-rebuild-query-cases.py %clang %t

//--- expect.json
{
  "default_noexcept_allocation": {"old_ir": "ret i1 true", "new_ir": "ret i1 false"},
  "dependent_default_noexcept": {"old_ir": "ret i1 true", "new_ir": "ret i1 false"},
  "dependent_explicit_argument": {"rebuild": false, "same_ir": true},
  "static_object": {
    "old_ir": "ret i32 1",
    "new_ir": "ret i32 2"
  },
  "static_temporary": {
    "old_ir": "ret i32 1",
    "new_ir": "ret i32 2"
  },
  "static_pointer": {
    "old_ir": "ret i32 1",
    "new_ir": "ret i32 2"
  },
  "static_template": {
    "old_ir": "ret i32 1",
    "new_ir": "ret i32 2"
  },
  "static_unevaluated": {
    "rebuild": false,
    "same_ir": true
  },
  "copy_assignment": {
    "rebuild": false,
    "same_ir": true
  },
  "move_assignment": {
    "rebuild": false,
    "same_ir": true
  },
  "copy_assignment_throwing": {
    "rebuild": false,
    "same_ir": true
  },
  "default_sizeof": {
    "rebuild": false,
    "same_ir": true
  },
  "default_noexcept": {
    "rebuild": false,
    "same_ir": true
  },
  "default_evaluated": {
    "old_ir": "ret i32 1",
    "new_ir": "ret i32 2"
  },
  "default_discarded": {
    "rebuild": false,
    "same_ir": true
  },
  "default_noexcept_interface": {
    "old_ir": "ret i1 true",
    "new_ir": "ret i1 false"
  },
  "member_default_unevaluated": {
    "rebuild": false,
    "same_ir": true
  },
  "lookup_added_using": {
    "old_ir": "call.*i64 noundef 1",
    "new_ir": "call.*i32 noundef 1"
  }
}

//--- static_object/old.cppm
export module M;
struct R { static constexpr int value = 1; };
export constexpr int f() { R r; R *p = &r; return r.value; }

//--- static_object/new.cppm
export module M;
struct R { static constexpr int value = 2; };
export constexpr int f() { R r; R *p = &r; return r.value; }

//--- static_object/user.cpp
import M;
int use() { return f(); }

//--- static_temporary/old.cppm
export module M;
struct R { static constexpr int value = 1; };
export constexpr int f() { R r; R *p = &r; return R{}.value; }

//--- static_temporary/new.cppm
export module M;
struct R { static constexpr int value = 2; };
export constexpr int f() { R r; R *p = &r; return R{}.value; }

//--- static_temporary/user.cpp
import M;
int use() { return f(); }

//--- static_pointer/old.cppm
export module M;
struct R { static constexpr int value = 1; };
export constexpr int f() { R r; R *p = &r; return p->value; }

//--- static_pointer/new.cppm
export module M;
struct R { static constexpr int value = 2; };
export constexpr int f() { R r; R *p = &r; return p->value; }

//--- static_pointer/user.cpp
import M;
int use() { return f(); }

//--- static_template/old.cppm
export module M;
template<class T> struct R { static constexpr int value = 1; }; export constexpr int f() { return R<int>{}.value; }

//--- static_template/new.cppm
export module M;
template<class T> struct R { static constexpr int value = 2; }; export constexpr int f() { return R<int>{}.value; }

//--- static_template/user.cpp
import M;
int use() { return f(); }

//--- static_unevaluated/old.cppm
export module M;
struct R { static constexpr int value = 1; }; export constexpr int f() { return sizeof(R{}.value); }

//--- static_unevaluated/new.cppm
export module M;
struct R { static constexpr int value = 2; }; export constexpr int f() { return sizeof(R{}.value); }

//--- static_unevaluated/user.cpp
import M;
int use() { return f(); }

//--- copy_assignment/old.cppm
export module M;
export struct R { int x; R& operator=(const R&)=default; };

//--- copy_assignment/new.cppm
export module M;
export struct R { int x; R& operator=(const R&)=default; };

//--- copy_assignment/user.cpp
import M;
void use(R &a, const R &b) { a=b; }

//--- move_assignment/old.cppm
export module M;
export struct R { int x; R& operator=(R&&)=default; };

//--- move_assignment/new.cppm
export module M;
export struct R { int x; R& operator=(R&&)=default; };

//--- move_assignment/user.cpp
import M;
void use(R &a, R &b) { a=static_cast<R&&>(b); }

//--- copy_assignment_throwing/old.cppm
export module M;
struct Member { Member &operator=(const Member &) noexcept(false); };
export struct R { Member x; R& operator=(const R&)=default; };

//--- copy_assignment_throwing/new.cppm
export module M;
struct Member { Member &operator=(const Member &) noexcept(false); };
export struct R { Member x; R& operator=(const R&)=default; };

//--- copy_assignment_throwing/user.cpp
import M;
void use(R &a, const R &b) { a=b; }

//--- default_sizeof/old.cppm
export module M;
constexpr int impl(int x = 1) noexcept { return x; } export constexpr int f() { return sizeof(impl()); }

//--- default_sizeof/new.cppm
export module M;
constexpr int impl(int x = 2) noexcept { return x; } export constexpr int f() { return sizeof(impl()); }

//--- default_sizeof/user.cpp
import M;
int use() { return f(); }

//--- default_noexcept/old.cppm
export module M;
constexpr int impl(int x = 1) noexcept { return x; } export constexpr int f() { return noexcept(impl()); }

//--- default_noexcept/new.cppm
export module M;
constexpr int impl(int x = 2) noexcept { return x; } export constexpr int f() { return noexcept(impl()); }

//--- default_noexcept/user.cpp
import M;
int use() { return f(); }

//--- default_evaluated/old.cppm
export module M;
constexpr int impl(int x = 1) noexcept { return x; } export constexpr int f() { return impl(); }

//--- default_evaluated/new.cppm
export module M;
constexpr int impl(int x = 2) noexcept { return x; } export constexpr int f() { return impl(); }

//--- default_evaluated/user.cpp
import M;
int use() { constexpr int value = f(); return value; }

//--- default_discarded/old.cppm
export module M;
constexpr int impl(int x=1) { return x; } export constexpr int f() { if constexpr (false) return impl(); return 3; }

//--- default_discarded/new.cppm
export module M;
constexpr int impl(int x=2) { return x; } export constexpr int f() { if constexpr (false) return impl(); return 3; }

//--- default_discarded/user.cpp
import M;
int use() { return f(); }

//--- default_noexcept_interface/old.cppm
export module M;
int g() noexcept; int impl(int x=g()) noexcept; export constexpr bool f() { return noexcept(impl()); }

//--- default_noexcept_interface/new.cppm
export module M;
int g() noexcept(false); int impl(int x=g()) noexcept; export constexpr bool f() { return noexcept(impl()); }

//--- default_noexcept_interface/user.cpp
import M;
bool use() { return f(); }

//--- member_default_unevaluated/old.cppm
export module M;
struct R { int x=1; }; export constexpr int f() { return sizeof(R{}); }

//--- member_default_unevaluated/new.cppm
export module M;
struct R { int x=2; }; export constexpr int f() { return sizeof(R{}); }

//--- member_default_unevaluated/user.cpp
import M;
int use() { return f(); }

//--- lookup_added_using/old.cppm
export module M;
export int f(long); export namespace N {}

//--- lookup_added_using/new.cppm
export module M;
export int f(long); export namespace N { int f(int); }

//--- lookup_added_using/user.cpp
import M;
namespace local { int before() { return f(1); } using namespace N; int after() { return f(1); } }

//--- default_noexcept_allocation/old.cppm
export module M;
int impl(int x=1) noexcept;
export constexpr bool f() { return noexcept(impl()); }
//--- default_noexcept_allocation/new.cppm
export module M;
int impl(int x=*new int(1)) noexcept;
export constexpr bool f() { return noexcept(impl()); }
//--- default_noexcept_allocation/user.cpp
import M;
bool use() { return f(); }

//--- dependent_default_noexcept/old.cppm
export module M;
template<class T> int impl(int x=1) noexcept;
export template<class T> constexpr bool f() { return noexcept(impl<T>()); }
//--- dependent_default_noexcept/new.cppm
export module M;
template<class T> int impl(int x=*new int(1)) noexcept;
export template<class T> constexpr bool f() { return noexcept(impl<T>()); }
//--- dependent_default_noexcept/user.cpp
import M;
bool use() { return f<int>(); }

//--- dependent_explicit_argument/old.cppm
export module M;
template<class T> int impl(int x=1) noexcept;
export template<class T> constexpr bool f() { return noexcept(impl<T>(0)); }
//--- dependent_explicit_argument/new.cppm
export module M;
template<class T> int impl(int x=*new int(1)) noexcept;
export template<class T> constexpr bool f() { return noexcept(impl<T>(0)); }
//--- dependent_explicit_argument/user.cpp
import M;
bool use() { return f<int>(); }
