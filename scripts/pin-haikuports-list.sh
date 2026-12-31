#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Pin the HaikuPorts package list of the Haiku tree (build/jam/repositories/
# HaikuPorts/x86_64) to this branch's Mesa, libdrm, LLVM, Vulkan, SDL,
# wpa_supplicant and network security packages.
#
#   pin-haikuports-list.sh <haiku tree>
#
# The edits were three steps of pin-mesa-packages.sh, moved here unchanged
# (#4968). apply-overlay.sh runs this before "tree-owner.sh end": begin puts
# the list back to the Haiku HEAD before every apply, so when only
# pin-mesa-packages.sh pinned it, after end, end saw the HEAD content, gave
# the list the time of now and reported it changed on every build.
# pin-mesa-packages.sh still runs it and then finds nothing to change. The
# list is written only when its content differs, so its time stays.
set -eu
PIN="${1:?usage: pin-haikuports-list.sh <haiku tree>}/build/jam/repositories/HaikuPorts/x86_64"
work="$(mktemp)"
trap 'rm -f "$work"' EXIT
cp "$PIN" "$work"

python3 - "$work" <<'PY'
import pathlib, re, sys
path = pathlib.Path(sys.argv[1])
text = path.read_text(encoding="utf-8")
# The pin is shared build state. Another worktree may have left any Mesa,
# libdrm or LLVM runtime: an older one (25.3.6, llvm21) or a later one.
# Every revision becomes this branch's, up or down (#5248), before the
# older 25.3.6 steps below look at it. Mesa 22 is handled below.
MESA26 = (
    (r"\tmesa-(?!22\.)[0-9][0-9.]*-[0-9]+\n", "mesa-26.3.2-17"),
    (r"\tmesa_devel-(?!22\.)[0-9][0-9.]*-[0-9]+\n", "mesa_devel-26.3.2-1"),
    (r"\tmesa_lavapipe-[0-9][0-9.]*-[0-9]+\n", "mesa_lavapipe-26.3.2-17"),
    (r"\tmesa_radv-[0-9][0-9.]*-[0-9]+\n", "mesa_radv-26.3.2-17"),
    (r"\tmesa_anv-[0-9][0-9.]*-[0-9]+\n", "mesa_anv-26.3.2-17"),
    (r"\tlibdrm-[0-9][0-9.]*-[0-9]+\n", "libdrm-2.4.134-14"),
    (r"\tllvm[0-9]+_runtime-[0-9][0-9.]*-[0-9]+\n", "llvm23_runtime-23.1.6-1"),
)
def pin_mesa26(text):
    for pattern, pinned in MESA26:
        text = re.sub(pattern, "\t%s\n" % pinned, text)
    return text
text = pin_mesa26(text)
old = (
    "\tmesa-22.0.5-3\n"
    "\tmesa_devel-22.0.5-3\n"
    "\tmesa_swpipe-22.0.5-3\n"
)
new = (
    "\tlibglvnd-1.7.0-1\n"
    "\tllvm23_runtime-23.1.6-1\n"
    "\tlibdrm-2.4.134-14\n"
    "\tmesa-26.3.2-17\n"
    "\tmesa_devel-26.3.2-1\n"
    "\tmesa_lavapipe-26.3.2-17\n"
    "\tmesa_radv-26.3.2-17\n"
    "\tmesa_anv-26.3.2-17\n"
    "\tvulkan_loader-1.4.367-6\n"
    "\tvulkan_tools-1.4.367-4\n"
    "\tvulkanteapot-1.0.0-9\n"
)
if old in text:
    text = text.replace(old, new, 1)
elif "\tmesa-25.3.6-1\n" in text and "\tmesa_zink-25.3.6-1\n" not in text:
    text = text.replace(
        "\tmesa-25.3.6-1\n",
        "\tlibdrm-2.4.124-7\n\tmesa_zink-25.3.6-1\n\tmesa_radv-25.3.6-14\n",
        1,
    )
elif "\tvulkan_tools-1.4.367-" not in text:
    anchor = "\tvulkan_loader-1.4.367-6\n"
    if anchor not in text:
        sys.exit("mesa pin block not found")
    text = text.replace(anchor, anchor + "\tvulkan_tools-1.4.367-4\n", 1)
