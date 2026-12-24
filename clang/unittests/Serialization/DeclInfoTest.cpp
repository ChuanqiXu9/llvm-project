//===- unittests/Serialization/DeclInfoTest.cpp ---------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "clang/AST/ODRHash.h"
#include "clang/ASTMatchers/ASTMatchFinder.h"
#include "clang/Frontend/ASTUnit.h"
#include "clang/Serialization/ASTBitCodes.h"
#include "clang/Basic/CodeGenOptions.h"
#include "clang/Serialization/ASTWriter.h"
#include "clang/Serialization/ModuleCache.h"
#include "clang/Tooling/Tooling.h"

#include "gtest/gtest.h"

using namespace clang::serialization;

namespace {

TEST(DeclInfoTest, EqualityUsesHashOnly) {
  DeclInfo A(/*Hash=*/10);
  DeclInfo SameAsA(/*Hash=*/10);
  DeclInfo Different(/*Hash=*/11);

  EXPECT_EQ(A, SameAsA);
  EXPECT_NE(A, Different);
}

TEST(DeclInfoTest, ODRHashRetains64BitEntropy) {
  clang::ODRHash TruncatedHasher;
  clang::ODRHash FullHasher;
  clang::ODRHash RepeatedFullHasher;

  for (bool Value : {true, false, true, true, false, false, true}) {
    TruncatedHasher.AddBoolean(Value);
    FullHasher.AddBoolean(Value);
    RepeatedFullHasher.AddBoolean(Value);
  }

  const uint64_t FullHash = FullHasher.CalculateHash64();
  EXPECT_EQ(TruncatedHasher.CalculateHash(), static_cast<unsigned>(FullHash));
  EXPECT_EQ(FullHash, RepeatedFullHasher.CalculateHash64());
  EXPECT_NE(FullHash >> 32, 0u);
}

// Equivalent header functions must not depend on which GMF supplied the copy.
// Parameters, locals and internal-linkage functions still identify that copy.
TEST(DeclInfoTest, GlobalModuleFunctionIdentity) {
  using namespace clang;
  using namespace clang::ast_matchers;
  const char *Header = R"cpp(
    inline int external(int parameter) { int local = parameter; return local; }
    static int internal(int parameter) { return parameter; }
    template<class T> T identity(T value) { return value; }
    inline int instantiate() { return identity(1); }
  )cpp";
  auto Build = [&](StringRef Name) {
    return tooling::buildASTFromCodeWithArgs(
        ("module;\n#include \"common.h\"\nexport module " + Name +
         ";\nexport int named(int value) { return value; }\n")
            .str(),
        {"-std=c++20", "-I."}, "input.cppm", "clang-tool",
        std::make_shared<PCHContainerOperations>(),
        tooling::getClangStripDependencyFileAdjuster(), {{"common.h", Header}});
  };
  auto A = Build("A"), B = Build("B");
  ASSERT_TRUE(A);
  ASSERT_TRUE(B);
  auto Hash = [&](ASTUnit &AST, const auto &Matcher) {
    auto Nodes = match(Matcher.bind("decl"), AST.getASTContext());
    EXPECT_EQ(Nodes.size(), 1u);
    llvm::SmallVector<char, 0> Buffer;
    llvm::BitstreamWriter Stream(Buffer);
    auto Cache = createCrossProcessModuleCache();
    CodeGenOptions CGOpts;
    ASTWriter Writer(Stream, Buffer, *Cache, CGOpts, {});
    return Writer.getDeclHashForDeclInfo(
        Nodes[0].template getNodeAs<Decl>("decl"));
  };
  for (StringRef Name : {"external", "instantiate"}) {
    auto Matcher = functionDecl(hasName(Name));
    EXPECT_EQ(Hash(*A, Matcher), Hash(*B, Matcher));
  }
  auto Specialization =
      functionDecl(hasName("identity"), isTemplateInstantiation());
  EXPECT_EQ(Hash(*A, Specialization), Hash(*B, Specialization));
  for (StringRef Name : {"internal", "named"}) {
    auto Matcher = functionDecl(hasName(Name));
    EXPECT_NE(Hash(*A, Matcher), Hash(*B, Matcher));
  }
  auto Parameter = parmVarDecl(
      hasName("parameter"), hasDeclContext(functionDecl(hasName("external"))));
  EXPECT_NE(Hash(*A, Parameter), Hash(*B, Parameter));
  auto Local = varDecl(hasName("local"));
  EXPECT_NE(Hash(*A, Local), Hash(*B, Local));
}

