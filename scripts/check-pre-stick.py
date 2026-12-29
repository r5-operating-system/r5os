#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5OS Contributors
# SPDX-License-Identifier: MIT
"""Fail if an anyboot was built from a different tree than this branch.

The shared Haiku tree can still hold another branch's overlay. This compares
the radeon sources, the Login sources, and the built programs, and stops on
the first mismatch (and, for M11, "--paper" runs only the line and the
settings checks below, before an image exists):

- every radeon source at this commit, the worktree, and the Haiku tree
- every Login source apply-login.py copies, the same three ways
- the built r5-gpu-selftest, radeon_hd, app_server and Login against the image
- check.sh and boot2.sh in the image against this commit

write-stick.py runs this before it writes. A mix exits 1.
"""

from __future__ import annotations

import ast
import hashlib
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
HAIKU = "/home/nickr/r5os/haiku"
GENERATED = f"{HAIKU}/generated.x86_64"
BFS = f"{GENERATED}/objects/linux/x86_64/release/tools/bfs_shell/bfs_shell"
PKG = f"{GENERATED}/objects/linux/x86_64/release/tools/package/package"
OFFSET = "6291456"

PACKAGES = (
    "mesa_lavapipe-26.3.2-15-x86_64.hpkg",
    "mesa_radv-26.3.2-15-x86_64.hpkg",
    "mesa_anv-26.3.2-15-x86_64.hpkg",
    "vulkan_loader-1.4.367-5-x86_64.hpkg",
    "vulkan_tools-1.4.367-2-x86_64.hpkg",
    "vulkanteapot-1.0.0-9-x86_64.hpkg",
)

def _first_line(path: Path) -> str:
    for line in path.read_text(encoding="utf-8").splitlines():
        line = line.strip()
        if line and not line.startswith("#"):
            return line
    raise SystemExit(f"{path} is empty")


# The system package as PackageRules names it from HAIKU_REVISION
# (scripts/r5-version.sh --revision, with "-" and "+" turned into "_").
_REVISION = "r5_{}_{}".format(_first_line(ROOT / "distro" / "BUILD"),
    _first_line(ROOT / "distro" / "VERSION")).replace("-", "_").replace("+", "_")
HAIKU_PKG = f"haiku-r1~beta6_{_REVISION}-1-x86_64.hpkg"
BUILT = {
    "r5-gpu-selftest": (
        f"{GENERATED}/objects/haiku/x86_64/release/bin/r5-gpu-selftest/r5-gpu-selftest",
        "bin/r5-gpu-selftest",
    ),
    "radeon_hd": (
        f"{GENERATED}/objects/haiku/x86_64/release/add-ons/kernel/drivers/graphics/radeon_hd/radeon_hd",
        "add-ons/kernel/drivers/dev/graphics/radeon_hd",
    ),
    "intel_gpu": (
        f"{GENERATED}/objects/haiku/x86_64/release/add-ons/kernel/drivers/graphics/intel_gpu/intel_gpu",
        "add-ons/kernel/drivers/dev/graphics/intel_gpu",
    ),
    "app_server": (
        f"{GENERATED}/objects/haiku/x86_64/release/servers/app/app_server",
        "servers/app_server",
    ),
    "Login": (
        f"{GENERATED}/objects/haiku/x86_64/release/apps/login/Login",
        "apps/Login",
    ),
}

# Haiku path, worktree path. apply-login.py copies these into src/apps/login.
LOGIN_SOURCES = (
    ("src/apps/login/DesktopWindow.cpp", "distro/login/DesktopWindow.cpp"),
    ("src/apps/login/DesktopWindow.h", "distro/login/DesktopWindow.h"),
    ("src/apps/login/Jamfile", "distro/login/Jamfile"),
    ("src/apps/login/Login.rdef", "distro/login/Login.rdef"),
    ("src/apps/login/LockWindow.cpp", "distro/login/LockWindow.cpp"),
    ("src/apps/login/LockWindow.h", "distro/login/LockWindow.h"),
    ("src/apps/login/LoginApp.cpp", "distro/login/LoginApp.cpp"),
    ("src/apps/login/LoginApp.h", "distro/login/LoginApp.h"),
    ("src/apps/login/LoginView.cpp", "distro/login/LoginView.cpp"),
    ("src/apps/login/LoginView.h", "distro/login/LoginView.h"),
    ("src/apps/login/LoginWindow.cpp", "distro/login/LoginWindow.cpp"),
    ("src/apps/login/LoginWindow.h", "distro/login/LoginWindow.h"),
    ("src/apps/login/R5Desktop.cpp", "distro/login/R5Desktop.cpp"),
    ("src/apps/login/SessionLog.h", "distro/login/SessionLog.h"),
    ("src/apps/login/SignInClock.cpp", "distro/login/SignInClock.cpp"),
    ("src/apps/login/SignInClock.h", "distro/login/SignInClock.h"),
    ("src/apps/login/TrayApp.cpp", "distro/login/TrayApp.cpp"),
    ("src/apps/login/main.cpp", "distro/login/main.cpp"),
    ("src/apps/login/AccountAdmin.cpp", "distro/users/AccountAdmin.cpp"),
    ("src/apps/login/AccountAdmin.h", "distro/users/AccountAdmin.h"),
    ("src/apps/login/HomeLock.cpp", "distro/users/HomeLock.cpp"),
    ("src/apps/login/HomeLock.h", "distro/users/HomeLock.h"),
    ("src/apps/login/MimeDatabaseConversion.cpp", "distro/users/MimeDatabaseConversion.cpp"),
    ("src/apps/login/MimeDatabaseConversion.h", "distro/users/MimeDatabaseConversion.h"),
    ("src/apps/login/ShippedIcons.h", "distro/users/ShippedIcons.h"),
)

SCRIPTS = {
    "check.sh": "distro/graphics/boot/check.sh",
    "boot2.sh": "distro/graphics/boot/boot2.sh",
    "m8-run": "distro/graphics/boot/m8-run",
    "m8-boot2": "distro/graphics/boot/m8-boot2",
    "m8-show": "distro/graphics/boot/m8-show",
    "check": "distro/graphics/boot/check",
    "boot-next": "distro/graphics/boot/boot-next",
    "check-user": "distro/graphics/boot/check-user",
    "m11-vulkan": "distro/graphics/boot/m11-vulkan",
    "m11-scroll": "distro/graphics/boot/m11-scroll",
    "m12-measure": "distro/graphics/boot/m12-measure",
    "m12-scenario": "distro/graphics/boot/m12-scenario",
    "m13-measure": "distro/graphics/boot/m13-measure",
    "gpu-profile": "distro/graphics/boot/gpu-profile",
}

# Files planted in /boot/home (plant-m8-stick.sh, M8). The M10 stick runs
# check, boot-next and check-user from /boot/system/non-packaged/bin, so
# nothing is planted.
HOME = ()

STRINGS = (b"gpu_isolation_test", b"window vkcube")

# M11 stick (generated/gpu-m11/BRIEF.md, "Stick (step 6)"). Every line the
# M11 part of check looks for: the pattern as check has it, and the text
# and the source file that print it.
COMPOSITOR = "distro/app_server/Compositor.cpp"
COMPOSITOR_VULKAN = "distro/app_server/CompositorVulkan.cpp"
COMPOSITOR_ANIM = "distro/app_server/CompositorAnimations.cpp"
COMPOSITOR_SHARE = "distro/app_server/CompositorShare.cpp"
KERNEL = "distro/graphics/src/add-ons/kernel/drivers/graphics/r5gpu/r5_gpu_core.cpp"
# Since step I2a of the Intel GPU plan the core prints with gpu_dprintf(),
# which puts the vendor driver's prefix in front; the AMD backend's prefix
# is "radeon_hd", so the log lines are the same as before.
AMD_BACKEND = "distro/graphics/src/add-ons/kernel/drivers/graphics/radeon_hd/r5_gpu.cpp"
SHARE = "distro/graphics/src/bin/r5-share-check/r5-share-check.cpp"
M11_LINES = (
    ("decorator: r5 loaded", "decorator: r5 loaded",
     "distro/desktop/src/add-ons/decorators/R5Decorator/R5DecoratorAddOn.cpp"),
    ("radeon_hd: gpu available", 'gpu_dprintf("gpu available', KERNEL),
    ("radeon_hd: gpu available", 'return "radeon_hd";', AMD_BACKEND),
    ("radeon_hd: bo domain .* snooped 1", "bytes %llu snooped %d", KERNEL),
    ("radeon_hd: gpu hang ring", 'gpu_dprintf("gpu hang ring', KERNEL),
    ("radeon_hd: gpu reset mode2 ok", 'gpu_dprintf("gpu reset mode2 %s', KERNEL),
    ("radeon_hd: gpu selftest after reset ok", "gpu selftest after reset", KERNEL),
    ("gpu off until reboot", "gpu off until reboot", KERNEL),
    ("gpu lost", "gpu lost", KERNEL),
    ("gpu lost watchdog", '"gpu lost watchdog"', KERNEL),
    ("app_server: gpu compositor on radv", "gpu compositor on %s (%s)", COMPOSITOR),
    ("app_server: gpu compositor on radv", 'return "radv";', "distro/app_server/GPUNode.cpp"),
    ("app_server: gpu compositor on lavapipe: forced", "gpu compositor on lavapipe: %s",
     COMPOSITOR),
    ("app_server: gpu compositor off", "gpu compositor off: %s", COMPOSITOR),
    ("gpu compositor off: forced failure", '"forced failure"', COMPOSITOR),
    ("app_server: gpu compositor restarted after reset",
     "gpu compositor restarted after reset", COMPOSITOR),
    ("app_server: compose compare ok", "compose compare ok", COMPOSITOR),
    ("compose compare MISMATCH", "compose compare MISMATCH", COMPOSITOR),
    ("app_server: compose median [0-9]+ us cpu [0-9]+ ms per 10 s", "compose median %",
     COMPOSITOR),
    ("compose effects shadow on frosted on", "compose effects shadow %s frosted %s",
     COMPOSITOR),
    ("app_server: window memory [0-9]+ MB", "window memory %", COMPOSITOR),
    ("app_server: window memory type", "window memory type %", COMPOSITOR_VULKAN),
    ("app_server: window buffer write fill", "window buffer write fill %", COMPOSITOR_VULKAN),
    ("zero-copy on", "\" zero-copy on\"", COMPOSITOR_SHARE),
    ("zero-copy off: setting", '"setting"', COMPOSITOR_SHARE),
    ("zero-copy off: lavapipe", '"lavapipe"', COMPOSITOR_SHARE),
    ("app_server: zero-copy setting off", "zero-copy setting %s", COMPOSITOR),
    ("app_server: team cpu", "team cpu %", COMPOSITOR),
    ("app_server: animation $a [0-9]+ ms frames [0-9]+", "animation workspace %",
     COMPOSITOR_ANIM),
    ("app_server: compositor paused: direct window", "compositor paused: direct window",
     COMPOSITOR_SHARE),
    ("app_server: compositor resumed", "compositor resumed", COMPOSITOR_SHARE),
    ("app_server: $e off", "app_server: %s %s",
     "distro/rest/src/servers/app/ServerApp.cpp"),
    ("second import of the same number refused", "second import of the same number refused",
     SHARE),
    ("not app_server refused", "import by a program that is not app_server refused", SHARE),
    ("hold: exported", "hold: exported", SHARE),
    ("r5-share-check: buffers", "r5-share-check: buffers %d", SHARE),
    ("^window fps [0-9]", "window fps %.1f", "distro/apps/vulkanteapot/VulkanWindow.cpp"),
    ("^selftest done", "selftest done",
     "distro/graphics/src/bin/r5-gpu-selftest/r5-gpu-selftest.cpp"),
)

# The settings boot-next writes for each M11 boot, and nothing after boot 4.
M11_BASE = ["gpu_compositor true", "gpu_debug true", "gpu_selftest true"]
M11_BOOTS = {
    "1": M11_BASE,
    "2": M11_BASE + ["gpu_compositor_fail true"],
    "3": M11_BASE + ["gpu_compositor_lavapipe true"],
    "4": M11_BASE + ["gpu_hang_test 1"],
    "done": None,
}

# Programs the M11 stick runs, in the extracted packages.
M11_IMAGE = (
    "haiku/bin/r5-share-check",
    "haiku/bin/r5-effects-test",
    "haiku/demos/Chart",
    "haiku/add-ons/decorators/R5Decorator",
    "teapot/bin/VulkanTeapot",
    "tools/bin/vkcube",
)
M11_STRINGS = {
    "haiku/servers/app_server": (b" zero-copy on", b"team cpu", b"window buffer write fill",
                                 b"zero-copy setting", b"compositor paused: direct window"),
    "teapot/bin/VulkanTeapot": (b"window fps", b"--seconds"),
}


# M12 measurement stick (generated/gpu-m12/STICK-PLAN.md). The lines the
# M12 part of check looks for, as for M11. Boot 4 is M11's boot 4.
DRAW_COMPARE = "distro/graphics/src/bin/r5-draw-compare/r5-draw-compare.cpp"
M12_LINES = (
    ("app_server: gpu draw on .*RADV", "gpu draw on %s skia %s", COMPOSITOR),
    ("app_server: gpu draw on llvmpipe", "gpu draw on %s skia %s", COMPOSITOR),
    ("app_server: gpu draw off", "gpu draw off: %s", COMPOSITOR),
    ("app_server: gpu draw budget heap [0-9]+ MB", "gpu draw budget heap %zu MB",
     "distro/app_server/skia/SkiaGpu.cpp"),
    ("app_server: gpu draw warm up [0-9]+ ms", "gpu draw warm up %",
     "distro/app_server/skia/SkiaOffscreen.cpp"),
    ("app_server: $1 median [0-9]+ us cpu [0-9]+ ms per 10 s", "draw median %",
     COMPOSITOR),
    ("m12_scenario 'draw cpu'", "draw cpu median %", COMPOSITOR),
    ("app_server: gpu compositor on lavapipe", "gpu compositor on lavapipe: %s",
     COMPOSITOR),
    ("draw-compare [0-9]+/[0-9]+ ok", "draw-compare %d/%d ok", DRAW_COMPARE),
    ("^draw-time ", "draw-time %s gpu %", DRAW_COMPARE),
    ("scenario done", "scenario done", "distro/graphics/boot/m12-scenario"),
)
M12_DRAW = ["gpu_draw true"]
M12_BASE = ["gpu_debug true", "gpu_selftest true"]
M12_BOOTS = {
    "1": M12_DRAW + M12_BASE,
    "2": M12_BASE,
    "3": M12_DRAW + ["gpu_compositor_lavapipe true"] + M12_BASE,
    "4": M11_BOOTS["4"],
    "done": None,
}
M12_STRINGS = {
    "haiku/servers/app_server": (b"gpu draw on", b"gpu draw warm up", b"draw cpu median"),
    "haiku/bin/r5-draw-compare": (b"--new-look", b"draw-time"),
}