text = text.replace("\tmesa_zink-25.3.6-1\n", "\tmesa-25.3.6-7\n")
text = text.replace("\tmesa-25.3.6-2\n", "\tmesa-25.3.6-7\n")
text = text.replace("\tmesa-25.3.6-3\n", "\tmesa-25.3.6-7\n")
text = text.replace("\tmesa-25.3.6-4\n", "\tmesa-25.3.6-7\n")
text = text.replace("\tmesa-25.3.6-5\n", "\tmesa-25.3.6-7\n")
text = text.replace("\tmesa-25.3.6-6\n", "\tmesa-25.3.6-7\n")
text = text.replace("\tmesa-25.3.6-1\n", "")
# Another worktree may have pinned a newer revision in the shared tree (the
# HaikuPorts pin is build state, not source): any revision becomes this
# branch's, so a build never stops on what another branch left (27 Nov 2026).
import re
text = re.sub(r"\tmesa-25\.3\.6-(?!1\n)[0-9]+\n", "\tmesa-25.3.6-7\n", text)
text = re.sub(r"\tmesa_lavapipe-25\.3\.6-[0-9]+\n", "\tmesa_lavapipe-25.3.6-7\n",
    text)
text = re.sub(r"\tmesa_radv-25\.3\.6-[0-9]+\n", "\tmesa_radv-25.3.6-14\n", text)
text = re.sub(r"\tvulkan_loader-1\.4\.367-[0-9]+\n", "\tvulkan_loader-1.4.367-6\n",
    text)
if "\tmesa-25.3.6-7\n" not in text and "\tmesa-26.3.2-17\n" not in text:
    sys.exit("mesa 25.3.6-7 missing from the pin")
text = re.sub(r"\tvulkan_tools-1\.4\.367-[0-9]+\n", "\tvulkan_tools-1.4.367-4\n",
    text)
if "\tvulkanteapot-1.0.0-9\n" not in text and "\tvulkanteapot-1.0.0-8\n" not in text and "\tvulkanteapot-1.0.0-7\n" not in text and "\tvulkanteapot-1.0.0-6\n" not in text and "\tvulkanteapot-1.0.0-5\n" not in text and "\tvulkanteapot-1.0.0-4\n" not in text and "\tvulkan_tools-1.4.367-4\n" in text:
    text = text.replace(
        "\tvulkan_tools-1.4.367-4\n",
        "\tvulkan_tools-1.4.367-4\n\tvulkanteapot-1.0.0-9\n",
        1,
    )
if "mesa-22.0.5-3" in text or "mesa_swpipe-22" in text:
    sys.exit("mesa 22 still in the pin")
text = text.replace("\tmesa_lavapipe-25.3.6-1\n", "\tmesa_lavapipe-25.3.6-7\n")
text = text.replace("\tmesa_lavapipe-25.3.6-2\n", "\tmesa_lavapipe-25.3.6-7\n")
text = text.replace("\tmesa_lavapipe-25.3.6-3\n", "\tmesa_lavapipe-25.3.6-7\n")
text = text.replace("\tmesa_lavapipe-25.3.6-4\n", "\tmesa_lavapipe-25.3.6-7\n")
text = text.replace("\tmesa_lavapipe-25.3.6-5\n", "\tmesa_lavapipe-25.3.6-7\n")
text = text.replace("\tmesa_lavapipe-25.3.6-6\n", "\tmesa_lavapipe-25.3.6-7\n")
text = text.replace("\tmesa_radv-25.3.6-1\n", "\tmesa_radv-25.3.6-14\n")
text = text.replace("\tmesa_radv-25.3.6-2\n", "\tmesa_radv-25.3.6-14\n")
text = text.replace("\tmesa_radv-25.3.6-3\n", "\tmesa_radv-25.3.6-14\n")
text = text.replace("\tmesa_radv-25.3.6-4\n", "\tmesa_radv-25.3.6-14\n")
text = text.replace("\tmesa_radv-25.3.6-5\n", "\tmesa_radv-25.3.6-14\n")
text = text.replace("\tmesa_radv-25.3.6-6\n", "\tmesa_radv-25.3.6-14\n")
text = text.replace("\tmesa_radv-25.3.6-7\n", "\tmesa_radv-25.3.6-14\n")
text = text.replace("\tmesa_radv-25.3.6-8\n", "\tmesa_radv-25.3.6-14\n")
text = text.replace("\tmesa_radv-25.3.6-9\n", "\tmesa_radv-25.3.6-14\n")
text = text.replace("\tmesa_radv-25.3.6-10\n", "\tmesa_radv-25.3.6-14\n")
text = text.replace("\tmesa_radv-25.3.6-11\n", "\tmesa_radv-25.3.6-14\n")
text = text.replace("\tmesa_radv-25.3.6-12\n", "\tmesa_radv-25.3.6-14\n")
text = text.replace("\tmesa_radv-25.3.6-13\n", "\tmesa_radv-25.3.6-14\n")
# Any libdrm revision becomes this branch's (2.4.124-7: the fence page).
text = re.sub(r"\tlibdrm-2\.4\.124-[0-9]+\n", "\tlibdrm-2.4.124-7\n", text)
if "\tmesa_radv-25.3.6-14\n" not in text and "\tmesa_radv-26.3.2-17\n" not in text:
    sys.exit("mesa_radv 25.3.6-14 missing from the pin")
