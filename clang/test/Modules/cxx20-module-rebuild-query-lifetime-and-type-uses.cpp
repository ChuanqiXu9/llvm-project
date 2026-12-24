// REQUIRES: x86-registered-target
// RUN: split-file %s %t
// RUN: %python %S/Inputs/module-rebuild-query-cases.py %clang %t

//--- expect.json
{
  "trait_category_control": {
    "old_ir": "ret i1 true",
    "new_ir": "ret i1 false"
  },
  "ctor_scope_destructor": {
    "old_ir": "ret i32 1",
    "new_ir": "ret i32 2",
    "decl_kind": "function"
  },
  "ctor_temp_destructor": {
    "old_ir": "ret i32 1",
    "new_ir": "ret i32 2",
    "decl_kind": "function"
  },
  "scope_destructor": {
    "old_ir": "ret i32 1",
    "new_ir": "ret i32 2",
    "decl_kind": "function"
  },
  "temp_destructor": {
    "old_ir": "ret i32 1",
    "new_ir": "ret i32 2",
    "decl_kind": "function"
  },
  "array_destructor": {
    "old_ir": "ret i32 1",
    "new_ir": "ret i32 2",
    "decl_kind": "function"
  },
  "member_destructor": {
    "old_ir": "ret i32 1",
    "new_ir": "ret i32 2",
    "decl_kind": "function"
  },
  "base_destructor": {
    "old_ir": "ret i32 1",
    "new_ir": "ret i32 2",
    "decl_kind": "function"
  },
  "extended_temporary": {
    "old_ir": "ret i32 1",
    "new_ir": "ret i32 2",
    "decl_kind": "function"
  },
  "trait_is_same": {
    "rebuild": false,
    "same_ir": true
  },
  "trait_is_class": {
    "rebuild": false,
    "same_ir": true
  },
  "trait_is_const": {
    "rebuild": false,
    "same_ir": true
  },
  "trait_is_pointer": {
    "rebuild": false,
    "same_ir": true
  },
  "trait_is_fundamental": {
    "rebuild": false,
    "same_ir": true
  },
  "pointer_roundtrip": {
    "rebuild": false,
    "same_ir": true
  },
  "pointer_parens": {
    "rebuild": false,
    "same_ir": true
  },
  "pointer_side_effect": {
    "rebuild": false,
    "same_ir": true,
    "old_ir": "call.*ptr %",
    "new_ir": "call.*ptr %"
  },
  "pointer_field_control": {
    "decl_kind": [
      "function",
      "class_layout"
    ]
  },
  "pointer_then_object_control": {
    "decl_kind": "class_layout"
  },
  "consumer_pointer_roundtrip": {
    "rebuild": false,
    "same_ir": true
  },
  "unused_destructor": {
    "rebuild": false,
    "same_ir": true
  },
  "new_without_delete": {
    "rebuild": false,
    "same_ir": true
  }
}

//--- ctor_scope_destructor/old.cppm
export module M;
struct R {
  int *p;
  constexpr R(int *p) : p(p) {}
  constexpr ~R() { *p = 1; }
};
export constexpr int f() {
  int x = 0;
  {
    R r(&x);
  }
  return x;
}

//--- ctor_scope_destructor/new.cppm
export module M;
struct R {
  int *p;
  constexpr R(int *p) : p(p) {}
  constexpr ~R() { *p = 2; }
};
export constexpr int f() {
  int x = 0;
  {
    R r(&x);
  }
  return x;
}

//--- ctor_scope_destructor/user.cpp
import M;
int use() {
  constexpr int x = f();
  return x;
}

//--- ctor_temp_destructor/old.cppm
export module M;
struct R {
  int *p;
  constexpr R(int *p) : p(p) {}
  constexpr ~R() { *p = 1; }
};
export constexpr int f() {
  int x = 0;
  (void)R(&x);
  return x;
}

//--- ctor_temp_destructor/new.cppm
export module M;
struct R {
  int *p;
  constexpr R(int *p) : p(p) {}
  constexpr ~R() { *p = 2; }
};
export constexpr int f() {
  int x = 0;
  (void)R(&x);
  return x;
}

//--- ctor_temp_destructor/user.cpp
import M;
int use() {
  constexpr int x = f();
  return x;
}

//--- scope_destructor/old.cppm
export module M;
struct R {
  int *p;
  constexpr ~R() { *p = 1; }
};
export constexpr int f() {
  int x = 0;
  {
    R r{&x};
  }
  return x;
}

//--- scope_destructor/new.cppm
export module M;
struct R {
  int *p;
  constexpr ~R() { *p = 2; }
};
export constexpr int f() {
  int x = 0;
  {
    R r{&x};
  }
  return x;
}