# M13 stick (generated/m13/STICK-PLAN.md): every check line has a source
# that prints it, and boot-next writes these settings per boot.
M13_LINES = (
    ("app_server: lavapipe vector width 128", "lavapipe vector width %d (setting)",
     COMPOSITOR),
    ("app_server: scanout through vulkan [0-9]", "scanout through vulkan %",
     COMPOSITOR_VULKAN),
    ("gpu draw pipeline cache [a-z]+", "gpu draw pipeline cache %s",
     "distro/app_server/skia/SkiaGpu.cpp"),
    ("page table pool full", "page table pool full used",
     "distro/graphics/src/add-ons/kernel/drivers/graphics/r5gpu/r5_gpu_core.cpp"),
    ("compose compare MISMATCH", "compose compare MISMATCH", COMPOSITOR),
    ("m13-measure: per motion", "per motion, the worst 10 s window",
     "distro/graphics/boot/m13-measure"),
    ("app_server: gpu compositor off", "gpu compositor off: %s", COMPOSITOR),
    # M13 step 4 (#4396): the Lavapipe warm-up in parts, boots 3 and 4
    ("app_server: gpu draw warm-up parts 8", "gpu draw warm-up parts %",
     "distro/app_server/skia/SkiaOffscreen.cpp"),
    ("app_server: gpu draw warm up status", "gpu draw warm up status %s",
     "distro/app_server/skia/SkiaOffscreen.cpp"),
)
M13_BASE = ["gpu_draw true", "gpu_debug true", "gpu_selftest true"]
M13_BOOTS = {
    "1": M13_BASE + ["gpu_m13_boot 1"],
    "2": M13_BASE + ["gpu_app_server true", "gpu_compositor_scanout true",
                     "gfx9_wc_gtt true", "gpu_m13_boot 2"],
    "3": M13_BASE + ["gpu_compositor_lavapipe true", "gpu_lavapipe_vector 128",
                     "gpu_m13_boot 3"],
    # the second Lavapipe start: Mesa's shader cache from boot 3
    "4": M13_BASE + ["gpu_compositor_lavapipe true", "gpu_lavapipe_vector 128",
                     "gpu_m13_boot 4"],
    "done": None,
}

# The M13 follow-up stick (boot-next m13f): defaults with gpu_debug, then
# scanout, write-combined GTT, gpu false, and the 8 s warm-up wait (#4475).
M13F_BOOTS = {
    "1": ["gpu_debug true", "gpu_m13f_boot 1"],
    "2": ["gpu_debug true", "gpu_app_server true", "gpu_compositor_scanout true",
          "gpu_m13f_boot 2"],
    "3": ["gpu_debug true", "gfx9_wc_gtt true", "gpu_m13f_boot 3"],
    "4": ["gpu_debug true", "gpu false", "gpu_m13f_boot 4"],
    "5": ["gpu_debug true", "gpu_draw_settle true", "gpu_m13f_boot 5"],
    "done": None,
}

# The round 3 stick (stick 75, boot-next round3): one boot with every GPU
# switch at its default; boot-next only saves the results and never writes
# other settings or restarts.
R3_BOOT = ["r5_round3_boot 1"]


# What the M13 stick's app_server must be built with (steps 2 and 3).
M13_STRINGS = {
    "haiku/servers/app_server": (b"lavapipe threads %s (default)",
                                 b"compose work per frame",
                                 b"gpu draw hardware blend off",
                                 b"gpu draw pipeline cache %s",
                                 b"compose passes us per frame",
                                 # M13 step 4 (#4396)
                                 b"gpu draw warm-up parts %"),
    # the GPU stop before a restart or power off (PR #4355)
    "haiku/add-ons/kernel/drivers/dev/graphics/radeon_hd": (b"shutdown gpu stop",
                                                            b"r5_register_shutdown_hook",
                                                            # #4363
                                                            b"tmr destroy"),
}


def check_m13_sources(commit: str) -> None:
    check = blob(commit, "distro/graphics/boot/check").decode("utf-8")
    for pattern, text, path in M13_LINES:
        if pattern not in check:
            die(f"check has no M13 line {pattern!r}")
        if text.encode() not in blob(commit, path):
            die(f"{path} at {commit} does not print {text!r} (check: {pattern!r})")
    print(f"m13 lines {len(M13_LINES)} have a source at {commit}")


def check_m13_boots(commit: str) -> None:
    """The M13 order 1, 2, 3, 4, done, in a sandbox in WSL."""
    stage = ROOT / "generated" / "_pre-stick-m13"
    stage.mkdir(parents=True, exist_ok=True)
    for name in ("boot-next", "check"):
        data = blob(commit, f"distro/graphics/boot/{name}").replace(b"\r\n", b"\n")
        (stage / name).write_bytes(data)
    steps = ["m13", "", "", "", ""]
    script = ["#!/bin/sh", "set -u", "T=/tmp/r5-pre-stick-m13", "rm -rf $T",
              "mkdir -p $T/home $T/us $T/ss $T/cache",
              "echo 'selftest done' > $T/cache/r5-gpu-selftest.txt",
              "echo x > $T/syslog",
              "export R5_HOME=$T/home R5_USER_SETTINGS=$T/us R5_SYSTEM_SETTINGS=$T/ss",
              "export R5_SYSLOG=$T/syslog R5_CACHE=$T/cache CHECK_WAIT=0 CHECK_LIVE=0",
              "export BOOT_NEXT_YES=0", 'D="$(dirname "$0")"']
    for i, arg in enumerate(steps):
        script.append(f'sh "$D/boot-next" {arg} > /dev/null || echo "step {i} boot-next failed"')
        script.append(f'echo "== step {i} next $(cat $T/home/m13/next)"')
        script.append("cat $T/us/kernel/drivers/radeon_hd 2>/dev/null || echo '(none)'")
        script.append(f'sh "$D/check" 2>/dev/null | grep "^boot " || true')
    (stage / "run.sh").write_text("\n".join(script) + "\n", encoding="utf-8", newline="\n")
    path = wsl(f"wslpath -u '{stage / 'run.sh'}'").strip()
    out = wsl(f"sh '{path}'")
    blocks = out.split("== step ")[1:]
    if len(blocks) != len(steps):
        die(f"m13 boot-next sandbox: {out}")
    for block in blocks:
        lines = [line for line in block.strip().splitlines() if line]
        boot = lines[0].split("next ", 1)[1]
        got = [line for line in lines[1:] if not line.startswith("boot ")]
        want = M13_BOOTS.get(boot, "unknown")
        if want is None:
            if got != ["(none)"]:
                die(f"m13: after boot 4 a settings file stays: {got}")
        elif got != want:
            die(f"m13 boot {boot}: boot-next wrote {got}, want {want}")
        else:
            seen = [line for line in lines if line.startswith("boot ")]
            if seen != [f"boot {boot} (m13)"]:
                die(f"m13 boot {boot}: check says {seen}")
        print(f"m13 boot {boot} settings ok")


def check_m13f_boots(commit: str) -> None:
    """The M13f order from a planted boot 1: 2, 3, 4, 5, done, in WSL."""
    stage = ROOT / "generated" / "_pre-stick-m13f"
    stage.mkdir(parents=True, exist_ok=True)
    data = blob(commit, "distro/graphics/boot/boot-next").replace(b"\r\n", b"\n")
    (stage / "boot-next").write_bytes(data)
    p6m = blob(commit, "distro/graphics/boot/p6-measure").replace(b"\r\n", b"\n")
    (stage / "p6-measure").write_bytes(p6m)
    first = "\\n".join(M13F_BOOTS["1"])
    script = ["#!/bin/sh", "set -u", "T=/tmp/r5-pre-stick-m13f", "rm -rf $T",
              "mkdir -p $T/home $T/us/kernel/drivers $T/ss $T/cache",
              "echo 'selftest done' > $T/cache/r5-gpu-selftest.txt",
              "echo x > $T/syslog",
              "export R5_HOME=$T/home R5_USER_SETTINGS=$T/us R5_SYSTEM_SETTINGS=$T/ss",
              "export R5_SYSLOG=$T/syslog R5_CACHE=$T/cache CHECK_WAIT=0 CHECK_LIVE=0",
              "export BOOT_NEXT_YES=0", 'D="$(dirname "$0")"',
              f"printf '{first}\\n' > $T/us/kernel/drivers/radeon_hd"]
    for i in range(5):
        script.append(f'sh "$D/boot-next" > /dev/null || echo "step {i} boot-next failed"')
        script.append(f'echo "== step {i} next $(cat $T/home/m13f/next)"')
        script.append("cat $T/us/kernel/drivers/radeon_hd 2>/dev/null || echo '(none)'")
    (stage / "run.sh").write_text("\n".join(script) + "\n", encoding="utf-8", newline="\n")
    path = wsl(f"wslpath -u '{stage / 'run.sh'}'").strip()
    out = wsl(f"sh '{path}'")
    blocks = out.split("== step ")[1:]
    if len(blocks) != 5:
        die(f"m13f boot-next sandbox: {out}")
    for block in blocks:
        lines = [line for line in block.strip().splitlines() if line]
        boot = lines[0].split("next ", 1)[1]
        got = lines[1:]
        want = M13F_BOOTS.get(boot, "unknown")
        if want is None:
            if got != ["(none)"]:
                die(f"m13f: after boot 5 a settings file stays: {got}")
        elif got != want:
            die(f"m13f boot {boot}: boot-next wrote {got}, want {want}")
        print(f"m13f boot {boot} settings ok")


# GPU performance round 1, stick 1 (docs/design/GPU-ROUND1-STICK1.md):
# the settings boot-next writes after the planted boot A.
# What "plant-m10-stick.sh perf1" plants as boot A, byte for byte.
PERF1_A = b"gpu_debug true\nr5_perf1_boot A\n"
PERF1_BOOTS = {
    "B": ["gpu_debug true", "gfx9_vram_cached true", "gfx9_flush_on_change true",
          "gfx9_lean_submit true", "gpu_lock_split true", "gpu_sync_wake_exact true",
          "gpu_retire_priority 20", "r5_perf1_boot B"],
    "R2": ["gpu_debug true", "gpu_selftest true", "gpu_hang_test 1", "r5_perf1_boot R2"],
    "R3": ["gpu_debug true", "gpu_selftest true", "gpu_hang_test 2", "r5_perf1_boot R3"],
    "done": None,
}
# check judges R2 and R3 as M10 boots 2 and 3, and the start after done as
# M10 boot 1.
PERF1_CHECK = {"R2": "m10 2", "R3": "m10 3", "done": "m10 1"}
# What plant-m10-stick.sh p6 plants as the HP's first start.
P6_HP1 = b"gpu_debug true\ngpu_p6_boot 1\n"
# What plant-m10-stick.sh p6x1h plants as the HP's start h1 (stick 10).
P6_HP_H1 = b"gpu_debug true\ngpu_p6_boot h1\n"
# The stick for AMD's own driver (plant-m10-stick.sh amd).
AMD_MAKER = (b"gpu_maker_core true\ngpu_debug true\ngpu_present false\n"
    b"gpu_opengl false\ngpu_compositor false\n")
# The I8 stick (plant-m10-stick.sh i8): the AMD laptop's start, and the
# Intel laptop's starts 1 to 6 as boot-next writes them
I8_HP = b"gpu_debug true\ngpu_i8_boot r\n"
I8_ON = ["intel_ring true", "intel_fence true", "intel_kernel true", "gpu_render true",
         "gpu_selftest true", "gpu_present true", "gpu_opengl true", "intel_power true",
         "gpu_compositor true"]
I8_STARTS = {
    "1": I8_ON + ["gpu_i8_boot 1"],
    "2": I8_ON + ["gpu_hang_test 1", "gpu_i8_boot 2"],
    "3": I8_ON + ["gpu_hang_test 2", "gpu_i8_boot 3"],
    "4": ["gpu false", "gpu_i8_boot 4"],
    "5": I8_ON + ["gpu_debug true", "gpu_lock_split false", "gpu_sync_wake_exact false",
                  "intel_hotplug_log true", "gpu_p6_boot i5", "gpu_i8_boot 5"],
    "6": I8_ON + ["gpu_debug true", "gpu_lock_split true", "gpu_sync_wake_exact true",
                  "gpu_retire_priority 20", "gpu_p6_boot i6", "gpu_i8_boot 6"]}
# What plant-m10-stick.sh p7 plants as the HP's start p7h (#5567 P6 stick):
# every P6 switch on, with gpu_debug.
P7_SWITCHES = ["gpu_compositor_scanout true", "gpu_rect_compose true",
               "gpu_draw_two_runs true", "gpu_lean_barriers true",
               "gpu_share_wait_us 1000"]
P7_HP = ["gpu_debug true"] + P7_SWITCHES + ["gpu_p6_boot p7h"]
P6_HP_P7H = ("\n".join(P7_HP) + "\n").encode()


