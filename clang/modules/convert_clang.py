#!/usr/bin/env python3
"""
Convert Clang libraries to native C++23 named module partitions (`export module clang;`)
following Chuanqi Xu's C++20 Modules Native Best Practices:
  - Single named module `clang` (`export module clang;`)
  - Public headers (`clang/include/clang/.../*.h`) -> Module Interface Partition Units (`.cppm`, `export module clang:...;`)
  - Internal headers (`clang/lib/.../*.h`) -> Importable Module Implementation Partition Units (`.cppm`, `module clang:impl....;`)
  - Sources (`clang/lib/.../*.cpp`) -> Module Implementation Partition Units (`.cpp`, `module clang:impl.....tu;`)
  - Macro-only / `.def` / `.inc` / config headers remain `#include`
  - Third-party LLVM headers become `import llvm.core;` / `import llvm.mc;` / `import llvm.ir;`
  - Standard library headers become `import std.compat;` (which `export import std;`)
"""

import argparse
import os
import re
import sys
from collections import defaultdict

WORKTREE = "/home/chuanqi.xcq/llvm-clang-modules"
CLANG_INC = f"{WORKTREE}/clang/include"
CLANG_LIB = f"{WORKTREE}/clang/lib"

# Headers that are pure-macro / config / C-API and MUST remain #include (never converted to .cppm)
KEEP_AS_HEADER = {
    "clang/Config/config.h",
    "clang/Config/clang-config.h",
    "clang/Support/Compiler.h",
    "clang/ASTMatchers/ASTMatchersMacros.h",
    "clang/Basic/VersionMacros.h",
    "clang/Basic/BuiltinMacros.h",
    "clang/Basic/ClangMacros.h",
    "clang/StaticAnalyzer/Core/PathSensitive/ProgramStateTraitMacros.h",
}

STD_HEADERS = {
    "algorithm", "any", "array", "atomic", "barrier", "bit", "bitset",
    "cassert", "cctype", "cerrno", "cfenv", "cfloat", "charconv", "chrono",
    "cinttypes", "climits", "clocale", "cmath", "codecvt", "compare",
    "complex", "concepts", "condition_variable", "coroutine", "csetjmp",
    "csignal", "cstdarg", "cstddef", "cstdint", "cstdio", "cstdlib",
    "cstring", "ctime", "cuchar", "cwchar", "cwctype", "deque", "exception",
    "execution", "expected", "filesystem", "flat_map", "flat_set", "format",
    "forward_list", "fstream", "functional", "future", "generator",
    "initializer_list", "iomanip", "ios", "iosfwd", "iostream", "istream",
    "iterator", "latch", "limits", "list", "locale", "map", "mdspan",
    "memory", "memory_resource", "mutex", "new", "numbers", "numeric",
    "optional", "ostream", "print", "queue", "random", "ranges", "ratio",
    "regex", "scoped_allocator", "semaphore", "set", "shared_mutex",
    "source_location", "span", "spanstream", "sstream", "stack",
    "stacktrace", "stdexcept", "stdfloat", "stop_token", "streambuf",
    "string", "string_view", "strstream", "syncstream", "system_error",
    "thread", "tuple", "type_traits", "typeindex", "typeinfo",
    "unordered_map", "unordered_set", "utility", "valarray", "variant",
    "vector", "version",
}

# C headers whose declarations come from std.compat (and macros from LLVMMacros.h)
C_STD_COMPAT_HEADERS = {
    "assert.h", "ctype.h", "errno.h", "float.h", "inttypes.h", "limits.h",
    "math.h", "stdarg.h", "stdbool.h", "stddef.h", "stdint.h", "stdio.h",
    "stdlib.h", "string.h",
}

# Pure-macro LLVM headers already provided by LLVMMacros.h
LLVM_MACRO_ONLY_HEADERS = {
    "llvm/Config/llvm-config.h",
    "llvm/Config/config.h",
    "llvm/Config/abi-breaking.h",
    "llvm/Support/Compiler.h",
}