TEST(DeclInfoTest, ConstrainedClassPartialSpecializationIdentity) {
  using namespace clang;
  const char *Prefix = R"cpp(
    template<class T> concept Small = sizeof(T) == 1;
    template<class T> concept Large = sizeof(T) > 1;
    template<class T> struct Traits;
  )cpp";
  auto Hashes = [&](StringRef Partials) {
    auto AST = tooling::buildASTFromCodeWithArgs(
        (Twine(Prefix) + Partials).str(), {"-std=c++20"});
    EXPECT_TRUE(AST);
    EXPECT_FALSE(AST->getDiagnostics().hasErrorOccurred());
    llvm::SmallVector<char, 0> Buffer;
    llvm::BitstreamWriter Stream(Buffer);
    auto Cache = createCrossProcessModuleCache();
    CodeGenOptions CGOpts;
    ASTWriter Writer(Stream, Buffer, *Cache, CGOpts, {});
    SmallVector<SmallVector<uint64_t, 4>, 2> Result;
    for (const Decl *D :
         AST->getASTContext().getTranslationUnitDecl()->decls()) {
      const auto *Partial = dyn_cast<ClassTemplatePartialSpecializationDecl>(D);
      if (!Partial)
        continue;
      SmallVector<uint64_t, 4> Row{Writer.getDeclHashForDeclInfo(Partial)};
      for (const Decl *Member : Partial->decls())
        if (isa<FieldDecl, TypeAliasDecl>(Member))
          Row.push_back(Writer.getDeclHashForDeclInfo(Member));
      Result.push_back(std::move(Row));
    }
    return Result;
  };
  for (bool Abbreviated : {false, true}) {
    std::string Small = Abbreviated ? "template<Small T>"
                                    : "template<class T> requires Small<T>";
    std::string Large = Abbreviated ? "template<Large T>"
                                    : "template<class T> requires Large<T>";
    const char *Body = " struct Traits<T> { int member; using type = int; };\n";
    auto Original = Hashes(Small + Body + Large + Body);
    auto Reversed =
        Hashes(Large + Body + "\n// unrelated comment\n" + Small + Body);
    ASSERT_EQ(Original.size(), 2u);
    ASSERT_EQ(Reversed.size(), 2u);
    ASSERT_EQ(Original[0].size(), 3u);
    ASSERT_EQ(Original[1].size(), 3u);
    for (unsigned I = 0; I != 3; ++I) {
      EXPECT_NE(Original[0][I], Original[1][I]);
      EXPECT_EQ(Original[0][I], Reversed[1][I]);
      EXPECT_EQ(Original[1][I], Reversed[0][I]);
    }
    // A definition change affects impact, not the identity of the partial or
    // its existing members.
    auto Extended = Hashes(Small +
                           " struct Traits<T> { int member; "
                           "using type = int; int extra; };\n" +
                           Large + Body);
    ASSERT_EQ(Extended.size(), 2u);
    ASSERT_GE(Extended[0].size(), 3u);
    for (unsigned I = 0; I != 3; ++I)
      EXPECT_EQ(Original[0][I], Extended[0][I]);
  }
}

