// REQUIRES: x86-registered-target
// RUN: split-file %s %t
// RUN: %python %S/Inputs/module-rebuild-query-cases.py %clang %t

//--- expect.json
{
  "local_hides_outer_using": {"rebuild": false, "same_ir": true},
  "local_using_hides_outer": {"rebuild": false, "same_ir": true},
  "imported_hides_outer_using": {"rebuild": false, "same_ir": true},
  "inner_using_remains_visible": {"old_ir": "call .*chooseEd", "new_ir": "call .*chooseEi"},
  "local_inner_using_remains_visible": {"old_ir": "call .*chooseEd", "new_ir": "call .*chooseEi"},
  "transitive_using_returns_to_inner": {"old_ir": "call .*chooseEd", "new_ir": "call .*chooseEi"},
  "local_transitive_using_returns_to_inner": {"old_ir": "call .*chooseEd", "new_ir": "call .*chooseEi"},
  "local_transitive_using_hides_outer": {"rebuild": false, "same_ir": true},
  "new_direct_overload": {"old_ir": "call .*chooseEd", "new_ir": "call .*chooseEi"},
  "unused_nested_layout": {"rebuild": false, "same_ir": true},
  "unused_nested_template_layout": {"rebuild": false, "same_ir": true},
  "used_nested_layout": {"old_ir": "ret i32 4", "new_ir": "ret i32 8"},
  "used_nested_template_layout": {"old_ir": "ret i32 4", "new_ir": "ret i32 8"},
  "inline_nested_layout": {"old_ir": "ret i32 4", "new_ir": "ret i32 8"},
  "nested_access": {"old_ir": "ret i1 true", "new_ir": "ret i1 false"}
}

//--- local_hides_outer_using/old.cppm
export module M;
export namespace A { int choose(int); }
export namespace B { using namespace A; }
//--- local_hides_outer_using/new.cppm
export module M;
export namespace A { int choose(int); int choose(double); }
export namespace B { using namespace A; }
//--- local_hides_outer_using/user.cpp
import M;
namespace B { int choose(int); int use() { return choose(1); } }

//--- local_using_hides_outer/old.cppm
export module M;
export namespace A { int choose(int); }
//--- local_using_hides_outer/new.cppm
export module M;
export namespace A { int choose(int); int choose(double); }
//--- local_using_hides_outer/user.cpp
import M;
namespace B { using namespace A; int choose(int); int use() { return choose(1); } }

//--- imported_hides_outer_using/old.cppm
export module M;
export namespace A { int choose(int); }
export namespace B { using namespace A; int choose(int); }
//--- imported_hides_outer_using/new.cppm
export module M;
export namespace A { int choose(int); int choose(double); }
export namespace B { using namespace A; int choose(int); }
//--- imported_hides_outer_using/user.cpp
import M;
namespace B { int use() { return choose(1); } }

//--- inner_using_remains_visible/old.cppm
export module M;
export namespace B { namespace A {} using namespace A; }
//--- inner_using_remains_visible/new.cppm
export module M;
export namespace B { namespace A { int choose(int); } using namespace A; }
//--- inner_using_remains_visible/user.cpp
import M;
namespace B { int choose(double); int use() { return choose(1); } }

//--- local_inner_using_remains_visible/old.cppm
export module M;
export namespace B { namespace A {} }
//--- local_inner_using_remains_visible/new.cppm
export module M;
export namespace B { namespace A { int choose(int); } }
//--- local_inner_using_remains_visible/user.cpp
import M;
namespace B { using namespace A; int choose(double); int use() { return choose(1); } }

//--- new_direct_overload/old.cppm
export module M;
export namespace A { int choose(int); }
export namespace B { using namespace A; }
//--- new_direct_overload/new.cppm
export module M;
export namespace A { int choose(int); }
export namespace B { using namespace A; int choose(int); }
//--- new_direct_overload/user.cpp
import M;
namespace B { int choose(double); int use() { return choose(1); } }

//--- transitive_using_returns_to_inner/old.cppm
export module M;
export namespace B { namespace C {} }
export namespace A { using namespace B::C; }
export namespace B { using namespace A; }
//--- transitive_using_returns_to_inner/new.cppm
export module M;
export namespace B { namespace C { int choose(int); } }
export namespace A { using namespace B::C; }
export namespace B { using namespace A; }
//--- transitive_using_returns_to_inner/user.cpp
import M;
namespace B { int choose(double); int use() { return choose(1); } }

//--- local_transitive_using_returns_to_inner/old.cppm
export module M;
export namespace B { namespace C {} }
export namespace A { using namespace B::C; }
//--- local_transitive_using_returns_to_inner/new.cppm
export module M;
export namespace B { namespace C { int choose(int); } }
export namespace A { using namespace B::C; }
//--- local_transitive_using_returns_to_inner/user.cpp
import M;
namespace B { using namespace A; int choose(double); int use() { return choose(1); } }

//--- local_transitive_using_hides_outer/old.cppm
export module M;
export namespace A { int choose(long); }
export namespace B { namespace C { using namespace A; } }
//--- local_transitive_using_hides_outer/new.cppm
export module M;
export namespace A { int choose(long); int choose(int); }
export namespace B { namespace C { using namespace A; } }
//--- local_transitive_using_hides_outer/user.cpp
import M;
namespace B { using namespace C; int choose(double); int use() { return choose(1); } }

//--- unused_nested_layout/old.cppm
export module M;
export struct R { int x; struct N { int y; }; };
//--- unused_nested_layout/new.cppm
export module M;
export struct R { int x; struct N { long y; }; };
//--- unused_nested_layout/user.cpp
import M;
int use() { return sizeof(R); }

//--- unused_nested_template_layout/old.cppm
export module M;
export struct R { int x; template<class T> struct N { int y; }; };
//--- unused_nested_template_layout/new.cppm
export module M;
export struct R { int x; template<class T> struct N { long y; }; };
//--- unused_nested_template_layout/user.cpp
import M;
int use() { return sizeof(R); }

//--- used_nested_layout/old.cppm
export module M;
export struct R { int x; struct N { int y; }; };
//--- used_nested_layout/new.cppm
export module M;
export struct R { int x; struct N { long y; }; };
//--- used_nested_layout/user.cpp
import M;
int use() { return sizeof(R::N); }

//--- used_nested_template_layout/old.cppm
export module M;
export struct R { int x; template<class T> struct N { int y; }; };
//--- used_nested_template_layout/new.cppm
export module M;
export struct R { int x; template<class T> struct N { long y; }; };
//--- used_nested_template_layout/user.cpp
import M;
int use() { return sizeof(R::N<int>); }

//--- inline_nested_layout/old.cppm
export module M;
struct R { struct N { int y; }; };
export constexpr int size() { return sizeof(R::N); }
//--- inline_nested_layout/new.cppm
export module M;
struct R { struct N { long y; }; };
export constexpr int size() { return sizeof(R::N); }
//--- inline_nested_layout/user.cpp
import M;
int use() { constexpr int x = size(); return x; }

//--- nested_access/old.cppm
export module M;
export class R { public: struct N {}; };
//--- nested_access/new.cppm
export module M;
export class R { private: struct N {}; };
//--- nested_access/user.cpp
import M;
template<class T> constexpr bool has() { return requires { typename T::N; }; }
bool use() { return has<R>(); }