def classify_llvm_layer(h: str) -> str:
    if h.startswith("llvm-c/"):
        return "llvm.core"
    parts = h.split("/")
    sub = parts[1] if len(parts) > 1 else ""
    if sub in ("ADT", "Support", "TargetParser", "BinaryFormat", "Bitstream",
               "Option", "Demangle", "ABI", "Plugins", "Config"):
        return "llvm.core"
    if sub in ("MC", "Object", "TextAPI", "WindowsDriver", "ProfileData",
               "Remarks", "DebugInfo", "Target"):
        return "llvm.mc"
    return "llvm.ir"

def sanitize_ident(s: str) -> str:
    return re.sub(r'[^A-Za-z0-9_.]', '_', s)

def pub_header_to_partition(rel_inc: str) -> str:
    """clang/Basic/SourceLocation.h -> :Basic.SourceLocation"""
    assert rel_inc.startswith("clang/") and rel_inc.endswith(".h")
    stem = rel_inc[len("clang/"):-2]
    return ":" + sanitize_ident(stem.replace("/", "."))

def priv_header_to_partition(rel_lib: str) -> str:
    """Basic/Targets/X86.h -> :impl.Basic.Targets.X86"""
    assert rel_lib.endswith(".h")
    stem = rel_lib[:-2]
    return ":impl." + sanitize_ident(stem.replace("/", "."))

def cpp_to_partition(rel_lib: str) -> str:
    """Basic/SourceLocation.cpp -> :impl.Basic.SourceLocation.tu"""
    assert rel_lib.endswith(".cpp")
    stem = rel_lib[:-4]
    return ":impl." + sanitize_ident(stem.replace("/", ".")) + ".tu"

def is_xmacro_or_inc(path: str) -> bool:
    return path.endswith((".def", ".inc", ".gen", ".td", ".table"))

def strip_include_guard(lines: list) -> list:
    """Strip standard #ifndef GUARD / #define GUARD ... #endif wrapping the whole header."""
    n = len(lines)
    i = 0
    # Skip leading comments and blank lines
    in_block = False
    while i < n:
        s = lines[i].strip()
        if in_block:
            if "*/" in s:
                in_block = False
            i += 1
            continue
        if not s or s.startswith("//"):
            i += 1
            continue
        if s.startswith("/*"):
            if "*/" not in s[2:]:
                in_block = True
            i += 1
            continue
        break
    if i >= n:
        return lines
    if re.match(r'^#\s*pragma\s+once\b', lines[i].strip()):
        return lines[:i] + lines[i + 1:]

    m_ifndef = re.match(r'^#\s*ifndef\s+([A-Za-z_][A-Za-z0-9_]*)\s*(?://.*|/\*.*\*/)?$', lines[i].strip())
    if not m_ifndef:
        return lines
    guard = m_ifndef.group(1)
    # Find matching #define GUARD on next non-blank line
    j = i + 1
    while j < n and (not lines[j].strip() or lines[j].strip().startswith("//")):
        j += 1
    if j >= n:
        return lines
    m_def = re.match(r'^#\s*define\s+' + re.escape(guard) + r'\b', lines[j].strip())
    if not m_def:
        return lines

    # Verify the matching #endif is the last non-comment/non-blank line of the file
    depth = 1
    match_endif = -1
    for k in range(j + 1, n):
        st = lines[k].strip()
        if re.match(r'^#\s*(if|ifdef|ifndef)\b', st):
            depth += 1
        elif re.match(r'^#\s*endif\b', st):
            depth -= 1
            if depth == 0:
                match_endif = k
                break
    if match_endif == -1:
        return lines
    # Make sure only blank lines / comments follow match_endif
    for k in range(match_endif + 1, n):
        st = lines[k].strip()
        if st and not st.startswith("//") and not st.startswith("/*") and not st.startswith("*"):
            return lines
    # Strip the guard lines
    out = list(lines)
    out[i] = ""
    out[j] = ""
    out[match_endif] = ""
    return out

