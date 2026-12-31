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
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def wsl_home() -> str:
    """The home folder in WSL: this script runs on Windows."""
    return subprocess.run(["wsl", "-e", "sh", "-c", 'printf %s "$HOME"'],
        capture_output=True, text=True, check=True).stdout


HAIKU = f"{wsl_home()}/r5os/haiku"
GENERATED = f"{HAIKU}/generated.x86_64"
BFS = f"{GENERATED}/objects/linux/x86_64/release/tools/bfs_shell/bfs_shell"
PKG = f"{GENERATED}/objects/linux/x86_64/release/tools/package/package"
OFFSET = "6291456"

PACKAGES = (
    "mesa_lavapipe-26.3.2-18-x86_64.hpkg",
    "mesa_radv-26.3.2-18-x86_64.hpkg",
    "mesa_anv-26.3.2-18-x86_64.hpkg",
    "vulkan_loader-1.4.367-6-x86_64.hpkg",
    "vulkan_tools-1.4.367-4-x86_64.hpkg",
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
    "amd_gpu": (
        f"{GENERATED}/objects/haiku/x86_64/release/add-ons/kernel/drivers/graphics/amd_gpu/amd_gpu",
        "add-ons/kernel/drivers/dev/graphics/amd_gpu",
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


# GPU performance round 1, stick 1 (docs/archive/GPU-ROUND1-STICK1.md):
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
# The sticks for AMD's own driver (plant-m10-stick.sh amd, amd-flips and
# amd-default). On the last one no line turns anything on.
AMD_DESKTOP = ("gpu_present", "gpu_opengl", "gpu_compositor", "gpu_app_server",
    "gpu_compositor_scanout", "gpu_page_flip")
AMD_MAKER = {
    mode: ("gpu_maker_core true\ngpu_debug true\n"
        + "".join(f"{name} {renders}\n" for name in AMD_DESKTOP)).encode()
    for mode, renders in (("amd", "false"), ("amd-flips", "true"))}
AMD_MAKER["amd-default"] = b"gpu_debug true\n"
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
# boot-next writes after it (stick 3's since 16 Dec 2026).
P6_ON = ["gpu_debug true", "gpu_rect_compose true", "gpu_lean_barriers true",
         "gpu_draw_two_runs true", "gpu_share_wait_us 1000", "gpu_shadow_analytic true",
         "gpu_glass_images true", "gpu_draw_spare_image true"]
P6_PLANT = ["gpu_debug true", "gpu_p6_boot 1"]
P6_STARTS = [
    P6_ON + ["gpu_page_flip true", "gpu_multi_scanout false",
             "hardware_cursor true", "gpu_p6_boot 2"],
    P6_ON + ["gpu_page_flip false", "gpu_multi_scanout true",
             "hardware_cursor true", "gpu_p6_boot 3"],
    ["gpu_debug true", "gpu_selftest true", "gpu_hang_test 2", "gpu_p6_boot r3"],
    None]


def check_p6_boots(commit: str) -> None:
    """The p6 starts from the planted file."""
    stage = ROOT / "generated" / "_pre-stick-p6"
    stage.mkdir(parents=True, exist_ok=True)
    data = blob(commit, "distro/graphics/boot/boot-next").replace(b"\r\n", b"\n")
    (stage / "boot-next").write_bytes(data)
    p6m = blob(commit, "distro/graphics/boot/p6-measure").replace(b"\r\n", b"\n")
    (stage / "p6-measure").write_bytes(p6m)
    plant = blob(commit, "scripts/plant-m10-stick.sh").decode()
    if "gpu_debug true\\ngpu_p6_boot 1" not in plant:
        die("plant-m10-stick.sh p6 does not plant start 1")
    settings = "$T/us/kernel/drivers/radeon_hd"
    script = ["#!/bin/sh", "set -u", "T=/tmp/r5-pre-stick-p6", "rm -rf $T",
              "mkdir -p $T/home $T/us/kernel/drivers",
              "export R5_HOME=$T/home R5_USER_SETTINGS=$T/us",
              "export BOOT_NEXT_YES=0", 'D="$(dirname "$0")"',
              "printf '" + "\\n".join(P6_PLANT) + f"\\n' > {settings}"]
    for i in range(len(P6_STARTS)):
        script.append(f'sh "$D/boot-next" > /dev/null || echo "step {i} boot-next failed"')
        script.append(f'echo "== step {i}"')
        script.append(f"cat {settings} 2>/dev/null || echo '(none)'")
    run = stage / "run.sh"
    run.write_text("\n".join(script) + "\n", encoding="utf-8", newline="\n")
    path = wsl(f"wslpath -u '{run}'").strip()
    out = wsl(f"sh '{path}'")
    blocks = out.split("== step ")[1:]
    if len(blocks) != len(P6_STARTS) or "failed" in out:
        die(f"p6 boot-next sandbox: {out}")
    for i, (block, want) in enumerate(zip(blocks, P6_STARTS)):
        got = [line for line in block.strip().splitlines()[1:] if line]
        if want is None:
            if got != ["(none)"]:
                die(f"p6: after the last start a settings file stays: {got}")
        elif got != want:
            die(f"p6 step {i}: boot-next wrote {got}, want {want}")
    print("p6 starts ok")
    check_p7(commit, stage)


# "INTEL_GPU_SCREEN=FILE plant-m10-stick.sh hang": Intel's own driver, and after
# "intel-next screen" one start with Intel's own screen code.
HANG_ALWAYS = ["gpu_debug true"]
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
        "gpu_maker_core true", "gpu_maker_screen true", "gpu_maker_screen_once true"]


# r5-machine-file on a PC: Login's own rule (MachineFiles.h) for a folder that the
# person cannot write. It counts the questions, and says no as Login does.
MACHINE_FILE = r"""
#include "MachineFiles.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

int
main(int argc, char** argv)
{
	const std::string settings = std::string(getenv("R5_SYSTEM_SETTINGS")) + "/";
	const std::string folder = settings + "kernel/drivers";
	const bool remove = argc >= 3 && strcmp(argv[1], "--remove") == 0;
	if (argc < 3 || (!remove && (argc != 3 || strcmp(argv[2], "-") != 0)))
		return 2;
	FILE* asked = fopen(getenv("R5_ASKED"), "a");
	fputs("asked\n", asked);
	fclose(asked);
	int result = 0;
	for (int i = remove ? 2 : 1; i < (remove ? argc : 2); i++) {
		if (strncmp(argv[i], "kernel/drivers/", 15) != 0
			|| !is_driver_file_allowed(argv[i] + 15, remove)) {
			fprintf(stderr, "r5-machine-file: %s: Operation not allowed\n",
				argv[i]);
			result = 1;
			continue;
		}
		const std::string file = settings + argv[i];
		chmod(folder.c_str(), 0755);
		unlink(file.c_str());
		if (!remove) {
			FILE* out = fopen(file.c_str(), "w");
			for (int c = getchar(); c != EOF; c = getchar())
				fputc(c, out);
			fclose(out);
			chmod(file.c_str(), 0444);
		}
		chmod(folder.c_str(), 0555);
	}
	return result;
}
"""


def check_as_administrator(commit: str) -> None:
    """intel-next as somebody who is not root, right after a start with Intel's own
    screen code, and what Login refuses. amd-next has the same marks."""
    stage = ROOT / "generated" / "_pre-stick-administrator"
    stage.mkdir(parents=True, exist_ok=True)
    for name, path in (("intel-next", "distro/graphics/boot/intel-next"),
            ("amd-next", "distro/graphics/boot/amd-next"),
            ("MachineFiles.h", "distro/users/MachineFiles.h")):
        (stage / name).write_bytes(blob(commit, path).replace(b"\r\n", b"\n"))
    (stage / "machine-file.cpp").write_text(MACHINE_FILE, encoding="utf-8",
        newline="\n")
    intel = ["intel_extreme_screen_screen_start", "intel_extreme_screen_start_try",
        "intel_extreme_screen_video_start"]
    amd = ["radeon_hd_screen_start", "radeon_hd_start_try", "radeon_hd_video_start"]
    run = stage / "run.sh"
    run.write_text("\n".join([
        "#!/bin/sh", "set -u", 'H="$(cd "$(dirname "$0")" && pwd)"', "T=$(mktemp -d)",
        "trap 'chmod -R u+w $T; rm -rf $T' EXIT", "d=$T/s/kernel/drivers",
        "[ $(id -u) != 0 ] || { echo 'this needs somebody who is not root'; exit 1; }",
        "export HOME=$T/home R5_SYSTEM_SETTINGS=$T/s R5_SYSLOG=$T/syslog",
        "export R5_GRAPHICS=$T/nodes R5_ASKED=$T/asked R5_KERNEL_ADDONS=$T/addons",
        "mkdir -p $HOME $T/nodes $T/bin $d", ": > $T/syslog",
        "g++ -Wall -Wextra -Werror -I$H $H/machine-file.cpp "
        "-o $T/bin/r5-machine-file || exit 1", "export PATH=$T/bin:$PATH",
        "echo '- drivers/bin/radeon_hd' > $T/s/packages",
        "printf '%s\\n' " + " ".join(f"'{line}'" for line in HANG_START)
        + " > $d/intel_extreme", ": > $d/radeon_hd",
        f"for mark in {' '.join(intel + amd)}; do : > $d/$mark; done",
        "chmod 444 $d/*", "chmod 555 $d",
        'echo "== screen"', ": > $T/asked", "sh $H/intel-next screen",
        'echo "== askedintel"', "cat $T/asked", 'echo "== settings"',
        "cat $d/intel_extreme",
        # the same card with marks again, and then the test of sleep
        "mkdir -p $T/own/bin; : > $T/own/bin/r5-screen-test",
        "chmod 755 $d",
        f"for mark in {' '.join(intel)}; do : > $d/$mark; done",
        "chmod 555 $d", 'echo "== sleep"', "R5_NON_PACKAGED=$T/own sh $H/intel-next sleep",
        'echo "== sleepsettings"', "cat $d/intel_extreme",
        'echo "== amd"', ": > $T/asked", "sh $H/amd-next amd",
        'echo "== askedamd"', "cat $T/asked",
        'echo "== left"', "ls $d",
        'echo "== refused"',
        "for target in kernel/drivers/other_start "
        "kernel/drivers/radeon_hd_/../../x_start kernel/drivers/radeon_hd_start_other "
        "network/x_start; do r5-machine-file --remove $target 2>&1; done",
        "echo text | r5-machine-file kernel/drivers/radeon_hd_screen_start - 2>&1",
        'echo "== end"']) + "\n", encoding="utf-8", newline="\n")
    path = wsl(f"wslpath -u '{run}'").strip()
    out = wsl(f"sh '{path}'")

    def part(name: str) -> list[str]:
        return out.split(f"== {name}\n", 1)[1].split("== ", 1)[0].splitlines()

    if part("screen")[:1] != ["In the next start the card renders."]:
        die(f"intel-next screen, not as root: {part('screen')}")
    if part("settings") != screen_start("true"):
        die(f"intel-next screen, not as root, writes {part('settings')}")
    if not part("sleep") or not part("sleep")[0].startswith("In the next start: sign"):
        die(f"intel-next sleep, not as root: {part('sleep')}")
    if part("sleepsettings") != screen_start("true") + ["gpu_screen_test true",
            "gpu_screen_sleep true"]:
        die(f"intel-next sleep, not as root, writes {part('sleepsettings')}")
    if part("amd") != ["The next start is with AMD's own driver. Restart now."]:
        die(f"amd-next amd, not as root: {part('amd')}")
    if part("left") != ["intel_extreme", "radeon_hd"]:
        die(f"marks that stay, not as root: {part('left')}")
    for name in ("askedintel", "askedamd"):
        # the settings, and all marks together
        if len(part(name)) != 2:
            die(f"questions for an administrator ({name}): {part(name)}")
    refused = part("refused")
    if len(refused) != 5 or any("Operation not allowed" not in line
            for line in refused):
        die(f"Login does not refuse: {refused}")
    print("not as root ok: the marks go with one Yes, and nothing else does")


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
        "export R5_NON_PACKAGED=$T/own R5_SCREEN_ANSWERS=$T/answers",
        "mkdir -p $HOME $T/nodes $d $T/own/bin", ": > $T/syslog",
        "say() { rm -f $T/nodes/*; [ -z \"$1\" ] || : > $T/nodes/$1; "
        "echo \"== $2\"; sh $N; }",
        "printf '%s\\n' " + " ".join(f"'{line}'" for line in HANG_START)
        + " > $d/intel_extreme",
        "say intel_extreme_000200 before",
        ": > $d/intel_extreme_screen_screen_start",
        ": > $d/intel_extreme_screen_start_try",
        'echo "== screen"', "sh $N screen", 'echo "== settings"',
        "cat $d/intel_extreme", 'echo "== mark"', "ls $d",
        "cp $d/intel_extreme $T/screen",
        'echo "== early"', "sh $N > $T/o; cat $d/intel_extreme",
        ": > $d/intel_extreme_screen_screen_start",
        "again() { cp $T/screen $d/intel_extreme; }",
        "say intel_gpu_000200 runs", "again", "say framebuffer failed", "again",
        "say intel_extreme_000200 after",
        'echo "== back"', "cat $d/intel_extreme", 'echo "== twice"',
        "sh $N screen > $T/o; cat $d/intel_extreme", 'echo "== cpu"',
        "sh $N screen cpu > $T/o; cat $d/intel_extreme", 'echo "== cpuback"',
        ": > $d/intel_extreme_screen_screen_start",
        "sh $N > $T/o; cat $d/intel_extreme",
        'echo "== noprogram"', "sh $N streaks",
        ": > $T/own/bin/r5-screen-test",
        'echo "== streaks"', "sh $N streaks > $T/o; cat $d/intel_extreme",
        'echo "== sleep"', "sh $N sleep > $T/o; cat $d/intel_extreme",
        "sh $N streaks > $T/o",
        "cp $d/intel_extreme $T/screen",
        # answers of an earlier start do not count
        "echo 'ANSWER: old' > $T/answers",
        "touch -d '1 hour ago' $T/answers", ": > $d/intel_extreme_screen_screen_start",
        "say intel_gpu_000200 old", "again",
        "printf 'ANSWER: new\\ndone after 1.0 s\\n' > $T/answers",
        "touch -d '1 minute ago' $d/intel_extreme_screen_screen_start",
        "say intel_extreme_000200 new", 'echo "== streaksback"',
        "cat $d/intel_extreme", 'echo "== end"']) + "\n",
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
    if part("noprogram") != ["FAIL: this stick was made without r5-screen-test."]:
        die(f"intel-next streaks without the program: {part('noprogram')}")
    if part("streaks") != screen_start("true") + ["gpu_screen_test true"]:
        die(f"intel-next streaks writes {part('streaks')}")
    if part("sleep") != screen_start("true") + ["gpu_screen_test true",
            "gpu_screen_sleep true"]:
        die(f"intel-next sleep writes {part('sleep')}")
    if "The test did NOT run." not in part("old") or "ANSWER: old" in part("old"):
        die(f"intel-next with old answers: {part('old')}")
    if not {"ANSWER: new", "The test is done."} <= set(part("new")):
        die(f"intel-next with answers: {part('new')}")
    if part("streaksback") != HANG_START:
        die(f"intel-next after streaks leaves {part('streaksback')}")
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