def check_perf1_boots(commit: str) -> None:
    """The perf1 order from the planted boot A: B, R2, R3, done, in WSL."""
    stage = ROOT / "generated" / "_pre-stick-perf1"
    stage.mkdir(parents=True, exist_ok=True)
    for name in ("boot-next", "check"):
        data = blob(commit, f"distro/graphics/boot/{name}").replace(b"\r\n", b"\n")
        (stage / name).write_bytes(data)
    script = ["#!/bin/sh", "set -u", "T=/tmp/r5-pre-stick-perf1", "rm -rf $T",
              "mkdir -p $T/home $T/us/kernel/drivers $T/ss $T/cache",
              "echo x > $T/syslog",
              "export R5_HOME=$T/home R5_USER_SETTINGS=$T/us R5_SYSTEM_SETTINGS=$T/ss",
              "export R5_SYSLOG=$T/syslog R5_CACHE=$T/cache CHECK_WAIT=0 CHECK_LIVE=0",
              "export BOOT_NEXT_YES=0", 'D="$(dirname "$0")"',
              "printf 'gpu_debug true\\nr5_perf1_boot A\\n' > $T/us/kernel/drivers/radeon_hd"]
    for i in range(4):
        script.append(f'sh "$D/boot-next" > /dev/null || echo "step {i} boot-next failed"')
        script.append(f'echo "== step {i} next $(cat $T/home/perf1/next)"')
        script.append("cat $T/us/kernel/drivers/radeon_hd 2>/dev/null || echo '(none)'")
        script.append('echo "check $(sh "$D/check" which 2>/dev/null | tail -n 1 | cut -d" " -f1-2)"')
    # F, the cold start: the first boot-next names the Bluetooth steps, the
    # second ends the stick; neither writes a settings file.
    for i in ("F1", "F2"):
        script.append(f'echo "== {i}"')
        script.append('sh "$D/boot-next" 2>&1 | grep -E "Bluetooth|stick done|FAIL" | head -n 2')
        script.append("cat $T/us/kernel/drivers/radeon_hd 2>/dev/null || echo '(none)'")
        script.append('echo "note $(cat $T/home/perf1/next)"')
    (stage / "run.sh").write_text("\n".join(script) + "\n", encoding="utf-8", newline="\n")
    path = wsl(f"wslpath -u '{stage / 'run.sh'}'").strip()
    out = wsl(f"sh '{path}'")
    fpart = out.split("== F1", 1)
    if len(fpart) != 2 or "== F2" not in fpart[1]:
        die(f"perf1 boot-next sandbox, start F: {out}")
    f1, f2 = fpart[1].split("== F2", 1)
    if "Bluetooth" not in f1 or "(none)" not in f1 or "note finished" not in f1:
        die(f"perf1 start F, first boot-next: {f1.strip()}")
    if "stick done" not in f2 or "(none)" not in f2 or "FAIL" in f1 + f2:
        die(f"perf1 start F, second boot-next: {f2.strip()}")
    out = fpart[0]
    blocks = out.split("== step ")[1:]
    if len(blocks) != 4:
        die(f"perf1 boot-next sandbox: {out}")
    for block in blocks:
        lines = [line for line in block.strip().splitlines() if line]
        boot = lines[0].split("next ", 1)[1]
        got = [line for line in lines[1:] if not line.startswith("check ")]
        seen = [line[6:] for line in lines if line.startswith("check ")]
        want = PERF1_BOOTS.get(boot, "unknown")
        if want is None:
            if got != ["(none)"]:
                die(f"perf1: after boot R3 a settings file stays: {got}")
        elif got != want:
            die(f"perf1 boot {boot}: boot-next wrote {got}, want {want}")
        if boot in PERF1_CHECK and seen != [PERF1_CHECK[boot]]:
            die(f"perf1 boot {boot}: check says {seen}, want {PERF1_CHECK[boot]}")
        print(f"perf1 boot {boot} settings ok")
    print("perf1 start F: Bluetooth steps, then stick done")


# GPU performance round 1, sticks 2 and 3 (boot-next, "GPU performance
# round 1, stick 3"): what "plant-m10-stick.sh p6" plants, and the starts
# boot-next writes after it on each machine (stick 3's since 16 Dec 2026).
P6_X1 = ["intel_ring true", "intel_fence true", "intel_kernel true", "gpu_render true",
         "gpu_selftest true", "gpu_present true", "gpu_opengl true", "intel_power true",
         "gpu_compositor true", "gpu_debug true"]
P6_X1_NOPOWER = ["intel_ring true", "intel_fence true", "intel_kernel true", "gpu_render true",
                 "gpu_selftest true", "gpu_present true", "gpu_opengl true", "intel_power false",
                 "gpu_compositor true", "gpu_debug true"]
P6_X1_NOCOMP = ["intel_ring true", "intel_fence true", "intel_kernel true", "gpu_render true",
                "gpu_selftest true", "gpu_present true", "gpu_opengl true", "intel_power false",
                "gpu_compositor false", "gpu_debug true"]
P6_ON = ["gpu_debug true", "gpu_rect_compose true", "gpu_lean_barriers true",
         "gpu_draw_two_runs true", "gpu_share_wait_us 1000", "gpu_shadow_analytic true",
         "gpu_glass_images true", "gpu_draw_spare_image true"]
P6_PLANT = {"hp": ["gpu_debug true", "gpu_p6_boot 1"],
            "x1": P6_X1 + ["gpu_lock_split false", "gpu_sync_wake_exact false",
                           "gpu_p6_boot x1a"]}
P6_STARTS = {
    "hp": [P6_ON + ["gpu_page_flip true", "gpu_multi_scanout false",
                    "hardware_cursor true", "gpu_p6_boot 2"],
           P6_ON + ["gpu_page_flip false", "gpu_multi_scanout true",
                    "hardware_cursor true", "gpu_p6_boot 3"],
           ["gpu_debug true", "gpu_selftest true", "gpu_hang_test 2", "gpu_p6_boot r3"],
           None],
    "x1": [P6_X1_NOPOWER + ["gpu_lock_split false", "gpu_sync_wake_exact false",
                            "gpu_p6_boot x1p"],
           P6_X1_NOCOMP + ["gpu_lock_split false", "gpu_sync_wake_exact false",
                           "gpu_p6_boot x1c"],
           P6_X1 + ["gpu_lock_split true", "gpu_sync_wake_exact true",
                    "gpu_retire_priority 20", "gpu_app_server true",
                    "gpu_p6_boot x1b"],
           None],
}


def check_p6_boots(commit: str) -> None:
    """The p6 starts from the planted files, on the HP and on the X1."""
    stage = ROOT / "generated" / "_pre-stick-p6"
    stage.mkdir(parents=True, exist_ok=True)
    data = blob(commit, "distro/graphics/boot/boot-next").replace(b"\r\n", b"\n")
    (stage / "boot-next").write_bytes(data)
    p6m = blob(commit, "distro/graphics/boot/p6-measure").replace(b"\r\n", b"\n")
    (stage / "p6-measure").write_bytes(p6m)
    plant = blob(commit, "scripts/plant-m10-stick.sh").decode()
    if "gpu_debug true\\ngpu_p6_boot 1" not in plant or "gpu_p6_boot\\ x1a" not in plant \
            or '"$STAGE/intel_extreme"' not in plant:
        die("plant-m10-stick.sh p6 does not plant the starts 1 and x1a "
            "(radeon_hd and intel_extreme)")
    # the X1's planted file holds every line of start x1a
    for line in P6_PLANT["x1"]:
        if line.replace(" ", "\\ ") not in plant:
            die(f"plant-m10-stick.sh p6: intel_extreme has no '{line}'")
    for machine, starts in P6_STARTS.items():
        name = "intel_extreme" if machine == "x1" else "radeon_hd"
        script = ["#!/bin/sh", "set -u", f"T=/tmp/r5-pre-stick-p6-{machine}", "rm -rf $T",
                  "mkdir -p $T/home $T/us/kernel/drivers",
                  f"export R5_HOME=$T/home R5_USER_SETTINGS=$T/us R5_P6_MACHINE={machine}",
                  "export BOOT_NEXT_YES=0", 'D="$(dirname "$0")"',
                  "printf '" + "\\n".join(P6_PLANT[machine]) + "\\n' > "
                  f"$T/us/kernel/drivers/{name}"]
        for i in range(len(starts)):
            script.append(f'sh "$D/boot-next" > /dev/null || echo "step {i} boot-next failed"')
            script.append(f'echo "== step {i}"')
            script.append(f"cat $T/us/kernel/drivers/{name} 2>/dev/null || echo '(none)'")
        if machine == "hp":
            # the HP's last boot-next writes the X1's first start
            script.append('echo "== x1"')
            script.append("cat $T/us/kernel/drivers/intel_extreme 2>/dev/null || echo '(none)'")
        if machine == "x1":
            # #5614: if x1a froze before checks.txt (touch.txt present without
            # checks.txt), the next boot-next advances straight to x1p.
            script.append("rm -rf $T/home/p6")
            script.append("mkdir -p $T/home/p6/x1a")
            script.append("printf 'x1a\\n' > $T/home/p6/x1a/touch.txt")
            script.append("printf '" + "\\n".join(P6_PLANT["x1"]) + "\\n' > "
                          "$T/us/kernel/drivers/intel_extreme")
            script.append('sh "$D/boot-next" > /dev/null || echo "x1a-freeze boot-next failed"')
            script.append('echo "== x1a-freeze"')
            script.append("cat $T/us/kernel/drivers/intel_extreme 2>/dev/null || echo '(none)'")
            # #5614 round 3: if x1p froze before checks.txt (started without
            # checks.txt), the next boot-next advances straight to x1c.
            script.append("rm -rf $T/home/p6")
            script.append("mkdir -p $T/home/p6/x1p")
            script.append(": > $T/home/p6/x1p/started")
            script.append("printf '" + "\\n".join(P6_STARTS["x1"][0]) + "\\n' > "
                          "$T/us/kernel/drivers/intel_extreme")
            script.append('sh "$D/boot-next" > /dev/null || echo "x1p-freeze boot-next failed"')
            script.append('echo "== x1p-freeze"')
            script.append("cat $T/us/kernel/drivers/intel_extreme 2>/dev/null || echo '(none)'")
            # #5550: x1p asks the Bluetooth DualSense step by hand after checks.txt
            script.append("rm -rf $T/home/p6")
            script.append("mkdir -p $T/home/p6/x1p")
            script.append("printf 'x1p\\n' > $T/home/p6/next")
            script.append("printf 'p6 start x1p: PASS\\n' > $T/home/p6/x1p/checks.txt")
            script.append("printf '" + "\\n".join(P6_STARTS["x1"][0]) + "\\n' > "
                          "$T/us/kernel/drivers/intel_extreme")
            script.append('echo "== x1p-hand-ask"')
            script.append('BOOT_NEXT_YES=1 sh "$D/boot-next" || echo "x1p-hand-ask failed"')
            script.append('test -f $T/home/p6/x1p/hand-asked && echo "hand-asked ok" || echo "no hand-asked"')
            # #5550: if x1p froze before asking Bluetooth, x1c asks it instead
            script.append("rm -rf $T/home/p6")
            script.append("mkdir -p $T/home/p6/x1c")
            script.append("printf 'x1c\\n' > $T/home/p6/next")
            script.append("printf 'p6 start x1c: PASS\\n' > $T/home/p6/x1c/checks.txt")
            script.append("printf '" + "\\n".join(P6_STARTS["x1"][1]) + "\\n' > "
                          "$T/us/kernel/drivers/intel_extreme")
            script.append('echo "== x1c-hand-ask"')
            script.append('BOOT_NEXT_YES=1 sh "$D/boot-next" || echo "x1c-hand-ask failed"')
            script.append('test -f $T/home/p6/x1c/hand-asked && echo "x1c hand-asked ok" || echo "no x1c hand-asked"')
            # #5550: p6-measure hand fails with 1 published joystick and passes with 2
            script.append("mkdir -p $T/hand/x1p")
            script.append("printf '" + "\\n".join(P6_STARTS["x1"][0]) + "\\n' > $T/hand/x1p/settings")
            script.append("printf 'radio builtin\\ncontroller y\\nmouse -\\n' > $T/hand/x1p/bt.txt")
            script.append("cat > $T/hand/syslog1 << 'EOF'\n"
                          "class of device 0x080000 (chassis 0x1f)\n"
                          "link key stored\n"
                          "sdp: the records kept from the pairing are used\n"
                          "device opened PSM 0x11\n"
                          "br-edr hid ready\n"
                          "br-edr hid ready\n"
                          "published joystick\n"
                          "EOF")
            script.append("cp $T/hand/syslog1 $T/hand/syslog2")
            script.append("printf 'published joystick\\n' >> $T/hand/syslog2")
            script.append('echo "== x1p-hand-1"')
            script.append('R5_SYSLOG=$T/hand/syslog1 sh "$D/p6-measure" hand "$T/hand/x1p" || true')
            script.append('echo "== x1p-hand-2"')
            script.append('R5_SYSLOG=$T/hand/syslog2 sh "$D/p6-measure" hand "$T/hand/x1p" || echo "x1p-hand-2 failed"')
        run = stage / f"run-{machine}.sh"
        run.write_text("\n".join(script) + "\n", encoding="utf-8", newline="\n")
        path = wsl(f"wslpath -u '{run}'").strip()
        out = wsl(f"sh '{path}'")
        if machine == "hp":
            out, x1 = out.split("== x1", 1)
            got = [line for line in x1.strip().splitlines() if line]
            if got != P6_PLANT["x1"]:
                die(f"p6 hp: after the last start intel_extreme is {got}, "
                    f"want {P6_PLANT['x1']}")
        if machine == "x1":
            out, extra = out.split("== x1a-freeze", 1)
            frozen, extra = extra.split("== x1p-freeze", 1)
            frozen_p, extra = extra.split("== x1p-hand-ask", 1)
            hand_ask, extra = extra.split("== x1c-hand-ask", 1)
            hand_ask_c, extra = extra.split("== x1p-hand-1", 1)
            hand1, hand2 = extra.split("== x1p-hand-2", 1)
            got = [line for line in frozen.strip().splitlines() if line]
            if got != P6_STARTS["x1"][0]:
                die(f"p6 x1 freeze advance: boot-next wrote {got}, "
                    f"want {P6_STARTS['x1'][0]}")
            got_p = [line for line in frozen_p.strip().splitlines() if line]
            if got_p != P6_STARTS["x1"][1]:
                die(f"p6 x1p freeze advance: boot-next wrote {got_p}, "
                    f"want {P6_STARTS['x1'][1]}")
            if "hand-asked ok" not in hand_ask or "DualSense" not in hand_ask \
                    or "USB-BT600" not in hand_ask:
                die(f"p6 x1p hand ask missing expected prompt: {hand_ask}")
            if "x1c hand-asked ok" not in hand_ask_c or "DualSense" not in hand_ask_c:
                die(f"p6 x1c hand fallback missing expected prompt: {hand_ask_c}")
            if "p6 start x1p by hand: FAIL" not in hand1 \
                    or "FAIL bluetooth: 'published joystick' 1 times" not in hand1:
                die(f"p6 x1p hand(1 joystick) should FAIL: {hand1}")
            if "p6 start x1p by hand: PASS" not in hand2 \
                    or "PASS bluetooth: 'published joystick' 2 times" not in hand2:
                die(f"p6 x1p hand(2 joysticks) should PASS: {hand2}")
        blocks = out.split("== step ")[1:]
        if len(blocks) != len(starts) or "failed" in out:
            die(f"p6 boot-next sandbox ({machine}): {out}")
        for i, (block, want) in enumerate(zip(blocks, starts)):
            got = [line for line in block.strip().splitlines()[1:] if line]
            if want is None:
                if got != ["(none)"]:
                    die(f"p6 {machine}: after the last start a settings file stays: {got}")
            elif got != want:
                die(f"p6 {machine} step {i}: boot-next wrote {got}, want {want}")
        print(f"p6 {machine} starts ok")
    check_p6_x1d(commit, stage)
    check_p6_x1e(commit, stage)
    check_p6_x1f(commit, stage)
    check_p6_x1g(commit, stage)
    check_p6_x1h(commit, stage)
    check_p7(commit, stage)


