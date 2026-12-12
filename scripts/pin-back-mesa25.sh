#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Puts the shared HaikuPorts pin back on the Mesa 25.3.6 set (#5248).
#
# After a build of a branch with Mesa 26 the pin in the shared WSL Haiku
# tree names mesa-26.3.2-1, libdrm-2.4.134-1 and llvm23_runtime. The
# pin-mesa-packages.sh of a branch from before Mesa 26 only knows the
# 25.3.6 revisions and stops with "mesa 25.3.6-7 missing from the pin".
# Run this once, in WSL, before building such a branch. A branch with
# Mesa 26 needs nothing: its pin-mesa-packages.sh maps any revision.
#
#   bash scripts/pin-back-mesa25.sh
#
# It takes the build lock, so it waits for a running build.
set -eu
HERE="$(cd "$(dirname "$0")" && pwd)"
. "$HERE/build-lock.sh"
PIN="$HERE/../haiku/build/jam/repositories/HaikuPorts/x86_64"
python3 - "$PIN" <<'PY'
import pathlib, re, sys
path = pathlib.Path(sys.argv[1])
text = path.read_text(encoding="utf-8")
for pattern, pinned in (
    (r"\tmesa-(?!22\.)[0-9][0-9.]*-[0-9]+\n", "mesa-25.3.6-7"),
    (r"\tmesa_devel-(?!22\.)[0-9][0-9.]*-[0-9]+\n", "mesa_devel-25.3.6-1"),
    (r"\tmesa_lavapipe-[0-9][0-9.]*-[0-9]+\n", "mesa_lavapipe-25.3.6-7"),
    (r"\tmesa_radv-[0-9][0-9.]*-[0-9]+\n", "mesa_radv-25.3.6-14"),
    (r"\tlibdrm-[0-9][0-9.]*-[0-9]+\n", "libdrm-2.4.124-7"),
    (r"\tllvm[0-9]+_runtime-[0-9][0-9.]*-[0-9]+\n", "llvm21_runtime-21.1.8-1"),
):
    text = re.sub(pattern, "\t%s\n" % pinned, text)
path.write_text(text, encoding="utf-8")
for line in text.splitlines():
    if re.match(r"\t(mesa|libdrm|llvm[0-9]+_runtime)", line):
        print(line.strip())
PY
