// Test C++20 module rebuild query and TU snapshot output.

// RUN: rm -rf %t
// RUN: mkdir -p %t
// RUN: split-file %s %t

// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/enum-v1.cppm -o %t/EM.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=EM=%t/EM.pcm %t/enum-user.cpp -emit-obj -o %t/enum-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/enum.snapshot.json
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-snapshot=%t/enum.snapshot.json -fmodule-file=EM=%t/EM.pcm %t/query-dummy.cpp | FileCheck %s --check-prefix=CHECK-NO-REBUILD
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/enum-v2.cppm -o %t/EM-v2.pcm
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/enum.snapshot.json -fmodule-file=EM=%t/EM-v2.pcm %t/query-dummy.cpp | FileCheck %s --check-prefix=CHECK-ENUM
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/enum.snapshot.json %t/query-dummy.cpp | FileCheck %s --check-prefix=CHECK-MODULE-MISSING
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/enum.snapshot.json -fmodule-file=%t/EM.pcm %t/query-dummy.cpp | FileCheck %s --check-prefix=CHECK-PLAIN-MODULE-FILE
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/bad-version.snapshot.json %t/query-dummy.cpp | FileCheck %s --check-prefix=CHECK-SNAPSHOT-VERSION
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons %t/query-dummy.cpp | FileCheck %s --check-prefix=CHECK-QUERY-ERROR
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/invalid.snapshot.json %t/query-dummy.cpp | FileCheck %s --check-prefix=CHECK-SNAPSHOT-LOAD-FAILED
// RUN: not %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/enum.snapshot.json -fmodule-file=EM=%t/bad-prebuilt.pcm %t/query-dummy.cpp 2>&1 | FileCheck %s --check-prefix=CHECK-PREBUILT-LOAD-FAILED

// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/decl-missing-v1.cppm -o %t/DMISS.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=DMISS=%t/DMISS.pcm %t/decl-missing-user.cpp -emit-obj -o %t/decl-missing-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/decl-missing.snapshot.json
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/decl-missing-v2.cppm -o %t/DMISS-v2.pcm
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/decl-missing.snapshot.json -fmodule-file=DMISS=%t/DMISS-v2.pcm %t/query-dummy.cpp | FileCheck %s --check-prefix=CHECK-DECL-MISSING

// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/partition-part.cppm -o %t/PM-Part.pcm
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/partition-primary-v1.cppm -fmodule-file=PM:Part=%t/PM-Part.pcm -o %t/PM.pcm
// RUN: %clang_cc1 -std=c++20 -fprebuilt-module-path=%t %t/partition-user.cpp -emit-obj -o %t/partition-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/partition.snapshot.json
// RUN: FileCheck %s --check-prefix=CHECK-PARTITION-SNAPSHOT < %t/partition.snapshot.json
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fprebuilt-module-path=%t -fmodule-rebuild-query-snapshot=%t/partition.snapshot.json %t/query-dummy.cpp | FileCheck %s --check-prefix=CHECK-PARTITION-NO-REBUILD

// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/transitive-b.cppm -o %t/TRB.pcm
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/transitive-a.cppm -fmodule-file=TRB=%t/TRB.pcm -o %t/TRA.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=TRA=%t/TRA.pcm -fmodule-file=TRB=%t/TRB.pcm %t/transitive-user.cpp -emit-obj -o %t/transitive-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/transitive.snapshot.json
// RUN: FileCheck %s --check-prefix=CHECK-TRANSITIVE-SNAPSHOT < %t/transitive.snapshot.json
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-snapshot=%t/transitive.snapshot.json -fmodule-file=TRA=%t/TRA.pcm -fmodule-file=TRB=%t/TRB.pcm -fmodule-file=UNUSED=%t/bad-prebuilt.pcm %t/query-dummy.cpp | FileCheck %s --check-prefix=CHECK-TRANSITIVE-NO-REBUILD

// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/unrelated-v1.cppm -o %t/U.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=U=%t/U.pcm %t/unrelated-user.cpp -emit-obj -o %t/unrelated-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/unrelated.snapshot.json
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/unrelated-v2.cppm -o %t/U-v2.pcm
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/unrelated.snapshot.json -fmodule-file=U=%t/U-v2.pcm %t/query-dummy.cpp | FileCheck %s --check-prefix=CHECK-UNRELATED

// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/nttp-var-v1.cppm -o %t/NTTP.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=NTTP=%t/NTTP.pcm %t/nttp-var-user.cpp -emit-obj -o %t/nttp-var-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/nttp-var.snapshot.json
// RUN: FileCheck %s --check-prefix=CHECK-NTTP-SNAPSHOT < %t/nttp-var.snapshot.json
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/nttp-var-v2.cppm -o %t/NTTP-v2.pcm
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/nttp-var.snapshot.json -fmodule-file=NTTP=%t/NTTP-v2.pcm %t/query-dummy.cpp | FileCheck %s --check-prefix=CHECK-NTTP-VAR

// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/default-arg-v1.cppm -o %t/DEF.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=DEF=%t/DEF.pcm %t/default-arg-user.cpp -emit-obj -o %t/default-arg-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/default-arg.snapshot.json
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/default-arg-v2.cppm -o %t/DEF-v2.pcm
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/default-arg.snapshot.json -fmodule-file=DEF=%t/DEF-v2.pcm %t/query-dummy.cpp | FileCheck %s --check-prefix=CHECK-DEFAULT-ARG

// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/inline-v1.cppm -o %t/FINL.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=FINL=%t/FINL.pcm %t/inline-user.cpp -emit-obj -o %t/inline-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/inline.snapshot.json
// RUN: FileCheck %s --check-prefix=CHECK-INLINE-SNAPSHOT < %t/inline.snapshot.json
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/inline-v2.cppm -o %t/FINL-v2.pcm
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/inline.snapshot.json -fmodule-file=FINL=%t/FINL-v2.pcm %t/query-dummy.cpp | FileCheck %s --check-prefix=CHECK-INLINE

// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/constexpr-fn-v1.cppm -o %t/FCEX.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=FCEX=%t/FCEX.pcm %t/constexpr-fn-user.cpp -emit-obj -o %t/constexpr-fn-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/constexpr-fn.snapshot.json
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/constexpr-fn-v2.cppm -o %t/FCEX-v2.pcm
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/constexpr-fn.snapshot.json -fmodule-file=FCEX=%t/FCEX-v2.pcm %t/query-dummy.cpp | FileCheck %s --check-prefix=CHECK-CONSTEXPR-FN

// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/consteval-v1.cppm -o %t/FCEV.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=FCEV=%t/FCEV.pcm %t/consteval-user.cpp -emit-obj -o %t/consteval-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/consteval.snapshot.json
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/consteval-v2.cppm -o %t/FCEV-v2.pcm
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/consteval.snapshot.json -fmodule-file=FCEV=%t/FCEV-v2.pcm %t/query-dummy.cpp | FileCheck %s --check-prefix=CHECK-CONSTEVAL

// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/constexpr-var2-v1.cppm -o %t/VCEX.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=VCEX=%t/VCEX.pcm %t/constexpr-var2-user.cpp -emit-obj -o %t/constexpr-var2-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/constexpr-var2.snapshot.json
// RUN: FileCheck %s --check-prefix=CHECK-CONSTEXPR-VAR-SNAPSHOT < %t/constexpr-var2.snapshot.json
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/constexpr-var2-v2.cppm -o %t/VCEX-v2.pcm
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/constexpr-var2.snapshot.json -fmodule-file=VCEX=%t/VCEX-v2.pcm %t/query-dummy.cpp | FileCheck %s --check-prefix=CHECK-CONSTEXPR-VAR

// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/var-type-v1.cppm -o %t/VTY.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=VTY=%t/VTY.pcm %t/var-type-user.cpp -emit-obj -o %t/var-type-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/var-type.snapshot.json
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/var-type-v2.cppm -o %t/VTY-v2.pcm
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/var-type.snapshot.json -fmodule-file=VTY=%t/VTY-v2.pcm %t/query-dummy.cpp | FileCheck %s --check-prefix=CHECK-VAR-TYPE

// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/uneval-fn-v1.cppm -o %t/UFN.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=UFN=%t/UFN.pcm %t/uneval-fn-user.cpp -emit-obj -o %t/uneval-fn-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/uneval-fn.snapshot.json
// RUN: FileCheck %s --check-prefix=CHECK-UNEVAL-FN-SNAPSHOT < %t/uneval-fn.snapshot.json
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/uneval-fn-v2.cppm -o %t/UFN-v2.pcm
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/uneval-fn.snapshot.json -fmodule-file=UFN=%t/UFN-v2.pcm %t/query-dummy.cpp | FileCheck %s --check-prefix=CHECK-UNEVAL-FN

// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/uneval-var-v1.cppm -o %t/UVAR.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=UVAR=%t/UVAR.pcm %t/uneval-var-user.cpp -emit-obj -o %t/uneval-var-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/uneval-var.snapshot.json
// RUN: FileCheck %s --check-prefix=CHECK-UNEVAL-VAR-SNAPSHOT < %t/uneval-var.snapshot.json
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/uneval-var-v2.cppm -o %t/UVAR-v2.pcm
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/uneval-var.snapshot.json -fmodule-file=UVAR=%t/UVAR-v2.pcm %t/query-dummy.cpp | FileCheck %s --check-prefix=CHECK-UNEVAL-VAR

// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/constraint-alias-v1.cppm -o %t/CALIAS.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=CALIAS=%t/CALIAS.pcm %t/constraint-alias-user.cpp -emit-obj -o %t/constraint-alias-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/constraint-alias.snapshot.json
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/constraint-alias-v2.cppm -o %t/CALIAS-v2.pcm
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/constraint-alias.snapshot.json -fmodule-file=CALIAS=%t/CALIAS-v2.pcm %t/query-dummy.cpp | FileCheck %s --check-prefix=CHECK-CONSTRAINT-ALIAS

// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/constraint-class-template-v1.cppm -o %t/CCT.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=CCT=%t/CCT.pcm %t/constraint-class-template-user.cpp -emit-obj -o %t/constraint-class-template-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/constraint-class-template.snapshot.json
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/constraint-class-template-v2.cppm -o %t/CCT-v2.pcm
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/constraint-class-template.snapshot.json -fmodule-file=CCT=%t/CCT-v2.pcm %t/query-dummy.cpp | FileCheck %s --check-prefix=CHECK-CONSTRAINT-CLASS-TEMPLATE

// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/constraint-ttp-class-template-v1.cppm -o %t/CTTP.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=CTTP=%t/CTTP.pcm %t/constraint-ttp-class-template-user.cpp -emit-obj -o %t/constraint-ttp-class-template-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/constraint-ttp-class-template.snapshot.json
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/constraint-ttp-class-template-v2.cppm -o %t/CTTP-v2.pcm
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/constraint-ttp-class-template.snapshot.json -fmodule-file=CTTP=%t/CTTP-v2.pcm %t/query-dummy.cpp | FileCheck %s --check-prefix=CHECK-CONSTRAINT-TTP-CLASS-TEMPLATE

// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/constraint-ttp-function-template-v1.cppm -o %t/CTTPFN.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=CTTPFN=%t/CTTPFN.pcm %t/constraint-ttp-function-template-user.cpp -emit-obj -o %t/constraint-ttp-function-template-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/constraint-ttp-function-template.snapshot.json
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/constraint-ttp-function-template-v2.cppm -o %t/CTTPFN-v2.pcm
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/constraint-ttp-function-template.snapshot.json -fmodule-file=CTTPFN=%t/CTTPFN-v2.pcm %t/query-dummy.cpp | FileCheck %s --check-prefix=CHECK-CONSTRAINT-TTP-FUNCTION-TEMPLATE

// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/constraint-ttp-alias-template-v1.cppm -o %t/CTTPALIAS.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=CTTPALIAS=%t/CTTPALIAS.pcm %t/constraint-ttp-alias-template-user.cpp -emit-obj -o %t/constraint-ttp-alias-template-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/constraint-ttp-alias-template.snapshot.json
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/constraint-ttp-alias-template-v2.cppm -o %t/CTTPALIAS-v2.pcm
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/constraint-ttp-alias-template.snapshot.json -fmodule-file=CTTPALIAS=%t/CTTPALIAS-v2.pcm %t/query-dummy.cpp | FileCheck %s --check-prefix=CHECK-CONSTRAINT-TTP-ALIAS-TEMPLATE

// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/constraint-cvar-v1.cppm -o %t/CCVAR.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=CCVAR=%t/CCVAR.pcm %t/constraint-cvar-user.cpp -emit-obj -o %t/constraint-cvar-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/constraint-cvar.snapshot.json
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/constraint-cvar-v2.cppm -o %t/CCVAR-v2.pcm
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/constraint-cvar.snapshot.json -fmodule-file=CCVAR=%t/CCVAR-v2.pcm %t/query-dummy.cpp | FileCheck %s --check-prefix=CHECK-CONSTRAINT-CVAR

// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/constraint-var-requires-v1.cppm -o %t/CVREQ.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=CVREQ=%t/CVREQ.pcm %t/constraint-var-requires-user.cpp -emit-obj -o %t/constraint-var-requires-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/constraint-var-requires.snapshot.json
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/constraint-var-requires-v2.cppm -o %t/CVREQ-v2.pcm
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/constraint-var-requires.snapshot.json -fmodule-file=CVREQ=%t/CVREQ-v2.pcm %t/query-dummy.cpp | FileCheck %s --check-prefix=CHECK-CONSTRAINT-VAR-REQ

// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/constraint-var-nested-v1.cppm -o %t/CVNEST.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=CVNEST=%t/CVNEST.pcm %t/constraint-var-nested-user.cpp -emit-obj -o %t/constraint-var-nested-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/constraint-var-nested.snapshot.json
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/constraint-var-nested-v2.cppm -o %t/CVNEST-v2.pcm
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/constraint-var-nested.snapshot.json -fmodule-file=CVNEST=%t/CVNEST-v2.pcm %t/query-dummy.cpp | FileCheck %s --check-prefix=CHECK-CONSTRAINT-VAR-NESTED

// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/constraint-ret-v1.cppm -o %t/CRET.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=CRET=%t/CRET.pcm %t/constraint-ret-user.cpp -emit-obj -o %t/constraint-ret-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/constraint-ret.snapshot.json
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/constraint-ret-v2.cppm -o %t/CRET-v2.pcm
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/constraint-ret.snapshot.json -fmodule-file=CRET=%t/CRET-v2.pcm %t/query-dummy.cpp | FileCheck %s --check-prefix=CHECK-CONSTRAINT-RET

// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/constraint-alias-requires-v1.cppm -o %t/CALIASREQ.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=CALIASREQ=%t/CALIASREQ.pcm %t/constraint-alias-requires-user.cpp -emit-obj -o %t/constraint-alias-requires-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/constraint-alias-requires.snapshot.json
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/constraint-alias-requires-v2.cppm -o %t/CALIASREQ-v2.pcm
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/constraint-alias-requires.snapshot.json -fmodule-file=CALIASREQ=%t/CALIASREQ-v2.pcm %t/query-dummy.cpp | FileCheck %s --check-prefix=CHECK-CONSTRAINT-ALIAS-REQ

// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/trailing-requires-v1.cppm -o %t/TREQ.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=TREQ=%t/TREQ.pcm %t/trailing-requires-user.cpp -emit-obj -o %t/trailing-requires-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/trailing-requires.snapshot.json
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/trailing-requires-v2.cppm -o %t/TREQ-v2.pcm
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/trailing-requires.snapshot.json -fmodule-file=TREQ=%t/TREQ-v2.pcm %t/query-dummy.cpp | FileCheck %s --check-prefix=CHECK-TRAILING-REQ

// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/nested-concept-v1.cppm -o %t/NC.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=NC=%t/NC.pcm %t/nested-concept-user.cpp -emit-obj -o %t/nested-concept-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/nested-concept.snapshot.json
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/nested-concept-v2.cppm -o %t/NC-v2.pcm
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/nested-concept.snapshot.json -fmodule-file=NC=%t/NC-v2.pcm %t/query-dummy.cpp | FileCheck %s --check-prefix=CHECK-NESTED-CONCEPT

// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/alias-v1.cppm -o %t/ALIAS.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=ALIAS=%t/ALIAS.pcm %t/alias-user.cpp -emit-obj -o %t/alias-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/alias.snapshot.json
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/alias-v2.cppm -o %t/ALIAS-v2.pcm
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/alias.snapshot.json -fmodule-file=ALIAS=%t/ALIAS-v2.pcm %t/query-dummy.cpp | FileCheck %s --check-prefix=CHECK-ALIAS

// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/cycle-sentinel.cppm -o %t/CYCLE.pcm
// RUN: sed 's/"impact": "0x0"/"impact": "0xffffffffffffffff"/' %t/cycle.snapshot.json > %t/cycle-sentinel.snapshot.json
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/cycle-sentinel.snapshot.json -fmodule-file=CYCLE=%t/CYCLE.pcm %t/query-dummy.cpp | FileCheck %s --check-prefix=CHECK-DECL-IMPACT-CYCLE

// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/codegen.cppm -o %t/CG.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=CG=%t/CG.pcm %t/codegen-user.cpp -emit-obj -o %t/codegen-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/codegen.snapshot.json
// RUN: FileCheck %s --check-prefix=CHECK-CODEGEN-SNAPSHOT < %t/codegen.snapshot.json

// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/record-v1.cppm -o %t/RM.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=RM=%t/RM.pcm %t/record-user.cpp -emit-obj -o %t/record-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/record.snapshot.json
// RUN: FileCheck %s --check-prefix=CHECK-RECORD-SNAPSHOT < %t/record.snapshot.json
// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/record-v2.cppm -o %t/RM-v2.pcm
// RUN: %clang_cc1 -std=c++20 -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/record.snapshot.json -fmodule-file=RM=%t/RM-v2.pcm %t/query-dummy.cpp | FileCheck %s --check-prefix=CHECK-RECORD

// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/field.cppm -o %t/FM.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=FM=%t/FM.pcm %t/field-user.cpp -emit-obj -o %t/field-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/field.snapshot.json
// RUN: FileCheck %s --check-prefix=CHECK-FIELD-SNAPSHOT < %t/field.snapshot.json

// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/typeloc.cppm -o %t/TM.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=TM=%t/TM.pcm %t/typeloc-user.cpp -emit-obj -o %t/typeloc-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/typeloc.snapshot.json
// RUN: FileCheck %s --check-prefix=CHECK-TYPELOC-SNAPSHOT < %t/typeloc.snapshot.json

// RUN: %clang_cc1 -std=c++20 -emit-module-interface %t/driver.cppm -o %t/DM.pcm
// RUN: %clang_cc1 -std=c++20 -fmodule-file=DM=%t/DM.pcm %t/driver-user.cpp -emit-obj -o %t/driver-user.o -ftu-snapshot-format=json -ftu-snapshot-output=%t/driver.snapshot.json
// RUN: FileCheck %s --check-prefix=CHECK-DRIVER-SNAPSHOT < %t/driver.snapshot.json
// RUN: %clang --driver-mode=g++ -std=c++20 -fprebuilt-module-path=%t -query-module-rebuild-info -fmodule-rebuild-query-reasons -fmodule-rebuild-query-snapshot=%t/driver.snapshot.json %t/query-dummy.cpp -### 2>&1 | FileCheck %s --check-prefix=CHECK-DRIVER-ARGS

// CHECK-ENUM:      "needs_rebuild": true
// CHECK-ENUM:      "kind": "decl-impact-changed"
// CHECK-ENUM:      "decl_kind": "enum"
// CHECK-ENUM:      "display_name": "E"
// CHECK-ENUM:      "source": "sema"
// CHECK-ENUM:      "detail": "enum-impact-changed"

// CHECK-NO-REBUILD:      "needs_rebuild": false

// CHECK-MODULE-MISSING:      "needs_rebuild": true
// CHECK-MODULE-MISSING:      "kind": "module-missing"
// CHECK-MODULE-MISSING:      "module_unit": "EM"
// CHECK-MODULE-MISSING:      "display_name": "EM"
// CHECK-MODULE-MISSING:      "detail": "module-file-not-found-for:EM"

// CHECK-PLAIN-MODULE-FILE:      "needs_rebuild": true
// CHECK-PLAIN-MODULE-FILE:      "kind": "module-missing"
// CHECK-PLAIN-MODULE-FILE:      "module_unit": "EM"
// CHECK-PLAIN-MODULE-FILE:      "display_name": "EM"
// CHECK-PLAIN-MODULE-FILE:      "detail": "module-file-not-found-for:EM"

// CHECK-SNAPSHOT-VERSION:      "needs_rebuild": true
// CHECK-SNAPSHOT-VERSION:      "kind": "snapshot-version-mismatch"
// CHECK-SNAPSHOT-VERSION:      "detail": "snapshot-version-unsupported"

