#!/usr/bin/env python3
"""Compare undefined libdrm symbols in a Mesa binary with the R5 libdrm exports."""
import os
import re
import subprocess
import sys
from pathlib import Path

# The folders, as in distro/mesa/r5-build-paths.sh.
SYSROOT = Path(os.environ.get("R5_SYSROOT", Path.home() / "r5os/r5-sysroot"))
BUILD = (Path(os.environ.get("R5_MESA_BUILD", Path.home() / "r5os/mesa-build"))
    / "mesa-26.3.2/build-radv")
LIBS = [
    SYSROOT / "lib/libdrm.so.2",
    SYSROOT / "lib/libdrm_amdgpu.so.1",
]
BINARIES = [
    BUILD / "src/amd/vulkan/libvulkan_radeon.so",
    BUILD / "src/gallium/targets/lavapipe/libvulkan_lvp.so",
    # ANV (Intel, step I3b of docs/design/INTEL-GPU-PLAN.md). It has no
    # libdrm library of its own: every i915 request goes through drmIoctl.
    BUILD / "src/intel/vulkan/libvulkan_intel.so",
]

# The R5 calls of the R5 DRM library (r5_translate.h, docs/LIBR5.md "The R5
# DRM library"). They are additive: one that shipped is never removed, so
# each must still be exported. app_server, the WSI and Zink load the
# sharing calls with dlsym, which nm -u does not show. r5_drm_render_node
# (the render node rule for every vendor, r5_gpu_node.h) since libdrm-r5 -2.
R5_EXPORTS = (
    "r5_drm_fd_to_token", "r5_drm_mark_set", "r5_drm_token_to_fd",
    "r5_drm_import_bytes", "r5_drm_mark_get", "r5_drm_import_size",
    "r5_bo_cpu_map", "r5_bo_cpu_unmap", "r5_drm_render_node",
    # libdrm_amdgpu.so itself calls it (haiku-lost-device.patch, -12)
    "r5_drm_file_lost",
)


def dynamic(path):
    text = subprocess.check_output(["nm", "-D", "--defined-only", str(path)], text=True)
    names = set()
    for line in text.splitlines():
        parts = line.split()
        if len(parts) >= 3:
            names.add(parts[-1])
    return names


def undefined(path):
    text = subprocess.check_output(["nm", "-D", "-u", str(path)], text=True)
    names = []
    for line in text.splitlines():
        parts = line.split()
        if parts:
            names.append(parts[-1])
    return names


# Haiku's libc names the syscall __ioctl. A direct ioctl() on the DRM fd is
# rejected. The only allowed request is SYNC_IOC_MERGE (0xc0303e03) on a
# sync-file descriptor: radv_amdgpu_winsys_cs_submit, wsi_create_sync_for_image_syncobj,
# and vk_drm_syncobj_copy_payloads merge two sync files. That fd is not the
# render node, and drmIoctl would not translate it.
ALLOWED_IOCTL = {0xC0303E03}
# One more known use, allowed only in the one function that makes it:
# R5_GPU_GET_INFO (R5_GPU_OP_BASE + 0 = 30479, r5_gpu.h) in the R5 WSI
# (distro/mesa/wsi/wsi_common_haiku.cpp, r5_gpu_available, since M10). It
# reads the R5_GPU_CAP_AVAILABLE bit to decide whether RADV may present.
# That is R5 code reading the R5 GPU interface directly, which is allowed.
# It is not a Linux DRM request, so drmIoctl has nothing to translate. The
# Lavapipe and ANV (I3c) builds carry the same WSI. The same number in any other
# function, and any other request, still fails.
ALLOWED_IOCTL_IN = {(30479, "_ZL16r5_gpu_availablev")}
REG_ALIAS = {
    "eax": "rax", "ebx": "rbx", "ecx": "rcx", "edx": "rdx",
    "esi": "rsi", "edi": "rdi", "ebp": "rbp", "esp": "rsp",
    "r8d": "r8", "r9d": "r9", "r10d": "r10", "r11d": "r11",
    "r12d": "r12", "r13d": "r13", "r14d": "r14", "r15d": "r15",
}