TEST(DeclInfoTest, ConstraintConceptSemanticContext) {
  using namespace clang;
  const char *Prefix = R"cpp(
    namespace N { template<class T> concept C = sizeof(T) == 1; }
    namespace O { template<class T> concept C = sizeof(T) > 1; }
    namespace Alias = N;
    template<class> concept WrapperType = true;
    template<bool> concept WrapperBool = true;
    template<class T> struct Traits;
  )cpp";
  auto Hashes = [&](StringRef Code) {
    auto AST = tooling::buildASTFromCodeWithArgs(Code.str(), {"-std=c++20"});
    EXPECT_TRUE(AST);
    EXPECT_FALSE(AST->getDiagnostics().hasErrorOccurred());
    llvm::SmallVector<char, 0> Buffer;
    llvm::BitstreamWriter Stream(Buffer);
    auto Cache = createCrossProcessModuleCache();
    CodeGenOptions CGOpts;
    ASTWriter Writer(Stream, Buffer, *Cache, CGOpts, {});
    SmallVector<SmallVector<uint64_t, 4>, 2> Result;
    for (const Decl *D :
         AST->getASTContext().getTranslationUnitDecl()->decls()) {
      const auto *Partial = dyn_cast<ClassTemplatePartialSpecializationDecl>(D);
      if (!Partial)
        continue;
      SmallVector<uint64_t, 4> Row{Writer.getDeclHashForDeclInfo(Partial)};
      for (const Decl *Member : Partial->decls())
        if (isa<FieldDecl, TypeAliasDecl>(Member))
          Row.push_back(Writer.getDeclHashForDeclInfo(Member));
      Result.push_back(std::move(Row));
    }
    return Result;
  };
  for (unsigned Form = 0; Form < 7; ++Form) {
    auto Partial = [&](StringRef Concept, StringRef Param) {
      std::string Head;
      if (Form == 0)
        Head = ("template<" + Concept + " " + Param + "> ").str();
      else {
        std::string Constraint = (Concept + "<" + Param + ">").str();
        if (Form == 4)
          Constraint = "(sizeof(" + Param.str() + ") > 0) && " + Constraint;
        if (Form == 5)
          Constraint = "WrapperType<decltype(" + Constraint + ")>";
        if (Form == 6)
          Constraint = "WrapperBool<" + Constraint + ">";
        if (Form == 2)
          Constraint = "requires { requires " + Constraint + "; }";
        else if (Form == 3)
          Constraint = ("requires(" + Param + " value) { { value } -> " +
                        Concept + "; }")
                           .str();
        Head = ("template<class " + Param + "> requires " + Constraint + " ")
                   .str();
      }
      return Head + ("struct Traits<" + Param +
                     "> { int member; using type = int; };\n")
                        .str();
    };
    std::string N = Partial("N::C", "T"), O = Partial("O::C", "T");
    auto Original = Hashes(Twine(Prefix).concat(N).concat(O).str());
    auto Reversed = Hashes(Twine(Prefix).concat(O).concat(N).str());
    auto Renamed = Hashes(Twine(Prefix)
                              .concat(Partial("N::C", "U"))
                              .concat(Partial("O::C", "U"))
                              .str());
    auto Aliased =
        Hashes(Twine(Prefix).concat(Partial("Alias::C", "T")).concat(O).str());
    // Referencing a concept must not import its definition into the identity.
    std::string ChangedPrefix = Prefix;
    auto Pos = ChangedPrefix.find("sizeof(T) == 1");
    ChangedPrefix.replace(Pos, strlen("sizeof(T) == 1"), "sizeof(T) <= 1");
    auto DefinitionChanged = Hashes(ChangedPrefix + N + O);
    ASSERT_EQ(Original.size(), 2u);
    ASSERT_EQ(Reversed.size(), 2u);
    ASSERT_EQ(Original[0].size(), 3u);
    ASSERT_EQ(Original[1].size(), 3u);
    for (unsigned I = 0; I != 3; ++I) {
      EXPECT_NE(Original[0][I], Original[1][I]);
      EXPECT_EQ(Original[0][I], Reversed[1][I]);
      EXPECT_EQ(Original[1][I], Reversed[0][I]);
    }
    EXPECT_EQ(Original, Renamed);
    EXPECT_EQ(Original, Aliased);
    EXPECT_EQ(Original, DefinitionChanged);
  }
}

TEST(DeclInfoTest, ODRHashBooleanBatchesMatchScalar) {
  using namespace clang;
  // Cover every packing alignment, the inline-storage boundary, every bit
  // position, and successive batches mixed with ordinary Boolean appends.
  for (unsigned Prefix = 0; Prefix <= 129; ++Prefix) {
    SCOPED_TRACE(Prefix);
    ODRHash Scalar, Batched;
    for (unsigned I = 0; I < Prefix; ++I) {
      Scalar.AddBoolean(I % 3 == 0);
      Batched.AddBoolean(I % 3 == 0);
    }
    for (unsigned Case = 0; Case < 68; ++Case) {
      uint64_t Value = Case < 64    ? uint64_t(1) << Case
                       : Case == 64 ? 0
                       : Case == 65 ? ~uint64_t(0)
                       : Case == 66 ? UINT64_C(0xaaaaaaaaaaaaaaaa)
                                    : UINT64_C(0x0123456789abcdef);
      for (unsigned I = 0; I < 64; ++I)
        Scalar.AddBoolean((Value >> I) & 1);
      Batched.AddBooleanBits(Value);
      EXPECT_TRUE(Scalar.hasSameState(Batched));
      Scalar.AddBoolean(Case % 2);
      Batched.AddBoolean(Case % 2);
    }
    ODRHash Scalar32 = Scalar, Batched32 = Batched;
    EXPECT_EQ(Scalar32.CalculateHash(), Batched32.CalculateHash());
    EXPECT_EQ(Scalar.CalculateHash64(), Batched.CalculateHash64());
    EXPECT_TRUE(Scalar.hasSameState(Batched));
    Scalar.clear();
    Batched.clear();
    Scalar.AddBoolean(true);
    Batched.AddBoolean(true);
    EXPECT_TRUE(Scalar.hasSameState(Batched));
  }
}