// CHECK-QUERY-ERROR:      "needs_rebuild": true
// CHECK-QUERY-ERROR:      "kind": "query-error"
// CHECK-QUERY-ERROR:      "detail": "snapshot-path-missing"

// CHECK-SNAPSHOT-LOAD-FAILED:      "needs_rebuild": true
// CHECK-SNAPSHOT-LOAD-FAILED:      "kind": "query-error"
// CHECK-SNAPSHOT-LOAD-FAILED:      "detail": "snapshot-load-failed"

// CHECK-PREBUILT-LOAD-FAILED: fatal error: file '{{.*}}bad-prebuilt.pcm' is not a valid module file
// CHECK-PREBUILT-LOAD-FAILED:      "needs_rebuild": true
// CHECK-PREBUILT-LOAD-FAILED:      "kind": "module-missing"
// CHECK-PREBUILT-LOAD-FAILED:      "module_unit": "EM"
// CHECK-PREBUILT-LOAD-FAILED:      "display_name": "EM"
// CHECK-PREBUILT-LOAD-FAILED:      "detail": "prebuilt-module-load-failed"

// CHECK-DECL-MISSING:      "needs_rebuild": true
// CHECK-DECL-MISSING:      "kind": "decl-missing"
// CHECK-DECL-MISSING:      "decl_kind": "enum"
// CHECK-DECL-MISSING:      "display_name": "Gone"
// CHECK-DECL-MISSING:      "source": "sema"
// CHECK-DECL-MISSING:      "detail": "decl-impact-missing"

// CHECK-MACRO-IMPACT-SNAPSHOT:      "macro_deps": [
// CHECK-MACRO-IMPACT-SNAPSHOT-NEXT:   {
// CHECK-MACRO-IMPACT-SNAPSHOT:          "identity": "MI_VAL"
// CHECK-MACRO-IMPACT-SNAPSHOT:          "module_unit": "MI"
// CHECK-MACRO-IMPACT-SNAPSHOT-NEXT:   }
// CHECK-MACRO-IMPACT-SNAPSHOT: ]

// CHECK-MACRO-IMPACT:      "needs_rebuild": true
// CHECK-MACRO-IMPACT:      "kind": "macro-impact-changed"
// CHECK-MACRO-IMPACT:      "module_unit": "MI"
// CHECK-MACRO-IMPACT:      "identity": "MI_VAL"
// CHECK-MACRO-IMPACT:      "decl_kind": "macro"
// CHECK-MACRO-IMPACT:      "display_name": "MI_VAL"
// CHECK-MACRO-IMPACT:      "detail": "macro-final-state-changed"

// CHECK-MACRO-MISSING-SNAPSHOT:      "macro_deps": [
// CHECK-MACRO-MISSING-SNAPSHOT-NEXT:   {
// CHECK-MACRO-MISSING-SNAPSHOT:          "identity": "MM_GONE"
// CHECK-MACRO-MISSING-SNAPSHOT:          "module_unit": "MM"
// CHECK-MACRO-MISSING-SNAPSHOT-NEXT:   }
// CHECK-MACRO-MISSING-SNAPSHOT: ]

// CHECK-MACRO-MISSING:      "needs_rebuild": true
// CHECK-MACRO-MISSING:      "kind": "macro-missing"
// CHECK-MACRO-MISSING:      "module_unit": "MM"
// CHECK-MACRO-MISSING:      "identity": "MM_GONE"
// CHECK-MACRO-MISSING:      "decl_kind": "macro"
// CHECK-MACRO-MISSING:      "display_name": "MM_GONE"
// CHECK-MACRO-MISSING:      "detail": "macro-impact-missing"

// CHECK-MACRO-COLLIDE-SNAPSHOT:      "macro_deps": [
// CHECK-MACRO-COLLIDE-SNAPSHOT-NEXT:   {
// CHECK-MACRO-COLLIDE-SNAPSHOT:          "identity": "COLLIDE"
// CHECK-MACRO-COLLIDE-SNAPSHOT:          "module_unit": "MCA"
// CHECK-MACRO-COLLIDE-SNAPSHOT-NEXT:   }
// CHECK-MACRO-COLLIDE-SNAPSHOT: ]

// CHECK-MACRO-COLLIDE-NO-REBUILD:      "needs_rebuild": false
// CHECK-MACRO-COLLIDE-NO-REBUILD:      "reasons": []

// CHECK-DECL-IMPACT-CYCLE:      "needs_rebuild": true
// CHECK-DECL-IMPACT-CYCLE:      "kind": "decl-impact-cycle"
// CHECK-DECL-IMPACT-CYCLE:      "module_unit": "CYCLE"
// CHECK-DECL-IMPACT-CYCLE:      "decl_kind": "class_layout"
// CHECK-DECL-IMPACT-CYCLE:      "display_name": "Node"
// CHECK-DECL-IMPACT-CYCLE:      "source": "ast"
// CHECK-DECL-IMPACT-CYCLE:      "detail": "decl-impact-cycle-detected-contact-developer"

// CHECK-PARTITION-SNAPSHOT:      "modules": [
// CHECK-PARTITION-SNAPSHOT-DAG:    "name": "PM"
// CHECK-PARTITION-SNAPSHOT-DAG:    "name": "PM:Part"
// CHECK-PARTITION-SNAPSHOT:      ]

// CHECK-PARTITION-NO-REBUILD:      "needs_rebuild": false

// CHECK-TRANSITIVE-SNAPSHOT:      "modules": [
// CHECK-TRANSITIVE-SNAPSHOT-DAG:    "name": "TRA"
// CHECK-TRANSITIVE-SNAPSHOT-DAG:    "name": "TRB"
// CHECK-TRANSITIVE-SNAPSHOT:      ]

// CHECK-TRANSITIVE-NO-REBUILD:      "needs_rebuild": false

// CHECK-UNRELATED:      "needs_rebuild": false
// CHECK-UNRELATED:      "reasons": []

// CHECK-NTTP-VAR:      "needs_rebuild": true
// CHECK-NTTP-VAR:      "kind": "decl-impact-changed"
// CHECK-NTTP-VAR:      "decl_kind": "var"
// CHECK-NTTP-VAR:      "display_name": "const int S::N"
// CHECK-NTTP-VAR:      "source": "sema"

// CHECK-DEFAULT-ARG:      "needs_rebuild": true
// CHECK-DEFAULT-ARG:      "kind": "decl-impact-changed"
// CHECK-DEFAULT-ARG:      "decl_kind": "default_argument"
// CHECK-DEFAULT-ARG:      "display_name": "f(int)"
// CHECK-DEFAULT-ARG:      "detail": "default_argument-impact-changed"

// CHECK-INLINE-SNAPSHOT:      "decl_deps": [
// CHECK-INLINE-SNAPSHOT-DAG:   "kind": "function"
// CHECK-INLINE-SNAPSHOT-DAG:   "source": "codegen"
// CHECK-INLINE-SNAPSHOT-DAG:   "display_name": "inl()"
// CHECK-INLINE-SNAPSHOT-DAG:   "kind": "overload_name"
// CHECK-INLINE-SNAPSHOT-DAG:   "display_name": "inl"
// CHECK-INLINE-SNAPSHOT:      "macro_deps": []

