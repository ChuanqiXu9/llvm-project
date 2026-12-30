#!/usr/bin/env python3
"""
Generate layered export-using C++23 module wrappers for LLVM headers used by Clang,
without modifying any LLVM source files.
"""

import json
import os
import re
import subprocess
import sys
from collections import defaultdict

WORKTREE = "/home/chuanqi.xcq/llvm-clang-modules"
CLANG_CXX = "/home/chuanqi.xcq/llvm-project-for-work/build_clang_libcxx/installed/bin/clang++"
LIBCXX_INC = f"{WORKTREE}/libcxx-install/include/c++/v1"
LLVM_SRC_INC = f"{WORKTREE}/llvm/include"
LLVM_BLD_INC = f"{WORKTREE}/build-llvm/include"
OUT_DIR = f"{WORKTREE}/clang/modules/llvm"

# Headers that are macro-only, .def/.inc, config-only, or platform-specific non-Linux
SKIP_HEADERS = {
    "llvm/Config/llvm-config.h",
    "llvm/Config/config.h",
    "llvm/Config/abi-breaking.h",
    "llvm/Config/Targets.def",
    "llvm/Config/AsmPrinters.def",
    "llvm/Config/AsmParsers.def",
    "llvm/Config/Disassemblers.def",
    "llvm/Config/TargetMCAs.def",
    "llvm/Support/Solaris/sys/regset.h",
    "llvm/Support/Windows/WindowsSupport.h",
}

def is_skippable_header(h: str) -> bool:
    if h in SKIP_HEADERS:
        return True
    if h.endswith((".def", ".inc", ".gen", ".td")):
        return True
    if "Windows/" in h or "Solaris/" in h or "AIX" in h:
        return True
    # Check file exists in either source or build include dir
    if not (os.path.exists(os.path.join(LLVM_SRC_INC, h)) or
            os.path.exists(os.path.join(LLVM_BLD_INC, h))):
        return True
    return False

def collect_llvm_headers():
    inc_re = re.compile(r'^\s*#\s*include\s*[<"]((?:llvm|llvm-c)/[^>"]+)[>"]')
    headers = set()
    for root in [f"{WORKTREE}/clang/include/clang",
                 f"{WORKTREE}/clang/lib",
                 f"{WORKTREE}/clang/tools/driver"]:
        for dp, dns, fns in os.walk(root):
            parts = dp.split(os.sep)
            if "Headers" in parts or "CIR" in parts:
                continue
            for fn in fns:
                if not fn.endswith((".h", ".cpp", ".cppm")):
                    continue
                with open(os.path.join(dp, fn), errors="ignore") as f:
                    for line in f:
                        m = inc_re.match(line)
                        if m:
                            h = m.group(1)
                            if not is_skippable_header(h):
                                headers.add(h)
    return sorted(headers)

def classify_layer(h: str) -> str:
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

class NamespaceNode:
    def __init__(self, name="", is_inline=False):
        self.name = name
        self.is_inline = is_inline
        self.children = {}  # name -> NamespaceNode
        self.exports = set()  # symbol names to `using ns::name;`
        self.internal_names = set()  # symbol names with internal linkage
        self.aliases = {}  # alias_name -> target_qualified_name

    def get_child(self, name, is_inline=False):
        if name not in self.children:
            self.children[name] = NamespaceNode(name, is_inline)
        elif is_inline:
            self.children[name].is_inline = True
        return self.children[name]

def is_llvm_file(filepath: str) -> bool:
    if not filepath:
        return False
    return (LLVM_SRC_INC in filepath or LLVM_BLD_INC in filepath)

def get_decl_file(node, cur_file):
    loc = node.get("loc") or {}
    if "expansionLoc" in loc and "file" in loc["expansionLoc"]:
        return loc["expansionLoc"]["file"]
    if "file" in loc:
        return loc["file"]
    rng = node.get("range") or {}
    beg = rng.get("begin") or {}
    if "expansionLoc" in beg and "file" in beg["expansionLoc"]:
        return beg["expansionLoc"]["file"]
    if "file" in beg:
        return beg["file"]
    return cur_file

def is_internal_var(node) -> bool:
    sc = node.get("storageClass", "")
    if sc == "static":
        return True
    if sc == "extern":
        return False
    if node.get("inline", False):
        return False
    # At namespace scope, non-inline non-extern const/constexpr variable has internal linkage
    if node.get("constexpr", False):
        return True
    qt = (node.get("type") or {}).get("qualType", "")
    # Top-level const check (e.g. "const int", "const char *const", "const Foo[4]")
    if qt.startswith("const ") and not ("*" in qt and not qt.rstrip().endswith("const")):
        return True
    return False

