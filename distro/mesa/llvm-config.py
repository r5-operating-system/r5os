#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""llvm-config for the Mesa cross build.

The HaikuPorts llvm-config is a Haiku program and does not run on the build
machine. setup-llvm.sh installs this file as mesa-build/bin/llvm-config and
fills in @VERSION@ and @PREFIX@ (the unpacked HaikuPorts packages). Mesa asks
for the bitreader component when the amd Vulkan driver is enabled; the shared
libLLVM.so contains every component listed here.
"""
import sys

version = "@VERSION@"
root = "@PREFIX@"
inc = root + "/develop/headers"
lib = root + "/develop/lib"
parts = []
for a in sys.argv[1:]:
    if a == "--version":
        parts.append(version)
    elif a == "--includedir":
        parts.append(inc)
    elif a == "--libdir":
        parts.append(lib)
    elif a == "--cmakedir":
        parts.append(lib + "/cmake/llvm")
    elif a == "--prefix":
        parts.append(root)
    elif a == "--bindir":
        parts.append(root + "/bin")
    elif a in ("--ldflags",):
        parts.append("-L" + lib)
    elif a in ("--cxxflags", "--cflags", "--cppflags"):
        parts.append("-I" + inc)
    elif a == "--system-libs":
        parts.append("-lroot -lnetwork")
    elif a == "--libs":
        # A full path, so the linker cannot take another libLLVM.so
        # from a -L directory of some other dependency.
        parts.append(lib + "/libLLVM.so")
    elif a == "--libnames":
        parts.append("libLLVM.so")
    elif a == "--libfiles":
        parts.append(lib + "/libLLVM.so")
    elif a == "--has-rtti":
        parts.append("YES")
    elif a == "--shared-mode":
        parts.append("shared")
    elif a == "--components":
        parts.append("bitreader bitwriter core engine executionengine instcombine mcdisassembler mcjit native scalaropts transformutils coroutines lto analysis ipo mc support target x86 amdgpu aarch64 arm")
    elif a == "--targets-built":
        parts.append("X86 AMDGPU AArch64 ARM")
    elif a == "--host-target":
        parts.append("x86_64-unknown-haiku")
    elif a.startswith("--"):
        pass
print(" ".join(parts))
