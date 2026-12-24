//===-- ODRHash.h - Hashing to diagnose ODR failures ------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
///
/// \file
/// This file contains the declaration of the ODRHash class, which calculates
/// a hash based on AST nodes, which is stable across different runs.
///
//===----------------------------------------------------------------------===//

#ifndef LLVM_CLANG_AST_ODRHASH_H
#define LLVM_CLANG_AST_ODRHASH_H

#include "clang/AST/DeclarationName.h"
#include "clang/AST/Type.h"
#include "clang/AST/TemplateBase.h"
#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/FoldingSet.h"
#include "llvm/ADT/PointerUnion.h"
#include "llvm/ADT/SmallVector.h"

#include <cstdint>

namespace clang {

class APValue;
class ASTContext;
class Decl;
class IdentifierInfo;
class NestedNameSpecifier;
class SourceLocation;
class Stmt;
class TemplateParameterList;

// ODRHash is used to calculate a hash based on AST node contents that
// does not rely on pointer addresses.  This allows the hash to not vary
// between runs and is usable to detect ODR problems in modules.  To use,
// construct an ODRHash object, then call Add* methods over the nodes that
// need to be hashed.  Then call CalculateHash to get the hash value.
// Typically, only one Add* call is needed.  clear can be called to reuse the
// object.
class ODRHash {
public:
  enum class ProfileMode {
    Full,
    NormalizeBuiltinLine,
  };

private:
  // Use DenseMaps to convert from DeclarationName and Type pointers
  // to an index value.
  llvm::DenseMap<DeclarationName, unsigned> DeclNameMap;

  // Save space by processing bools at the end.
  llvm::SmallVector<bool, 128> Bools;

  llvm::FoldingSetNodeID ID;

  const ASTContext *Context = nullptr;
  ProfileMode Mode = ProfileMode::Full;
  bool NormalizeTemplateParameters = false;

public:
  ODRHash() = default;
  ODRHash(const ASTContext &Context, ProfileMode Mode,
          bool NormalizeTemplateParameters = false)
      : Context(&Context), Mode(Mode),
        NormalizeTemplateParameters(NormalizeTemplateParameters) {}

  // Canonical dependent types may retain expressions from an equivalent
  // template with differently named parameters. Impact profiling identifies
  // those parameters by position without changing ordinary ODR diagnostics.
  bool isNormalizingTemplateParameters() const {
    return NormalizeTemplateParameters;
  }
  void setNormalizeTemplateParameters(bool Value) {
    NormalizeTemplateParameters = Value;
  }

  bool shouldNormalizeBuiltinLine(SourceLocation Loc) const;
  bool isNormalizingBuiltinLine() const {
    return Mode == ProfileMode::NormalizeBuiltinLine;
  }
  uint64_t getFunctionHash(const FunctionDecl *Function) const;

  // Use this for ODR checking classes between modules.  This method compares
  // more information than the AddDecl class.
  void AddCXXRecordDecl(const CXXRecordDecl *Record);

  // Use this for ODR checking records in C/Objective-C between modules. This
  // method compares more information than the AddDecl class.
  void AddRecordDecl(const RecordDecl *Record);

  // Use this for ODR checking ObjC interfaces. This
  // method compares more information than the AddDecl class.
  void AddObjCInterfaceDecl(const ObjCInterfaceDecl *Record);

  // Use this for ODR checking functions between modules.  This method compares
  // more information than the AddDecl class.  SkipBody will process the
  // hash as if the function has no body.
  void AddFunctionDecl(const FunctionDecl *Function, bool SkipBody = false);

  // Use this for ODR checking enums between modules.  This method compares
  // more information than the AddDecl class.
  void AddEnumDecl(const EnumDecl *Enum);

  // Use this for ODR checking ObjC protocols. This
  // method compares more information than the AddDecl class.
  void AddObjCProtocolDecl(const ObjCProtocolDecl *P);

  // Process SubDecls of the main Decl.  This method calls the DeclVisitor
  // while AddDecl does not.
  void AddSubDecl(const Decl *D);

  // Reset the object for reuse.
  void clear();

  // Add booleans to ID and use it to calculate the hash.
  unsigned CalculateHash();
  uint64_t CalculateHash64();

  /// Whether appending the same profile will produce identical state. Unlike
  /// CalculateHash64, this includes name interning and pending booleans and
  /// does not finalize or mutate either hasher.
  bool hasSameState(const ODRHash &Other) const {
    return Context == Other.Context && Mode == Other.Mode &&
           NormalizeTemplateParameters == Other.NormalizeTemplateParameters &&
           ID == Other.ID && Bools == Other.Bools &&
           DeclNameMap == Other.DeclNameMap;
  }

  // Add AST nodes that need to be processed.
  void AddDecl(const Decl *D);
  void AddType(const Type *T);
  void AddQualType(QualType T);
  void AddStmt(const Stmt *S);
  void AddIdentifierInfo(const IdentifierInfo *II);
  void AddNestedNameSpecifier(NestedNameSpecifier NNS);
  void AddDependentTemplateName(const DependentTemplateStorage &Name);
  void AddTemplateName(TemplateName Name);
  void AddDeclarationNameInfo(DeclarationNameInfo NameInfo,
                              bool TreatAsDecl = false);
  void AddDeclarationName(DeclarationName Name, bool TreatAsDecl = false) {
    AddDeclarationNameInfo(DeclarationNameInfo(Name, SourceLocation()),
                           TreatAsDecl);
  }

  void AddTemplateArgument(TemplateArgument TA);
  void AddTemplateParameterList(const TemplateParameterList *TPL);

  // Save booleans until the end to lower the size of data to process.
  void AddBoolean(bool value);

  /// Append a 64-bit integer directly to the underlying FoldingSetNodeID.
  void AddInteger(uint64_t Value) { ID.AddInteger(Value); }

  /// Append 64 booleans, least significant bit first, exactly as repeated
  /// AddBoolean calls would. Reserve storage once for the whole group.
  void AddBooleanBits(uint64_t Value);

  void AddStructuralValue(const APValue &);

  static bool isSubDeclToBeProcessed(const Decl *D, const DeclContext *Parent);

private:
  void AppendBoolsToID();
  void AddDeclarationNameImpl(DeclarationName Name);
  void AddDeclarationNameInfoImpl(DeclarationNameInfo NameInfo);
};

}  // end namespace clang

#endif