def walk_ast(node, ns_node: NamespaceNode, cur_file: str, ns_path: tuple):
    kind = node.get("kind", "")
    cur_file = get_decl_file(node, cur_file)
    in_llvm = is_llvm_file(cur_file)

    if kind == "TranslationUnitDecl":
        for ch in node.get("inner", []):
            cur_file = walk_ast(ch, ns_node, cur_file, ns_path)
        return cur_file

    if kind == "LinkageSpecDecl":
        for ch in node.get("inner", []):
            cur_file = walk_ast(ch, ns_node, cur_file, ns_path)
        return cur_file

    if kind == "NamespaceDecl":
        name = node.get("name", "")
        if not name:
            # Anonymous namespace -> internal linkage, skip completely
            return cur_file
        if ns_path == () and name in ("std", "__gnu_cxx", "__cxxabiv1"):
            return cur_file
        is_inl = bool(node.get("isInline", False))
        child_ns = ns_node.get_child(name, is_inl)
        sub_file = cur_file
        for ch in node.get("inner", []):
            sub_file = walk_ast(ch, child_ns, sub_file, ns_path + (name,))
        return cur_file

    if kind == "NamespaceAliasDecl":
        if in_llvm:
            name = node.get("name", "")
            # We skip aliases unless needed or handle via target
            # Clang JSON doesn't always print full qualified target easily; let's inspect
        return cur_file

    if not in_llvm:
        return cur_file

    if node.get("isImplicit", False):
        return cur_file

    name = node.get("name", "")

    if kind == "EnumDecl":
        if name:
            ns_node.exports.add(name)
        # If unscoped enum, also export its enumerators
        if not node.get("scopedEnumTag"):
            for ch in node.get("inner", []):
                if ch.get("kind") == "EnumConstantDecl":
                    ename = ch.get("name", "")
                    if ename:
                        ns_node.exports.add(ename)
        return cur_file

    if kind in ("CXXRecordDecl", "RecordDecl", "ClassTemplateDecl",
                "TypeAliasDecl", "TypeAliasTemplateDecl", "TypedefDecl",
                "ConceptDecl"):
        if name and not name.startswith("__"):
            ns_node.exports.add(name)
        return cur_file

    if kind in ("FunctionDecl", "FunctionTemplateDecl"):
        if not name or name.startswith("__"):
            return cur_file
        # For FunctionTemplateDecl, inspect inner FunctionDecl for storageClass
        sc = node.get("storageClass", "")
        if kind == "FunctionTemplateDecl":
            for ch in node.get("inner", []):
                if ch.get("kind") == "FunctionDecl":
                    sc = ch.get("storageClass", "")
                    break
        if sc == "static":
            ns_node.internal_names.add(name)
            return cur_file
        # Skip literal operators if weird, keep normal operators and functions
        ns_node.exports.add(name)
        return cur_file

    if kind in ("VarDecl", "VarTemplateDecl"):
        if not name or name.startswith("__"):
            return cur_file
        if kind == "VarDecl" and is_internal_var(node):
            ns_node.internal_names.add(name)
            return cur_file
        if kind == "VarTemplateDecl":
            for ch in node.get("inner", []):
                if ch.get("kind") == "VarDecl" and ch.get("storageClass") == "static":
                    ns_node.internal_names.add(name)
                    return cur_file
        ns_node.exports.add(name)
        return cur_file

    if kind == "UsingDecl":
        if name and not name.startswith("__"):
            ns_node.exports.add(name)
        return cur_file

    return cur_file

def emit_ns(ns_node: NamespaceNode, prefix: str, lines: list, indent: int = 0):
    sp = "  " * indent
    # Emit symbols in this namespace
    valid_syms = sorted(ns_node.exports - ns_node.internal_names)
    if prefix == "":
        # Global namespace: export using ::name;
        for sym in valid_syms:
            if sym in ("main",):
                continue
            lines.append(f"export using ::{sym};")
    else:
        for sym in valid_syms:
            lines.append(f"{sp}using {prefix}::{sym};")

    for cname in sorted(ns_node.children.keys()):
        child = ns_node.children[cname]
        if not has_any_exports(child):
            continue
        inl = "inline " if child.is_inline else ""
        child_prefix = f"{prefix}::{cname}" if prefix else f"::{cname}"
        if prefix == "":
            lines.append(f"export {inl}namespace {cname} {{")
        else:
            lines.append(f"{sp}{inl}namespace {cname} {{")
        emit_ns(child, child_prefix, lines, indent + 1)
        lines.append(f"{sp}}} // namespace {cname}")

def has_any_exports(ns_node: NamespaceNode) -> bool:
    if ns_node.exports - ns_node.internal_names:
        return True
    return any(has_any_exports(c) for c in ns_node.children.values())

def compile_check(cppm_path: str, pcm_path: str):
    cmd = [
        CLANG_CXX, "-std=c++23", "-nostdinc++", f"-isystem{LIBCXX_INC}",
        f"-I{LLVM_SRC_INC}", f"-I{LLVM_BLD_INC}",
        "-fno-exceptions", "-fno-rtti",
        "-D__STDC_CONSTANT_MACROS", "-D__STDC_FORMAT_MACROS", "-D__STDC_LIMIT_MACROS",
        "-Wno-deprecated-declarations", "-Wno-unused-function",
        "-ferror-limit=0",
        "-x", "c++-module", cppm_path, "--precompile", "-o", pcm_path,
    ]
    return subprocess.run(cmd, capture_output=True, text=True)