def resolve_include(inc_path: str, bracket: str, cur_file: str, known_pub_headers: set, known_priv_headers: set):
    """
    Classify an #include directive.
    Returns (kind, value):
      - ('xmacro', inc_path) : keep right in place in body (.def/.inc)
      - ('gmf_keep', raw)    : keep in Global Module Fragment (config/macro/OS header)
      - ('drop', None)       : already provided by LLVMMacros.h
      - ('std', 'std.compat')
      - ('llvm', 'llvm.core'|'llvm.mc'|'llvm.ir')
      - ('pub', ':Basic.SourceLocation')
      - ('priv', ':impl.Basic.Targets.X86')
    """
    if is_xmacro_or_inc(inc_path):
        # Special case: clang/Basic/Version.inc defines macros -> keep in GMF if at top, or in place
        return ('xmacro', inc_path)

    if inc_path in KEEP_AS_HEADER or inc_path.startswith("clang-c/"):
        return ('gmf_keep', f'"{inc_path}"' if bracket == '"' else f'<{inc_path}>')

    if inc_path in LLVM_MACRO_ONLY_HEADERS:
        return ('drop', None)

    if inc_path.startswith("clang/CIR/"):
        return ('gmf_keep', f'"{inc_path}"')  # Only under #if CLANG_ENABLE_CIR

    if inc_path.startswith("clang/"):
        if inc_path in known_pub_headers:
            return ('pub', pub_header_to_partition(inc_path))
        # Not yet converted or not in core -> keep as GMF or convert if known
        return ('gmf_keep', f'"{inc_path}"')

    if inc_path.startswith("llvm/") or inc_path.startswith("llvm-c/"):
        return ('llvm', classify_llvm_layer(inc_path))

    if bracket == '<':
        if inc_path in STD_HEADERS:
            # Keep <cstdio>/<cstdlib> macros only if needed? No, std.compat covers decls
            return ('std', 'std.compat')
        if inc_path in C_STD_COMPAT_HEADERS:
            return ('std', 'std.compat')
        # OS / intrinsics header -> keep in GMF
        return ('gmf_keep', f'<{inc_path}>')

    # Quoted relative include (e.g. "TargetInfo.h", "Targets/X86.h", "../Basic/...")
    cur_dir = os.path.dirname(cur_file)
    cand = os.path.normpath(os.path.join(cur_dir, inc_path))
    if cand.startswith(CLANG_INC + "/"):
        rel = os.path.relpath(cand, CLANG_INC)
        if rel in KEEP_AS_HEADER:
            return ('gmf_keep', f'"{rel}"')
        if rel in known_pub_headers:
            return ('pub', pub_header_to_partition(rel))
    if cand.startswith(CLANG_LIB + "/"):
        rel = os.path.relpath(cand, CLANG_LIB)
        if rel in known_priv_headers:
            return ('priv', priv_header_to_partition(rel))
    # Also check relative to library root (e.g., clang/lib/CodeGen/Targets/X86.cpp including "CodeGenFunction.h")
    if cur_file.startswith(CLANG_LIB + "/"):
        rel_cur = os.path.relpath(cur_file, CLANG_LIB)
        top_lib = rel_cur.split(os.sep)[0]
        cand2 = os.path.normpath(os.path.join(CLANG_LIB, top_lib, inc_path))
        if cand2.startswith(CLANG_LIB + "/"):
            rel2 = os.path.relpath(cand2, CLANG_LIB)
            if rel2 in known_priv_headers:
                return ('priv', priv_header_to_partition(rel2))
        # Also check 2-level sublib (e.g. StaticAnalyzer/Checkers, ScalableStaticAnalysis/Core)
        parts = rel_cur.split(os.sep)
        if len(parts) >= 2:
            cand3 = os.path.normpath(os.path.join(CLANG_LIB, parts[0], parts[1], inc_path))
            if cand3.startswith(CLANG_LIB + "/"):
                rel3 = os.path.relpath(cand3, CLANG_LIB)
                if rel3 in known_priv_headers:
                    return ('priv', priv_header_to_partition(rel3))
    return ('gmf_keep', f'"{inc_path}"')