//--- scope_destructor/user.cpp
import M;
int use() {
  constexpr int x = f();
  return x;
}

//--- temp_destructor/old.cppm
export module M;
struct R {
  int *p;
  constexpr ~R() { *p = 1; }
};
export constexpr int f() {
  int x = 0;
  (void)R{&x};
  return x;
}

//--- temp_destructor/new.cppm
export module M;
struct R {
  int *p;
  constexpr ~R() { *p = 2; }
};
export constexpr int f() {
  int x = 0;
  (void)R{&x};
  return x;
}

//--- temp_destructor/user.cpp
import M;
int use() {
  constexpr int x = f();
  return x;
}

//--- array_destructor/old.cppm
export module M;
struct R {
  int *p;
  constexpr R(int *p) : p(p) {}
  constexpr ~R() { *p = 1; }
};
export constexpr int f() {
  int x = 0;
  {
    R r[2][2] = {{&x, &x}, {&x, &x}};
  }
  return x;
}

//--- array_destructor/new.cppm
export module M;
struct R {
  int *p;
  constexpr R(int *p) : p(p) {}
  constexpr ~R() { *p = 2; }
};
export constexpr int f() {
  int x = 0;
  {
    R r[2][2] = {{&x, &x}, {&x, &x}};
  }
  return x;
}

//--- array_destructor/user.cpp
import M;
int use() {
  constexpr int x = f();
  return x;
}

//--- member_destructor/old.cppm
export module M;
struct R {
  int *p;
  constexpr R(int *p) : p(p) {}
  constexpr ~R() { *p = 1; }
};
export constexpr int f() {
  int x = 0;
  {
    struct Outer {
      R r;
    };
    Outer o{&x};
  }
  return x;
}

//--- member_destructor/new.cppm
export module M;
struct R {
  int *p;
  constexpr R(int *p) : p(p) {}
  constexpr ~R() { *p = 2; }
};
export constexpr int f() {
  int x = 0;
  {
    struct Outer {
      R r;
    };
    Outer o{&x};
  }
  return x;
}

//--- member_destructor/user.cpp
import M;
int use() {
  constexpr int x = f();
  return x;
}

//--- base_destructor/old.cppm
export module M;
struct R {
  int *p;
  constexpr R(int *p) : p(p) {}
  constexpr ~R() { *p = 1; }
};
export constexpr int f() {
  int x = 0;
  {
    struct Outer : R {
      constexpr Outer(int *p) : R(p) {}
    };
    Outer o(&x);
  }
  return x;
}

//--- base_destructor/new.cppm
export module M;
struct R {
  int *p;
  constexpr R(int *p) : p(p) {}
  constexpr ~R() { *p = 2; }
};
export constexpr int f() {
  int x = 0;
  {
    struct Outer : R {
      constexpr Outer(int *p) : R(p) {}
    };
    Outer o(&x);
  }
  return x;
}

//--- base_destructor/user.cpp
import M;
int use() {
  constexpr int x = f();
  return x;
}

//--- extended_temporary/old.cppm
export module M;
struct R {
  int *p;
  constexpr R(int *p) : p(p) {}
  constexpr ~R() { *p = 1; }
};
export constexpr int f() {
  int x = 0;
  {
    const R &r = R(&x);
  }
  return x;
}

//--- extended_temporary/new.cppm
export module M;
struct R {
  int *p;
  constexpr R(int *p) : p(p) {}
  constexpr ~R() { *p = 2; }
};
export constexpr int f() {
  int x = 0;
  {
    const R &r = R(&x);
  }
  return x;
}

//--- extended_temporary/user.cpp
import M;
int use() {
  constexpr int x = f();
  return x;
}

//--- trait_is_same/old.cppm
export module M;
struct R {
  int x;
};
export constexpr bool f() { return __is_same(R, R); }

//--- trait_is_same/new.cppm
export module M;
struct R {
  long x;
};
export constexpr bool f() { return __is_same(R, R); }

//--- trait_is_same/user.cpp
import M;
bool use() {
  constexpr bool b = f();
  return b;
}

//--- trait_is_class/old.cppm
export module M;
struct R {
  int x;
};
export constexpr bool f() { return __is_class(R); }

//--- trait_is_class/new.cppm
export module M;
struct R {
  long x;
};
export constexpr bool f() { return __is_class(R); }

//--- trait_is_class/user.cpp
import M;
bool use() {
  constexpr bool b = f();
  return b;
}