def check_maker_driver(out: str, name: str) -> None:
    """A maker's own driver in the image belongs to the kernel there:
    it was made after that kernel, and the kernel has every name that it asks
    for. check_image() compared it with the one of the last build already."""
    built, relative = BUILT[name]
    linked = f"{GENERATED}/objects/haiku/x86_64/release/system/kernel/kernel.so"
    wsl(f"test ! '{linked}' -nt '{built}' "
        f"|| {{ echo '{name} is older than the kernel of the last build'; exit 1; }}")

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
        die(f"cannot read the names: kernel {len(kernel)}, {name} {len(asked)}")
    missing = sorted(one for one in asked if one not in kernel)
    if missing:
        die(f"{name} does not belong to this kernel, which has no {missing}")
    shown = {name for name in names(driver, "--defined-only")
        if not name.startswith("_gSharedObject")}
    if shown != DRIVER_HOOKS:
        die(f"{name} shows {sorted(shown)}")
    print(f"{name} belongs to the kernel: {len(asked)} names of it")


# The drivers that plant-m10-stick.sh puts beside the image's package.
STICK_DRIVERS = ("intel_gpu", "intel_gpu_screen", "intel_xe", "amd_gpu")


def two_copies(planted: set[str], packaged: set[str], packages: str) -> list[str]:
    """What is wrong with the drivers of a stick. With a copy in the package and
    one in non-packaged, the kernel starts the first and then the other."""
    blocked = set(re.findall(
        r"^\s*add-ons/kernel/drivers/bin/(\S+)\s*$", packages, re.M))
    wrong = []
    for name in STICK_DRIVERS:
        if name in planted and name in packaged - blocked:
            wrong.append(f"{name} is in the image's package and in non-packaged")
        if name in packaged & blocked and name not in planted:
            wrong.append(f"{name} is blocked, and there is no other one")
    return wrong