def canonical(name):
    return REG_ALIAS.get(name, name)


def ioctl_requests(binary):
    text = subprocess.check_output(["objdump", "-d", str(binary)], text=True, errors="replace")
    regs = {}
    found = []
    function = None
    imm = re.compile(r"mov\s+\$(0x[0-9a-f]+),%([a-z0-9]+)")
    copy = re.compile(r"mov\s+%([a-z0-9]+),%([a-z0-9]+)")
    for line in text.splitlines():
        header = re.search(r"<(.*)>:$", line)
        if header:
            regs = {}
            function = header.group(1)
            continue
        match = imm.search(line)
        if match:
            regs[canonical(match.group(2))] = int(match.group(1), 16)
            continue
        match = copy.search(line)
        if match:
            src = canonical(match.group(1))
            dst = canonical(match.group(2))
            if src in regs:
                regs[dst] = regs[src]
            else:
                regs.pop(dst, None)
            continue
        if "__ioctl@plt" in line:
            found.append((regs.get("rsi"), function))
            continue
        written = re.search(r",%([a-z0-9]+)\s*$", line)
        if written:
            regs.pop(canonical(written.group(1)), None)
    return found


def main():
    exports = set()
    for lib in LIBS:
        exports |= dynamic(lib)
    missing = [f"libdrm.so.2 {name}" for name in R5_EXPORTS if name not in exports]
    for binary in BINARIES:
        if not binary.exists():
            print(f"absent {binary}")
            continue
        for name in undefined(binary):
            if (name.startswith("drm") or name.startswith("amdgpu_")
                    or name.startswith("r5_drm_") or name.startswith("r5_bo_")):
                if name not in exports:
                    missing.append(f"{binary.name} {name}")
    ioctl_hits = []
    for binary in BINARIES:
        if not binary.exists():
            continue
        names = set(undefined(binary))
        if "ioctl" in names:
            ioctl_hits.append(f"{binary.name} ioctl")
        if "__ioctl" not in names:
            continue
        requests = ioctl_requests(binary)
        bad = [
            (request, function) for request, function in requests
            if request not in ALLOWED_IOCTL
            and (request, function) not in ALLOWED_IOCTL_IN
        ]
        if not requests or bad:
            ioctl_hits.append(f"{binary.name} __ioctl {bad or requests}")
    if ioctl_hits:
        print("ioctl")
        print("\n".join(ioctl_hits))
        print("Mesa drm_ioctl must call drmIoctl on Haiku.")
        print("Allowed: __ioctl for SYNC_IOC_MERGE, and R5_GPU_GET_INFO only in")
        print("the WSI's r5_gpu_available.")
        return 1
    radeon = BINARIES[0]
    if radeon.exists():
        names = set(undefined(radeon))
        for sym in ("r5_bo_cpu_map", "r5_bo_cpu_unmap"):
            if sym in names and sym not in exports:
                missing.append(f"{radeon.name} {sym}")
        # mmap stays for the shader cache (a file, not the render node).
        # DRM_AMDGPU_GEM_MMAP is 0xc0086441. That request must not remain.
        text = subprocess.check_output(["objdump", "-d", str(radeon)], text=True, errors="replace")
        if "0xc0086441" in text:
            print("gem mmap 0xc0086441 still in libvulkan_radeon.so")
            return 1
    # ANV: haiku-anv-intel-ioctl.patch makes intel_ioctl() call drmIoctl,
    # and haiku-anv-bo-cpu-map.patch maps buffers with r5_bo_cpu_map. If
    # either import is absent, a patch did not reach the build. A direct
    # ioctl would already have failed above.
    anv = BINARIES[2]
    if anv.exists():
        names = set(undefined(anv))
        for sym in ("drmIoctl", "r5_bo_cpu_map"):
            if sym not in names:
                print(f"{anv.name} does not import {sym}: an ANV patch is missing")
                return 1
        if "r5_bo_cpu_map" not in exports:
            missing.append(f"{anv.name} r5_bo_cpu_map")
    if missing:
        print("missing")
        print("\n".join(missing))
        return 1
    print("ok libdrm symbols")
    return 0


if __name__ == "__main__":
    sys.exit(main())
