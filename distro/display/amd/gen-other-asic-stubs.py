#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 R5OS Contributors
"""Write dm/r5_dc_other_asics.c: stand-ins for the Display Core names of
other GPU generations, which the DCN 2.1 sources refer to but never call.

Input: the undefined symbols of the DCN 2.1 objects linked together, one
per line (host/Makefile target `undef`). Symbols that R5's own files define,
and C library symbols, are left out.

    python3 gen-other-asic-stubs.py ~/r5dc-build/undef.txt
"""
import glob
import pathlib
import re
import subprocess
import sys

HERE = pathlib.Path(__file__).resolve().parent
LIBC = {
    "_GLOBAL_OFFSET_TABLE_", "__memcpy_chk", "__memmove_chk",
    "__stack_chk_fail", "__vsnprintf_chk", "calloc", "free", "malloc",
    "memcmp", "memcpy", "memmove", "memset", "realloc", "strncmp",
}


def libc_names():
    """Names the C library defines (on the build host); they are not
    Display Core's and never get a stand-in."""
    names = set(LIBC)
    for lib in ("/lib/x86_64-linux-gnu/libc.so.6", "/lib/x86_64-linux-gnu/libm.so.6"):
        try:
            out = subprocess.run(["nm", "-D", "--defined-only", lib],
                capture_output=True, text=True, check=True).stdout
        except (OSError, subprocess.CalledProcessError):
            continue
        for line in out.splitlines():
            parts = line.split()
            if parts:
                names.add(parts[-1].split("@")[0])
    return names


def own_names():
    names = set()
    files = glob.glob(str(HERE / "dm" / "*.c")) + [str(HERE.parent / "lib" / "r5_display.c")]
    for path in files:
        if path.endswith("r5_dc_other_asics.c"):
            continue
        text = pathlib.Path(path).read_text(encoding="utf-8")
        for m in re.finditer(r"^(?:[a-z_ ]+\s\**)?([a-z_0-9]+)\s*\(", text, re.M):
            names.add(m.group(1))
    return names


def main():
    undefined = pathlib.Path(sys.argv[1]).read_text().split()
    mine = own_names()
    libc = libc_names()
    data = sorted(s for s in undefined if re.fullmatch(r"dmub_srv_dcn\d+[a-z]?_regs", s))
    funcs = sorted(s for s in undefined
        if s not in mine and s not in libc and s not in data
            and not s.startswith("_"))
    out = [
        "/*",
        " * SPDX-License-Identifier: MIT",
        " * Copyright 2026 R5OS Contributors",
        " *",
        " * libr5display_amd: the parts of AMD Display Core for other GPU generations",
        " * than DCN 2.1. Display Core refers to them from its tables of all",
        " * generations; R5 builds only DCN 2.1 (sources-dcn21.txt), so these names",
        " * stand in. None of them is called on DCN 2.1; if one is, the engine stops",
        " * with its name in the log instead of running code that is not there.",
        " *",
        " * Generated from the link of the DCN 2.1 sources (gen-other-asic-stubs.py).",
        " */",
        "#include <stdio.h>",
        "#include <stdlib.h>",
        "",
        "static void",
        "r5_dc_other_asic(const char *name)",
        "{",
        '\tfprintf(stderr, "r5 display: %s is for another GPU generation\\n", name);',
        "\tabort();",
        "}",
        "",
    ]
    out += ["char %s[4096];" % d for d in data]
    out.append("")
    for f in funcs:
        out.append("void %s(void);" % f)
        out.append('void %s(void) { r5_dc_other_asic("%s"); }' % (f, f))
    (HERE / "dm" / "r5_dc_other_asics.c").write_text("\n".join(out) + "\n", newline="\n")
    print("%d data, %d functions" % (len(data), len(funcs)))


if __name__ == "__main__":
    main()