# Mesa 26.3.2, libdrm 2.4.134 and LLVM 23 (#5248) replace the 25.3.6 set
# that the Mesa 22 replacement and the older steps above may have written.
text = pin_mesa26(text)
# ANV (I3c): the Intel Vulkan driver, next to RADV.
if "\tmesa_anv-26.3.2-17\n" not in text:
    text = text.replace("\tmesa_radv-26.3.2-17\n",
        "\tmesa_radv-26.3.2-17\n\tmesa_anv-26.3.2-17\n", 1)
for pinned in ("mesa-26.3.2-17", "mesa_anv-26.3.2-17", "mesa_devel-26.3.2-1", "mesa_lavapipe-26.3.2-17",
        "mesa_radv-26.3.2-17", "libdrm-2.4.134-14", "llvm23_runtime-23.1.6-1"):
    if "\t%s\n" % pinned not in text:
        sys.exit("%s missing from the pin" % pinned)
text = text.replace("\tvulkan_loader-1.4.367-1\n", "\tvulkan_loader-1.4.367-6\n")
text = text.replace("\tvulkan_loader-1.4.367-2\n", "\tvulkan_loader-1.4.367-6\n")
text = text.replace("\tvulkan_loader-1.4.367-3\n", "\tvulkan_loader-1.4.367-6\n")
text = text.replace("\tvulkan_loader-1.4.367-4\n", "\tvulkan_loader-1.4.367-6\n")
text = text.replace("\tvulkanteapot-1.0.0-1\n", "\tvulkanteapot-1.0.0-9\n")
text = text.replace("\tvulkanteapot-1.0.0-2\n", "\tvulkanteapot-1.0.0-9\n")
text = text.replace("\tvulkanteapot-1.0.0-3\n", "\tvulkanteapot-1.0.0-9\n")
text = text.replace("\tvulkanteapot-1.0.0-4\n", "\tvulkanteapot-1.0.0-9\n")
text = text.replace("\tvulkanteapot-1.0.0-5\n", "\tvulkanteapot-1.0.0-9\n")
text = text.replace("\tvulkanteapot-1.0.0-6\n", "\tvulkanteapot-1.0.0-9\n")
text = text.replace("\tvulkanteapot-1.0.0-7\n", "\tvulkanteapot-1.0.0-9\n")
text = text.replace("\tvulkanteapot-1.0.0-8\n", "\tvulkanteapot-1.0.0-9\n")
if "\tvulkan_loader-1.4.367-6\n" not in text:
    sys.exit("vulkan loader pin missing")
# Any older r5servo revision becomes the pinned one (distro/servo/r5servo.sha256).
text = re.sub(r"\tr5servo-[0-9]+\.[0-9]+\.[0-9]+-[0-9]+\n", "\tr5servo-0.9.0-7\n", text)
if "\tr5servo-0.9.0-7\n" not in text:
    text = text.replace(
        "\tvulkanteapot-1.0.0-9\n",
        "\tvulkanteapot-1.0.0-9\n\tr5servo-0.9.0-7\n",
        1,
    )
