#!/usr/bin/env python3
"""Pack the R5 libdrm, RADV, ANV, Lavapipe, and the EGL library that contains Zink."""
import os
import shutil
import subprocess
from pathlib import Path

# The folders, as in distro/mesa/r5-build-paths.sh: each can be set from the
# environment; the defaults are the shared WSL folders.
HAIKU = Path(os.environ.get("R5_HAIKU", Path.home() / "r5os/haiku"))
PKG = HAIKU / "generated.x86_64/objects/linux/x86_64/release/tools/package/package"
STRIP = HAIKU / "generated.x86_64/cross-tools-x86_64/bin/x86_64-unknown-haiku-strip"
OUT = Path(__file__).resolve().parents[1] / "distro/packages/x86_64"
SYS = Path(os.environ.get("R5_SYSROOT", Path.home() / "r5os/r5-sysroot")) / "lib"
# Mesa 26.3.2, libdrm 2.4.134, LLVM 23 (#5248). The library version in the
# file names is libdrm's third version number.
MESA_VERSION = "26.3.2"
# Mesa -6: main's -5 (the Vulkan window wait, G5) plus the Intel work:
# the ANV view surface, the WSI and EGL read the settings of the render
# node's driver (#5335), the ANV import size and the sync-file present
# (#5444, #5445, #5447). libdrm -2: the Intel front end of I3a and the
# sync-file calls. libdrm -3: built as a release (-O2, no asserts;
# GPU performance audit round 1, finding D1). libdrm -4: fewer kernel
# calls (round 1, P4: D4, D6, D7). libdrm -5: GPU interface 2 (K14,
# docs/design/GPU-SUBMIT-QUEUE.md).
# libdrm -6: sync-file waits always ask the kernel (#5585).
# Mesa -9: the WSI offers premultiplied alpha, so a Vulkan view on glass
# lets the window's glass show through (#5613).
# Mesa -10 and libdrm -7: the WSI settings and acquire fixes and the
# r5_translate.c fix of the GPU stack review, round 1 (#5634).
# Mesa -11 and libdrm -8: the libdrm-r5 device lookup and share fd
# fixes and the Mesa CPU map patch of the GPU stack review, round 2
# (#5634).
# libdrm -10: timeline syncobj point 0 is binary and WAIT_CS takes an
# absolute timeout with ~0 as infinite (#5630). Mesa -12 and libdrm -9:
# libdrm-r5 stand-in fds are pipes, found by inode (#5642).
# libdrm -11: the Intel front end waits for every program that uses a
# shared buffer (#5586).
# libdrm -12: a new device does not share an open file that a GPU reset
# lost, so app_server's restart stays on the GPU (#5907).
# Mesa -13: a Vulkan view has the size of its pixels when the desktop is
# drawn larger (#5934).
# libdrm -13: the Intel front end says that a part of a buffer can be
# mapped, so ANV puts small buffers together (#6383), and HUC_STATUS says
# whether the firmware for H.265 runs (#6428).
# Mesa -14: the decoders of H.264 and H.265 (#6278), a late picture is kept
# (#6316), and ANV goes on when the kernel refuses memory.
# Mesa -15: ANV offers video when the kernel names a video engine, without
# ANV_DEBUG=video-decode.
# libdrm -14: r5_gpu_info and r5_gpu_read_reg are 8 bytes longer, so an older
# library has no use of a card with this kernel (#6400); what AMD's cards of
# other kinds need (#6400) and the names of their video engines (#6483); and
# the front end for Intel's driver xe (#6492).
# Mesa -16: ANV on the cards of Intel's driver xe (haiku-anv-xe.patch, #6492),
# and a copy between two buffers keeps the cache that the kernel chose, so the
# screen has no streaks (haiku-anv-copy-buffer.patch, #6496).
# RADV has no change: it offers video by itself when the kernel names an engine.
# Mesa -17: a shader that writes into a buffer from outside keeps out of the L3
# on Intel (haiku-anv-outside-write.patch, #5649, #6493).
# Mesa -18: an OpenGL window's visual is cleared before it is filled in
# (haiku-egl-visual.patch, #3968).
MESA_REVISION = "18"
LIBDRM_VERSION = "2.4.134"
LIBDRM_REVISION = "14"
LLVM_MAJOR = "23"
# VK_HEADER_VERSION of Mesa 26.3.2 include/vulkan/vulkan_core.h.
VULKAN_API = "1.4.363"
RADV = (Path(os.environ.get("R5_MESA_BUILD", Path.home() / "r5os/mesa-build"))
    / f"mesa-{MESA_VERSION}/build-radv")
