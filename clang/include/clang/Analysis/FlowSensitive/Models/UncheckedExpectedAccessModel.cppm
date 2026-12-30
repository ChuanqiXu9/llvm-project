export module clang:Analysis.FlowSensitive.Models.UncheckedExpectedAccessModel;

export import std.compat;
export import llvm.core;
export import :AST.ASTContext;
export import :ASTMatchers.ASTMatchers;
export import :Analysis.CFG;
export import :Analysis.FlowSensitive.CFGMatchSwitch;
export import :Analysis.FlowSensitive.DataflowAnalysis;
export import :Analysis.FlowSensitive.DataflowEnvironment;
export import :Analysis.FlowSensitive.NoopLattice;
export import :Basic.SourceLocation;

//===-- UncheckedExpectedAccessModel.h --------------------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
//  This file defines a dataflow analysis that detects unsafe accesses to the
//  values of `std::expected` and `tl::expected` objects.
//
//===----------------------------------------------------------------------===//



export namespace clang {
namespace dataflow {

/// Dataflow analysis that models whether expected objects hold values.
///
/// Supported types are `std::expected` and `tl::expected`
/// (https://github.com/TartanLlama/expected).
class UncheckedExpectedAccessModel
    : public DataflowAnalysis<UncheckedExpectedAccessModel, NoopLattice> {
public:
  UncheckedExpectedAccessModel(ASTContext &Ctx, Environment &Env);

  /// Returns a matcher for calls to member functions of a supported expected
  /// type.
  static ast_matchers::StatementMatcher callToExpectedClass();

  static NoopLattice initialElement() { return {}; }

  void transfer(const CFGElement &Elt, NoopLattice &L, Environment &Env);

private:
  CFGMatchSwitch<TransferState<NoopLattice>> TransferMatchSwitch;
};

/// The part of an expected object that is accessed.
///
/// The values are used as `%select` indices in diagnostics, so they must not
/// be reordered.
enum class UncheckedExpectedAccessKind : int {
  /// `value()`, `operator*` or `operator->`, which require a value.
  Value = 0,
  /// `error()`, which requires an error.
  Error = 1,
};

/// Diagnostic information for an unchecked expected access.
struct UncheckedExpectedAccessDiagnostic {
  SourceLocation Loc;
  UncheckedExpectedAccessKind Kind;
  /// The accessed type, e.g. "std::expected".
  llvm::StringRef TypeName;
};

struct UncheckedExpectedAccessModelOptions {
  /// In generating diagnostics, ignore calls to `expected::value()`.
  bool IgnoreValueCalls = false;
};

/// Reports accesses to the value (or error) of expected objects that are not
/// provably preceded by a check that the object holds a value (or error).
class UncheckedExpectedAccessDiagnoser {
public:
  UncheckedExpectedAccessDiagnoser(
      UncheckedExpectedAccessModelOptions Options = {});

  llvm::SmallVector<UncheckedExpectedAccessDiagnostic>
  operator()(const CFGElement &Elt, ASTContext &Ctx,
             const TransferStateForDiagnostics<NoopLattice> &State) {
    return DiagnoseMatchSwitch(Elt, Ctx, State.Env);
  }

private:
  CFGMatchSwitch<const Environment,
                 llvm::SmallVector<UncheckedExpectedAccessDiagnostic>>
      DiagnoseMatchSwitch;
};

} // namespace dataflow
} // namespace clang