if "\tr5servo-0.9.0-7\n" not in text:
    sys.exit("r5servo pin missing")
# Any older vkquake2 revision becomes this one (1.5.10-3: error dialog, frame skip, glass status).
text = re.sub(r"\tvkquake2-1\.5\.10-[0-9]+\n", "\tvkquake2-1.5.10-3\n", text)
if "\tvkquake2-1.5.10-3\n" not in text:
    text = text.replace(
        "\tvulkanteapot-1.0.0-9\n",
        "\tvulkanteapot-1.0.0-9\n\tvkquake2-1.5.10-3\n",
        1,
    )
if "\tvkquake2-1.5.10-3\n" not in text:
    sys.exit("vkquake2 pin missing")
# WavePebble 3D (#5356), in Deskbar > Demos in place of Haiku3d.
text = re.sub(r"\twavepebble3d-[0-9]+\.[0-9]+\.[0-9]+-[0-9]+\n", "\twavepebble3d-1.0.0-2\n", text)
if "\twavepebble3d-1.0.0-2\n" not in text:
    text = text.replace(
        "\tvulkanteapot-1.0.0-9\n",
        "\tvulkanteapot-1.0.0-9\n\twavepebble3d-1.0.0-2\n",
        1,
    )
if "\twavepebble3d-1.0.0-2\n" not in text:
    sys.exit("wavepebble3d pin missing")
# R5 SDL3 (with VK_RFIVE_view_surface) and sdl2-compat replacing HaikuPorts libsdl2/libsdl3.
# HaikuPorts' intel_wifi_firmwares-2025_02_11-1 is of architecture "any" and
# stands in that part of the list. R5's is for x86_64, so the line moves.
text = re.sub(r"\tintel_wifi_firmwares-[0-9]+_[^\n]*\n", "", text)
for pkg, ver in (
    ("libsdl3", "3.4.22-1"),
    ("libsdl3_devel", "3.4.22-1"),
    ("libsdl2", "2.32.74-1"),
    ("libsdl2_devel", "2.32.74-1"),
    # R5 libarchive (distro/libarchive, #4972): the Archive Kit's formats.
    # HaikuPorts' build-packages have no libarchive; the libarchive build
    # feature (distro/rest/build/jam/BuildFeatures) needs it in this list.
    ("libarchive", "3.8.11-1"),
    ("libarchive_devel", "3.8.11-1"),
    ("libarchive_tools", "3.8.11-1"),
    # R5 ntfsresize (distro/ntfsresize, #5022): the installer shrinks
    # Windows' NTFS with it. GPL-2.0-or-later, a separate program.
    ("ntfsresize", "2026.11.30-1"),
    # R5 coreutils (distro/coreutils, #5448): HaikuPorts' 9.11-2 with
    # uname -o = R5. Replaces HaikuPorts' coreutils-9.11-2 in the image.
    ("coreutils", "9.11.r5.1-1"),
    # Firmware for graphics cards (distro/gpu-firmware, #6265), in the image.
    ("r5_amd_gpu_firmware", "20261224-2"),
    ("r5_intel_gpu_firmware", "20261224-2"),
    # Firmware for Intel's Wi-Fi cards (distro/wifi-firmware, #6328), in the
    # image. It replaces HaikuPorts' package of the same name, see below.
    ("intel_wifi_firmwares", "20261224-1"),
    # R5 FFmpeg (distro/ffmpeg, #6265): the build takes the libraries and the
    # headers of the Media Kit's FFmpeg add-on from these two. They are not
    # installed. The ffmpeg6 lines stay in the list: without these two
    # lines the add-on is built with ffmpeg6 (docs/FFMPEG.md, "Way back").
    ("r5_ffmpeg", "8.1.4-1"),
    ("r5_ffmpeg_devel", "8.1.4-1"),
):
    text = re.sub(r"\t%s-[0-9][^\n]*\n" % pkg, "\t%s-%s\n" % (pkg, ver), text)
    if "\t%s-%s\n" % (pkg, ver) not in text:
        text = text.replace(
            "\tvkquake2-1.5.10-3\n",
            "\tvkquake2-1.5.10-3\n\t%s-%s\n" % (pkg, ver),
            1,
        )
    if "\t%s-%s\n" % (pkg, ver) not in text:
        sys.exit("%s pin missing" % pkg)