IDS = (Path(os.environ.get("R5_SRC_THIRD", Path.home() / "r5os/src-third"))
    / f"libdrm-{LIBDRM_VERSION}/data/amdgpu.ids")
STAGE = Path(os.environ.get("R5_PKG_STAGE", "/tmp/r5-gpu-pkg"))
# The package tool's RUNPATH names the tree it was built in. A copy in an
# own R5_HAIKU finds its libraries next to it; the shared tree is unchanged.
PKG_ENV = dict(os.environ)
if "R5_HAIKU" in os.environ:
    PKG_ENV["LD_LIBRARY_PATH"] = str(HAIKU / "generated.x86_64/objects/linux/lib")


def drop_build_path(path):
    """A shipped file must not name the build machine. RPATH is rewritten to the system lib directory."""
    data = bytearray(path.read_bytes())
    needle = os.fsencode(Path.home())
    start = 0
    while True:
        index = data.find(needle, start)
        if index < 0:
            break
        end = data.find(b"\x00", index)
        if end < 0:
            raise SystemExit(f"unterminated build path in {path}")
        replacement = b"/boot/system/lib"
        if end - index < len(replacement):
            raise SystemExit(f"build path is shorter than the system path in {path}")
        data[index:index + len(replacement)] = replacement
        data[index + len(replacement):end] = b"\x00" * (end - index - len(replacement))
        start = end
    path.write_bytes(data)


def ship(src, dest, symbols=False):
    """symbols keeps the symbol table (only the debug sections go): Haiku's
    profile and Debugger read function names from the file, and without it
    a stripped driver shows only its few exported calls. X1 boot 54: ANV,
    about 1.1 MB more (27.4 MB stripped, 28.6 MB with symbols)."""
    shutil.copy2(src, dest)
    strip = "--strip-debug" if symbols else "--strip-unneeded"
    subprocess.check_call([str(STRIP), strip, str(dest)])
    drop_build_path(dest)


def info(path, text):
    path.write_text(text)


def create(root, dest):
    dest.parent.mkdir(parents=True, exist_ok=True)
    if dest.exists():
        dest.unlink()
    subprocess.check_call([str(PKG), "create", "-C", str(root), str(dest)],
        env=PKG_ENV)
    print("created", dest)


def libdrm():
    root = STAGE / "libdrm"
    shutil.rmtree(root, ignore_errors=True)
    lib = root / "lib"
    lib.mkdir(parents=True)
    minor = LIBDRM_VERSION.split(".")[2]
    drm = f"libdrm.so.2.{minor}.0"
    amd = f"libdrm_amdgpu.so.1.{minor}.0"
    for name in (drm, amd):
        ship(SYS / name, lib / name)
    data = root / "data" / "libdrm"
    data.mkdir(parents=True)
    shutil.copy2(IDS, data / "amdgpu.ids")
    (lib / "libdrm.so.2").symlink_to(drm)
    (lib / "libdrm_amdgpu.so.1").symlink_to(amd)
    info(root / ".PackageInfo", f"""name\t\t\tlibdrm
version\t\t\t{LIBDRM_VERSION}-{LIBDRM_REVISION}
architecture\t\tx86_64
summary\t\t\t"R5 libdrm for the AMD render node"
description\t\t"Translates AMDGPU ioctls onto the R5 GPU interface."
packager\t\t"R5OS <r5os@localhost>"
vendor\t\t\t"R5OS"
copyrights\t\t"1999 Precision Insight, Inc."
licenses\t\t"MIT"
provides {{
\tlibdrm = {LIBDRM_VERSION}
\tlib:libdrm.so.2 = {LIBDRM_VERSION}
\tlib:libdrm_amdgpu.so.1 = {LIBDRM_VERSION}
}}
requires {{
\thaiku >= r1~beta5_hrev57937_5-1
}}
""")
    create(root, OUT / f"libdrm-{LIBDRM_VERSION}-{LIBDRM_REVISION}-x86_64.hpkg")