// CHECK-INLINE:      "needs_rebuild": true
// CHECK-INLINE:      "kind": "decl-impact-changed"
// CHECK-INLINE:      "decl_kind": "function"
// CHECK-INLINE:      "display_name": "inl()"
// CHECK-INLINE:      "source": "codegen"
// CHECK-INLINE:      "detail": "function-impact-changed"

// CHECK-CONSTEXPR-FN:      "needs_rebuild": true
// CHECK-CONSTEXPR-FN:      "kind": "decl-impact-changed"
// CHECK-CONSTEXPR-FN:      "decl_kind": "function"
// CHECK-CONSTEXPR-FN:      "display_name": "cexprf()"
// CHECK-CONSTEXPR-FN:      "source": "sema"
// CHECK-CONSTEXPR-FN:      "detail": "function-impact-changed"

// CHECK-CONSTEVAL:      "needs_rebuild": true
// CHECK-CONSTEVAL:      "kind": "decl-impact-changed"
// CHECK-CONSTEVAL:      "decl_kind": "function"
// CHECK-CONSTEVAL:      "display_name": "cevalf()"
// CHECK-CONSTEVAL:      "source": "sema"
// CHECK-CONSTEVAL:      "detail": "function-impact-changed"

// CHECK-CONSTEXPR-VAR-SNAPSHOT:      "decl_deps": [
// CHECK-CONSTEXPR-VAR-SNAPSHOT-NEXT:   {
// CHECK-CONSTEXPR-VAR-SNAPSHOT:        "kind": "var"
// CHECK-CONSTEXPR-VAR-SNAPSHOT:        "module_unit": "VCEX"
// CHECK-CONSTEXPR-VAR-SNAPSHOT:        "source": "sema"
// CHECK-CONSTEXPR-VAR-SNAPSHOT:        "display_name": "const int N"
// CHECK-CONSTEXPR-VAR-SNAPSHOT-NEXT:   }
// CHECK-CONSTEXPR-VAR-SNAPSHOT-NEXT: ],
// CHECK-CONSTEXPR-VAR-SNAPSHOT-NEXT: "macro_deps": []

// CHECK-CONSTEXPR-VAR:      "needs_rebuild": true
// CHECK-CONSTEXPR-VAR:      "kind": "decl-impact-changed"
// CHECK-CONSTEXPR-VAR:      "decl_kind": "var"
// CHECK-CONSTEXPR-VAR:      "display_name": "const int N"
// CHECK-CONSTEXPR-VAR:      "source": "sema"
// CHECK-CONSTEXPR-VAR:      "detail": "var-impact-changed"

// CHECK-VAR-TYPE:      "needs_rebuild": true
// CHECK-VAR-TYPE:      "kind": "decl-missing"
// CHECK-VAR-TYPE:      "decl_kind": "var"
// CHECK-VAR-TYPE:      "display_name": "int G"
// CHECK-VAR-TYPE:      "source": "codegen"
// CHECK-VAR-TYPE:      "detail": "decl-impact-missing"

// CHECK-UNEVAL-FN-SNAPSHOT:      "decl_deps": [
// CHECK-UNEVAL-FN-SNAPSHOT-NEXT:   {
// CHECK-UNEVAL-FN-SNAPSHOT:        "kind": "function"
// CHECK-UNEVAL-FN-SNAPSHOT:        "module_unit": "UFN"
// CHECK-UNEVAL-FN-SNAPSHOT:        "display_name": "f()"
// CHECK-UNEVAL-FN-SNAPSHOT-NEXT:   }

// CHECK-UNEVAL-FN:      "needs_rebuild": true
// CHECK-UNEVAL-FN:      "decl_kind": "function"
// CHECK-UNEVAL-FN:      "display_name": "f()"

// CHECK-UNEVAL-VAR-SNAPSHOT:      "decl_deps": [
// CHECK-UNEVAL-VAR-SNAPSHOT-NEXT:   {
// CHECK-UNEVAL-VAR-SNAPSHOT:        "kind": "var"
// CHECK-UNEVAL-VAR-SNAPSHOT:        "module_unit": "UVAR"
// CHECK-UNEVAL-VAR-SNAPSHOT:        "display_name": "int G"
// CHECK-UNEVAL-VAR-SNAPSHOT-NEXT:   }

// CHECK-UNEVAL-VAR:      "needs_rebuild": true
// CHECK-UNEVAL-VAR:      "decl_kind": "var"
// CHECK-UNEVAL-VAR:      "display_name": "int G"

// CHECK-CONSTRAINT-ALIAS:      "needs_rebuild": true
// CHECK-CONSTRAINT-ALIAS:      "kind": "decl-impact-changed"
// CHECK-CONSTRAINT-ALIAS:      "decl_kind": "alias_template"
// CHECK-CONSTRAINT-ALIAS:      "display_name": "A"
// CHECK-CONSTRAINT-ALIAS:      "detail": "alias_template-impact-changed"

// CHECK-CONSTRAINT-CLASS-TEMPLATE:      "needs_rebuild": true
// CHECK-CONSTRAINT-CLASS-TEMPLATE:      "kind": "decl-impact-changed"
// CHECK-CONSTRAINT-CLASS-TEMPLATE:      "decl_kind": "class_template"
// CHECK-CONSTRAINT-CLASS-TEMPLATE:      "display_name": "A"
// CHECK-CONSTRAINT-CLASS-TEMPLATE:      "detail": "class_template-impact-changed"

// CHECK-CONSTRAINT-TTP-CLASS-TEMPLATE:      "needs_rebuild": true
// CHECK-CONSTRAINT-TTP-CLASS-TEMPLATE:      "kind": "decl-impact-changed"
// CHECK-CONSTRAINT-TTP-CLASS-TEMPLATE:      "decl_kind": "class_template"
// CHECK-CONSTRAINT-TTP-CLASS-TEMPLATE:      "display_name": "A"
// CHECK-CONSTRAINT-TTP-CLASS-TEMPLATE:      "detail": "class_template-impact-changed"

// CHECK-CONSTRAINT-TTP-FUNCTION-TEMPLATE:      "needs_rebuild": true
// CHECK-CONSTRAINT-TTP-FUNCTION-TEMPLATE:      "kind": "decl-impact-changed"
// CHECK-CONSTRAINT-TTP-FUNCTION-TEMPLATE:      "decl_kind": "function"
// CHECK-CONSTRAINT-TTP-FUNCTION-TEMPLATE:      "display_name": "f(TT<T>)"
// CHECK-CONSTRAINT-TTP-FUNCTION-TEMPLATE:      "detail": "function-impact-changed"

