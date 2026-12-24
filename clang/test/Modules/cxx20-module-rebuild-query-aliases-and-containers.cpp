// Check aliases and containers against compilation and rebuild queries.
// REQUIRES: x86-registered-target
// RUN: rm -rf %t
// RUN: split-file %s %t
// RUN: %python %S/Inputs/module-rebuild-query-cases.py %clang %t

//--- expect.json
{
  "type_alias": {
    "old_ir": "ret i64 4",
    "new_ir": "ret i64 8"
  },
  "namespace_alias": {
    "old_ir": "call .*?3Old.*?5valueEv",
    "new_ir": "call .*?3New.*?5valueEv"
  },
  "alias_template_global": {
    "old_ir": "ret i64 4",
    "new_ir": "ret i64 8"
  },
  "alias_template_namespace": {
    "old_ir": "ret i64 4",
    "new_ir": "ret i64 8"
  },
  "alias_template_linkage": {
    "old_ir": "ret i64 4",
    "new_ir": "ret i64 8"
  },
  "alias_template_export": {
    "old_ir": "ret i64 4",
    "new_ir": "ret i64 8"
  },
  "unused_alias": {
    "old_ir": "call .*chosen",
    "new_ir": "call .*chosen",
    "rebuild": false
  }
}

//--- type_alias/old.cppm
export module M;
export using Value = int;

//--- type_alias/new.cppm
export module M;
export using Value = long;

//--- type_alias/user.cpp
import M;
unsigned long run() { return sizeof(Value); }

//--- namespace_alias/old.cppm
export module M;
export namespace Old { int value(); } export namespace New { int value(); } export namespace Selected = Old;

//--- namespace_alias/new.cppm
export module M;
export namespace Old { int value(); } export namespace New { int value(); } export namespace Selected = New;

//--- namespace_alias/user.cpp
import M;
int run() { return Selected::value(); }

//--- alias_template_global/old.cppm
export module M;
export template<class T> using Value = int;

//--- alias_template_global/new.cppm
export module M;
export template<class T> using Value = long;

//--- alias_template_global/user.cpp
import M;
unsigned long run() { return sizeof(Value<void>); }

//--- alias_template_namespace/old.cppm
export module M;
export template<class T> using Value = int;

//--- alias_template_namespace/new.cppm
export module M;
export template<class T> using Value = long;

//--- alias_template_namespace/user.cpp
import M;
namespace consumer { unsigned long run() { return sizeof(Value<void>); } }

//--- alias_template_linkage/old.cppm
export module M;
export template<class T> using Value = int;

//--- alias_template_linkage/new.cppm
export module M;
export template<class T> using Value = long;

//--- alias_template_linkage/user.cpp
import M;
extern "C" { unsigned long run() { return sizeof(Value<void>); } }

//--- alias_template_export/old.cppm
export module M;
export template<class T> using Value = int;

//--- alias_template_export/new.cppm
export module M;
export template<class T> using Value = long;

//--- alias_template_export/user.cppm
export module C;
import M;
export unsigned long run() { return sizeof(Value<void>); }

//--- unused_alias/old.cppm
export module M;
export using Value = int; export int chosen();

//--- unused_alias/new.cppm
export module M;
export using Value = long; export int chosen();

//--- unused_alias/user.cpp
import M;
int run() { return chosen(); }