def check_two_copies() -> None:
    """two_copies() itself."""
    both = {"intel_gpu"}
    text = "Package haiku {\n\tBlockedEntries {\n\t\tadd-ons/kernel/drivers/bin/%s\n\t}\n}\n"
    for planted, packaged, packages, wrong in (
            (set(), both, "", 0), (both, set(), "", 0), (both, both, "", 1),
            (both, both, text % "intel_gpu", 0), (set(), both, text % "intel_gpu", 1),
            (both, both, text % "intel_gpu_screen", 1),
            (set(), both, text % "radeon_hd", 0)):
        if len(two_copies(planted, packaged, packages)) != wrong:
            die(f"two_copies({planted}, {packaged}, {packages!r}) is wrong")
    print("one copy of each driver: the check works")


def check_one_copy(out: str) -> None:
    found = wsl(f"cd {out}; for d in planted haiku/add-ons/kernel/drivers/bin; do "
        "echo \"== $d\"; ls $d; done; echo '== end'; cat packages 2> /dev/null || true")
    planted, rest = found.split("== planted\n", 1)[1].split("== haiku", 1)
    packaged, packages = rest.split("\n", 1)[1].split("== end\n", 1)
    if "radeon_hd" not in packaged.split():
        die("cannot read which drivers are in the image's package")
    wrong = two_copies(set(planted.split()), set(packaged.split()), packages)
    if wrong:
        die("; ".join(wrong))
    print(f"one copy of each driver; planted: {' '.join(planted.split()) or 'none'}")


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