def rewrite_body_namespaces_and_statics(body_lines: list, is_public_iface: bool, is_internal_hdr: bool) -> list:
    """
    Brace-aware rewrite of top-level namespaces and namespace-scope static/const in headers:
    - Depth 0 `namespace clang` -> `export namespace clang` (only in public interface .cppm)
    - Depth 0 `namespace llvm` / `namespace std` -> `extern "C++" namespace ...` (always)
    - Namespace-scope (not inside class/struct/enum/function!) `static` / non-inline `constexpr`/`const`
      in interface or internal headers -> `inline ...`
    """
    out = []
    # Scope stack entries: 'ns_clang', 'ns_ext', 'ns_other', 'class', 'block'
    scope_stack = []
    in_block_comment = False
    in_raw_str = False
    raw_delim = ""

    # Track pending keyword before '{' across lines
    pending_kind = None

    def current_is_namespace_scope():
        if not scope_stack:
            return True
        return scope_stack[-1] in ("ns_clang", "ns_other")

    def inside_export_ns():
        return "ns_clang" in scope_stack and is_public_iface

    for line in body_lines:
        orig = line
        stripped = line.strip()

        # Skip preprocessor lines from brace/scope tracking (mostly)
        if not in_block_comment and not in_raw_str and stripped.startswith("#"):
            out.append(orig)
            continue

        # Compute line rewriting BEFORE updating brace depth for this line
        depth_before = len(scope_stack)
        new_line = orig

        if not in_block_comment and not in_raw_str:
            # 1. Depth-0 namespace rewrites
            if depth_before == 0:
                m_ns = re.match(r'^(\s*)(namespace\s+(?:inline\s+)?([A-Za-z_][A-Za-z0-9_:]*)\s*\{?)', new_line)
                if m_ns:
                    ns_full = m_ns.group(3)
                    ns_root = ns_full.split("::")[0]
                    if ns_root in ("llvm", "std"):
                        # Avoid double extern "C++"
                        if 'extern "C++"' not in new_line:
                            new_line = m_ns.group(1) + 'extern "C++" ' + new_line[len(m_ns.group(1)):]
                    elif is_public_iface and not new_line.lstrip().startswith("export "):
                        # Check it's not a namespace alias `namespace foo = bar;`
                        if "=" not in new_line.split("//")[0]:
                            new_line = m_ns.group(1) + "export " + new_line[len(m_ns.group(1)):]

            # 2. Namespace-scope `static` -> `inline` in headers (public or internal)
            if (is_public_iface or is_internal_hdr) and current_is_namespace_scope():
                # Never touch lines inside extern "C++" (ns_ext)
                if not (scope_stack and scope_stack[-1] == "ns_ext"):
                    # `static inline ` or `inline static ` -> `inline `
                    if re.match(r'^(\s*)static\s+inline\b', new_line):
                        new_line = re.sub(r'^(\s*)static\s+inline\b', r'\1inline', new_line, count=1)
                    elif re.match(r'^(\s*)inline\s+static\b', new_line):
                        new_line = re.sub(r'^(\s*)inline\s+static\b', r'\1inline', new_line, count=1)
                    # `static const constexpr ` -> `inline constexpr `
                    elif re.match(r'^(\s*)static\s+const\s+constexpr\b', new_line):
                        new_line = re.sub(r'^(\s*)static\s+const\s+constexpr\b', r'\1inline constexpr', new_line, count=1)
                    # `static constexpr ` -> `inline constexpr `
                    elif re.match(r'^(\s*)static\s+constexpr\b', new_line):
                        new_line = re.sub(r'^(\s*)static\s+constexpr\b', r'\1inline constexpr', new_line, count=1)
                    # `static const ` -> `inline const `
                    elif re.match(r'^(\s*)static\s+const\b', new_line):
                        new_line = re.sub(r'^(\s*)static\s+const\b', r'\1inline const', new_line, count=1)
                    # `static <RetType> func(` at namespace scope -> `inline <RetType> func(`
                    elif re.match(r'^(\s*)static\s+(?!assert\b)', new_line):
                        new_line = re.sub(r'^(\s*)static\s+', r'\1inline ', new_line, count=1)
                    # Non-inline `constexpr <Type> <Var> = ...` (NOT constexpr function!) in export namespace
                    elif is_public_iface and re.match(r'^(\s*)constexpr\s+', new_line):
                        code_part = new_line.split("//")[0]
                        if "(" not in code_part and not re.search(r'\binline\b', code_part):
                            new_line = re.sub(r'^(\s*)constexpr\s+', r'\1inline constexpr ', new_line, count=1)
                    # Non-inline `const <Type> <Var> = ...` in export namespace (NOT function returning const T!)
                    elif is_public_iface and re.match(r'^(\s*)const\s+(?!inline\b)[A-Za-z_][A-Za-z0-9_:<>,\s\*&]+\s+[A-Za-z_][A-Za-z0-9_\[\]]*\s*=', new_line):
                        code_part = new_line.split("//")[0]
                        if "(" not in code_part.split("=")[0] and not re.search(r'\binline\b', code_part):
                            new_line = re.sub(r'^(\s*)const\s+', r'\1inline const ', new_line, count=1)

        out.append(new_line)

        # Now scan tokens on orig line to update scope_stack accurately
        i = 0
        L = len(orig)
        tok_buf = []
        while i < L:
            if in_block_comment:
                end = orig.find("*/", i)
                if end == -1:
                    break
                in_block_comment = False
                i = end + 2
                continue
            if in_raw_str:
                end = orig.find(f"){raw_delim}\"", i)
                if end == -1:
                    break
                in_raw_str = False
                i = end + len(raw_delim) + 2
                continue
            ch = orig[i]
            if ch == '/' and i + 1 < L:
                if orig[i + 1] == '/':
                    break
                if orig[i + 1] == '*':
                    in_block_comment = True
                    i += 2
                    continue
            if ch == 'R' and i + 1 < L and orig[i + 1] == '"':
                paren = orig.find("(", i + 2)
                if paren != -1 and paren - (i + 2) <= 16:
                    raw_delim = orig[i + 2:paren]
                    in_raw_str = True
                    i = paren + 1
                    continue
            if ch == '"' or ch == "'":
                quote = ch
                i += 1
                while i < L:
                    if orig[i] == '\\':
                        i += 2
                        continue
                    if orig[i] == quote:
                        i += 1
                        break
                    i += 1
                continue
            if ch == '{':
                prefix = "".join(tok_buf).strip()
                # Determine what kind of scope this '{' opens
                m_ns2 = re.search(r'\bnamespace\s+(?:inline\s+)?([A-Za-z_][A-Za-z0-9_:]*)?\s*$', prefix)
                if m_ns2:
                    nsn = (m_ns2.group(1) or "").split("::")[0]
                    if nsn in ("llvm", "std"):
                        scope_stack.append("ns_ext")
                    elif nsn == "clang":
                        scope_stack.append("ns_clang")
                    elif nsn == "":
                        scope_stack.append("block")  # anon namespace
                    else:
                        scope_stack.append("ns_other")
                elif pending_kind in ("ns_clang", "ns_ext", "ns_other"):
                    scope_stack.append(pending_kind)
                elif re.search(r'\b(class|struct|union|enum)\b', prefix) or pending_kind == "class":
                    scope_stack.append("class")
                else:
                    scope_stack.append("block")
                pending_kind = None
                tok_buf = []
                i += 1
                continue
            if ch == '}':
                if scope_stack:
                    scope_stack.pop()
                pending_kind = None
                tok_buf = []
                i += 1
                continue
            if ch == ';':
                pending_kind = None
                tok_buf = []
                i += 1
                continue
            tok_buf.append(ch)
            i += 1

        # Update pending_kind if line had a multi-line class/namespace header without '{' or ';'
        rem = "".join(tok_buf).strip()
        if rem:
            m_pns = re.search(r'\bnamespace\s+(?:inline\s+)?([A-Za-z_][A-Za-z0-9_:]*)?\s*$', rem)
            if m_pns and "=" not in rem:
                nsn = (m_pns.group(1) or "").split("::")[0]
                if nsn in ("llvm", "std"):
                    pending_kind = "ns_ext"
                elif nsn == "clang":
                    pending_kind = "ns_clang"
                elif nsn:
                    pending_kind = "ns_other"
            elif re.search(r'\b(class|struct|union|enum)\b', rem) and not re.search(r'\bfriend\b', rem):
                pending_kind = "class"

    return out