path.write_text(text, encoding="utf-8")
print("pin updated")
PY

python3 - "$work" <<'PY'
import pathlib, sys
path = pathlib.Path(sys.argv[1])
text = path.read_text(encoding="utf-8")
text = text.replace("\twpa_supplicant-2.11.haiku.1-1\n",
    "\twpa_supplicant-2.11.r5.7-1\n")
text = text.replace("\twpa_supplicant-2.11.r5.1-1\n",
    "\twpa_supplicant-2.11.r5.7-1\n")
text = text.replace("\twpa_supplicant-2.11.r5.2-1\n",
    "\twpa_supplicant-2.11.r5.7-1\n")
text = text.replace("\twpa_supplicant-2.11.r5.3-1\n",
    "\twpa_supplicant-2.11.r5.7-1\n")
text = text.replace("\twpa_supplicant-2.11.r5.4-1\n",
    "\twpa_supplicant-2.11.r5.7-1\n")
text = text.replace("\twpa_supplicant-2.11.r5.5-1\n",
    "\twpa_supplicant-2.11.r5.7-1\n")
text = text.replace("\twpa_supplicant-2.11.r5.6-1\n",
    "\twpa_supplicant-2.11.r5.7-1\n")
text = text.replace("\twpa_supplicant-2.11.r5.7-1\n",
    "\twpa_supplicant-2.11.r5.8-1\n")
text = text.replace("\twpa_supplicant-2.11.r5.8-1\n",
    "\twpa_supplicant-2.11.r5.9-1\n")
text = text.replace("\twpa_supplicant-2.11.r5.9-1\n",
    "\twpa_supplicant-2.11.r5.10-1\n")
if "\twpa_supplicant-2.11.r5.10-1\n" not in text:
    sys.exit("wpa_supplicant pin missing")
path.write_text(text, encoding="utf-8")
print("wpa_supplicant pin")
PY

python3 - "$work" <<'PY'
import pathlib, re, sys
path = pathlib.Path(sys.argv[1])
text = path.read_text(encoding="utf-8")
text, count = re.subn(r"\topenssl3-[^\n]+\n", "\topenssl3-3.5.10-1\n", text, count=1)
if count != 1:
    sys.exit("openssl3 pin not found")
text, count = re.subn(r"\topenssl3_devel-[^\n]+\n", "\topenssl3_devel-3.5.10-1\n", text, count=1)
if count != 1:
    sys.exit("openssl3_devel pin not found")
# openssl3 3.5.10-1 requires ca_root_certificates >= 2026_10_20.
text, count = re.subn(r"\tca_root_certificates-[^\n]+\n", "\tca_root_certificates-2026_10_20-1\n", text, count=1)
if count != 1:
    sys.exit("ca_root_certificates pin not found")
text, count = re.subn(r"\tzstd-[^\n]+\n", "\tzstd-1.5.7-1\n", text, count=1)
if count != 1:
    sys.exit("zstd pin not found")
text, count = re.subn(r"\tzstd_bin-[^\n]+\n", "\tzstd_bin-1.5.7-1\n", text, count=1)
if count != 1:
    sys.exit("zstd_bin pin not found")
text, count = re.subn(r"\tzstd_devel-[^\n]+\n", "\tzstd_devel-1.5.7-1\n", text, count=1)
if count != 1:
    sys.exit("zstd_devel pin not found")
text, count = re.subn(r"\topenssh-[^\n]+\n", "\topenssh-10.6p2-2\n", text, count=1)
if count != 1:
    sys.exit("openssh pin not found")
text, count = re.subn(r"\tlibedit-[^\n]+\n", "\tlibedit-20260512_3.1-1\n", text, count=1)
if count != 1:
    sys.exit("libedit pin not found")
text, count = re.subn(r"\tlibedit_devel-[^\n]+\n", "\tlibedit_devel-20260512_3.1-1\n", text, count=1)
if count != 1:
    sys.exit("libedit_devel pin not found")
path.write_text(text, encoding="utf-8")
print("network security package pins")
PY

if cmp -s "$work" "$PIN"; then
	echo "Kept the HaikuPorts pin"
else
	cat "$work" > "$PIN"
	echo "Wrote the HaikuPorts pin"
fi