def check_amd_maker(commit: str) -> None:
    """What plant-m10-stick.sh plants for AMD's own driver, made by the lines of the
    script itself."""
    plant = blob(commit, "scripts/plant-m10-stick.sh").decode().replace("\r\n", "\n")
    block = plant.split("\namd | amd-flips)", 1)[1].split("\n\t;;", 1)[0]
    lines = block.split("draws=false", 1)[1].split("tr -d", 1)[0]
    default = plant.split("\namd-default)", 1)[1].split("\n\t;;", 1)[0]
    lines_of = {"amd": "draws=false" + lines, "amd-flips": "draws=false" + lines,
        "amd-default": next(line for line in default.splitlines() if "printf" in line)}
    for mode, script in lines_of.items():
        got = wsl(f"d=$(mktemp -d); STAGE=$d; set -- {mode}\n{script}\n"
            "cat $d/radeon_hd; rm -r $d")
        if got.replace("\r\n", "\n") != AMD_MAKER[mode].decode():
            die(f"plant-m10-stick.sh {mode} plants {got!r}")
    print("amd, amd-flips and amd-default settings ok")


def maker_is_default(commit: str, vendor: int, device: int) -> bool:
    """The answer of r5_gpu_maker.h itself, which the drivers get too."""
    with tempfile.TemporaryDirectory() as folder:
        for path in ("distro/graphics/headers/private/r5gpu/r5_gpu_maker.h",
                "distro/graphics/headers/private/r5gpu/r5_gpu_cards.h",
                "scripts/start-host/SupportDefs.h"):
            (Path(folder) / Path(path).name).write_bytes(blob(commit, path))
        (Path(folder) / "ask.cpp").write_text('#include "r5_gpu_maker.h"\n'
            "#include <stdio.h>\n"
            "int main() { puts(r5_gpu_maker_is_default("
            f'{vendor:#x}, {device:#x}) ? "on" : "off"); }}\n')
        answer = wsl(f"d=$(wslpath -u '{folder}'); p=$(mktemp); "
            'g++ -std=c++17 -I"$d" "$d/ask.cpp" -o "$p" && "$p"; e=$?; rm -f "$p"; exit $e')
    if answer.split()[-1:] not in (["on"], ["off"]):
        die(f"r5_gpu_maker.h does not answer: {answer}")
    return answer.split()[-1] == "on"