def extract_includes_and_body(lines: list, cur_file: str, known_pub: set, known_priv: set):
    """
    Separate top-level includes (and #ifdef-guarded GMF includes) from body.
    Returns (gmf_lines, imports_dict, body_lines)
    where imports_dict has keys: 'std', 'llvm', 'pub', 'priv'.
    """
    inc_re = re.compile(r'^(\s*)#\s*include\s*([<"])([^>"]+)[>"]')
    gmf_lines = []
    imports = {"std": set(), "llvm": set(), "pub": set(), "priv": set()}
    body = []

    # Track whether we are inside a conditional #if block that wraps ONLY includes
    n = len(lines)
    i = 0
    in_block_comment = False
    while i < n:
        line = lines[i]
        stripped = line.strip()

        # Track block comments so we don't match #include inside comments
        if in_block_comment:
            body.append(line)
            if "*/" in stripped:
                in_block_comment = False
            i += 1
            continue
        if stripped.startswith("/*") and "*/" not in stripped[2:]:
            in_block_comment = True
            body.append(line)
            i += 1
            continue

        # Check for #if/#ifdef block containing ONLY OS/GMF includes (e.g. #ifdef __SSE2__ #include <emmintrin.h> #endif)
        if re.match(r'^#\s*(if|ifdef|ifndef)\b', stripped):
            # Look ahead to matching #endif to see if block contains ONLY includes/blanks/comments/defines-for-includes
            depth = 1
            j = i + 1
            only_gmf_or_inc = True
            has_any_inc = False
            has_xmacro = False
            while j < n and depth > 0:
                sj = lines[j].strip()
                if re.match(r'^#\s*(if|ifdef|ifndef)\b', sj):
                    depth += 1
                elif re.match(r'^#\s*endif\b', sj):
                    depth -= 1
                    if depth == 0:
                        break
                elif re.match(r'^#\s*(else|elif)\b', sj):
                    pass
                elif inc_re.match(lines[j]):
                    has_any_inc = True
                    m = inc_re.match(lines[j])
                    k, v = resolve_include(m.group(3), m.group(2), cur_file, known_pub, known_priv)
                    if k == 'xmacro':
                        has_xmacro = True
                        only_gmf_or_inc = False
                elif sj == "" or sj.startswith("//"):
                    pass
                else:
                    only_gmf_or_inc = False
                j += 1
            if only_gmf_or_inc and has_any_inc and not has_xmacro and depth == 0:
                # Inspect all includes in [i..j]
                block_lines = lines[i:j + 1]
                has_gmf = False
                for bl in block_lines:
                    m = inc_re.match(bl)
                    if m:
                        k, v = resolve_include(m.group(3), m.group(2), cur_file, known_pub, known_priv)
                        if k == 'gmf_keep':
                            has_gmf = True
                if has_gmf:
                    # Keep the whole #if block in GMF (removing any converted includes inside it)
                    for bl in block_lines:
                        m = inc_re.match(bl)
                        if m:
                            k, v = resolve_include(m.group(3), m.group(2), cur_file, known_pub, known_priv)
                            if k in ('std', 'llvm', 'pub', 'priv'):
                                imports[k].add(v)
                                continue
                            elif k == 'drop':
                                continue
                        gmf_lines.append(bl)
                    i = j + 1
                    continue

        m = inc_re.match(line)
        if m:
            bracket, target = m.group(2), m.group(3)
            k, v = resolve_include(target, bracket, cur_file, known_pub, known_priv)
            if k == 'xmacro':
                body.append(line)
            elif k == 'gmf_keep':
                gmf_lines.append(line)
            elif k == 'drop':
                pass
            elif k in ('std', 'llvm', 'pub', 'priv'):
                imports[k].add(v)
            i += 1
            continue

        body.append(line)
        i += 1

    return gmf_lines, imports, body