// CHECK-CONSTRAINT-TTP-ALIAS-TEMPLATE:      "needs_rebuild": true
// CHECK-CONSTRAINT-TTP-ALIAS-TEMPLATE:      "kind": "decl-impact-changed"
// CHECK-CONSTRAINT-TTP-ALIAS-TEMPLATE:      "decl_kind": "alias_template"
// CHECK-CONSTRAINT-TTP-ALIAS-TEMPLATE:      "display_name": "A"
// CHECK-CONSTRAINT-TTP-ALIAS-TEMPLATE:      "detail": "alias_template-impact-changed"

// CHECK-CONSTRAINT-CVAR:      "needs_rebuild": true
// CHECK-CONSTRAINT-CVAR:      "kind": "decl-missing"
// CHECK-CONSTRAINT-CVAR:      "decl_kind": "var"
// CHECK-CONSTRAINT-CVAR:      "display_name": "const int N"
// CHECK-CONSTRAINT-CVAR:      "source": "sema"
// CHECK-CONSTRAINT-CVAR:      "detail": "decl-impact-missing"

// CHECK-CONSTRAINT-VAR-REQ:      "needs_rebuild": true
// CHECK-CONSTRAINT-VAR-REQ:      "kind": "decl-impact-changed"
// CHECK-CONSTRAINT-VAR-REQ:      "decl_kind": "var"
// CHECK-CONSTRAINT-VAR-REQ:      "display_name": "const int N"
// CHECK-CONSTRAINT-VAR-REQ:      "source": "sema"
// CHECK-CONSTRAINT-VAR-REQ:      "detail": "var-impact-changed"

// CHECK-CONSTRAINT-VAR-NESTED:      "needs_rebuild": true
// CHECK-CONSTRAINT-VAR-NESTED:      "kind": "decl-impact-changed"
// CHECK-CONSTRAINT-VAR-NESTED:      "decl_kind": "var"
// CHECK-CONSTRAINT-VAR-NESTED:      "display_name": "const int N"
// CHECK-CONSTRAINT-VAR-NESTED:      "source": "sema"
// CHECK-CONSTRAINT-VAR-NESTED:      "detail": "var-impact-changed"

// CHECK-CONSTRAINT-RET:      "needs_rebuild": true
// CHECK-CONSTRAINT-RET:      "kind": "decl-missing"
// CHECK-CONSTRAINT-RET:      "decl_kind": "function"
// CHECK-CONSTRAINT-RET:      "display_name": "f()"
// CHECK-CONSTRAINT-RET:      "source": "sema"
// CHECK-CONSTRAINT-RET:      "detail": "decl-impact-missing"

// CHECK-CONSTRAINT-ALIAS-REQ:      "needs_rebuild": true
// CHECK-CONSTRAINT-ALIAS-REQ:      "kind": "decl-impact-changed"
// CHECK-CONSTRAINT-ALIAS-REQ:      "decl_kind": "alias_template"
// CHECK-CONSTRAINT-ALIAS-REQ:      "display_name": "A"
// CHECK-CONSTRAINT-ALIAS-REQ:      "detail": "alias_template-impact-changed"

// CHECK-TRAILING-REQ:      "needs_rebuild": true
// CHECK-TRAILING-REQ:      "kind": "decl-impact-changed"
// CHECK-TRAILING-REQ:      "decl_kind": "function"
// CHECK-TRAILING-REQ:      "display_name": "f(T)"
// CHECK-TRAILING-REQ:      "source": "codegen"
// CHECK-TRAILING-REQ:      "detail": "function-impact-changed"

// CHECK-NESTED-CONCEPT:      "needs_rebuild": true
// CHECK-NESTED-CONCEPT:      "kind": "decl-impact-changed"
// CHECK-NESTED-CONCEPT:      "decl_kind": "function"
// CHECK-NESTED-CONCEPT:      "display_name": "f(T)"
// CHECK-NESTED-CONCEPT:      "detail": "function-impact-changed"

// CHECK-ALIAS:      "needs_rebuild": true
// CHECK-ALIAS:      "kind": "decl-impact-changed"
// CHECK-ALIAS:      "decl_kind": "alias_template"
// CHECK-ALIAS:      "display_name": "Ptr"
// CHECK-ALIAS:      "source": "ast"
// CHECK-ALIAS:      "detail": "alias_template-impact-changed"

// CHECK-NTTP-SNAPSHOT:      "decl_deps": [
// CHECK-NTTP-SNAPSHOT-DAG:    "kind": "var"
// CHECK-NTTP-SNAPSHOT-DAG:    "display_name": "const int S::N"
// CHECK-NTTP-SNAPSHOT-DAG:    "kind": "class_template"
// CHECK-NTTP-SNAPSHOT-DAG:    "display_name": "Tag"
// CHECK-NTTP-SNAPSHOT:      ],
// CHECK-NTTP-SNAPSHOT-NEXT: "macro_deps": []

// CHECK-CODEGEN-SNAPSHOT:      "decl_deps": [
// CHECK-CODEGEN-SNAPSHOT-DAG:    "kind": "function"
// CHECK-CODEGEN-SNAPSHOT-DAG:    "display_name": "Base::f()"
// CHECK-CODEGEN-SNAPSHOT-DAG:    "kind": "class_layout"
// CHECK-CODEGEN-SNAPSHOT-DAG:    "source": "codegen"
// CHECK-CODEGEN-SNAPSHOT-DAG:    "display_name": "Base"
// CHECK-CODEGEN-SNAPSHOT:      ],
// CHECK-CODEGEN-SNAPSHOT-NEXT: "macro_deps": []

// CHECK-RECORD-SNAPSHOT:      "decl_deps": [
// CHECK-RECORD-SNAPSHOT-DAG:  "kind": "class_layout"
// CHECK-RECORD-SNAPSHOT-DAG:  "module_unit": "RM"
// CHECK-RECORD-SNAPSHOT-DAG:  "source": "codegen"
// CHECK-RECORD-SNAPSHOT-DAG:  "display_name": "B"
// CHECK-RECORD-SNAPSHOT-DAG:  "kind": "class_layout"
// CHECK-RECORD-SNAPSHOT-DAG:  "module_unit": "RM"
// CHECK-RECORD-SNAPSHOT-DAG:  "source": "codegen"
// CHECK-RECORD-SNAPSHOT-DAG:  "display_name": "D"
// CHECK-RECORD-SNAPSHOT:      ],
// CHECK-RECORD-SNAPSHOT-NEXT: "macro_deps": []

// CHECK-RECORD:      "needs_rebuild": true
// CHECK-RECORD:      "kind": "decl-impact-changed"
// CHECK-RECORD:      "decl_kind": "class_layout"
// CHECK-RECORD:      "display_name": "B"
// CHECK-RECORD:      "source": "codegen"
// CHECK-RECORD:      "detail": "class_layout-impact-changed"

// CHECK-FIELD-SNAPSHOT:      "kind": "class_layout"
// CHECK-FIELD-SNAPSHOT:      "module_unit": "FM"
// CHECK-FIELD-SNAPSHOT:      "source": "codegen"
// CHECK-FIELD-SNAPSHOT:      "display_name": "S"
// CHECK-TYPELOC-SNAPSHOT:    "decl_deps": []