def radv():
    root = STAGE / "radv"
    shutil.rmtree(root, ignore_errors=True)
    lib = root / "lib"
    icd = root / "add-ons/vulkan/icd.d"
    lib.mkdir(parents=True)
    icd.mkdir(parents=True)
    ship(RADV / "src/amd/vulkan/libvulkan_radeon.so", lib / "libvulkan_radeon.so")
    (icd / "radeon_icd.json").write_text(
        "{\n"
        '\t"file_format_version": "1.0.0",\n'
        '\t"ICD": {\n'
        '\t\t"library_path": "/boot/system/lib/libvulkan_radeon.so",\n'
        f'\t\t"api_version": "{VULKAN_API}"\n'
        "\t}\n"
        "}\n"
    )
    info(root / ".PackageInfo", f"""name\t\t\tmesa_radv
version\t\t\t{MESA_VERSION}-{MESA_REVISION}
architecture\t\tx86_64
summary\t\t\t"Mesa RADV Vulkan driver"
description\t\t"AMD Vulkan driver. The loader uses it when the render node is present. Lavapipe stays installed."
packager\t\t"R5OS <r5os@localhost>"
vendor\t\t\t"R5OS"
copyrights\t\t"1999-2026 Brian Paul and others"
licenses\t\t"MIT"
provides {{
\tmesa_radv = {MESA_VERSION}
}}
requires {{
\thaiku >= r1~beta5_hrev57937_5-1
\tlib:libdrm.so.2
\tlib:libdrm_amdgpu.so.1
\tlib:libllvm_{LLVM_MAJOR} >= {LLVM_MAJOR}
\tlib:libz >= 1.3.1
}}
""")
    create(root, OUT / f"mesa_radv-{MESA_VERSION}-{MESA_REVISION}-x86_64.hpkg")


def anv():
    """ANV, the Intel Vulkan driver (step I3b of docs/design/INTEL-GPU-PLAN.md).

    Without an Intel render node it reports no device, as RADV does without
    AMD, and the loader goes on to the other ICDs.
    """
    root = STAGE / "anv"
    shutil.rmtree(root, ignore_errors=True)
    lib = root / "lib"
    icd = root / "add-ons/vulkan/icd.d"
    lib.mkdir(parents=True)
    icd.mkdir(parents=True)
    ship(RADV / "src/intel/vulkan/libvulkan_intel.so", lib / "libvulkan_intel.so",
        symbols=True)
    (icd / "intel_icd.json").write_text(
        "{\n"
        '\t"file_format_version": "1.0.0",\n'
        '\t"ICD": {\n'
        '\t\t"library_path": "/boot/system/lib/libvulkan_intel.so",\n'
        f'\t\t"api_version": "{VULKAN_API}"\n'
        "\t}\n"
        "}\n"
    )
    info(root / ".PackageInfo", f"""name\t\t\tmesa_anv
version\t\t\t{MESA_VERSION}-{MESA_REVISION}
architecture\t\tx86_64
summary\t\t\t"Mesa ANV Vulkan driver"
description\t\t"Intel Vulkan driver. The loader uses it when an Intel render node is present. Lavapipe stays installed."
packager\t\t"R5OS <r5os@localhost>"
vendor\t\t\t"R5OS"
copyrights\t\t"1999-2026 Brian Paul and others"
licenses\t\t"MIT"
provides {{
\tmesa_anv = {MESA_VERSION}
}}
requires {{
\thaiku >= r1~beta5_hrev57937_5-1
\tlib:libdrm.so.2
\tlibdrm >= {LIBDRM_VERSION}-{LIBDRM_REVISION}
\tlib:libz >= 1.3.1
}}
""")
    create(root, OUT / f"mesa_anv-{MESA_VERSION}-{MESA_REVISION}-x86_64.hpkg")