P6_X1D = ["intel_ring false", "intel_fence false", "intel_kernel false",
          "gpu_render false", "gpu_selftest false", "gpu_present false",
          "gpu_opengl false", "intel_power false", "gpu_compositor false",
          "gpu_debug true", "gpu_p6_boot x1d"]


def check_p6_x1d(commit: str, stage: Path) -> None:
    """#5614 round 4: "plant-m10-stick.sh p6x1d" plants start x1d (every
    Intel GPU switch off); after it, and after an x1d freeze, the stick is
    done (the settings file goes)."""
    plant = blob(commit, "scripts/plant-m10-stick.sh").decode()
    if "p6x1d)" not in plant:
        die("plant-m10-stick.sh has no p6x1d stick")
    for line in P6_X1D:
        if line.replace(" ", "\\ ") not in plant:
            die(f"plant-m10-stick.sh p6x1d: intel_extreme has no '{line}'")
    script = ["#!/bin/sh", "set -u", "T=/tmp/r5-pre-stick-p6-x1d", "rm -rf $T",
              "mkdir -p $T/home $T/us/kernel/drivers",
              "export R5_HOME=$T/home R5_USER_SETTINGS=$T/us R5_P6_MACHINE=x1",
              "export BOOT_NEXT_YES=0", 'D="$(dirname "$0")"',
              "printf '" + "\\n".join(P6_X1D) + "\\n' > $T/us/kernel/drivers/intel_extreme",
              'sh "$D/boot-next" || echo "x1d boot-next failed"',
              'echo "== after"',
              "cat $T/us/kernel/drivers/intel_extreme 2>/dev/null || echo '(none)'",
              "printf '" + "\\n".join(P6_X1D) + "\\n' > $T/us/kernel/drivers/intel_extreme",
              "printf 'x1d\\n' > $T/home/p6/next",
              "mkdir -p $T/home/p6/x1d", ": > $T/home/p6/x1d/started",
              'sh "$D/boot-next" || echo "x1d-freeze boot-next failed"',
              'echo "== frozen"',
              "cat $T/us/kernel/drivers/intel_extreme 2>/dev/null || echo '(none)'"]
    run = stage / "run-x1d.sh"
    run.write_text("\n".join(script) + "\n", encoding="utf-8", newline="\n")
    path = wsl(f"wslpath -u '{run}'").strip()
    out = wsl(f"sh '{path}'")
    first, rest = out.split("== after", 1)
    after, frozen = rest.split("== frozen", 1)
    # "after" holds the file after x1d, then the frozen run's own output
    after_lines = after.strip().splitlines()
    if "failed" in out or not after_lines or after_lines[0] != "(none)" \
            or frozen.strip() != "(none)":
        die(f"p6 x1d: the stick should be done after x1d and after a frozen x1d: {out}")
    if "stick done" not in first:
        die(f"p6 x1d: boot-next after x1d did not end the stick: {first}")
    if "froze with the Intel GPU unused" not in after:
        die(f"p6 x1d: a frozen x1d is not reported: {after}")
    print("p6 x1d start ok")


def check_p6_x1e(commit: str, stage: Path) -> None:
    """#5614 round 5: "plant-m10-stick.sh p6x1e" plants x1e1 (every Intel
    GPU switch on, as x1a). A frozen x1e1 goes on with x1e2 (only C1:
    r5_max_cstate 1 in the kernel settings), a frozen x1e2 with x1e3
    (r5_cstate_stats true), a frozen x1e3 ends the stick and takes both
    lines out again. The kernel file's other lines stay."""
    plant = blob(commit, "scripts/plant-m10-stick.sh").decode()
    if "p6x1e)" not in plant or "gpu_p6_boot\\ x1e1" not in plant:
        die("plant-m10-stick.sh has no p6x1e stick starting at x1e1")
    k = "$T/us/kernel/drivers/kernel"
    i = "$T/us/kernel/drivers/intel_extreme"
    script = ["#!/bin/sh", "set -u", "T=/tmp/r5-pre-stick-p6-x1e", "rm -rf $T",
              "mkdir -p $T/home/p6 $T/us/kernel/drivers",
              "export R5_HOME=$T/home R5_USER_SETTINGS=$T/us R5_P6_MACHINE=x1",
              "export BOOT_NEXT_YES=0", 'D="$(dirname "$0")"',
              f"printf 'syslog_time_stamps true\\n' > {k}"]
    for cur in ("x1e1", "x1e2", "x1e3"):
        script += [f"printf 'gpu_p6_boot {cur}\\n' > {i}",
                   f"printf '{cur}\\n' > $T/home/p6/next",
                   f"mkdir -p $T/home/p6/{cur}", f": > $T/home/p6/{cur}/scenario.txt",
                   f'sh "$D/boot-next" || echo "{cur} boot-next failed"',
                   f'echo "== {cur} kernel"', f"cat {k}",
                   f'echo "== {cur} intel"', f"cat {i} 2>/dev/null || echo '(none)'"]
    run = stage / "run-x1e.sh"
    run.write_text("\n".join(script) + "\n", encoding="utf-8", newline="\n")
    path = wsl(f"wslpath -u '{run}'").strip()
    out = wsl(f"sh '{path}'")
    if "failed" in out:
        die(f"p6 x1e: boot-next failed: {out}")
    want = {"x1e1": (["syslog_time_stamps true", "r5_max_cstate 1"], "gpu_p6_boot x1e2"),
            "x1e2": (["syslog_time_stamps true", "r5_cstate_stats true"], "gpu_p6_boot x1e3"),
            "x1e3": (["syslog_time_stamps true"], None)}
    for cur, (kern, intel) in want.items():
        part = out.split(f"== {cur} kernel", 1)[1]
        kpart, rest = part.split(f"== {cur} intel", 1)
        ipart = rest.split("== ", 1)[0]
        klines = [l for l in kpart.strip().splitlines() if l]
        ilines = [l for l in ipart.strip().splitlines() if l]
        if klines != kern:
            die(f"p6 {cur} freeze: kernel settings {klines}, want {kern}")
        if intel is None:
            if ilines != ["(none)"]:
                die(f"p6 x1e3 freeze: intel_extreme stays: {ilines}")
        elif intel not in ilines or "intel_ring true" not in ilines:
            die(f"p6 {cur} freeze: intel_extreme {ilines}, want every switch on and '{intel}'")
    print("p6 x1e starts ok")


def check_p6_x1f(commit: str, stage: Path) -> None:
    """#5614 round 6: "plant-m10-stick.sh p6x1f" plants x1f1 (every Intel
    GPU switch on, disable_smp true in the kernel settings). A frozen x1f1
    goes on with x1f2 (disable_smp out; the Wi-Fi and Bluetooth drivers
    blocked through r5-machine-file), a frozen x1f2 with x1f3 (those on
    again, intel_pstates blocked), a frozen x1f3 ends the stick with every
    driver on again. r5-machine-file is a stub that logs its calls."""
    plant = blob(commit, "scripts/plant-m10-stick.sh").decode()
    if "p6x1f)" not in plant or "gpu_p6_boot\\ x1f1" not in plant \
            or "disable_smp true" not in plant:
        die("plant-m10-stick.sh has no p6x1f stick starting at x1f1 on one core")
    k = "$T/us/kernel/drivers/kernel"
    i = "$T/us/kernel/drivers/intel_extreme"
    a = "$T/addons"
    script = ["#!/bin/sh", "set -u", "T=/tmp/r5-pre-stick-p6-x1f", "rm -rf $T",
              "mkdir -p $T/home/p6 $T/us/kernel/drivers $T/bin "
              f"{a}/drivers/bin {a}/power/cpufreq",
              f"touch {a}/drivers/bin/iaxwifi200 {a}/drivers/bin/h2generic "
              f"{a}/drivers/bin/bluetooth_hid {a}/power/cpufreq/intel_pstates",
              "printf '#!/bin/sh\\necho \"MF $*\" >> %s/mf.log\\n"
              "[ \"$1\" = --block ] && echo BlockedEntries > %s/packages\\nexit 0\\n'"
              " $T $T > $T/bin/r5-machine-file", "chmod +x $T/bin/r5-machine-file",
              "export PATH=$T/bin:$PATH",
              "export R5_HOME=$T/home R5_USER_SETTINGS=$T/us R5_P6_MACHINE=x1",
              f"export R5_KERNEL_ADDONS={a} R5_PACKAGES_SETTINGS=$T/packages",
              "export BOOT_NEXT_YES=0", 'D="$(dirname "$0")"',
              f"printf 'syslog_time_stamps true\\ndisable_smp true\\n' > {k}"]
    for cur in ("x1f1", "x1f2", "x1f3"):
        script += [f"printf 'gpu_p6_boot {cur}\\n' > {i}",
                   f"printf '{cur}\\n' > $T/home/p6/next",
                   f"mkdir -p $T/home/p6/{cur}", f": > $T/home/p6/{cur}/scenario.txt",
                   ": > $T/mf.log",
                   f'sh "$D/boot-next" || echo "{cur} boot-next failed"',
                   f'echo "== {cur} kernel"', f"cat {k}",
                   f'echo "== {cur} intel"', f"cat {i} 2>/dev/null || echo '(none)'",
                   f'echo "== {cur} mf"', "cat $T/mf.log"]
    run = stage / "run-x1f.sh"
    run.write_text("\n".join(script) + "\n", encoding="utf-8", newline="\n")
    path = wsl(f"wslpath -u '{run}'").strip()
    out = wsl(f"sh '{path}'")
    if "failed" in out:
        die(f"p6 x1f: boot-next failed: {out}")
    radios = ["/drivers/bin/iaxwifi200", "/drivers/bin/h2generic",
              "/drivers/bin/bluetooth_hid"]
    speed = ["/power/cpufreq/intel_pstates"]
    # x1f1 -> x1f2: nothing is blocked yet, so nothing is turned on
    want = {"x1f1": ("gpu_p6_boot x1f2", radios, []),
            "x1f2": ("gpu_p6_boot x1f3", speed, radios),
            "x1f3": (None, [], radios + speed)}
    for cur, (intel, off, on) in want.items():
        part = out.split(f"== {cur} kernel", 1)[1]
        kpart, rest = part.split(f"== {cur} intel", 1)
        ipart, mpart = rest.split(f"== {cur} mf", 1)
        mpart = mpart.split("== ", 1)[0]
        klines = [l for l in kpart.strip().splitlines() if l]
        ilines = [l for l in ipart.strip().splitlines() if l]
        if klines != ["syslog_time_stamps true"]:
            die(f"p6 {cur} freeze: kernel settings {klines}, want disable_smp out")
        if intel is None:
            if ilines != ["(none)"]:
                die(f"p6 x1f3 freeze: intel_extreme stays: {ilines}")
        elif intel not in ilines or "intel_ring true" not in ilines:
            die(f"p6 {cur} freeze: intel_extreme {ilines}, want every switch on and '{intel}'")
        blocked = [l for l in mpart.splitlines() if l.startswith("MF --block ")]
        unblocked = [l for l in mpart.splitlines() if l.startswith("MF --unblock ")]
        if off and (len(blocked) != 1 or any(d not in blocked[0] for d in off)
                    or any(d in blocked[0] for d in on)):
            die(f"p6 {cur} freeze: blocked {blocked}, want {off}")
        if not off and blocked:
            die(f"p6 {cur} freeze: blocked {blocked}, want none")
        if not on and unblocked:
            die(f"p6 {cur} freeze: unblocked {unblocked}, want none")
        if on and (len(unblocked) != 1 or any(d not in unblocked[0] for d in on)):
            die(f"p6 {cur} freeze: unblocked {unblocked}, want {on}")
    print("p6 x1f starts ok")