//--- trait_is_const/old.cppm
export module M;
struct R {
  int x;
};
export constexpr bool f() { return __is_const(R); }

//--- trait_is_const/new.cppm
export module M;
struct R {
  long x;
};
export constexpr bool f() { return __is_const(R); }

//--- trait_is_const/user.cpp
import M;
bool use() {
  constexpr bool b = f();
  return b;
}

//--- trait_is_pointer/old.cppm
export module M;
struct R {
  int x;
};
export constexpr bool f() { return __is_pointer(R); }

//--- trait_is_pointer/new.cppm
export module M;
struct R {
  long x;
};
export constexpr bool f() { return __is_pointer(R); }

//--- trait_is_pointer/user.cpp
import M;
bool use() {
  constexpr bool b = f();
  return b;
}

//--- trait_is_fundamental/old.cppm
export module M;
struct R {
  int x;
};
export constexpr bool f() { return __is_fundamental(R); }

//--- trait_is_fundamental/new.cppm
export module M;
struct R {
  long x;
};
export constexpr bool f() { return __is_fundamental(R); }

//--- trait_is_fundamental/user.cpp
import M;
bool use() {
  constexpr bool b = f();
  return b;
}

//--- pointer_roundtrip/old.cppm
export module M;
export struct R {
  int x;
};
export inline R *pass(R *p) { return &*p; }

//--- pointer_roundtrip/new.cppm
export module M;
export struct R {
  long x;
};
export inline R *pass(R *p) { return &*p; }

//--- pointer_roundtrip/user.cpp
import M;
R *use(R *p) { return pass(p); }

//--- pointer_parens/old.cppm
export module M;
export struct R {
  int x;
};
export inline R *pass(R *p) { return &(*p); }

//--- pointer_parens/new.cppm
export module M;
export struct R {
  long x;
};
export inline R *pass(R *p) { return &(*p); }

//--- pointer_parens/user.cpp
import M;
R *use(R *p) { return pass(p); }

//--- pointer_side_effect/old.cppm
export module M;
export struct R {
  int x;
};
export inline R *pass(R *(*get)()) { return &*get(); }

//--- pointer_side_effect/new.cppm
export module M;
export struct R {
  long x;
};
export inline R *pass(R *(*get)()) { return &*get(); }

//--- pointer_side_effect/user.cpp
import M;
R *use(R *(*get)()) { return pass(get); }

//--- pointer_field_control/old.cppm
export module M;
export struct R {
  int x;
};
export inline long pass(R *p) { return (&*p)->x; }

//--- pointer_field_control/new.cppm
export module M;
export struct R {
  long x;
};
export inline long pass(R *p) { return (&*p)->x; }

//--- pointer_field_control/user.cpp
import M;
long use(R *p) { return pass(p); }

//--- pointer_then_object_control/old.cppm
export module M;
export struct R {
  int x;
};

//--- pointer_then_object_control/new.cppm
export module M;
export struct R {
  long x;
};

//--- pointer_then_object_control/user.cpp
import M;
R *pass(R *p) { return &*p; }
R object;

//--- trait_category_control/old.cppm
export module M;
struct R {
  int x;
};
export constexpr bool f() { return __is_class(R); }

//--- trait_category_control/new.cppm
export module M;
union R {
  int x;
};
export constexpr bool f() { return __is_class(R); }

//--- trait_category_control/user.cpp
import M;
bool use() {
  constexpr bool b = f();
  return b;
}

//--- consumer_pointer_roundtrip/old.cppm
export module M;
export struct R {
  int x;
};
//--- consumer_pointer_roundtrip/new.cppm
export module M;
export struct R {
  long x;
};
//--- consumer_pointer_roundtrip/user.cpp
import M;
R *use(R *p) { return &*p; }
//--- unused_destructor/old.cppm
export module M;
export struct R {
  int *p;
  constexpr ~R() { *p = 1; }
};
//--- unused_destructor/new.cppm
export module M;
export struct R {
  int *p;
  constexpr ~R() { *p = 2; }
};
//--- unused_destructor/user.cpp
import M;
int use() { return sizeof(R); }
//--- new_without_delete/old.cppm
export module M;
export struct R {
  int *p;
  constexpr R(int *p) : p(p) {}
  constexpr ~R() { *p = 1; }
};
export inline R *f(int *p) { return new R(p); }
//--- new_without_delete/new.cppm
export module M;
export struct R {
  int *p;
  constexpr R(int *p) : p(p) {}
  constexpr ~R() { *p = 2; }
};
export inline R *f(int *p) { return new R(p); }
//--- new_without_delete/user.cpp
import M;
R *use(int *p) { return f(p); }