def convert_file(filepath: str, mode: str, known_pub: set, known_priv: set,
                 priv_transitive: dict = None, dry_run: bool = False):
    """
    mode: 'pub_iface' (.h -> .cppm), 'priv_hdr' (.h -> .cppm), 'cpp_impl' (.cpp -> .cpp)
    """
    with open(filepath, "r", errors="ignore") as f:
        lines = f.readlines()

    if mode in ("pub_iface", "priv_hdr"):
        lines = strip_include_guard(lines)

    gmf_lines, imports, body = extract_includes_and_body(lines, filepath, known_pub, known_priv)

    # Always import std.compat so std:: and C global types (uint32_t, size_t, memcpy...) are available
    imports["std"].add("std.compat")

    # For .cpp implementation files, transitively pull in imports from any imported internal headers (:impl.*)
    if mode == "cpp_impl" and priv_transitive:
        seen_priv = set()
        queue = list(imports["priv"])
        while queue:
            p = queue.pop(0)
            if p in seen_priv:
                continue
            seen_priv.add(p)
            t = priv_transitive.get(p)
            if t:
                imports["llvm"] |= t["llvm"]
                imports["pub"] |= t["pub"]
                for np in t["priv"]:
                    if np not in seen_priv:
                        imports["priv"].add(np)
                        queue.append(np)

    body = rewrite_body_namespaces_and_statics(
        body,
        is_public_iface=(mode == "pub_iface"),
        is_internal_hdr=(mode == "priv_hdr"),
    )

    # Determine module declaration
    if mode == "pub_iface":
        rel = os.path.relpath(filepath, CLANG_INC)
        part = pub_header_to_partition(rel)
        mod_decl = f"export module clang{part};\n"
        out_path = filepath[:-2] + ".cppm"
        imp_kw = "export import"
    elif mode == "priv_hdr":
        rel = os.path.relpath(filepath, CLANG_LIB)
        part = priv_header_to_partition(rel)
        mod_decl = f"module clang{part};\n"
        out_path = filepath[:-2] + ".cppm"
        imp_kw = "import"
    else:
        rel = os.path.relpath(filepath, CLANG_LIB)
        part = cpp_to_partition(rel)
        mod_decl = f"module clang{part};\n"
        out_path = filepath
        imp_kw = "import"

    # Build output file
    out_lines = ["module;\n", '#include "LLVMMacros.h"\n']
    # Deduplicate non-conditional GMF includes while keeping order
    for gl in gmf_lines:
        if gl.strip() == '#include "clang/Support/Compiler.h"':
            continue
        out_lines.append(gl)
    out_lines.append("\n")
    out_lines.append(mod_decl)
    out_lines.append("\n")

    # Emit imports in clean deterministic order: std -> llvm -> public clang -> internal clang
    for s in sorted(imports["std"]):
        out_lines.append(f"{imp_kw} {s};\n")
    for lv in ["llvm.core", "llvm.mc", "llvm.ir"]:
        if lv in imports["llvm"]:
            out_lines.append(f"{imp_kw} {lv};\n")
    for p in sorted(imports["pub"]):
        # Avoid self-import
        if mode == "pub_iface" and p == pub_header_to_partition(os.path.relpath(filepath, CLANG_INC)):
            continue
        out_lines.append(f"{imp_kw} {p};\n")
    if mode != "pub_iface":
        for p in sorted(imports["priv"]):
            if mode == "priv_hdr" and p == priv_header_to_partition(os.path.relpath(filepath, CLANG_LIB)):
                continue
            out_lines.append(f"import {p};\n")
    else:
        if imports["priv"]:
            print(f"WARNING: public interface {filepath} tried to import internal {imports['priv']}", file=sys.stderr)

    out_lines.append("\n")
    out_lines.extend(body)

    if not dry_run:
        with open(out_path, "w") as f:
            f.writelines(out_lines)
        if mode in ("pub_iface", "priv_hdr") and out_path != filepath:
            os.remove(filepath)

    return out_path, imports