def check_p6_x1g(commit: str, stage: Path) -> None:
    """#5614 round 6, debug kernel: "plant-m10-stick.sh p6x1g" plants x1g1
    (every Intel GPU switch on). A frozen x1g1 goes on with x1g2
    (disable_smp true; the Wi-Fi, Bluetooth and Intel speed drivers
    blocked in one call), a frozen x1g2 ends the stick with disable_smp out
    and every driver on again. r5-machine-file is a stub."""
    plant = blob(commit, "scripts/plant-m10-stick.sh").decode()
    if "p6x1g)" not in plant or "gpu_p6_boot\\ x1g1" not in plant:
        die("plant-m10-stick.sh has no p6x1g stick starting at x1g1")
    k = "$T/us/kernel/drivers/kernel"
    i = "$T/us/kernel/drivers/intel_extreme"
    a = "$T/addons"
    script = ["#!/bin/sh", "set -u", "T=/tmp/r5-pre-stick-p6-x1g", "rm -rf $T",
              "mkdir -p $T/home/p6 $T/us/kernel/drivers $T/bin "
              f"{a}/drivers/bin {a}/power/cpufreq",
              f"touch {a}/drivers/bin/iaxwifi200 {a}/drivers/bin/h2generic "
              f"{a}/drivers/bin/bluetooth_hid {a}/power/cpufreq/intel_pstates",
              "printf '#!/bin/sh\\necho \"MF $*\" >> %s/mf.log\\n"
              "[ \"$1\" = --block ] && echo BlockedEntries > %s/packages\\nexit 0\\n'"
              " $T $T > $T/bin/r5-machine-file", "chmod +x $T/bin/r5-machine-file",
              "export PATH=$T/bin:$PATH",
              "export R5_HOME=$T/home R5_USER_SETTINGS=$T/us R5_P6_MACHINE=x1",
              f"export R5_KERNEL_ADDONS={a} R5_PACKAGES_SETTINGS=$T/packages",
              "export BOOT_NEXT_YES=0", 'D="$(dirname "$0")"',
              f"printf 'syslog_time_stamps true\\n' > {k}"]
    for cur in ("x1g1", "x1g2"):
        script += [f"printf 'gpu_p6_boot {cur}\\n' > {i}",
                   f"printf '{cur}\\n' > $T/home/p6/next",
                   f"mkdir -p $T/home/p6/{cur}", f": > $T/home/p6/{cur}/scenario.txt",
                   ": > $T/mf.log",
                   f'sh "$D/boot-next" || echo "{cur} boot-next failed"',
                   f'echo "== {cur} kernel"', f"cat {k}",
                   f'echo "== {cur} intel"', f"cat {i} 2>/dev/null || echo '(none)'",
                   f'echo "== {cur} mf"', "cat $T/mf.log"]
    run = stage / "run-x1g.sh"
    run.write_text("\n".join(script) + "\n", encoding="utf-8", newline="\n")
    path = wsl(f"wslpath -u '{run}'").strip()
    out = wsl(f"sh '{path}'")
    if "failed" in out:
        die(f"p6 x1g: boot-next failed: {out}")
    radios = ["/drivers/bin/iaxwifi200", "/drivers/bin/h2generic",
              "/drivers/bin/bluetooth_hid"]
    speed = ["/power/cpufreq/intel_pstates"]
    want = {"x1g1": ("gpu_p6_boot x1g2", radios + speed, [],
                     ["syslog_time_stamps true", "disable_smp true"]),
            "x1g2": (None, [], radios + speed, ["syslog_time_stamps true"])}
    for cur, (intel, off, on, kern) in want.items():
        part = out.split(f"== {cur} kernel", 1)[1]
        kpart, rest = part.split(f"== {cur} intel", 1)
        ipart, mpart = rest.split(f"== {cur} mf", 1)
        mpart = mpart.split("== ", 1)[0]
        klines = [l for l in kpart.strip().splitlines() if l]
        ilines = [l for l in ipart.strip().splitlines() if l]
        if klines != kern:
            die(f"p6 {cur} freeze: kernel settings {klines}, want {kern}")
        if intel is None:
            if ilines != ["(none)"]:
                die(f"p6 x1g2 freeze: intel_extreme stays: {ilines}")
        elif intel not in ilines or "intel_ring true" not in ilines:
            die(f"p6 {cur} freeze: intel_extreme {ilines}, want every switch on and '{intel}'")
        blocked = [l for l in mpart.splitlines() if l.startswith("MF --block ")]
        unblocked = [l for l in mpart.splitlines() if l.startswith("MF --unblock ")]
        if off and (len(blocked) != 1 or any(d not in blocked[0] for d in off)
                    or any(d in blocked[0] for d in on)):
            die(f"p6 {cur} freeze: blocked {blocked}, want {off}")
        if not off and blocked:
            die(f"p6 {cur} freeze: blocked {blocked}, want none")
        if not on and unblocked:
            die(f"p6 {cur} freeze: unblocked {unblocked}, want none")
        if on and (len(unblocked) != 1 or any(d not in unblocked[0] for d in on)):
            die(f"p6 {cur} freeze: unblocked {unblocked}, want {on}")
    print("p6 x1g starts ok")


def check_p6_x1h(commit: str, stage: Path) -> None:
    """#5614 stick 10 (#5626 with #5625): "plant-m10-stick.sh p6x1h" plants
    one start per machine with everything on. The HP's h1 (its defaults and
    gpu_debug) ends the HP and writes x1h for the X1, unless the X1 already
    ran it. x1h (every Intel GPU switch on, r5_thermal_stats true in the
    kernel settings) ends the stick, also when it froze, with
    r5_thermal_stats out and nothing blocked. check reads every X1 start
    from intel_extreme, not the HP's radeon_hd file (sticks 8 and 9).
    p6-measure checks the ACPI handshake lines on both, the HWP bit, HWP on
    and the 10 s thermal line on the X1, and the CPPC lines on the HP."""
    plant = blob(commit, "scripts/plant-m10-stick.sh").decode()
    block = plant.split("p6x1h)", 1)[1].split(";;", 1)[0] if "p6x1h)" in plant else ""
    if "gpu_debug true\\ngpu_p6_boot h1" not in block \
            or "gpu_p6_boot\\ x1h" not in block:
        die("plant-m10-stick.sh has no p6x1h stick with h1 and x1h")
    for line in P6_X1 + ["gpu_lock_split false", "gpu_sync_wake_exact false"]:
        if line.replace(" ", "\\ ") not in block:
            die(f"plant-m10-stick.sh p6x1h: intel_extreme has no '{line}'")
    if "= p6x1h ]" not in plant or "r5_thermal_stats true" not in plant:
        die("plant-m10-stick.sh p6x1h: no r5_thermal_stats true in the kernel file")
    check_src = blob(commit, "distro/graphics/boot/check").replace(b"\r\n", b"\n")
    (stage / "check").write_bytes(check_src)
    x1h = P6_X1 + ["gpu_lock_split false", "gpu_sync_wake_exact false", "gpu_p6_boot x1h"]
    k = "$T/us/kernel/drivers/kernel"
    i = "$T/us/kernel/drivers/intel_extreme"
    r = "$T/us/kernel/drivers/radeon_hd"
    a = "$T/addons"
    x1h_file = "printf '" + "\\n".join(x1h) + "\\n' > " + i
    script = ["#!/bin/sh", "set -u", "T=/tmp/r5-pre-stick-p6-x1h", "rm -rf $T",
              "mkdir -p $T/home/p6 $T/us/kernel/drivers $T/bin "
              f"{a}/drivers/bin {a}/power/cpufreq",
              f"touch {a}/drivers/bin/iaxwifi200 {a}/drivers/bin/h2generic "
              f"{a}/drivers/bin/bluetooth_hid {a}/power/cpufreq/intel_pstates",
              "printf '#!/bin/sh\\necho \"MF $*\" >> %s/mf.log\\nexit 0\\n'"
              " $T > $T/bin/r5-machine-file", "chmod +x $T/bin/r5-machine-file",
              "export PATH=$T/bin:$PATH",
              "export R5_HOME=$T/home R5_USER_SETTINGS=$T/us",
              f"export R5_KERNEL_ADDONS={a} R5_PACKAGES_SETTINGS=$T/packages",
              "export BOOT_NEXT_YES=0", 'D="$(dirname "$0")"',
              # the HP's h1, then the X1's x1h
              "printf 'gpu_debug true\\ngpu_p6_boot h1\\n' > " + r,
              'R5_P6_MACHINE=hp sh "$D/boot-next" > $T/o1 || echo "h1 boot-next failed"',
              'echo "== h1 radeon"', f"cat {r} 2>/dev/null || echo '(none)'",
              'echo "== h1 intel"', f"cat {i} 2>/dev/null || echo '(none)'",
              "printf 'syslog_time_stamps true\\nr5_thermal_stats true\\n' > " + k,
              ": > $T/mf.log",
              'R5_P6_MACHINE=x1 sh "$D/boot-next" > $T/o2 || echo "x1h boot-next failed"',
              'echo "== x1h kernel"', f"cat {k}",
              'echo "== x1h intel"', f"cat {i} 2>/dev/null || echo '(none)'",
              'echo "== x1h mf"', "cat $T/mf.log",
              # a frozen x1h ends the stick too
              x1h_file, "printf 'syslog_time_stamps true\\nr5_thermal_stats true\\n' > " + k,
              "printf 'x1h\\n' > $T/home/p6/next", "mkdir -p $T/home/p6/x1h",
              ": > $T/home/p6/x1h/scenario.txt",
              'R5_P6_MACHINE=x1 sh "$D/boot-next" > $T/o3 || echo "x1h-freeze boot-next failed"',
              'echo "== x1hf out"', "cat $T/o3",
              'echo "== x1hf kernel"', f"cat {k}",
              'echo "== x1hf intel"', f"cat {i} 2>/dev/null || echo '(none)'",
              # the HP after the X1: x1h is not written again
              "printf 'gpu_debug true\\ngpu_p6_boot h1\\n' > " + r,
              'R5_P6_MACHINE=hp sh "$D/boot-next" > $T/o4 || echo "h1-after boot-next failed"',
              'echo "== h1after out"', "cat $T/o4",
              'echo "== h1after intel"', f"cat {i} 2>/dev/null || echo '(none)'",
              # check on the X1 reads intel_extreme, whatever radeon_hd holds
              'echo "== which"',
              "printf 'gpu_debug true\\ngpu_p6_boot 1\\n' > " + r]
    for cur in ("x1f3", "x1g2", "x1h"):
        script += [f"printf 'gpu_p6_boot {cur}\\n' > {i}",
                   'R5_P6_MACHINE=x1 CHECK_WAIT=0 CHECK_LIVE=0 '
                   'R5_SYSLOG=$T/none R5_CACHE=$T/cache sh "$D/check" which 2>&1 | tail -n 1']
    # p6-measure's checks of the new lines
    good = ["KERN: [2.10] R5 ACPI: platform _OSC: support 0x00004060, query "
            "returned 0x00000000/0x00004060, request 0x00004060 returned "
            "0x00000000/0x00004060, control 0x00004060",
            "KERN: [2.11] R5 ACPI: processor PR00 (cpu 0): _OSC sent "
            "0x00001bbf, returned 0x00000000/0x00001bbf",
            "KERN: [2.11] R5 ACPI: processor PR01 (cpu 1): _OSC sent "
            "0x00001bbf, returned 0x00000000/0x00001bbf",
            "KERN: [3.20] R5 HWP enabled: cpu 0 profile 1 caps 0x0",
            "KERN: [60.0] p6-measure: step drag",
            "KERN: [70.0] R5 thermal: package 0x0000000088270000 (61 C), x",
            "KERN: [2.9] R5 CPPC: cpu 0 profile 2 cap1 0xba572a10 request "
            "0x00002aba epp 0 min 42 max 186"]
    bad = [l.replace("0x00001bbf", "0x00000bbf") for l in good
           if "R5 thermal" not in l]
    for name, boot, lines in (("x1h-good", "x1h", good), ("x1h-bad", "x1h", bad),
                              ("h1-good", "h1", good)):
        script += [f"mkdir -p $T/m/{name}",
                   f"printf 'gpu_p6_boot {boot}\\n' > $T/m/{name}/settings",
                   "printf '%s\\n' " + " ".join(f"'{l}'" for l in lines)
                   + f" > $T/m/{name}/syslog.txt",
                   f'echo "== m {name}"',
                   f'sh "$D/p6-measure" checks $T/m/{name} || true']
    run = stage / "run-x1h.sh"
    run.write_text("\n".join(script) + "\n", encoding="utf-8", newline="\n")
    path = wsl(f"wslpath -u '{run}'").strip()
    out = wsl(f"sh '{path}'")
    if "failed" in out:
        die(f"p6 x1h: boot-next failed: {out}")

    def part(name: str) -> list[str]:
        text = out.split(f"== {name}\n", 1)[1].split("\n== ", 1)[0]
        return [l for l in text.strip().splitlines() if l]

    if part("h1 radeon") != ["(none)"]:
        die(f"p6 h1: radeon_hd stays: {part('h1 radeon')}")
    if part("h1 intel") != x1h:
        die(f"p6 h1: intel_extreme {part('h1 intel')}, want {x1h}")
    for tag in ("x1h", "x1hf"):
        if part(f"{tag} kernel") != ["syslog_time_stamps true"]:
            die(f"p6 {tag}: kernel settings {part(f'{tag} kernel')}, "
                "want r5_thermal_stats out")
        if part(f"{tag} intel") != ["(none)"]:
            die(f"p6 {tag}: intel_extreme stays: {part(f'{tag} intel')}")
    if [l for l in part("x1h mf") if l.startswith("MF --block")]:
        die(f"p6 x1h: a driver was blocked: {part('x1h mf')}")
    if "froze with the ACPI processor handshake" not in "\n".join(part("x1hf out")):
        die(f"p6 x1h: a frozen x1h is not reported: {out}")
    if "the X1 already ran x1h" not in "\n".join(part("h1after out")):
        die(f"p6 h1 after x1h: not reported: {part('h1after out')}")
    if part("h1after intel") != ["(none)"]:
        die(f"p6 h1 after x1h: intel_extreme written again: {part('h1after intel')}")
    which = [w.split(" ")[:2] for w in part("which")]
    if which != [["p6x1", "x1f3"], ["p6x1", "x1g2"], ["p6x1", "x1h"]]:
        die(f"p6 x1h: check does not read the X1's start: {part('which')}")
    m = {n: "\n".join(part(f"m {n}")) for n in ("x1h-good", "x1h-bad", "h1-good")}
    for n, want in (("x1h-good", ["PASS ACPI platform _OSC: support 0x00004060",
                                  "PASS ACPI: 2 processor lines, sent 00001bbf",
                                  "PASS ACPI: HWP bit 0x1000 sent to every processor",
                                  "PASS 1 'R5 HWP enabled:' lines",
                                  "PASS 1 'R5 thermal: package' lines during the load"]),
                    ("x1h-bad", ["FAIL ACPI: a processor word without the HWP bit 0x1000",
                                 "FAIL no 'R5 thermal: package' line during the load"]),
                    ("h1-good", ["PASS ACPI: 2 processor lines",
                                 "PASS 1 'R5 CPPC: cpu N' lines",
                                 "INFO CPPC: cpu 0 profile 2 cap1 0xba572a10"])):
        for w in want:
            if w not in m[n]:
                die(f"p6 {n}: p6-measure has no '{w}': {m[n]}")
    print("p6 x1h and h1 starts ok")


