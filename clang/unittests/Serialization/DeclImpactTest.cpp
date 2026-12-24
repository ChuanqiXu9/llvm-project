//===- DeclImpactTest.cpp
//--------------------------------------------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "clang/Serialization/DeclImpact.h"
#include "clang/AST/ASTContext.h"
#include "clang/AST/DeclTemplate.h"
#include "clang/ASTMatchers/ASTMatchFinder.h"
#include "clang/Frontend/ASTUnit.h"
#include "clang/Tooling/Tooling.h"
#include "gtest/gtest.h"

using namespace clang;
using namespace clang::ast_matchers;

TEST(DeclImpact, ScopePreservesInlineNamespacesRegardlessOfPrintingPolicy) {
  auto AST = tooling::buildASTFromCodeWithArgs(R"cpp(
    namespace lib {
      inline namespace v1 { struct A {}; }
      inline namespace v2 { struct A {}; }
    }
  )cpp",
                                               {"-std=c++20"});
  ASSERT_TRUE(AST);
  auto &Context = AST->getASTContext();
  auto Records =
      match(cxxRecordDecl(isDefinition(), hasName("A")).bind("r"), Context);
  ASSERT_EQ(Records.size(), 2u);
  for (auto Mode : {PrintingPolicy::SuppressInlineNamespaceMode::All,
                    PrintingPolicy::SuppressInlineNamespaceMode::Redundant,
                    PrintingPolicy::SuppressInlineNamespaceMode::None}) {
    auto Policy = Context.getPrintingPolicy();
    Policy.SuppressInlineNamespace = llvm::to_underlying(Mode);
    Context.setPrintingPolicy(Policy);
    EXPECT_EQ(serialization::getFunctionLookupScope(
                  Records[0].getNodeAs<CXXRecordDecl>("r")),
              "lib::v1::A");
    EXPECT_EQ(serialization::getFunctionLookupScope(
                  Records[1].getNodeAs<CXXRecordDecl>("r")),
              "lib::v2::A");
  }
}

TEST(DeclImpact, ScopeIgnoresPreferredNamesInNestedTemplateArguments) {
  auto AST = tooling::buildASTFromCodeWithArgs(R"cpp(
    namespace lib { inline namespace v1 {
      template<class T> struct Text;
      using text = Text<char>;
      template<class T> struct __attribute__((preferred_name(text))) Text {};
      template<class T> struct Box { struct Inner {}; };
    }}
    lib::text complete;
    lib::Box<lib::text>::Inner a;
    lib::Box<lib::Box<lib::text>>::Inner b;
    lib::Box<lib::Text<int>>::Inner c;
  )cpp",
                                               {"-std=c++20"});
  ASSERT_TRUE(AST);
  auto &Context = AST->getASTContext();
  for (bool Preferred : {false, true}) {
    auto Policy = Context.getPrintingPolicy();
    Policy.UsePreferredNames = Preferred;
    Context.setPrintingPolicy(Policy);
    for (auto [Name, Expected] :
         {std::make_pair("a", "lib::v1::Box<lib::v1::Text<char>>::Inner"),
          std::make_pair(
              "b", "lib::v1::Box<lib::v1::Box<lib::v1::Text<char>>>::Inner"),
          std::make_pair("c", "lib::v1::Box<lib::v1::Text<int>>::Inner")}) {
      auto Vars = match(varDecl(hasName(Name)).bind("v"), Context);
      ASSERT_EQ(Vars.size(), 1u);
      const auto *RD =
          Vars[0].getNodeAs<VarDecl>("v")->getType()->getAsCXXRecordDecl();
      ASSERT_TRUE(RD);
      EXPECT_EQ(serialization::getFunctionLookupScope(RD), Expected);
    }
  }
}

TEST(DeclImpact, MemberTemplateOriginKeepsMemberSpecialization) {
  auto AST = tooling::buildASTFromCodeWithArgs(R"cpp(
    template<class T> struct Outer {
      template<class U> struct Inner {};
    };
    template<> template<class U> struct Outer<long>::Inner { int value; };
    Outer<int> ordinary;
    Outer<long>::Inner<int> specialized;
  )cpp",
                                               {"-std=c++20"});
  ASSERT_TRUE(AST);
  auto Templates = match(classTemplateDecl(hasName("Inner")).bind("t"),
                         AST->getASTContext());
  unsigned Instantiated = 0, Specialized = 0;
  for (const auto &Match : Templates) {
    const auto *T = Match.getNodeAs<ClassTemplateDecl>("t");
    const auto *From = T->getInstantiatedFromMemberTemplate();
    if (!From)
      continue;
    auto *Pattern = serialization::getClassImpactInstantiationPattern(
        T->getTemplatedDecl());
    if (T->isMemberSpecialization()) {
      ++Specialized;
      EXPECT_EQ(Pattern, nullptr);
    } else {
      ++Instantiated;
      EXPECT_EQ(Pattern, From->getTemplatedDecl());
    }
  }
  EXPECT_GT(Instantiated, 0u);
  EXPECT_GT(Specialized, 0u);
}