TEST(DeclInfoTest, ConstraintParameterPositions) {
  using namespace clang;
  auto Hashes = [](StringRef First, StringRef Second, bool Swap, bool Lambda) {
    std::string A = First.str(), B = Second.str();
    std::string Constraint =
        "sizeof(" + (Swap ? B : A) + ") > sizeof(" + (Swap ? A : B) + ")";
    if (Lambda)
      Constraint += " && [] { return true; }()";
    auto AST = tooling::buildASTFromCodeWithArgs(
        "template<class, class> struct S; template<class " + A + ", class " +
            B + "> requires (" + Constraint + ") struct S<" + A + ", " + B +
            "> { int member; };",
        {"-std=c++20"});
    EXPECT_TRUE(AST);
    EXPECT_FALSE(AST->getDiagnostics().hasErrorOccurred());
    llvm::SmallVector<char, 0> Buffer;
    llvm::BitstreamWriter Stream(Buffer);
    auto Cache = createCrossProcessModuleCache();
    CodeGenOptions CGOpts;
    ASTWriter Writer(Stream, Buffer, *Cache, CGOpts, {});
    SmallVector<uint64_t, 2> Result;
    for (const Decl *D : AST->getASTContext().getTranslationUnitDecl()->decls())
      if (const auto *Partial =
              dyn_cast<ClassTemplatePartialSpecializationDecl>(D)) {
        Result.push_back(Writer.getDeclHashForDeclInfo(Partial));
        for (const FieldDecl *Field : Partial->fields())
          Result.push_back(Writer.getDeclHashForDeclInfo(Field));
      }
    return Result;
  };
  for (bool Lambda : {false, true}) {
    auto Original = Hashes("T", "U", false, Lambda);
    auto Renamed = Hashes("X", "Y", false, Lambda);
    auto Swapped = Hashes("T", "U", true, Lambda);
    ASSERT_EQ(Original.size(), 2u);
    ASSERT_EQ(Swapped.size(), 2u);
    EXPECT_EQ(Original, Renamed);
    for (unsigned I = 0; I < Original.size(); ++I)
      EXPECT_NE(Original[I], Swapped[I]);
  }
}