def check_i8_boots(commit: str) -> None:
    """The I8 stick: "plant-m10-stick.sh i8" plants the AMD laptop's r and
    the Intel laptop's 1; boot-next walks 1 to 6 and removes the file, a start
    that froze is noted and skipped, and check names every start. The
    lines check looks for have a source."""
    stage = ROOT / "generated" / "_pre-stick-i8"
    stage.mkdir(parents=True, exist_ok=True)
    for name in ("boot-next", "check", "p6-measure"):
        data = blob(commit, f"distro/graphics/boot/{name}").replace(b"\r\n", b"\n")
        (stage / name).write_bytes(data)
    plant = blob(commit, "scripts/plant-m10-stick.sh").decode()
    block = plant.split("\ni8)", 1)[1].split(";;", 1)[0] if "\ni8)" in plant else ""
    if "gpu_debug true\\ngpu_i8_boot r" not in block:
        die("plant-m10-stick.sh i8 does not plant the AMD start r")
    for line in I8_STARTS["1"]:
        if line.replace(" ", "\\ ") not in block:
            die(f"plant-m10-stick.sh i8: intel_extreme has no '{line}'")
    drivers = "distro/graphics/src/add-ons/kernel/drivers/graphics"
    for text, path in (
            ("GT reset for gpu off %s", f"{drivers}/intel_extreme/intel_gpu_r5.cpp"),
            ("intel_gpu: switches ring %d fence %d kernel %d",
             f"{drivers}/intel_extreme/intel_extreme.cpp"),
            ("watching the ports", f"{drivers}/intel_extreme/intel_display_watch.cpp"),
            ("gpu compositor restarted after reset", "distro/app_server/Compositor.cpp")):
        if text not in blob(commit, path).decode("utf-8"):
            die(f"{path} at {commit} does not print {text!r}, which check wants")
    i = "$T/us/kernel/drivers/intel_extreme"
    r = "$T/us/kernel/drivers/radeon_hd"
    which = ('R5_P6_MACHINE=x1 CHECK_WAIT=0 CHECK_LIVE=0 R5_SYSLOG=$T/none '
             'R5_CACHE=$T/cache sh "$D/check" which 2>&1 | tail -n 1')
    script = ["#!/bin/sh", "set -u", "T=$(mktemp -d)", "trap 'rm -rf $T' EXIT",
              "mkdir -p $T/home $T/us/kernel/drivers",
              "export R5_HOME=$T/home R5_USER_SETTINGS=$T/us BOOT_NEXT_YES=0",
              'D="$(dirname "$0")"',
              f"printf 'gpu_debug true\\ngpu_i8_boot r\\n' > {r}",
              "printf '" + "\\n".join(I8_STARTS["1"]) + "\\n' > " + i,
              'R5_P6_MACHINE=hp sh "$D/boot-next" > $T/o || echo "r boot-next failed"',
              'echo "== r radeon"', f"cat {r} 2>/dev/null || echo '(none)'",
              'echo "== r intel"', f"cat {i}"]
    for start in "123456":
        script += [f'echo "== {start} which"', which]
        if start == "3":
            # a freeze on start 3: started, not finished
            script += ["mkdir -p $T/home/i8/3", ": > $T/home/i8/3/started"]
        script += [f'R5_P6_MACHINE=x1 sh "$D/boot-next" > $T/o || echo "{start} boot-next failed"',
                   f'echo "== {start} next"', f"cat {i} 2>/dev/null || echo '(none)'"]
    script += ['echo "== froze"', "cat $T/home/i8/3/froze", 'echo "== end"']
    # p6-measure's lines for i6, good and with a switch that did not come on
    for name, split in (("good", 1), ("bad", 0)):
        script += [f"mkdir -p $T/{name}", f"printf 'gpu_p6_boot i6\\n' > $T/{name}/settings",
                   "printf '%s\\n' "
                   f"'intel_extreme: 10 s gpu lock 9 hold us avg 1 max 2 wait us avg 1 max 2 split {split}' "
                   f"'intel_extreme: 10 s syncwait wakes 5 spurious 0 exact 1' "
                   f"'intel_extreme: 10 s retire wakes 5 late us avg 1 max 2 priority 20' "
                   f"> $T/{name}/syslog.txt", f'echo "== m {name}"',
                   f'sh "$D/p6-measure" checks $T/{name} || true']
    run = stage / "run-i8.sh"
    run.write_text("\n".join(script) + "\n", encoding="utf-8", newline="\n")
    out = wsl(f"sh '{wsl(f"wslpath -u '{run}'").strip()}'")
    if "failed" in out:
        die(f"i8: boot-next failed: {out}")

    def part(name: str) -> list[str]:
        text = out.split(f"== {name}\n", 1)[1].split("\n== ", 1)[0]
        return [line for line in text.strip().splitlines() if line]

    if part("r radeon") != ["(none)"] or part("r intel") != I8_STARTS["1"]:
        die(f"i8 r: radeon_hd {part('r radeon')}, intel_extreme {part('r intel')}")
    for start in "123456":
        if part(f"{start} which")[0].split(" ")[:2] != ["i8", start]:
            die(f"i8 {start}: check reads {part(f'{start} which')}")
        want = I8_STARTS.get(str(int(start) + 1), ["(none)"])
        if part(f"{start} next") != want:
            die(f"i8 {start}: next is {part(f'{start} next')}, want {want}")
    if "did not finish" not in "\n".join(part("froze")):
        die("i8: a start that froze is not reported")
    if part("m good")[-1] != "start i6: PASS" or part("m bad")[-1] != "start i6: FAIL":
        die(f"i8: p6-measure judges i6 as {part('m good')} and {part('m bad')}")
    print("i8 starts r and 1 to 6 ok")


# "INTEL_GPU_SCREEN=FILE plant-m10-stick.sh hang": Intel's own driver, and after
# "intel-next screen" one start with Intel's own screen code.
HANG_ALWAYS = ["gpu_maker_core true", "gpu_debug true", "intel_ring false",
    "intel_fence false", "intel_kernel false"]
# What plant-m10-stick.sh maker, video and hang plant for Intel's own driver, and
# the line that video, and hang with HANG_VIDEO=1, add.
INTEL_MAKER = HANG_ALWAYS + ["gpu_present true", "gpu_opengl true",
    "gpu_compositor true"]
INTEL_MAKER_VIDEO = "gpu_maker_video true"
HANG_START = INTEL_MAKER + ["gpu_maker_screen false"]
SCREEN_SWITCHES = ["gpu_present", "gpu_opengl", "gpu_compositor",
    "gpu_compositor_scanout", "gpu_page_flip"]


def screen_start(draws: str) -> list[str]:
    """The settings after "intel-next screen" (true) and "... screen cpu"."""
    return HANG_ALWAYS + [f"{name} {draws}" for name in SCREEN_SWITCHES] + [
        "gpu_maker_screen true", "gpu_maker_screen_once true"]


def check_intel_next(commit: str) -> None:
    """What the hang stick plants for the Intel laptop, what intel-next makes of
    it, and what intel-next says in each kind of start."""
    stage = ROOT / "generated" / "_pre-stick-intel-next"
    stage.mkdir(parents=True, exist_ok=True)
    (stage / "intel-next").write_bytes(blob(commit,
        "distro/graphics/boot/intel-next").replace(b"\r\n", b"\n"))
    plant = blob(commit, "scripts/plant-m10-stick.sh").decode().replace("\r\n", "\n")
    block = plant.split("\nmaker|video|hang)", 1)[1].split(";;", 1)[0]
    planted = block.split("printf '%s\\n' ", 1)[1].split(" > ", 1)[0]
    lines = planted.replace("\\\n", " ").replace("\\ ", "~").split()
    got = [line.replace("~", " ") for line in lines]
    got += re.findall(r"echo '(gpu_maker_screen \w+)'", block)
    if got != HANG_START:
        die(f"plant-m10-stick.sh hang plants {got}, want {HANG_START}")
    run = stage / "run.sh"
    run.write_text("\n".join([
        "#!/bin/sh", "set -u", "T=$(mktemp -d)", "trap 'rm -rf $T' EXIT",
        'N="$(dirname "$0")/intel-next"',
        "export HOME=$T/home R5_SYSTEM_SETTINGS=$T/s R5_SYSLOG=$T/syslog",
        "export R5_GRAPHICS=$T/nodes", "d=$T/s/kernel/drivers",
        "mkdir -p $HOME $T/nodes $d", ": > $T/syslog",
        "say() { rm -f $T/nodes/*; [ -z \"$1\" ] || : > $T/nodes/$1; "
        "echo \"== $2\"; sh $N; }",
        "printf '%s\\n' " + " ".join(f"'{line}'" for line in HANG_START)
        + " > $d/intel_extreme",
        "say intel_extreme_000200 before",
        ": > $d/intel_extreme_screen_start",
        'echo "== screen"', "sh $N screen", 'echo "== settings"',
        "cat $d/intel_extreme", 'echo "== mark"', "ls $d",
        "cp $d/intel_extreme $T/screen",
        'echo "== early"', "sh $N > $T/o; cat $d/intel_extreme",
        ": > $d/intel_extreme_screen_start",
        "again() { cp $T/screen $d/intel_extreme; }",
        "say intel_gpu_000200 runs", "again", "say framebuffer failed", "again",
        "say intel_extreme_000200 after",
        'echo "== back"', "cat $d/intel_extreme", 'echo "== twice"',
        "sh $N screen > $T/o; cat $d/intel_extreme", 'echo "== cpu"',
        "sh $N screen cpu > $T/o; cat $d/intel_extreme", 'echo "== cpuback"',
        ": > $d/intel_extreme_screen_start",
        "sh $N > $T/o; cat $d/intel_extreme", 'echo "== end"']) + "\n",
        encoding="utf-8", newline="\n")
    path = wsl(f"wslpath -u '{run}'").strip()
    out = wsl(f"sh '{path}'")

    def part(name: str) -> list[str]:
        text = out.split(f"== {name}\n", 1)[1].split("\n== ", 1)[0]
        return text.strip().splitlines()

    for name, draws in (("settings", "true"), ("twice", "true"), ("cpu", "false")):
        if part(name) != screen_start(draws):
            die(f"intel-next screen ({name}) writes {part(name)}, "
                f"want {screen_start(draws)}")
    # typed too early it changes nothing; after that start the usual ones are back
    if part("early") != screen_start("true"):
        die(f"intel-next before the start writes {part('early')}")
    for name in ("back", "cpuback"):
        if part(name) != HANG_START:
            die(f"intel-next ({name}) leaves {part(name)}, want {HANG_START}")
    if part("mark") != ["intel_extreme"]:
        die(f"intel-next screen leaves {part('mark')}")
    for name, want in (("before", "intel_extreme has the screen."),
            ("runs", "Intel's own screen code runs."),
            ("failed", "Intel's own screen code does not run."),
            ("after", "intel_extreme has the screen again.")):
        if not part(name)[0].startswith(want):
            die(f"intel-next, {name}: {part(name)}")
    print("intel-next ok: the planted settings, one start with the screen, and back")


# the functions that a driver shows
DRIVER_HOOKS = {"api_version", "find_device", "init_driver", "init_hardware",
    "publish_devices", "uninit_driver"}
NM = f"{GENERATED}/cross-tools-x86_64/bin/x86_64-unknown-haiku-nm"


def check_intel_gpu(out: str) -> None:
    """Intel's own driver in the image belongs to the kernel there:
    it was made after that kernel, and the kernel has every name that it asks
    for. check_image() compared it with the one of the last build already."""
    built, relative = BUILT["intel_gpu"]
    linked = f"{GENERATED}/objects/haiku/x86_64/release/system/kernel/kernel.so"
    wsl(f"test ! '{linked}' -nt '{built}' "
        "|| { echo 'intel_gpu is older than the kernel of the last build'; exit 1; }")

    def names(path: str, which: str) -> dict[str, str]:
        found = {}
        for line in wsl(f"'{NM}' -D {which} '{path}'").splitlines():
            kind, name = line.split()[-2:]
            found[name.split("@")[0]] = kind
        return found

    driver = f"{out}/haiku/{relative}"
    kernel = names(f"{out}/haiku/kernel_x86_64", "--defined-only")
    asked = [name for name, kind in names(driver, "--undefined-only").items()
        if kind == "U"]
    if len(kernel) < 1000 or not asked:
        die(f"cannot read the names: kernel {len(kernel)}, intel_gpu {len(asked)}")
    missing = sorted(name for name in asked if name not in kernel)
    if missing:
        die(f"intel_gpu does not belong to this kernel, which has no {missing}")
    shown = {name for name in names(driver, "--defined-only")
        if not name.startswith("_gSharedObject")}
    if shown != DRIVER_HOOKS:
        die(f"intel_gpu shows {sorted(shown)}")
    print(f"intel_gpu belongs to the kernel: {len(asked)} names of it")


def check_maker(commit: str) -> None:
    """The settings of the stick for Intel's own driver. radeon_hd is the usual
    one there, which check_image() compares."""
    plant = blob(commit, "scripts/plant-m10-stick.sh").decode().replace("\r\n", "\n")
    block = plant.split("\nmaker|video|hang)", 1)[1].split("\n\t;;", 1)[0]
    planted = block.split("printf '%s\\n' ", 1)[1].split(" > ", 1)[0]
    lines = [line.replace("~", " ") for line in
        planted.replace("\\\n", " ").replace("\\ ", "~").split()]
    if lines != INTEL_MAKER:
        die(f"plant-m10-stick.sh hang plants {lines}, want {INTEL_MAKER}")
    video = ('if [ "$1" = video ] || [ -n "${HANG_VIDEO:-}" ]; then\n'
        f"\t\techo '{INTEL_MAKER_VIDEO}' >> \"$STAGE/intel_extreme\"\n")
    if video not in block:
        die(f"plant-m10-stick.sh: HANG_VIDEO does not add '{INTEL_MAKER_VIDEO}'")
    if "boot/radeon_hd" not in block:
        die("plant-m10-stick.sh hang does not plant the usual radeon_hd")
    print("maker, video and hang settings ok")