def discover_all_headers():
    """Find all public headers in clang/include/clang (excl CIR) and private headers in clang/lib (excl Headers, CIR)."""
    pub = set()
    for dp, dns, fns in os.walk(f"{CLANG_INC}/clang"):
        if "CIR" in dp.split(os.sep):
            continue
        for fn in fns:
            if fn.endswith(".h"):
                rel = os.path.relpath(os.path.join(dp, fn), CLANG_INC)
                if rel not in KEEP_AS_HEADER:
                    pub.add(rel)
            elif fn.endswith(".cppm"):
                rel = os.path.relpath(os.path.join(dp, fn), CLANG_INC)[:-5] + ".h"
                pub.add(rel)
    priv = set()
    for dp, dns, fns in os.walk(CLANG_LIB):
        parts = dp.split(os.sep)
        if "Headers" in parts or "CIR" in parts:
            continue
        for fn in fns:
            if fn.endswith(".h"):
                rel = os.path.relpath(os.path.join(dp, fn), CLANG_LIB)
                priv.add(rel)
            elif fn.endswith(".cppm"):
                rel = os.path.relpath(os.path.join(dp, fn), CLANG_LIB)[:-5] + ".h"
                priv.add(rel)
    return pub, priv

def convert_component(pub_dirs: list, lib_dirs: list, dry_run: bool = False):
    known_pub, known_priv = discover_all_headers()
    print(f"Discovered {len(known_pub)} public headers, {len(known_priv)} private headers")

    converted_pub = []
    for pd in pub_dirs:
        full_pd = os.path.join(CLANG_INC, pd)
        if not os.path.isdir(full_pd):
            continue
        for dp, dns, fns in os.walk(full_pd):
            # Skip subdirs handled separately if requested
            for fn in sorted(fns):
                if not fn.endswith(".h"):
                    continue
                fp = os.path.join(dp, fn)
                rel = os.path.relpath(fp, CLANG_INC)
                if rel in KEEP_AS_HEADER:
                    continue
                out_p, _ = convert_file(fp, "pub_iface", known_pub, known_priv, dry_run=dry_run)
                converted_pub.append(out_p)

    # Convert internal headers first and collect their imports for transitive propagation to .cpp
    priv_imports = {}
    converted_priv = []
    for ld in lib_dirs:
        full_ld = os.path.join(CLANG_LIB, ld)
        if not os.path.isdir(full_ld):
            continue
        for dp, dns, fns in os.walk(full_ld):
            for fn in sorted(fns):
                if not fn.endswith(".h"):
                    continue
                fp = os.path.join(dp, fn)
                rel = os.path.relpath(fp, CLANG_LIB)
                part = priv_header_to_partition(rel)
                out_p, imps = convert_file(fp, "priv_hdr", known_pub, known_priv, dry_run=dry_run)
                priv_imports[part] = imps
                converted_priv.append(out_p)

    # Convert .cpp files
    converted_cpp = []
    for ld in lib_dirs:
        full_ld = os.path.join(CLANG_LIB, ld)
        if not os.path.isdir(full_ld):
            continue
        for dp, dns, fns in os.walk(full_ld):
            for fn in sorted(fns):
                if not fn.endswith(".cpp"):
                    continue
                fp = os.path.join(dp, fn)
                out_p, _ = convert_file(fp, "cpp_impl", known_pub, known_priv,
                                        priv_transitive=priv_imports, dry_run=dry_run)
                converted_cpp.append(out_p)

    print(f"Converted: {len(converted_pub)} public .cppm, {len(converted_priv)} internal .cppm, {len(converted_cpp)} .cpp")

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--pub", nargs="*", default=[], help="Subdirs under clang/include (e.g. clang/Basic)")
    ap.add_argument("--lib", nargs="*", default=[], help="Subdirs under clang/lib (e.g. Basic)")
    ap.add_argument("--dry-run", action="store_true")
    args = ap.parse_args()
    convert_component(args.pub, args.lib, dry_run=args.dry_run)

if __name__ == "__main__":
    main()