def dump_chunk(args):
    idx, chunk, mod_name, test_dir = args
    driver_cpp = os.path.join(test_dir, f"{mod_name}_chunk_{idx}.cpp")
    with open(driver_cpp, "w") as f:
        for h in chunk:
            f.write(f'#include "{h}"\n')
    cmd = [
        CLANG_CXX, "-std=c++23", "-nostdinc++", f"-isystem{LIBCXX_INC}",
        f"-I{LLVM_SRC_INC}", f"-I{LLVM_BLD_INC}",
        "-fno-exceptions", "-fno-rtti",
        "-D__STDC_CONSTANT_MACROS", "-D__STDC_FORMAT_MACROS", "-D__STDC_LIMIT_MACROS",
        "-fsyntax-only", "-Xclang", "-ast-dump=json", driver_cpp,
    ]
    res = subprocess.run(cmd, capture_output=True, text=True)
    if res.returncode != 0:
        raise RuntimeError(f"[{mod_name} chunk {idx}] AST dump failed:\n{res.stderr[:2000]}")
    ast = json.loads(res.stdout)
    root_ns = NamespaceNode("")
    walk_ast(ast, root_ns, "", ())
    return root_ns

def merge_ns(dst: NamespaceNode, src: NamespaceNode):
    dst.is_inline = dst.is_inline or src.is_inline
    dst.exports |= src.exports
    dst.internal_names |= src.internal_names
    for k, v in src.children.items():
        merge_ns(dst.get_child(k, v.is_inline), v)

def build_wrapper(mod_name: str, headers: list, test_dir: str):
    from concurrent.futures import ProcessPoolExecutor
    os.makedirs(OUT_DIR, exist_ok=True)
    os.makedirs(test_dir, exist_ok=True)

    # Split headers into small chunks and dump/parse ASTs in parallel!
    chunk_size = 12
    chunks = [headers[i:i + chunk_size] for i in range(0, len(headers), chunk_size)]
    print(f"[{mod_name}] Running parallel AST dump on {len(headers)} headers ({len(chunks)} chunks)...", flush=True)
    root_ns = NamespaceNode("")
    with ProcessPoolExecutor(max_workers=min(16, len(chunks))) as ex:
        for sub_ns in ex.map(dump_chunk, [(i, c, mod_name, test_dir) for i, c in enumerate(chunks)]):
            merge_ns(root_ns, sub_ns)

    lines = [
        f"// Auto-generated export-using C++23 module wrapper for {mod_name}",
        "module;",
        "",
    ]
    for h in headers:
        lines.append(f'#include "{h}"')
    lines.append("")
    lines.append(f"export module {mod_name};")
    lines.append("")
    emit_ns(root_ns, "", lines, 0)
    lines.append("")

    cppm_path = os.path.join(OUT_DIR, f"{mod_name}.cppm")
    with open(cppm_path, "w") as f:
        f.write("\n".join(lines))

    # Step 2: Compile-verify and iteratively prune any invalid `using` lines (e.g. internal linkage)
    pcm_path = os.path.join(test_dir, f"{mod_name}.pcm")
    err_line_re = re.compile(re.escape(cppm_path) + r":(\d+):\d+: error:")
    for attempt in range(1, 10):
        print(f"[{mod_name}] Compile-checking {cppm_path} (attempt {attempt})...", flush=True)
        cres = compile_check(cppm_path, pcm_path)
        if cres.returncode == 0:
            sz = os.path.getsize(pcm_path) / (1024 * 1024)
            print(f"[{mod_name}] SUCCESS! {cppm_path} -> {sz:.1f} MB BMI", flush=True)
            return cppm_path
        bad_lines = set(int(m.group(1)) for m in err_line_re.finditer(cres.stderr))
        if not bad_lines:
            print(f"[{mod_name}] Compile failed without line match:\n{cres.stderr[:3000]}", file=sys.stderr)
            sys.exit(1)
        print(f"[{mod_name}] Pruning {len(bad_lines)} invalid export-using lines...", flush=True)
        with open(cppm_path) as f:
            cur_lines = f.readlines()
        new_lines = []
        for idx, l in enumerate(cur_lines, 1):
            if idx in bad_lines and "using " in l:
                new_lines.append(f"// pruned: {l}")
            else:
                new_lines.append(l)
        with open(cppm_path, "w") as f:
            f.writelines(new_lines)
    print(f"[{mod_name}] Failed to converge!", file=sys.stderr)
    sys.exit(1)

def main():
    headers = collect_llvm_headers()
    by_layer = defaultdict(list)
    for h in headers:
        by_layer[classify_layer(h)].append(h)
    for k in sorted(by_layer):
        print(f"Layer {k}: {len(by_layer[k])} headers")
    test_dir = "/home/chuanqi.xcq/.orca/agy-sessions/a01479fb9c0f035e003957f9f731c1fd/brain/8c0b2ab5-e777-4999-bcaa-22f419047c78/scratch/llvm_wrap_test"
    layers = sys.argv[1:] if len(sys.argv) > 1 else ["llvm.core", "llvm.mc", "llvm.ir"]
    for layer in layers:
        build_wrapper(layer, sorted(by_layer[layer]), test_dir)

if __name__ == "__main__":
    main()