def check_p7(commit: str, stage: Path) -> None:
    """#5567 P6 stick: "plant-m10-stick.sh p7" plants the HP's p7h only
    (h1 with every P6 switch on and gpu_debug; P6 on Intel is off, #5649).
    p7h ends the stick without writing intel_extreme. p6-measure proves each
    switch by its gpu_debug line."""
    plant = blob(commit, "scripts/plant-m10-stick.sh").decode()
    block = plant.split("\np7)", 1)[1].split(";;", 1)[0] if "\np7)" in plant else ""
    for line in P7_HP:
        if line.replace(" ", "\\ ") not in block:
            die(f"plant-m10-stick.sh p7: no '{line}'")
    if '"$STAGE/radeon_hd"' not in block:
        die("plant-m10-stick.sh p7 does not plant radeon_hd")
    if '"$STAGE/intel_extreme"' in block:
        die("plant-m10-stick.sh p7 still plants intel_extreme")
    def order(text: str, lines: list[str]) -> list[str]:
        return sorted(lines, key=lambda l: text.index(l.replace(" ", "\\ ")))
    if order(block, P7_HP) != P7_HP:
        die(f"plant-m10-stick.sh p7: radeon_hd order is not {P7_HP}")
    thermal = [b.split("\nfi", 1)[0] for b in plant.split("\nif ")[1:]]
    thermal = [b for b in thermal if '= p7 ]' in b]
    if len(thermal) != 1 or "echo 'r5_thermal_stats true' >> \"$STAGE/kernel\"" \
            not in thermal[0]:
        die("plant-m10-stick.sh p7: no r5_thermal_stats true appended to the kernel file")
    i = "$T/us/kernel/drivers/intel_extreme"
    r = "$T/us/kernel/drivers/radeon_hd"
    hp_file = "printf '" + "\\n".join(P7_HP) + "\\n' > " + r
    script = ["#!/bin/sh", "set -u", "T=/tmp/r5-pre-stick-p7", "rm -rf $T",
              "mkdir -p $T/home/p6 $T/us/kernel/drivers $T/bin",
              "export PATH=$T/bin:$PATH",
              "export R5_HOME=$T/home R5_USER_SETTINGS=$T/us",
              "export BOOT_NEXT_YES=0", 'D="$(dirname "$0")"',
              # HP-only p7h
              hp_file,
              'R5_P6_MACHINE=hp sh "$D/boot-next" > $T/o1 || echo "p7h boot-next failed"',
              'echo "== p7h out"', "cat $T/o1",
              'echo "== p7h radeon"', f"cat {r} 2>/dev/null || echo '(none)'",
              'echo "== p7h intel"', f"cat {i} 2>/dev/null || echo '(none)'"]
    # p6-measure: every switch's line, and a start without them
    good = ["KERN: [9.0] app_server: compositor: perf round 1 rect_compose 1 "
            "lean_barriers 1 draw_two_runs 1 share_wait_us 1000",
            "KERN: [9.1] app_server: gpu compositor on radv (AMD Radeon)",
            "KERN: [9.3] app_server: gpu draw two runs in flight (setting)",
            "KERN: [20.0] app_server: compositor: compose scanout regions 3 "
            "rects 2 layer barriers 4 skipped 5 per frame (rect 1 lean 1) in layer 3",
            "KERN: [20.0] app_server: compositor: compose async frames 40 "
            "animating 7 of 600",
            "KERN: [20.0] app_server: compositor: share wait landed 6 missed 1 "
            "max 800 us of 1000",
            "KERN: [20.1] app_server: gpu draw: draw snapshots glass 3 opaque 4 "
            "runs overlapped 9 offscreen uploads 5 skipped 2"]
    bad = ["KERN: [9.0] app_server: compositor: perf round 1 rect_compose 0 "
           "lean_barriers 0 draw_two_runs 0 share_wait_us 0",
           "KERN: [9.1] app_server: gpu compositor on radv (AMD Radeon)"]
    for name, boot, lines in (("p7h-good", "p7h", good),
                              ("p7h-bad", "p7h", bad)):
        script += [f"mkdir -p $T/m/{name}",
                   f"printf 'gpu_p6_boot {boot}\\n' > $T/m/{name}/settings",
                   "printf '%s\\n' " + " ".join(f"'{l}'" for l in lines)
                   + f" > $T/m/{name}/syslog.txt",
                   f'echo "== m {name}"',
                   f'sh "$D/p6-measure" checks $T/m/{name} || true']
    run = stage / "run-p7.sh"
    run.write_text("\n".join(script) + "\n", encoding="utf-8", newline="\n")
    path = wsl(f"wslpath -u '{run}'").strip()
    out = wsl(f"sh '{path}'")
    if "failed" in out:
        die(f"p7: boot-next failed: {out}")

    def part(name: str) -> list[str]:
        text = out.split(f"== {name}\n", 1)[1].split("\n== ", 1)[0]
        return [l for l in text.strip().splitlines() if l]

    if part("p7h radeon") != ["(none)"]:
        die(f"p7h: radeon_hd stays: {part('p7h radeon')}")
    if part("p7h intel") != ["(none)"]:
        die(f"p7h: intel_extreme written: {part('p7h intel')}")
    if "stick done" not in "\n".join(part("p7h out")):
        die(f"p7h: the stick is not done: {part('p7h out')}")
    m = {n: "\n".join(part(f"m {n}")) for n in ("p7h-good", "p7h-bad")}
    proofs = ["PASS #5567 switches read",
              "PASS A6 and A10: compose scanout regions",
              "PASS A12: compose async frames",
              "PASS I1: share wait landed 6 missed 1",
              "PASS A9: gpu draw two runs in flight (setting)",
              "PASS A5, A9, A14: draw snapshots",
              "INFO A9 draw runs overlapped 9",
              "INFO A10 barriers inside a layer per frame (largest) 3",
              "INFO A14 offscreen uploads skipped (largest 10 s count) 2"]
    for n, want in (("p7h-good", proofs),
                    ("p7h-bad", ["FAIL #5567 switches not read",
                                 "FAIL A6 and A10: no 'compose scanout regions",
                                 "FAIL A12: no 'compose async frames",
                                 "FAIL I1: no 'share wait landed",
                                 "FAIL A9: no 'gpu draw two runs in flight (setting)'",
                                 "FAIL no 'draw snapshots glass"])):
        for w in want:
            if w not in m[n]:
                die(f"p7 {n}: p6-measure has no '{w}': {m[n]}")
    print("p7 p7h start ok")


def check_r3_boots(commit: str) -> None:
    """Round 3 from the planted file: boot-next saves twice (5625U, then a
    second computer), keeps the file as it is and restarts nothing."""
    stage = ROOT / "generated" / "_pre-stick-r3"
    stage.mkdir(parents=True, exist_ok=True)
    data = blob(commit, "distro/graphics/boot/boot-next").replace(b"\r\n", b"\n")
    (stage / "boot-next").write_bytes(data)
    p6m = blob(commit, "distro/graphics/boot/p6-measure").replace(b"\r\n", b"\n")
    (stage / "p6-measure").write_bytes(p6m)
    script = ["#!/bin/sh", "set -u", "T=/tmp/r5-pre-stick-r3", "rm -rf $T",
              "mkdir -p $T/home $T/us/kernel/drivers $T/ss",
              "printf 'KERN: CPU 0: updated from revision 0x1 to 0x2\\n' > $T/syslog",
              "export R5_HOME=$T/home R5_USER_SETTINGS=$T/us R5_SYSTEM_SETTINGS=$T/ss",
              "export R5_SYSLOG=$T/syslog BOOT_NEXT_YES=0", 'D="$(dirname "$0")"',
              "printf '" + "\\n".join(R3_BOOT) + "\\n' > $T/us/kernel/drivers/radeon_hd"]
    for i in (1, 2):
        script.append(f'sh "$D/boot-next" > $T/out{i} 2>&1 || echo "step {i} boot-next failed"')
        script.append(f'grep -q "^PASS" $T/out{i} || echo "step {i} no PASS"')
        script.append(f'grep -q "updated from" $T/out{i} || echo "step {i} no microcode line"')
        for kind in ("power", "card", "ucode"):
            script.append(f'test -s $T/home/round3/{i}-{kind}.txt || echo "no collect {i}-{kind}"')
    script.append('echo "== settings"')
    script.append("cat $T/us/kernel/drivers/radeon_hd 2>/dev/null || echo '(none)'")
    (stage / "run.sh").write_text("\n".join(script) + "\n", encoding="utf-8", newline="\n")
    path = wsl(f"wslpath -u '{stage / 'run.sh'}'").strip()
    out = wsl(f"sh '{path}'")
    head, _, tail = out.partition("== settings")
    if head.strip():
        die(f"round3 boot-next sandbox: {out}")
    got = [line for line in tail.strip().splitlines() if line]
    if got != R3_BOOT:
        die(f"round3: boot-next changed the settings to {got}, want {R3_BOOT}")
    print("round3 boot-next saves twice, settings kept, no restart")


def check_m12_sources(commit: str) -> None:
    check = blob(commit, "distro/graphics/boot/check").decode("utf-8")
    for pattern, text, path in M12_LINES:
        if pattern not in check:
            die(f"check has no M12 line {pattern!r}")
        if text.encode() not in blob(commit, path):
            die(f"{path} at {commit} does not print {text!r} (check: {pattern!r})")
    # M13 stick: the planted boot 1 is M13's (an M12 stick had M12's)
    settings = blob(commit, "distro/graphics/boot/radeon_hd").decode("utf-8").split()
    if " ".join(settings) not in (" ".join(" ".join(M12_BOOTS["1"]).split()),
            " ".join(" ".join(M13_BOOTS["1"]).split()),
            " ".join(" ".join(M13F_BOOTS["1"]).split()),
            " ".join(R3_BOOT)):
        die(f"distro/graphics/boot/radeon_hd is not M12, M13, M13f or round 3 boot 1: {settings}")
    print(f"m12 lines {len(M12_LINES)} have a source at {commit}")


def check_m12_boots(commit: str) -> None:
    """The M12 order 1, 2, 3, 4 (M11's), done, in a sandbox in WSL."""
    stage = ROOT / "generated" / "_pre-stick-m12"
    stage.mkdir(parents=True, exist_ok=True)
    for name in ("boot-next", "check"):
        data = blob(commit, f"distro/graphics/boot/{name}").replace(b"\r\n", b"\n")
        (stage / name).write_bytes(data)
    steps = ["m12", "", "", "", ""]
    script = ["#!/bin/sh", "set -u", "T=/tmp/r5-pre-stick-m12", "rm -rf $T",
              "mkdir -p $T/home $T/us $T/ss $T/cache",
              "echo 'selftest done' > $T/cache/r5-gpu-selftest.txt",
              "echo x > $T/syslog",
              "export R5_HOME=$T/home R5_USER_SETTINGS=$T/us R5_SYSTEM_SETTINGS=$T/ss",
              "export R5_SYSLOG=$T/syslog R5_CACHE=$T/cache CHECK_WAIT=0 CHECK_LIVE=0",
              "export BOOT_NEXT_YES=0", 'D="$(dirname "$0")"']
    for i, arg in enumerate(steps):
        script.append(f'sh "$D/boot-next" {arg} > /dev/null || echo "step {i} boot-next failed"')
        script.append(f'echo "== step {i} next $(cat $T/home/m12/next)"')
        script.append("cat $T/us/kernel/drivers/radeon_hd 2>/dev/null || echo '(none)'")
        script.append(f'sh "$D/check" 2>/dev/null | grep "^boot " || true')
    (stage / "run.sh").write_text("\n".join(script) + "\n", encoding="utf-8", newline="\n")
    path = wsl(f"wslpath -u '{stage / 'run.sh'}'").strip()
    out = wsl(f"sh '{path}'")
    blocks = out.split("== step ")[1:]
    if len(blocks) != len(steps):
        die(f"m12 boot-next sandbox: {out}")
    for block in blocks:
        lines = [line for line in block.strip().splitlines() if line]
        boot = lines[0].split("next ", 1)[1]
        # after boot 4 the M11 note says done; the M12 note stays at 4
        got = [line for line in lines[1:] if not line.startswith("boot ")]
        if boot == "4" and got == ["(none)"]:
            boot = "done"
        want = M12_BOOTS.get(boot, "unknown")
        if want is None:
            if got != ["(none)"]:
                die(f"m12: after boot 4 a settings file stays: {got}")
        elif got != want:
            die(f"m12 boot {boot}: boot-next wrote {got}, want {want}")
        else:
            seen = [line for line in lines if line.startswith("boot ")]
            stick = "m11" if boot == "4" else "m12"
            if seen != [f"boot {boot} ({stick})"]:
                die(f"m12 boot {boot}: check says {seen}")
        print(f"m12 boot {boot} settings ok")


def check_m11_sources(commit: str) -> None:
    check = blob(commit, "distro/graphics/boot/check").decode("utf-8")
    for pattern, text, path in M11_LINES:
        if pattern not in check:
            die(f"check has no M11 line {pattern!r}")
        if text.encode() not in blob(commit, path):
            die(f"{path} at {commit} does not print {text!r} (check: {pattern!r})")
    print(f"m11 lines {len(M11_LINES)} have a source at {commit}")


def check_m11_boots(commit: str) -> None:
    """boot-next and check from this commit, in a sandbox in WSL."""
    stage = ROOT / "generated" / "_pre-stick-m11"
    stage.mkdir(parents=True, exist_ok=True)
    for name in ("boot-next", "check"):
        data = blob(commit, f"distro/graphics/boot/{name}").replace(b"\r\n", b"\n")
        (stage / name).write_bytes(data)
    steps = ["m11", "", "", "", ""]
    script = ["#!/bin/sh", "set -u", "T=/tmp/r5-pre-stick-m11", "rm -rf $T",
              "mkdir -p $T/home $T/us $T/ss $T/cache",
              "echo 'selftest done' > $T/cache/r5-gpu-selftest.txt",
              "echo x > $T/syslog",
              "export R5_HOME=$T/home R5_USER_SETTINGS=$T/us R5_SYSTEM_SETTINGS=$T/ss",
              "export R5_SYSLOG=$T/syslog R5_CACHE=$T/cache CHECK_WAIT=0 CHECK_LIVE=0",
              "export BOOT_NEXT_YES=0", 'D="$(dirname "$0")"']
    for i, arg in enumerate(steps):
        script.append(f'sh "$D/boot-next" {arg} > /dev/null || echo "step {i} boot-next failed"')
        script.append(f'echo "== step {i} next $(cat $T/home/m11/next)"')
        script.append("cat $T/us/kernel/drivers/radeon_hd 2>/dev/null || echo '(none)'")
        script.append(f'sh "$D/check" 2>/dev/null | grep "^boot " || true')
    (stage / "run.sh").write_text("\n".join(script) + "\n", encoding="utf-8", newline="\n")
    path = wsl(f"wslpath -u '{stage / 'run.sh'}'").strip()
    out = wsl(f"sh '{path}'")
    blocks = out.split("== step ")[1:]
    if len(blocks) != len(steps):
        die(f"boot-next sandbox: {out}")
    for block in blocks:
        lines = [line for line in block.strip().splitlines() if line]
        boot = lines[0].split("next ", 1)[1]
        want = M11_BOOTS.get(boot, "unknown")
        got = [line for line in lines[1:] if not line.startswith("boot ")]
        if want is None:
            if got != ["(none)"]:
                die(f"after boot 4 a settings file stays: {got}")
        elif got != want:
            die(f"boot {boot}: boot-next wrote {got}, want {want}")
        else:
            seen = [line for line in lines if line.startswith("boot ")]
            if seen != [f"boot {boot} (m11)"]:
                die(f"boot {boot}: check says {seen}")
        print(f"m11 boot {boot} settings ok")