TEST(DeclInfoTest, ConstraintProfileCachePreservesHasherState) {
  using namespace clang;
  using namespace clang::ast_matchers;
  auto AST = tooling::buildASTFromCodeWithArgs(R"cpp(
    template<class T> concept C = sizeof(T) > 0;
    template<class T> void f(T) requires (C<T> && sizeof(T) < __LINE__ + 100);
  )cpp",
                                               {"-std=c++20"});
  ASSERT_TRUE(AST);
  ASSERT_FALSE(AST->getDiagnostics().hasErrorOccurred());
  auto Nodes =
      match(functionDecl(hasName("f")).bind("f"), AST->getASTContext());
  ASSERT_EQ(Nodes.size(), 1u);
  const Expr *E = Nodes[0]
                      .getNodeAs<FunctionDecl>("f")
                      ->getTrailingRequiresClause()
                      .ConstraintExpr;
  ASSERT_TRUE(E);
  llvm::SmallVector<char, 0> Buffer;
  llvm::BitstreamWriter Stream(Buffer);
  auto Cache = createCrossProcessModuleCache();
  CodeGenOptions CGOpts;
  ASTWriter Writer(Stream, Buffer, *Cache, CGOpts, {});
  // Repeat states, change name interning/booleans/modes, and exceed the bounded
  // replay cache. Both hits and fallback must reproduce the original profile.
  for (unsigned Round = 0; Round < 3; ++Round)
    for (unsigned Seed = 0; Seed < 8; ++Seed) {
      ODRHash Expected(AST->getASTContext(),
                       Seed & 4 ? ODRHash::ProfileMode::NormalizeBuiltinLine
                                : ODRHash::ProfileMode::Full,
                       Seed & 1);
      Expected.AddDeclarationName(
          &AST->getASTContext().Idents.get("seed" + std::to_string(Seed)));
      Expected.AddBoolean(Seed & 2);
      Expected.AddQualType(AST->getASTContext().IntTy);
      ODRHash Actual = Expected;
      llvm::FoldingSetNodeID ExpectedID, ActualID;
      ExpectedID.AddInteger(Round);
      ActualID.AddInteger(Round);
      for (unsigned Repeat = 0; Repeat < 2; ++Repeat) {
        E->ProcessODRHash(ExpectedID, Expected);
        (void)Writer.profileDeclInfoConstraint(E, ActualID, Actual);
        EXPECT_EQ(ExpectedID, ActualID);
        EXPECT_TRUE(Expected.hasSameState(Actual));
      }
      EXPECT_EQ(Expected.CalculateHash64(), Actual.CalculateHash64());
    }
  ASTWriter ModeWriter(Stream, Buffer, *Cache, CGOpts, {});
  for (unsigned I = 0; I < 68; ++I) {
    auto Mode = I == 66 ? ODRHash::ProfileMode::NormalizeBuiltinLine
                        : ODRHash::ProfileMode::Full;
    ODRHash Expected(AST->getASTContext(), Mode), Actual = Expected;
    llvm::FoldingSetNodeID ExpectedID, ActualID;
    E->ProcessODRHash(ExpectedID, Expected);
    (void)ModeWriter.profileDeclInfoConstraint(E, ActualID, Actual);
    EXPECT_EQ(ExpectedID, ActualID);
    EXPECT_TRUE(Expected.hasSameState(Actual));
  }
  auto OtherAST = tooling::buildASTFromCodeWithArgs("", {"-std=c++20"});
  ASSERT_TRUE(OtherAST);
  ODRHash A(AST->getASTContext(), ODRHash::ProfileMode::Full);
  ODRHash B(OtherAST->getASTContext(), ODRHash::ProfileMode::Full);
  EXPECT_FALSE(A.hasSameState(B));

  // Structural normalization can obtain context lazily from a nested function
  // without changing the caller's hasher state or its resulting function hash.
  ODRHash ExplicitContext(AST->getASTContext(), ODRHash::ProfileMode::Full,
                          true);
  ODRHash LazyContext;
  LazyContext.setNormalizeTemplateParameters(true);
  const auto *Function = Nodes[0].getNodeAs<FunctionDecl>("f");
  EXPECT_EQ(ExplicitContext.getFunctionHash(Function),
            LazyContext.getFunctionHash(Function));
  EXPECT_FALSE(ExplicitContext.hasSameState(LazyContext));
}

TEST(DeclInfoTest, TrailingConstraintConceptContext) {
  using namespace clang;
  using namespace clang::ast_matchers;
  auto AST = tooling::buildASTFromCodeWithArgs(R"cpp(
    namespace N { template<class T> concept C = sizeof(T) == 1; }
    namespace O { template<class T> concept C = sizeof(T) > 1; }
    template<class T> void f(T) requires N::C<T>;
    template<class T> void f(T) requires O::C<T>;
  )cpp",
                                               {"-std=c++20"});
  ASSERT_TRUE(AST);
  ASSERT_FALSE(AST->getDiagnostics().hasErrorOccurred());
  auto Nodes =
      match(functionDecl(hasName("f")).bind("f"), AST->getASTContext());
  ASSERT_EQ(Nodes.size(), 2u);
  llvm::SmallVector<char, 0> Buffer;
  llvm::BitstreamWriter Stream(Buffer);
  auto Cache = createCrossProcessModuleCache();
  CodeGenOptions CGOpts;
  ASTWriter Writer(Stream, Buffer, *Cache, CGOpts, {});
  EXPECT_NE(
      Writer.getDeclHashForDeclInfo(Nodes[0].getNodeAs<FunctionDecl>("f")),
      Writer.getDeclHashForDeclInfo(Nodes[1].getNodeAs<FunctionDecl>("f")));
}

} // namespace
