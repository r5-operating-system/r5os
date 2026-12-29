#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Symbols that packages import and our built system libraries do not have.

A package from HaikuPorts was built against Haiku. When a Haiku sync hides or
renames a symbol, such a program no longer starts ("Missing symbol"). Run this
after a sync and a build, in WSL:

    python3 scripts/check-package-symbols.py ~/r5os/haiku/generated.x86_64

It only reads: every package is decompressed in memory. MISSING is an import
that names one of our libraries (its symbol version) which does not export it:
ours to fix. NOBODY is an import without a version that no library or package
here exports: mostly a package that is not in download/, but look at it. Weak
imports may be missing and are left out. Exit code 1 with a MISSING or a
package that cannot be read, 2 when nothing could be compared.

Limits: 64-bit little endian only; it does not see symbols looked up by name
at run time (get_image_symbol()), and it says nothing about a changed class
or struct behind the same name.
"""

import argparse
import ctypes
import ctypes.util
import glob
import os
import struct
import sys
import zlib
from concurrent.futures import ProcessPoolExecutor

HPKG = struct.Struct(">IHHQHHIQQ")
SECTION = struct.Struct("<IIQQQQIIQQ")
SYMBOL = struct.Struct("<IBBHQQ")
SHT_DYNAMIC, SHT_DYNSYM = 6, 11
SHT_VERNEED, SHT_VERSYM = 0x6ffffffe, 0x6fffffff
DT_SONAME = 14


def zstd():
    lib = ctypes.CDLL(ctypes.util.find_library("zstd") or "libzstd.so.1")
    lib.ZSTD_decompress.restype = ctypes.c_size_t
    lib.ZSTD_decompress.argtypes = [ctypes.c_char_p, ctypes.c_size_t,
        ctypes.c_char_p, ctypes.c_size_t]

    def decompress(data, size):
        out = ctypes.create_string_buffer(size)
        if lib.ZSTD_decompress(out, size, data, len(data)) != size:
            raise ValueError("bad zstd chunk")
        return out.raw
    return decompress


def package_heap(path):
    """The uncompressed heap of an .hpkg: the contents of its files, each in
    one piece (headers/os/package/hpkg, PackageFileHeapReader.cpp)."""
    with open(path, "rb") as f:
        data = f.read()
    (magic, header_size, version, _, _, compression, chunk_size, packed,
        size) = HPKG.unpack_from(data)
    if magic != 0x68706b67 or version != 2:
        raise ValueError("not a version 2 hpkg")
    if compression == 0:
        return data[header_size:header_size + size]
    unpack = zstd() if compression == 2 else (
        lambda chunk, _: zlib.decompress(chunk))
    count = (size + chunk_size - 1) // chunk_size
    table = header_size + packed - (count - 1) * 2
    sizes = [n + 1 for n in struct.unpack_from(">%dH" % (count - 1), data,
        table)]
    sizes.append(packed - (count - 1) * 2 - sum(sizes))
    out = []
    offset = header_size
    for index, length in enumerate(sizes):
        want = min(chunk_size, size - index * chunk_size)
        chunk = data[offset:offset + length]
        out.append(chunk if length == want else unpack(chunk, want))
        offset += length
    return b"".join(out)


def text(data, offset):
    return data[offset:data.find(b"\0", offset)].decode("utf-8", "replace")


def read_elf(data, base):
    """(soname, exports, imports) of the ELF file at base, or None. An import
    is (symbol, library its version names or None)."""
    if data[base + 4:base + 7] != b"\2\1\1":
        return None
    kind, = struct.unpack_from("<H", data, base + 16)
    offset, = struct.unpack_from("<Q", data, base + 40)
    entry, count = struct.unpack_from("<HH", data, base + 58)
    if kind not in (2, 3) or entry != 64 or offset == 0 \
            or base + offset + count * 64 > len(data):
        return None
    sections = [SECTION.unpack_from(data, base + offset + i * 64)
        for i in range(count)]
    soname, versions, version_table, symbols = None, {}, None, None
    for section in sections:
        kind, start = section[1], base + section[4]
        if kind == SHT_DYNSYM:
            symbols = section
        elif kind == SHT_VERSYM:
            version_table = struct.unpack_from("<%dH" % (section[5] // 2),
                data, start)
        elif kind == SHT_DYNAMIC:
            strings = base + sections[section[6]][4]
            for tag, value in struct.iter_unpack("<qQ",
                    data[start:start + section[5]]):
                if tag == DT_SONAME:
                    soname = text(data, strings + value)
        elif kind == SHT_VERNEED:
            strings = base + sections[section[6]][4]
            while True:
                _, number, name, aux, following = struct.unpack_from(
                    "<HHIII", data, start)
                library, position = text(data, strings + name), start + aux
                for _ in range(number):
                    _, _, other, _, step = struct.unpack_from("<IHHII", data,
                        position)
                    versions[other & 0x7fff] = library
                    position += step
                if following == 0:
                    break
                start += following
    if symbols is None:
        return None
    strings = base + sections[symbols[6]][4]
    start = base + symbols[4]
    exports, imports = set(), set()
    for index, (name, info, _, where, _, _) in enumerate(SYMBOL.iter_unpack(
            data[start:start + symbols[5]])):
        binding = info >> 4
        if name == 0 or binding == 0:
            continue
        if where != 0:
            exports.add(text(data, strings + name))
        elif binding == 1:
            version = version_table[index] & 0x7fff if version_table else 0
            imports.add((text(data, strings + name), versions.get(version)))
    return soname, exports, imports


def read_package(path):
    try:
        heap = package_heap(path)
    except (ValueError, struct.error, zlib.error) as error:
        return path, str(error), []
    files = []
    position = heap.find(b"\x7fELF")
    while position >= 0:
        try:
            elf = read_elf(heap, position)
        except (struct.error, IndexError):
            elf = None
        if elf is not None:
            files.append(elf)
        position = heap.find(b"\x7fELF", position + 4)
    return path, None, files


def base_name(soname):
    """libbe.so.1 and libbe.so are the same library."""
    return soname.split(".so")[0] if soname else None


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("generated", help="the generated.<arch> directory")
    parser.add_argument("packages", nargs="*",
        help="packages to check (default: all in download/)")
    args = parser.parse_args()

    libraries = {}
    pattern = os.path.join(args.generated, "objects/haiku/*/release/**/lib*.so")
    for path in glob.glob(pattern, recursive=True):
        with open(path, "rb") as f:
            data = f.read()
        elf = read_elf(data, 0) if data[:4] == b"\x7fELF" else None
        if elf is not None and "libroot_debug" not in path:
            name = base_name(elf[0] or os.path.basename(path))
            libraries.setdefault(name, set()).update(elf[1])
    packages = args.packages or sorted(path for path in glob.glob(
            os.path.join(args.generated, "download/*.hpkg"))
        if not path.endswith("-any.hpkg") and "_devel-" not in path
            and os.path.getsize(path) > 0)
    if "libbe" not in libraries or "libroot" not in libraries or not packages:
        print("no built libbe and libroot, or no packages, in "
            + args.generated)
        return 2

    with ProcessPoolExecutor(max_workers=min(4, os.cpu_count() or 1)) as pool:
        results = list(pool.map(read_package, packages))

    everything = set().union(*libraries.values())
    for _, _, files in results:
        for _, exports, _ in files:
            everything |= exports
    checked = missing = nobody = unread = 0
    for path, error, files in results:
        if error is not None:
            print("UNREAD %s: %s" % (os.path.basename(path), error))
            unread += 1
            continue
        wanted = set().union(*(imports for _, _, imports in files)) \
            if files else set()
        checked += len(wanted)
        for symbol, library in sorted(wanted, key=str):
            known = libraries.get(base_name(library))
            if symbol in (known if known is not None else everything):
                continue
            if known is None and library is not None:
                continue
            if known is None:
                nobody += 1
                print("NOBODY %s: %s" % (os.path.basename(path), symbol))
            else:
                missing += 1
                print("MISSING %s: %s from %s%s" % (os.path.basename(path),
                    symbol, library,
                    " (another file has it)" if symbol in everything else ""))
    print("%d libraries, %d packages, %d imports: %d MISSING, %d NOBODY, "
        "%d not read" % (len(libraries), len(results), checked, missing,
        nobody, unread))
    return 2 if checked == 0 else 1 if missing or unread else 0


if __name__ == "__main__":
    sys.exit(main())