def die(message: str) -> None:
    print(f"MIX: {message}", file=sys.stderr)
    raise SystemExit(1)


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def head_commit() -> str:
    try:
        out = subprocess.check_output(
            ["git", "-C", str(ROOT), "rev-parse", "HEAD"], text=True)
    except (OSError, subprocess.CalledProcessError) as error:
        die(f"cannot read the branch head: {error}")
    return out.strip()


def blob(commit: str, relative: str) -> bytes:
    try:
        return subprocess.check_output(
            ["git", "-C", str(ROOT), "show", f"{commit}:{relative}"])
    except subprocess.CalledProcessError:
        die(f"{relative} is not in {commit}")


def at_head(commit: str, relative: str) -> None:
    """The worktree file is the file at this commit. Git's filters apply."""
    result = subprocess.run(
        ["git", "-C", str(ROOT), "diff", "--quiet", commit, "--", relative],
        capture_output=True, text=True)
    if result.returncode != 0:
        die(f"{relative} in the worktree is not {commit}")


def source_list() -> tuple[str, ...]:
    path = ROOT / "scripts" / "apply-radeon.py"
    module = ast.parse(path.read_text(encoding="utf-8"))
    for node in module.body:
        if not isinstance(node, ast.Assign):
            continue
        for target in node.targets:
            if isinstance(target, ast.Name) and target.id == "FILES":
                value = ast.literal_eval(node.value)
                return tuple(value)
    die("apply-radeon.py has no FILES list")


def pinned_sha(package: str) -> str:
    """The sha256 the branch pins for a package. Packages are not in git
    (#4681): the hash is in distro/packages/packages.sha256, and the build
    takes the file from the cache or the GitHub Release by that hash. A
    local build output, when present, must match it."""
    pins = ROOT / "distro" / "packages" / "packages.sha256"
    pinned = None
    for line in pins.read_text(encoding="utf-8").splitlines():
        fields = line.split()
        if len(fields) >= 2 and fields[0] == package:
            pinned = fields[1]
    if pinned is None:
        die(f"{package} has no line in distro/packages/packages.sha256")
    local = ROOT / "distro" / "packages" / "x86_64" / package
    if local.exists() and sha256(local.read_bytes()) != pinned:
        die(f"{local} does not match its pin {pinned}")
    return pinned


# The host tools (package, bfs_shell) need libroot_build.so; jam sets this
# path itself, a plain WSL shell does not, and an elevated write-stick.py
# starts with a fresh environment (13 Dec 2026).
HOST_LIBS = f"export LD_LIBRARY_PATH={GENERATED}/objects/linux/lib; "


def wsl(script: str) -> str:
    try:
        out = subprocess.check_output(
            ["wsl", "-e", "bash", "-lc", HOST_LIBS + script], text=True,
            stderr=subprocess.STDOUT)
    except subprocess.CalledProcessError as error:
        die(error.stdout or str(error))
    return out


def tree_hashes(relatives: list[str]) -> dict[str, str]:
    lines = "\n".join(
        f"sha256sum {HAIKU}/{relative}" for relative in relatives)
    text = wsl(lines)
    found = {}
    for line in text.splitlines():
        parts = line.split(None, 1)
        if len(parts) != 2:
            continue
        digest, name = parts
        relative = name.replace(f"{HAIKU}/", "", 1)
        found[relative] = digest
    return found


def check_sources(commit: str) -> None:
    copied = list(source_list())
    loose = list(SCRIPTS.values()) + [
        "distro/graphics/src/bin/r5-wsi-window-test/r5-wsi-window-test.sh"]
    tree = tree_hashes(copied)
    matched = 0
    for haiku_rel in copied:
        relative = f"distro/graphics/{haiku_rel}"
        at_head(commit, relative)
        work = ROOT / relative
        if not work.is_file():
            die(f"{relative} is missing in the worktree at {commit}")
        digest = sha256(work.read_bytes())
        if tree.get(haiku_rel) != digest:
            die(
                f"{haiku_rel} in the Haiku tree is not the worktree copy at {commit}: "
                f"tree {tree.get(haiku_rel)} worktree {digest}")
        matched += 1
    print(f"sources {matched} match {commit}")
    for relative in loose:
        at_head(commit, relative)
    check_login_sources(commit)


def check_login_sources(commit: str) -> None:
    tree = tree_hashes([haiku_rel for haiku_rel, _work in LOGIN_SOURCES])
    matched = 0
    for haiku_rel, relative in LOGIN_SOURCES:
        at_head(commit, relative)
        work = ROOT / relative
        if not work.is_file():
            die(f"{relative} is missing in the worktree at {commit}")
        digest = sha256(work.read_bytes())
        if tree.get(haiku_rel) != digest:
            die(
                f"{haiku_rel} in the Haiku tree is not the worktree copy at {commit}: "
                f"tree {tree.get(haiku_rel)} worktree {digest}")
        matched += 1
    print(f"login sources {matched} match {commit}")


def extract(iso_wsl: str, out: str) -> None:
    gets = [f"cp myfs/system/packages/{HAIKU_PKG} :{out}/{HAIKU_PKG}"]
    for package in PACKAGES:
        gets.append(f"cp myfs/system/packages/{package} :{out}/{package}")
    script = ROOT / "generated" / "_pre-stick-extract.sh"
    script.write_text(
        "#!/bin/bash\nset -eu\n"
        f"rm -rf {out}\nmkdir -p {out}/haiku {out}/teapot {out}/tools\n"
        f"'{BFS}' --start-offset {OFFSET} '{iso_wsl}' <<EOF\n"
        + "\n".join(gets) + "\nquit\nEOF\n"
        f"'{PKG}' extract -C {out}/haiku {out}/{HAIKU_PKG}\n"
        f"'{PKG}' extract -C {out}/teapot {out}/vulkanteapot-1.0.0-9-x86_64.hpkg\n"
        f"'{PKG}' extract -C {out}/tools {out}/vulkan_tools-1.4.367-2-x86_64.hpkg\n"
        f"test -s {out}/haiku/bin/r5-gpu-selftest\n"
        f"test -s {out}/haiku/servers/app_server\n"
        f"test -s {out}/haiku/apps/Login\n"
        f"test -s {out}/haiku/add-ons/kernel/drivers/dev/graphics/radeon_hd\n"
        f"test -s {out}/teapot/bin/r5-wsi-window-test.sh\n"
        f"mkdir -p {out}/home {out}/bin\n"
        f"'{BFS}' --start-offset {OFFSET} '{iso_wsl}' <<EOF\n"
        + "".join(
            f"cp myfs/home/{name} :{out}/home/{name}\n" for name in HOME)
        + "".join(
            f"cp myfs/system/non-packaged/bin/{name} :{out}/bin/{name}\n"
            for name in SCRIPTS)
        + f"cp myfs/system/settings/kernel/drivers/radeon_hd :{out}/home/radeon_hd\n"
        + f"cp myfs/system/settings/kernel/drivers/kernel :{out}/home/kernel\n"
        "quit\nEOF\n"
        + "".join(f"test -s {out}/bin/{name}\n" for name in SCRIPTS),
        encoding="utf-8", newline="\n")
    wsl_script = wsl(f"wslpath -u '{script}'").strip()
    wsl(f"sed -i 's/\\r$//' '{wsl_script}' && bash '{wsl_script}'")


def file_sha_wsl(path: str) -> str:
    line = wsl(f"sha256sum '{path}'").strip().split()
    if not line:
        die(f"no hash for {path}")
    return line[0]


def check_image(commit: str, iso: str) -> None:
    iso_wsl = wsl(f"wslpath -u '{iso}'").strip()
    out = "/tmp/r5-pre-stick"
    extract(iso_wsl, out)
    selftest = Path(wsl(f"wslpath -w {out}/haiku/bin/r5-gpu-selftest").strip())
    data = selftest.read_bytes()
    for needle in STRINGS:
        if needle not in data:
            die(f"r5-gpu-selftest has no {needle.decode()}; the image is the old selftest")
        print(f"string {needle.decode()}")
    for name, (built, image) in BUILT.items():
        image_sha = file_sha_wsl(f"{out}/haiku/{image}")
        built_sha = file_sha_wsl(built)
        if image_sha != built_sha:
            die(
                f"{name} in the image is not the build from {commit}: "
                f"image {image_sha} build {built_sha}")
        print(f"binary {name} {image_sha}")
    # The boot tools come from distro/graphics/boot through the image, in
    # /boot/system/non-packaged/bin, which PATH puts before the old copies
    # in the mesa_radv package (docs/STICK-BOOT-TOOLS.md).
    for name, relative in SCRIPTS.items():
        image_sha = file_sha_wsl(f"{out}/bin/{name}")
        committed = sha256(blob(commit, relative))
        if image_sha != committed:
            die(
                f"{name} in the image is not {commit}: "
                f"image {image_sha} branch {committed}")
        wsl(f"test -x '{out}/bin/{name}' || {{ echo '{name} is not executable'; exit 1; }}")
        print(f"script {name} {image_sha}")
    window = sha256(blob(
        commit, "distro/graphics/src/bin/r5-wsi-window-test/r5-wsi-window-test.sh"))
    packed = file_sha_wsl(f"{out}/teapot/bin/r5-wsi-window-test.sh")
    if packed != window:
        die(
            f"r5-wsi-window-test.sh in the image is not {commit}: "
            f"image {packed} branch {window}")
    print(f"script r5-wsi-window-test.sh {packed}")
    for package in PACKAGES:
        image_sha = file_sha_wsl(f"{out}/{package}")
        disk = pinned_sha(package)
        if image_sha != disk:
            die(f"{package} in the image is {image_sha}, the branch pin is {disk}")
        print(f"package {package} {image_sha}")
    for name in HOME:
        image_sha = file_sha_wsl(f"{out}/home/{name}")
        committed = sha256(blob(commit, f"distro/graphics/boot/{name}"))
        if image_sha != committed:
            die(
                f"home {name} is not {commit}: "
                f"image {image_sha} branch {committed}")
        print(f"home {name} {image_sha}")
    settings = file_sha_wsl(f"{out}/home/radeon_hd")
    wanted = sha256(blob(commit, "distro/graphics/boot/radeon_hd"))
    # A perf1 stick (plant-m10-stick.sh perf1) plants boot A instead, a p6
    # stick (plant-m10-stick.sh p6) its start HP 1.
    if settings == sha256(PERF1_A):
        print(f"home radeon_hd {settings} (perf1 boot A)")
    elif settings == sha256(P6_HP1):
        print(f"home radeon_hd {settings} (p6 start HP 1)")
    elif settings == sha256(P6_HP_H1):
        print(f"home radeon_hd {settings} (p6 start HP h1)")
    elif settings == sha256(I8_HP):
        print(f"home radeon_hd {settings} (I8 stick, AMD start r)")
    elif settings == sha256(AMD_MAKER):
        print(f"home radeon_hd {settings} (AMD's own driver)")
    elif settings == sha256(P6_HP_P7H):
        print(f"home radeon_hd {settings} (p7 start HP p7h)")
    elif settings != wanted:
        die(
            f"boot 1 settings are not {commit} or perf1 boot A: "
            f"image {settings} branch {wanted} perf1 {sha256(PERF1_A)}")
    else:
        print(f"home radeon_hd {settings}")
    kernel = Path(wsl(f"wslpath -w '{out}/home/kernel'").strip()).read_text(
        encoding="utf-8", errors="replace").split()
    for key, value in (("syslog_time_stamps", "true"), ("syslog_max_size", "4M"),
            ("syslog_buffer_size", "262144")):
        if key not in kernel or kernel[kernel.index(key) + 1] != value:
            die(f"planted kernel settings have no {key} {value}: {kernel}")
    print("home kernel syslog_buffer_size 262144")
    check_intel_gpu(out)
    check_m11_image(out)


def check_m11_image(out: str) -> None:
    for relative in M11_IMAGE:
        wsl(f"test -s '{out}/{relative}' || {{ echo 'missing {relative}'; exit 1; }}")
        print(f"m11 program {relative}")
    for relative, needles in M11_STRINGS.items():
        data = Path(wsl(f"wslpath -w '{out}/{relative}'").strip()).read_bytes()
        for needle in needles:
            if needle not in data:
                die(f"{relative} in the image has no {needle.decode()}; an older build")
            print(f"m11 string {relative} {needle.decode()}")
    for relative, needles in M12_STRINGS.items():
        data = Path(wsl(f"wslpath -w '{out}/{relative}'").strip()).read_bytes()
        for needle in needles:
            if needle not in data:
                die(f"{relative} in the image has no {needle.decode()}; an older build")
            print(f"m12 string {relative} {needle.decode()}")
    for relative, needles in M13_STRINGS.items():
        data = Path(wsl(f"wslpath -w '{out}/{relative}'").strip()).read_bytes()
        for needle in needles:
            if needle not in data:
                die(f"{relative} in the image has no {needle.decode()}; an older build")
            print(f"m13 string {relative} {needle.decode()}")


def main() -> int:
    if len(sys.argv) != 2:
        die("usage: check-pre-stick.py IMAGE | --paper")
    commit = head_commit()
    print(f"branch HEAD {commit}")
    check_m11_sources(commit)
    check_m11_boots(commit)
    check_m12_sources(commit)
    check_m12_boots(commit)
    check_m13_sources(commit)
    check_m13_boots(commit)
    check_m13f_boots(commit)
    check_r3_boots(commit)
    check_perf1_boots(commit)
    check_p6_boots(commit)
    check_i8_boots(commit)
    check_intel_next(commit)
    check_maker(commit)
    if sys.argv[1] == "--paper":
        # M11: the lines and the settings per boot, before an image exists.
        print(f"pre-stick paper ok {commit}")
        return 0
    iso = str(Path(sys.argv[1]).resolve())
    if not Path(iso).is_file():
        die(f"no image at {iso}")
    check_sources(commit)
    check_image(commit, iso)
    print(f"pre-stick ok {commit}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
