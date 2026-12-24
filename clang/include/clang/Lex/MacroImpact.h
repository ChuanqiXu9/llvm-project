//===- MacroImpact.h - Semantic macro impact hashing ------------*- C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#ifndef LLVM_CLANG_LEX_MACROIMPACT_H
#define LLVM_CLANG_LEX_MACROIMPACT_H

#include "llvm/ADT/StringRef.h"
#include <cstdint>
#include <string>

namespace clang {

class IdentifierInfo;
class MacroInfo;
class Preprocessor;

enum class MacroDependencyKind : uint8_t { Expansion, Definition, Numeric };

// A reserved table key for a simple integer replacement. Other numeric
// observations fall back to the ordinary impact when this entry is absent.
// Definition-only reads can use the ordinary table's zero/nonzero state.
inline std::string getMacroImpactKey(llvm::StringRef Name,
                                     MacroDependencyKind Kind) {
  return Kind == MacroDependencyKind::Numeric ? "#numeric:" + Name.str()
                                              : Name.str();
}

bool isSimpleIntegerMacro(const MacroInfo *MI, const Preprocessor &PP);

/// Hash the semantic macro state shared by TU snapshots and BMI impact tables.
/// Parameter names are normalized to their positions; source locations are
/// ignored. Internal token whitespace is observable by stringification.
/// An absent or undefined macro has zero impact.
uint64_t computeMacroImpactHash(
    const IdentifierInfo *II, const MacroInfo *MI, const Preprocessor &PP,
    MacroDependencyKind Kind = MacroDependencyKind::Expansion);

} // namespace clang

#endif // LLVM_CLANG_LEX_MACROIMPACT_H