def check_amd_default(commit: str, out: str, iso_wsl: str) -> None:
    """The stick tests what users get: the driver of the package, on by the table,
    with its firmware, and nothing that hides radeon_hd or puts another amd_gpu in
    its place."""
    if not maker_is_default(commit, 0x1002, 0x15e7):
        die("AMD's own driver is not on by default (r5_gpu_maker.h)")
    left = f"{out}/left"
    for name in ("system/settings/packages",
            "system/settings/kernel/drivers/radeon_hd_screen_start",
            "system/non-packaged/add-ons/kernel/drivers/bin/amd_gpu"):
        wsl(f"rm -f {left}; '{BFS}' --start-offset {OFFSET} '{iso_wsl}' "
            f"> /dev/null 2>&1 <<EOF\ncp myfs/{name} :{left}\nquit\nEOF\n"
            f"test ! -s {left} || {{ echo '{name} is in the image'; exit 1; }}")
    listing = wsl(f"'{BFS}' --start-offset {OFFSET} '{iso_wsl}' <<EOF\n"
        "ls myfs/system/packages\nls myfs/system/non-packaged/bin\nquit\nEOF\n")
    for name in ("r5_amd_gpu_firmware-", "amd-check", "play-test"):
        if name not in listing:
            die(f"the image has no {name}")
    print("amd-default: the driver of the package, its firmware, amd-check, play-test")