def lavapipe():
    """Lavapipe, made new from the build (until 25.3.6 a repack of -1)."""
    root = STAGE / "lavapipe"
    shutil.rmtree(root, ignore_errors=True)
    lib = root / "lib"
    icd = root / "add-ons/vulkan/icd.d"
    lib.mkdir(parents=True)
    icd.mkdir(parents=True)
    ship(RADV / "src/gallium/targets/lavapipe/libvulkan_lvp.so", lib / "libvulkan_lvp.so")
    (icd / "lvp_icd.json").write_text(
        "{\n"
        '    "file_format_version": "1.0.1",\n'
        '    "ICD": {\n'
        f'        "api_version": "{VULKAN_API}",\n'
        '        "library_arch": "64",\n'
        '        "library_path": "/boot/system/lib/libvulkan_lvp.so"\n'
        "    }\n"
        "}\n"
    )
    info(root / ".PackageInfo", f"""name\t\t\tmesa_lavapipe
version\t\t\t{MESA_VERSION}-{MESA_REVISION}
architecture\t\tx86_64
summary\t\t\t"Mesa Lavapipe software Vulkan driver"
description\t\t"Software Vulkan ICD. The Haiku loader reads add-ons/vulkan/icd.d. libvulkan_lvp.so stays in lib."
packager\t\t"R5OS <r5os@localhost>"
vendor\t\t\t"R5OS"
licenses {{
\t"MIT"
}}
copyrights {{
\t"1999-2026 Brian Paul and others"
\t"2026 R5OS Contributors"
}}
provides {{
\tmesa_lavapipe = {MESA_VERSION}
}}
requires {{
\thaiku >= r1~beta5_hrev57937_5-1
\tmesa == {MESA_VERSION}
\tlib:libllvm_{LLVM_MAJOR} >= {LLVM_MAJOR}
\tlib:libz >= 1.3.1
\tlib:libexpat >= 1.9.2
}}
""")
    create(root, OUT / f"mesa_lavapipe-{MESA_VERSION}-{MESA_REVISION}-x86_64.hpkg")


def zink():
    root = STAGE / "zink"
    shutil.rmtree(root, ignore_errors=True)
    vendor = root / "add-ons/opengl/egl_vendor.d"
    vendor.mkdir(parents=True)
    src = RADV / "src/egl/libEGL_mesa.so.0.0.0"
    ship(src, vendor / "libEGL_mesa.so.0.0.0")
    (vendor / "libEGL_mesa.so.0").symlink_to("libEGL_mesa.so.0.0.0")
    (vendor / "libEGL_mesa.so").symlink_to("libEGL_mesa.so.0")
    (vendor / "50_mesa.json").write_text(
        "{\n"
        '\t"file_format_version" : "1.0.0",\n'
        '\t"ICD" : {\n'
        '\t\t"library_path" : "./libEGL_mesa.so.0"\n'
        "\t}\n"
        "}\n"
    )
    info(root / ".PackageInfo", f"""name\t\t\tmesa
version\t\t\t{MESA_VERSION}-{MESA_REVISION}
architecture\t\tx86_64
summary\t\t\t"Mesa EGL with llvmpipe and Zink"
description\t\t"EGL vendor for libglvnd. Zink when the GPU is available, llvmpipe otherwise. gpu_opengl false in the radeon_hd settings turns Zink off. GALLIUM_DRIVER=zink selects Zink."
packager\t\t"R5OS <r5os@localhost>"
vendor\t\t\t"R5OS"
copyrights\t\t"1999-2026 Brian Paul and others"
licenses\t\t"MIT"
provides {{
\tmesa = {MESA_VERSION}
\tmesa_zink = {MESA_VERSION}
\tmesa_eglvnd = {MESA_VERSION}
}}
requires {{
\thaiku >= r1~beta5_hrev57937_5-1
\tlib:libllvm_{LLVM_MAJOR} >= {LLVM_MAJOR}
\tlib:libz >= 1.3.1
\tlib:libdrm.so.2
\tlib:libexpat >= 1
\tlib:libstdc++ >= 6
\tvulkan_loader >= 1.4.367
}}
""")
    create(root, OUT / f"mesa-{MESA_VERSION}-{MESA_REVISION}-x86_64.hpkg")


if __name__ == "__main__":
    import sys
    # "mesa" packs the four Mesa packages (build-radv.sh). No argument
    # packs all.
    if sys.argv[1:] == ["mesa"]:
        radv()
        anv()
        lavapipe()
        zink()
    # I3b: only ANV, so the published RADV, Lavapipe and EGL packages keep
    # their contents under their names.
    elif sys.argv[1:] == ["anv"]:
        anv()
    # M11 step 3b: only the R5 libdrm (its sharing calls).
    elif sys.argv[1:] == ["libdrm"]:
        libdrm()
    else:
        libdrm()
        radv()
        anv()
        lavapipe()
        zink()
