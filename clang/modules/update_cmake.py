#!/usr/bin/env python3
"""
Helper to update a Clang library's CMakeLists.txt to use MODULE_SOURCES
(FILE_SET CXX_MODULES) for its public interface partitions, internal
implementation partitions, and .cpp implementation partition units.
"""

import os
import re
import sys

WORKTREE = "/home/chuanqi.xcq/llvm-clang-modules"

def detect_llvm_modules(pub_dirs: list, lib_dir: str, extra_pub_files: list = None):
    mods = {"clang_llvm_core_module"}
    inc_re = re.compile(r'\bimport\s+(llvm\.(?:core|mc|ir))\s*;')
    dirs = [os.path.join(WORKTREE, "clang/include", d) for d in pub_dirs] + [
        os.path.join(WORKTREE, "clang/lib", lib_dir)
    ]
    for d in dirs:
        if not os.path.isdir(d):
            continue
        for dp, dns, fns in os.walk(d):
            for fn in fns:
                if not fn.endswith((".cppm", ".cpp")):
                    continue
                txt = open(os.path.join(dp, fn), errors="ignore").read()
                for m in inc_re.finditer(txt):
                    lm = m.group(1)
                    if lm == "llvm.mc":
                        mods.add("clang_llvm_mc_module")
                    elif lm == "llvm.ir":
                        mods.add("clang_llvm_ir_module")
    for fp in (extra_pub_files or []):
        full = os.path.join(WORKTREE, "clang/include", fp)
        if os.path.isfile(full):
            txt = open(full, errors="ignore").read()
            for m in inc_re.finditer(txt):
                lm = m.group(1)
                if lm == "llvm.mc":
                    mods.add("clang_llvm_mc_module")
                elif lm == "llvm.ir":
                    mods.add("clang_llvm_ir_module")
    order = ["clang_llvm_core_module", "clang_llvm_mc_module", "clang_llvm_ir_module"]
    return [m for m in order if m in mods]

def update_lib_cmake(lib_name: str, lib_dir: str, pub_dirs: list,
                     extra_pub_files: list = None,
                     exclude_pub_sub: list = None,
                     exclude_priv_sub: list = None,
                     extra_link_libs: list = None,
                     non_recursive_pub: bool = False,
                     non_recursive_priv: bool = False):
    cmake_path = os.path.join(WORKTREE, "clang/lib", lib_dir, "CMakeLists.txt")
    txt = open(cmake_path).read()

    # Locate add_clang_library(<lib_name> ... )
    pat = re.compile(r'add_clang_library\s*\(\s*' + re.escape(lib_name) + r'\b(.*?)\)', re.S)
    m = pat.search(txt)
    if not m:
        print(f"ERROR: Could not find add_clang_library({lib_name}) in {cmake_path}", file=sys.stderr)
        sys.exit(1)

    body = m.group(1)

    # Remove PRECOMPILE_HEADERS and ADDITIONAL_HEADERS sections (headers are now .cppm)
    body = re.sub(r'\n\s*PRECOMPILE_HEADERS\s+\[\[.*?\]\]\s*', '\n', body, flags=re.S)
    body = re.sub(r'\n\s*ADDITIONAL_HEADERS\b.*?(?=\n\s*(?:DEPENDS|LINK_LIBS|COMPONENT|INSTALL_WITH_TOOLCHAIN|\Z))', '\n', body, flags=re.S)

    # Parse sections: sources come before first keyword (DEPENDS|LINK_LIBS|ADDITIONAL_HEADERS|...)
    kw_re = re.compile(r'^\s*(DEPENDS|LINK_LIBS|ADDITIONAL_HEADERS|PARTIAL_SOURCES_INTENDED|SHARED|STATIC|INSTALL_WITH_TOOLCHAIN|FILE_DESCRIPTION|MODULE_SOURCES|LLVM_MODULES)\b', re.M)
    km = kw_re.search(body)
    if km:
        src_part = body[:km.start()]
        rest_part = body[km.start():]
    else:
        src_part = body
        rest_part = ""

    # Separate .cpp sources from non-.cpp (like ${version_inc}, .c, etc.)
    cpp_srcs = []
    other_srcs = []
    for tok in src_part.split():
        if tok.endswith(".cpp"):
            cpp_srcs.append(f"${{CMAKE_CURRENT_SOURCE_DIR}}/{tok}")
        else:
            other_srcs.append(tok)

    # Build public & internal .cppm glob preamble
    var_pfx = lib_name.upper()
    preamble_lines = []
    glob_vars = []
    glob_cmd = "GLOB" if non_recursive_pub else "GLOB_RECURSE"
    for idx, pd in enumerate(pub_dirs):
        v = f"{var_pfx}_PUB_MODULES_{idx}"
        preamble_lines.append(
            f'file({glob_cmd} {v} CONFIGURE_DEPENDS "${{CLANG_SOURCE_DIR}}/include/{pd}/*.cppm")'
        )
        for ex in (exclude_pub_sub or []):
            preamble_lines.append(f'list(FILTER {v} EXCLUDE REGEX "{ex}")')
        glob_vars.append(f"${{{v}}}")
    for fp in (extra_pub_files or []):
        glob_vars.append(f"${{CLANG_SOURCE_DIR}}/include/{fp}")

    pglob_cmd = "GLOB" if non_recursive_priv else "GLOB_RECURSE"
    v_priv = f"{var_pfx}_PRIV_MODULES"
    preamble_lines.append(
        f'file({pglob_cmd} {v_priv} CONFIGURE_DEPENDS "${{CMAKE_CURRENT_SOURCE_DIR}}/*.cppm")'
    )
    for ex in (exclude_priv_sub or []):
        preamble_lines.append(f'list(FILTER {v_priv} EXCLUDE REGEX "{ex}")')
    glob_vars.append(f"${{{v_priv}}}")

    llvm_mods = detect_llvm_modules(pub_dirs, lib_dir, extra_pub_files)

    # Add extra_link_libs into LINK_LIBS section if specified
    if extra_link_libs:
        if "LINK_LIBS" in rest_part:
            rest_part = re.sub(
                r'(LINK_LIBS\b)',
                r'\1\n  ' + '\n  '.join(extra_link_libs),
                rest_part,
                count=1,
            )
        else:
            rest_part = rest_part.rstrip() + "\n\n  LINK_LIBS\n  " + "\n  ".join(extra_link_libs) + "\n"

    new_call = []
    new_call.extend(preamble_lines)
    new_call.append("")
    new_call.append(f"add_clang_library({lib_name}")
    for os_tok in other_srcs:
        new_call.append(f"  {os_tok}")
    new_call.append("")
    new_call.append("  MODULE_SOURCES")
    for gv in glob_vars:
        new_call.append(f"  {gv}")
    for cs in cpp_srcs:
        new_call.append(f"  {cs}")
    new_call.append("")
    new_call.append("  LLVM_MODULES")
    for lm in llvm_mods:
        new_call.append(f"  {lm}")
    new_call.append("")
    if rest_part.strip():
        new_call.append("  " + rest_part.lstrip())
    new_call.append("  )")

    new_txt = txt[:m.start()] + "\n".join(new_call) + txt[m.end():]
    with open(cmake_path, "w") as f:
        f.write(new_txt)
    print(f"Updated {cmake_path} ({lib_name}): {len(cpp_srcs)} .cpp, llvm={llvm_mods}")

if __name__ == "__main__":
    # Quick batch mode via JSON arg or inline
    import json
    spec = json.loads(sys.argv[1])
    for item in spec:
        update_lib_cmake(**item)