// CHECK-DRIVER-SNAPSHOT:      "name": "DM",
// CHECK-DRIVER-SNAPSHOT-NEXT: "no_exported_macros": true
// CHECK-DRIVER-SNAPSHOT-NEXT:   }
// CHECK-DRIVER-SNAPSHOT-NEXT: ],

// CHECK-DRIVER-ARGS:      "-query-module-rebuild-info"
// CHECK-DRIVER-ARGS:      "-fprebuilt-module-path={{.*}}cxx20-module-rebuild-query.cpp.tmp"
// CHECK-DRIVER-ARGS:      "-fmodule-rebuild-query-snapshot={{.*}}driver.snapshot.json"
// CHECK-DRIVER-ARGS:      "-fmodule-rebuild-query-reasons"

//--- enum-v1.cppm
export module EM;
export enum E { A = 1, B = 2 };

//--- enum-v2.cppm
export module EM;
export enum E { A = 3, B = 2 };

//--- enum-user.cpp
import EM;
int use_enum() { return A; }

//--- bad-version.snapshot.json
{
  "version": 99,
  "tu": "bad.cpp",
  "modules": [],
  "decl_deps": [],
  "macro_deps": []
}

//--- invalid.snapshot.json
not valid json

//--- bad-prebuilt.pcm
not a pcm

//--- decl-missing-v1.cppm
export module DMISS;
export enum Gone { Value = 1 };

//--- decl-missing-v2.cppm
export module DMISS;
export int replacement();

//--- decl-missing-user.cpp
import DMISS;
int use_decl_missing() { return Value; }

//--- macro-impact-v1.cppm
module;
#define MI_VAL 1
export module MI;

//--- macro-impact-v2.cppm
module;
#define MI_VAL 2
export module MI;

//--- macro-impact-user.cpp
import MI;
int use_macro_impact() { return MI_VAL; }

//--- macro-missing-v1.cppm
module;
#define MM_GONE 1
export module MM;

//--- macro-missing-v2.cppm
module;
#define MM_GONE 1
#undef MM_GONE
export module MM;

//--- macro-missing-user.cpp
import MM;
int use_macro_missing() { return MM_GONE; }

//--- macro-collide-a-v1.cppm
module;
#define COLLIDE 1
export module MCA;

//--- macro-collide-b-v1.cppm
module;
#define COLLIDE 10
export module MCB;

//--- macro-collide-b-v2.cppm
module;
#define COLLIDE 20
export module MCB;

//--- macro-collide-user.cpp
import MCA;
int use_macro_collide() { return COLLIDE; }

//--- partition-primary-v1.cppm
export module PM;
export import :Part;

//--- partition-part.cppm
export module PM:Part;
export inline int part_value() { return 1; }

//--- partition-user.cpp
import PM;
int use_partition() { return part_value(); }

//--- transitive-b.cppm
export module TRB;
export inline int transitive_b() { return 1; }

//--- transitive-a.cppm
export module TRA;
export import TRB;

//--- transitive-user.cpp
import TRA;
int use_transitive() { return transitive_b(); }

//--- unrelated-v1.cppm
export module U;
export enum Used { UA = 1 };
export enum Unused { UX = 1 };

//--- unrelated-v2.cppm
export module U;
export enum Used { UA = 1 };
export enum Unused { UX = 2 };

//--- unrelated-user.cpp
import U;
int use_unrelated() { return UA; }

//--- nttp-var-v1.cppm
export module NTTP;
export struct S { static constexpr int N = 1; };
export template <int> struct Tag {};

//--- nttp-var-v2.cppm
export module NTTP;
export struct S { static constexpr int N = 2; };
export template <int> struct Tag {};

//--- nttp-var-user.cpp
import NTTP;
Tag<S::N> use_nttp_var();

//--- default-arg-v1.cppm
export module DEF;
export int f(int x = 1) { return x; }

//--- default-arg-v2.cppm
export module DEF;
export int f(int x = 2) { return x; }

//--- default-arg-user.cpp
import DEF;
int use_default_arg() { return f(); }

//--- inline-v1.cppm
export module FINL;
export inline int inl() { return 1; }

//--- inline-v2.cppm
export module FINL;
export inline int inl() { return 2; }

//--- inline-user.cpp
import FINL;
int use_inline() { return inl(); }

//--- constexpr-fn-v1.cppm
export module FCEX;
export constexpr int cexprf() { return 1; }

//--- constexpr-fn-v2.cppm
export module FCEX;
export constexpr int cexprf() { return 2; }

//--- constexpr-fn-user.cpp
import FCEX;
constexpr int use_constexpr_fn() { return cexprf(); }

//--- consteval-v1.cppm
export module FCEV;
export consteval int cevalf() { return 1; }

//--- consteval-v2.cppm
export module FCEV;
export consteval int cevalf() { return 2; }

//--- consteval-user.cpp
import FCEV;
constexpr int use_consteval() { return cevalf(); }

//--- constexpr-var2-v1.cppm
export module VCEX;
export constexpr int N = 1;

//--- constexpr-var2-v2.cppm
export module VCEX;
export constexpr int N = 2;

//--- constexpr-var2-user.cpp
import VCEX;
constexpr int use_constexpr_var2() { return N; }

//--- var-type-v1.cppm
export module VTY;
export extern int G;

//--- var-type-v2.cppm
export module VTY;
export extern long G;

//--- var-type-user.cpp
import VTY;
long use_var_type() { return G; }

//--- uneval-fn-v1.cppm
export module UFN;
export int f();

//--- uneval-fn-v2.cppm
export module UFN;
export long f();

//--- uneval-fn-user.cpp
import UFN;
using UnevalFnType = decltype(f());
UnevalFnType *use_uneval_fn();

//--- uneval-var-v1.cppm
export module UVAR;
export extern int G;

//--- uneval-var-v2.cppm
export module UVAR;
export extern long G;

//--- uneval-var-user.cpp
import UVAR;
using UnevalVarType = decltype(G);
UnevalVarType *use_uneval_var();

//--- constraint-alias-v1.cppm
export module CALIAS;
template <class T>
concept C = (sizeof(T) == 4);
export template <C T>
using A = T *;

//--- constraint-alias-v2.cppm
export module CALIAS;
template <class T>
concept C = (sizeof(T) == 8);
export template <C T>
using A = T *;

//--- constraint-alias-user.cpp
import CALIAS;
A<int> use_alias_constraint();

//--- constraint-class-template-v1.cppm
export module CCT;
template <class T>
concept C = (sizeof(T) == 4);
export template <C T>
struct A {};

//--- constraint-class-template-v2.cppm
export module CCT;
template <class T>
concept C = (sizeof(T) == 8);
export template <C T>
struct A {};

//--- constraint-class-template-user.cpp
import CCT;
A<int> use_constraint_class_template();

//--- constraint-ttp-class-template-v1.cppm
export module CTTP;
template <class T>
concept C = (sizeof(T) >= 4);

export template <class T>
struct W {};

export template <template <C> class TT, class T>
struct A {};

