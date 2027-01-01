# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Attributes that are kept in kernel memory (part of the bfs group of
host-tests.py).

ramfs, attribute_overlay (the DVD) and cdda (music CDs) keep an attribute in a
buffer that gets longer when somebody writes behind its end. What was in that
memory before may not be read back. attribute-memory.cpp has the checks, with a
malloc() that never gives empty memory. The class of each file system is taken
from its source; the kernel around it is a small stand-in.
"""
from __future__ import annotations

import pathlib

QUALITY = pathlib.Path(__file__).resolve().parent
ROOT = QUALITY.parents[1]
FILE_SYSTEMS = pathlib.Path("src/add-ons/kernel/file_systems")

# What DataContainer.cpp includes. attribute-memory.cpp has what it needs of it.
RAMFS_HEADERS = """OS.h StackOrHeapArray.h util/AutoLock.h util/BitUtils.h slab/Slab.h
    thread.h vfs.h vm/VMCache.h vm/vm_page.h VMAnonymousNoSwapCache.h
    vnode_store.h AllocationInfo.h DebugSupport.h Misc.h Volume.h
    cache_support.h""".split()


def source(relative: str) -> str:
    own = ROOT / "distro/kernel" / FILE_SYSTEMS / relative
    file = own if own.is_file() else ROOT / "haiku" / FILE_SYSTEMS / relative
    return file.read_text(encoding="utf-8")


def between(text: str, start: str, end: str) -> str:
    """From the one line that starts with 'start' up to 'end'."""
    if text.count("\n" + start) != 1:
        raise SystemExit(f"attribute_memory.py: '{start}' is not there once")
    begin = text.index("\n" + start) + 1
    return text[begin:text.index("\n" + end, begin) + 1]


def run(build: pathlib.Path, cxx: str, sanitize: list[str], run_compile,
        result) -> None:
    if not (ROOT / "haiku" / FILE_SYSTEMS / "ramfs").is_dir():
        print("== attributes in memory: haiku's ramfs is not in this tree, "
            "skipped")
        return
    print("== attributes in memory: ramfs, attribute_overlay and cdda")
    folder = build / "attribute-memory"
    for name in RAMFS_HEADERS:
        header = folder / "stand-ins" / name
        header.parent.mkdir(parents=True, exist_ok=True)
        header.write_text("")
    for name in ("DataContainer.h", "DataContainer.cpp"):
        (folder / name).write_text(source(f"ramfs/{name}"))

    overlay = source("layers/attribute_overlay/attribute_overlay.cpp")
    (folder / "overlay.inc").write_text(
        between(overlay, "class AttributeEntry : public", "//\t#pragma mark")
        + between(overlay, "//\t#pragma mark AttributeEntry",
            "//\t#pragma mark - vnode ops"))
    cdda = source("cdda/kernel_interface.cpp")
    (folder / "cdda.inc").write_text(
        between(cdda, "class Attribute : public", "class Inode {")
        + between(cdda, "//\t#pragma mark - Attribute class",
            "bool\nAttribute::IsProtectedNamespace()"))

    binary = folder / "attribute-memory"
    status, output = run_compile([cxx, "-std=gnu++17", "-g", "-w", *sanitize,
        f"-I{folder / 'stand-ins'}", f"-I{folder}",
        str(QUALITY / "attribute-memory.cpp"), "-o", str(binary)], folder)
    if status != 0:
        print(output)
        result.fail("compile attribute-memory.cpp",
            "see the compiler error above")
        return
    for name in ("ramfs", "attribute_overlay", "cdda"):
        status, output = run_compile([str(binary), name], folder)
        if status == 0:
            result.passed.append(f"attributes in memory: {name}")
        else:
            print(output)
            result.fail(f"attributes in memory: {name}",
                output.strip().splitlines()[0] if output.strip()
                else f"exit status {status}")