def check_p7(commit: str, stage: Path) -> None:
    """#5567 P6 stick: "plant-m10-stick.sh p7" plants the start p7h (h1 with
    every P6 switch on and gpu_debug), which ends the stick. p6-measure proves
    each switch by its gpu_debug line."""
    plant = blob(commit, "scripts/plant-m10-stick.sh").decode()
    block = plant.split("\np7)", 1)[1].split(";;", 1)[0] if "\np7)" in plant else ""
    for line in P7_HP:
        if line.replace(" ", "\\ ") not in block:
            die(f"plant-m10-stick.sh p7: no '{line}'")
    if '"$STAGE/radeon_hd"' not in block:
        die("plant-m10-stick.sh p7 does not plant radeon_hd")
    def order(text: str, lines: list[str]) -> list[str]:
        return sorted(lines, key=lambda l: text.index(l.replace(" ", "\\ ")))
    if order(block, P7_HP) != P7_HP:
        die(f"plant-m10-stick.sh p7: radeon_hd order is not {P7_HP}")
    thermal = [b.split("\nfi", 1)[0] for b in plant.split("\nif ")[1:]]
    thermal = [b for b in thermal if '= p7 ]' in b]
    if len(thermal) != 1 or "echo 'r5_thermal_stats true' >> \"$STAGE/kernel\"" \
            not in thermal[0]:
        die("plant-m10-stick.sh p7: no r5_thermal_stats true appended to the kernel file")
    r = "$T/us/kernel/drivers/radeon_hd"
    hp_file = "printf '" + "\\n".join(P7_HP) + "\\n' > " + r
    script = ["#!/bin/sh", "set -u", "T=/tmp/r5-pre-stick-p7", "rm -rf $T",
              "mkdir -p $T/home/p6 $T/us/kernel/drivers $T/bin",
              "export PATH=$T/bin:$PATH",
              "export R5_HOME=$T/home R5_USER_SETTINGS=$T/us",
              "export BOOT_NEXT_YES=0", 'D="$(dirname "$0")"',
              # HP-only p7h
              hp_file,
              'sh "$D/boot-next" > $T/o1 || echo "p7h boot-next failed"',
              'echo "== p7h out"', "cat $T/o1",
              'echo "== p7h radeon"', f"cat {r} 2>/dev/null || echo '(none)'"]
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
        f"'{PKG}' extract -C {out}/tools {out}/vulkan_tools-1.4.367-4-x86_64.hpkg\n"
        f"test -s {out}/haiku/bin/r5-gpu-selftest\n"
        f"test -s {out}/haiku/servers/app_server\n"
        f"test -s {out}/haiku/apps/Login\n"
        f"test -s {out}/haiku/add-ons/kernel/drivers/dev/graphics/radeon_hd\n"
        f"test -s {out}/teapot/bin/r5-wsi-window-test.sh\n"
        f"mkdir -p {out}/home {out}/bin {out}/planted\n"
        f"'{BFS}' --start-offset {OFFSET} '{iso_wsl}' <<EOF\n"
        + "".join(
            f"cp myfs/home/{name} :{out}/home/{name}\n" for name in HOME)
        + "".join(
            f"cp myfs/system/non-packaged/bin/{name} :{out}/bin/{name}\n"
            for name in SCRIPTS)
        + "".join(
            f"cp myfs/system/non-packaged/add-ons/kernel/drivers/bin/{name}"
            f" :{out}/planted/{name}\n" for name in STICK_DRIVERS)
        + f"cp myfs/system/settings/packages :{out}/packages\n"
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
    planted = next((mode for mode, data in AMD_MAKER.items()
        if settings == sha256(data)), None)
    wanted = sha256(blob(commit, "distro/graphics/boot/radeon_hd"))
    # A perf1 stick (plant-m10-stick.sh perf1) plants boot A instead, a p6
    # stick (plant-m10-stick.sh p6) its start HP 1.
    if settings == sha256(PERF1_A):
        print(f"home radeon_hd {settings} (perf1 boot A)")
    elif settings == sha256(P6_HP1):
        print(f"home radeon_hd {settings} (p6 start HP 1)")
    elif planted is not None:
        print(f"home radeon_hd {settings} (AMD's own driver, {planted})")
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
    check_maker_driver(out, "intel_gpu")
    check_maker_driver(out, "amd_gpu")
    check_one_copy(out)
    if planted == "amd-default":
        check_amd_default(commit, out, iso_wsl)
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
    check_intel_next(commit)
    check_as_administrator(commit)
    check_maker(commit)
    check_two_copies()
    check_amd_maker(commit)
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