//--- constraint-ttp-class-template-v2.cppm
export module CTTP;
template <class T>
concept C = (sizeof(T) != 1);

export template <class T>
struct W {};

export template <template <C> class TT, class T>
struct A {};

//--- constraint-ttp-class-template-user.cpp
import CTTP;
A<W, int> use_constraint_ttp_class_template();

//--- constraint-ttp-function-template-v1.cppm
export module CTTPFN;
template <class T>
concept C = (sizeof(T) >= 4);

export template <class T>
struct W {};

export template <template <C> class TT, class T>
int f(TT<T>) {
  return 1;
}

//--- constraint-ttp-function-template-v2.cppm
export module CTTPFN;
template <class T>
concept C = (sizeof(T) != 1);

export template <class T>
struct W {};

export template <template <C> class TT, class T>
int f(TT<T>) {
  return 1;
}

//--- constraint-ttp-function-template-user.cpp
import CTTPFN;
int use_constraint_ttp_function_template() { return f(W<int>{}); }

//--- constraint-ttp-alias-template-v1.cppm
export module CTTPALIAS;
template <class T>
concept C = (sizeof(T) >= 4);

export template <class T>
struct W {};

export template <template <C> class TT, class T>
using A = TT<T>;

//--- constraint-ttp-alias-template-v2.cppm
export module CTTPALIAS;
template <class T>
concept C = (sizeof(T) != 1);

export template <class T>
struct W {};

export template <template <C> class TT, class T>
using A = TT<T>;

//--- constraint-ttp-alias-template-user.cpp
import CTTPALIAS;
A<W, int> use_constraint_ttp_alias_template();

//--- constraint-cvar-v1.cppm
export module CCVAR;
template <class T>
concept C = (sizeof(T) == 4);
export constexpr C auto N = 1;

//--- constraint-cvar-v2.cppm
export module CCVAR;
template <class T>
concept C = (sizeof(T) == 8);
export constexpr C auto N = 1LL;

//--- constraint-cvar-user.cpp
import CCVAR;
constexpr auto use_cvar_constraint() { return N; }

//--- constraint-var-requires-v1.cppm
export module CVREQ;
template <class T>
concept C = (sizeof(T) == 4);
export template <class T>
  requires C<T>
constexpr int N = 1;

//--- constraint-var-requires-v2.cppm
export module CVREQ;
template <class T>
concept C = (sizeof(T) == 8);
export template <class T>
  requires C<T>
constexpr int N = 1;

//--- constraint-var-requires-user.cpp
import CVREQ;
constexpr int use_var_requires_constraint() { return N<int>; }

//--- constraint-var-nested-v1.cppm
export module CVNEST;
template <class T>
concept B = (sizeof(T) == 4);
template <class T>
concept A = B<T>;
export template <class T>
  requires A<T>
constexpr int N = 1;

//--- constraint-var-nested-v2.cppm
export module CVNEST;
template <class T>
concept B = (sizeof(T) == 8);
template <class T>
concept A = B<T>;
export template <class T>
  requires A<T>
constexpr int N = 1;

//--- constraint-var-nested-user.cpp
import CVNEST;
constexpr auto use_var_nested_constraint() { return N<int>; }

//--- constraint-ret-v1.cppm
export module CRET;
template <class T>
concept C = (sizeof(T) == 4);
export constexpr C auto f() { return 1; }

//--- constraint-ret-v2.cppm
export module CRET;
template <class T>
concept C = (sizeof(T) == 8);
export constexpr C auto f() { return 1LL; }

//--- constraint-ret-user.cpp
import CRET;
constexpr auto use_ret_constraint() { return f(); }

//--- constraint-alias-requires-v1.cppm
export module CALIASREQ;
template <class T>
concept C = (sizeof(T) == 4);
export template <class T>
  requires C<T>
using A = T *;

//--- constraint-alias-requires-v2.cppm
export module CALIASREQ;
template <class T>
concept C = (sizeof(T) == 8);
export template <class T>
  requires C<T>
using A = T *;

//--- constraint-alias-requires-user.cpp
import CALIASREQ;
A<int> use_alias_requires_constraint();

//--- trailing-requires-v1.cppm
export module TREQ;
template <class T>
concept C = (sizeof(T) == 4);
export template <class T>
int f(T) requires C<T> {
  return 1;
}

//--- trailing-requires-v2.cppm
export module TREQ;
template <class T>
concept C = (sizeof(T) == 8);
export template <class T>
int f(T) requires C<T> {
  return 1;
}

//--- trailing-requires-user.cpp
import TREQ;
int use_trailing_requires() { return f(0); }

//--- nested-concept-v1.cppm
export module NC;
template <class T>
concept B = (sizeof(T) == 4);
template <class T>
concept A = B<T>;
export template <class T>
int f(T) requires A<T> {
  return 1;
}

//--- nested-concept-v2.cppm
export module NC;
template <class T>
concept B = (sizeof(T) == 8);
template <class T>
concept A = B<T>;
export template <class T>
int f(T) requires A<T> {
  return 1;
}

//--- nested-concept-user.cpp
import NC;
int use_nested_concept() { return f(0); }

//--- alias-v1.cppm
export module ALIAS;
export template <class T> using Ptr = T *;

//--- alias-v2.cppm
export module ALIAS;
export template <class T> using Ptr = const T *;

//--- alias-user.cpp
import ALIAS;
Ptr<int> use_alias();

//--- cycle-sentinel.cppm
export module CYCLE;
export struct Node {};

//--- cycle.snapshot.json
{
  "version": 2,
  "serialized_asts": [],
  "tu": "cycle-sentinel-tu.cpp",
  "modules": [
    {
      "name": "CYCLE"
    }
  ],
  "decl_deps": [
    {
      "identity": "0x0",
      "impact": "0x0",
      "kind": "class_layout",
      "module_unit": "CYCLE",
      "source": "ast",
      "display_name": "Node"
    }
  ],
  "macro_deps": []
}

//--- codegen.cppm
export module CG;
export struct Base {
  virtual ~Base() = default;
  virtual int f() const { return 1; }
};

//--- codegen-user.cpp
import CG;
int use_codegen(Base *B) {
  (void)dynamic_cast<void *>(B);
  return B->f();
}

//--- record-v1.cppm
export module RM;
export struct B {
  virtual ~B() = default;
};
export struct D : B {};

//--- record-v2.cppm
export module RM;
export struct B {
  virtual ~B() = default;
  int pad = 0;
};
export struct D : B {};

//--- record-user.cpp
import RM;
D &use_record(B &b) { return dynamic_cast<D &>(b); }

//--- field.cppm
export module FM;
export struct S { int x; };

//--- field-user.cpp
import FM;
int use_field(S s) { return s.x; }

//--- typeloc.cppm
export module TM;
export struct T {};

//--- typeloc-user.cpp
import TM;
T make_t();

//--- driver.cppm
export module DM;
export int forty_two() { return 42; }

//--- driver-user.cpp
import DM;
import DM;
int use_driver_module() {
  return forty_two();
}

//--- query-dummy.cpp
int dummy();
