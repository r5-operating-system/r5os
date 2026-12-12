#!/usr/bin/env bash
# Point the HaikuPorts pin and the image package solver at libglvnd + Mesa 25.
# Mesa 22 is not downloaded and not installed.
set -eu
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
HAIKU="$ROOT/haiku"
DL="$HAIKU/generated.x86_64/download"
PIN="$HAIKU/build/jam/repositories/HaikuPorts/x86_64"
REPO_TOOL="$HAIKU/generated.x86_64/objects/linux/x86_64/release/tools/package_repo/package_repo"
CACHE="$HAIKU/generated.x86_64/objects/haiku/x86_64/packaging/repositories/HaikuPorts"
OUT="$DL/r5-haikuports.repo"

# R5-built packages are not in git (#4681). Each one comes from the local
# cache, the local build output or its GitHub Release asset, by sha256
# (distro/packages/packages.sha256, scripts/r5-packages.sh). A wrong hash
# stops the build.
# shellcheck source=/dev/null
. "$ROOT/scripts/r5-packages.sh"
mkdir -p "$DL"

# Write a repository file or package only when its content differs, so its
# time stays. Every package's -package-info depends on r5-haikuports.repo
# (PackageRules, UpdatePackageInfoRequires) and the image on the R5
# packages, so a rewrite with the same bytes remade all 10 system packages
# and the image on every build (7 Dec 2026). A real change still gets a new
# time and is built again.
# package_repo left hpkg_repo_header.reserved1 (bytes 45 to 48)
# uninitialized, so two writes of the same repository differed only there;
# those four bytes are not compared. R5's RepositoryWriterImpl.cpp sets
# them to 0 since #4968; the skip stays while a worktree without that fix
# can still build the old package_repo in the shared tree.
r5_replace_if_changed() {
	if [[ -f "$2" ]] && [[ "$(stat -c %s "$1")" == "$(stat -c %s "$2")" ]] \
			&& cmp -l "$1" "$2" | awk '$1 < 45 || $1 > 48 { d = 1 } END { exit d }'; then
		rm -f "$1"
	else
		mv -f "$1" "$2"
	fi
}
r5_copy_if_changed() {
	cmp -s "$1" "$2" || cp -f "$1" "$2"
}

# HaikuPorts current supplies these newer security-update binaries before the
# stable build-packages collection is regenerated. Fetch exact files by hash;
# the solver still sees them as Haiku Project packages, not R5 packages.
hpinned=()
fetch_haikuports_pkg() {
	local name="$1" sha="$2"
	if ! echo "$sha  $DL/$name" | sha256sum -c --status 2>/dev/null; then
		curl -fL --retry 3 -o "$DL/$name" \
			"https://eu.hpkg.haiku-os.org/haikuports/master/x86_64/current/packages/$name"
	fi
	echo "$sha  $DL/$name" | sha256sum -c --status
	hpinned+=("$name")
}

fetch_haikuports_pkg openssl3-3.5.9-1-x86_64.hpkg 04691139473bf16b19f762c390f214c1f4a91d20f39b8ef6ce91d9b9d55377db
fetch_haikuports_pkg openssl3_devel-3.5.9-1-x86_64.hpkg db0eb15d0d8a5aa5eef32a4ff3b83dbe4a9dc9ac3b9dcd5e2b867270f505a04b
fetch_haikuports_pkg zstd-1.5.7-1-x86_64.hpkg f20c71bce2961502d021e2ae5b95c994d343346b5b89bdc6eb6da0ed1df032ea
fetch_haikuports_pkg zstd_bin-1.5.7-1-x86_64.hpkg ffb0c6a40f0dafdfb1505062db6c5d77abcfc2e87917003f8f12a469d3b7a70d
fetch_haikuports_pkg zstd_devel-1.5.7-1-x86_64.hpkg e3c76f26b7e97333c50af470deb61b2e14eaf6032dd63b547c4f3c672fc86782
fetch_haikuports_pkg openssh-10.6p2-2-x86_64.hpkg c79b4ae84038e7ccdae811a5125a97c8c64602110fb9d539825fe6fa1e3e18a1
# OpenSSH 10.6p2 requires lib:libedit>=0.0.78. The build-packages pin is
# libedit 20230828, which is older than that soname.
fetch_haikuports_pkg libedit-20260512_3.1-1-x86_64.hpkg 28223979fe346853aee30f79d97061cb2337e89dbe208ec96575053cb5618c85
fetch_haikuports_pkg libedit_devel-20260512_3.1-1-x86_64.hpkg 05a4f0bcbfb7954d84491d963b06cda26bac8ec119cdfb4cc4a2c519627333da

mapfile -t needed < <(r5_pkg_list image)
if [[ "${#needed[@]}" -eq 0 ]]; then
	echo "ERROR: no image packages in $R5_PKG_LIST" >&2
	exit 1
fi
for name in "${needed[@]}"; do
	src="$(r5_pkg_fetch "$name")" || exit 1
	r5_copy_if_changed "$src" "$DL/$name"
done

# r5servo keeps its own pin (Aomi part 2); the local Servo build output is
# taken when its hash matches.
# shellcheck source=/dev/null
. "$ROOT/distro/servo/r5servo.sha256"
r5servo_local="${SERVO_SRC:-$HOME/r5os/servo-build}/r5servo-out/$R5SERVO_PKG"
if r5_pkg_hash_ok "$r5servo_local" "$R5SERVO_SHA256" \
		&& ! r5_pkg_hash_ok "$R5_PKG_CACHE/$R5SERVO_PKG" "$R5SERVO_SHA256"; then
	mkdir -p "$R5_PKG_CACHE"
	cp -f "$r5servo_local" "$R5_PKG_CACHE/$R5SERVO_PKG"
fi
src="$(r5_pkg_fetch "$R5SERVO_PKG" "$R5SERVO_SHA256" "$R5SERVO_URL")" || exit 1
r5_copy_if_changed "$src" "$DL/$R5SERVO_PKG"
needed+=("$R5SERVO_PKG")

# Skia is build-only: app_server links the staging tree of
# distro/skia/pack-skia.sh. Without that tree, unpack the pinned package.
SKIA_STAGE="$HOME/r5os/skia-build/pkg-root"
PKG_TOOL="$HAIKU/generated.x86_64/objects/linux/x86_64/release/tools/package/package"
for name in $(r5_pkg_list skia); do
	src="$(r5_pkg_fetch "$name")" || exit 1
	if [[ ! -f "$SKIA_STAGE/develop/lib/libskia.a" ]]; then
		if [[ ! -x "$PKG_TOOL" ]]; then
			echo "ERROR: $PKG_TOOL missing; cannot unpack $name" >&2
			exit 1
		fi
		mkdir -p "$SKIA_STAGE"
		"$PKG_TOOL" extract -C "$SKIA_STAGE" "$src"
		echo "skia staging tree unpacked from $name"
	fi
done
# PDFium is build-only too: the PDF translator links the staging tree of
# distro/pdfium/pack-pdfium.sh. Without that tree, unpack the pinned package.
PDFIUM_STAGE="$HOME/r5os/pdfium-build/pkg-root"
for name in $(r5_pkg_list pdfium); do
	src="$(r5_pkg_fetch "$name")" || exit 1
	if [[ ! -f "$PDFIUM_STAGE/develop/lib/libpdfium.a" ]]; then
		if [[ ! -x "$PKG_TOOL" ]]; then
			echo "ERROR: $PKG_TOOL missing; cannot unpack $name" >&2
			exit 1
		fi
		mkdir -p "$PDFIUM_STAGE"
		"$PKG_TOOL" extract -C "$PDFIUM_STAGE" "$src"
		echo "pdfium staging tree unpacked from $name"
	fi
done
# Older r5servo packages: only the pinned one stays in the repository.
rm -f "$DL/r5servo-0.8.0-1-x86_64.hpkg" "$DL/r5servo-0.8.0-2-x86_64.hpkg" \
	"$DL/r5servo-0.8.0-3-x86_64.hpkg" "$DL/r5servo-0.8.0-4-x86_64.hpkg" \
	"$DL/r5servo-0.8.0-5-x86_64.hpkg" "$DL/r5servo-0.8.0-6-x86_64.hpkg" \
	"$DL/r5servo-0.8.0-7-x86_64.hpkg"
rm -f "$DL/mesa-25.3.6-1-x86_64.hpkg" "$DL/mesa-25.3.6-2-x86_64.hpkg" "$DL/mesa-25.3.6-3-x86_64.hpkg" "$DL/mesa-25.3.6-4-x86_64.hpkg" "$DL/mesa-25.3.6-5-x86_64.hpkg" "$DL/mesa-25.3.6-6-x86_64.hpkg" "$DL/mesa_zink-25.3.6-1-x86_64.hpkg" \
	"$DL/mesa_radv-25.3.6-1-x86_64.hpkg" "$DL/mesa_radv-25.3.6-2-x86_64.hpkg" \
	"$DL/mesa_radv-25.3.6-3-x86_64.hpkg" "$DL/mesa_radv-25.3.6-4-x86_64.hpkg" "$DL/mesa_radv-25.3.6-5-x86_64.hpkg" "$DL/mesa_radv-25.3.6-6-x86_64.hpkg" "$DL/mesa_radv-25.3.6-7-x86_64.hpkg" "$DL/mesa_radv-25.3.6-8-x86_64.hpkg" "$DL/mesa_radv-25.3.6-9-x86_64.hpkg" "$DL/mesa_radv-25.3.6-10-x86_64.hpkg" "$DL/mesa_radv-25.3.6-11-x86_64.hpkg" "$DL/mesa_radv-25.3.6-12-x86_64.hpkg" "$DL/mesa_radv-25.3.6-13-x86_64.hpkg" \
	"$DL/mesa_lavapipe-25.3.6-2-x86_64.hpkg" "$DL/mesa_lavapipe-25.3.6-3-x86_64.hpkg" "$DL/mesa_lavapipe-25.3.6-4-x86_64.hpkg" "$DL/mesa_lavapipe-25.3.6-5-x86_64.hpkg" "$DL/mesa_lavapipe-25.3.6-6-x86_64.hpkg" \
	"$DL/libdrm-2.4.124-1-x86_64.hpkg" "$DL/libdrm-2.4.124-2-x86_64.hpkg" "$DL/libdrm-2.4.124-3-x86_64.hpkg" "$DL/libdrm-2.4.124-4-x86_64.hpkg" \
	"$DL/libdrm-2.4.124-5-x86_64.hpkg" "$DL/libdrm-2.4.124-6-x86_64.hpkg" "$DL/libdrm-2.4.124-7-x86_64.hpkg" \
	"$DL/mesa-25.3.6-7-x86_64.hpkg" "$DL/mesa_devel-25.3.6-1-x86_64.hpkg" "$DL/mesa_lavapipe-25.3.6-7-x86_64.hpkg" "$DL/mesa_radv-25.3.6-14-x86_64.hpkg" \
	"$DL/vulkan_loader-1.4.367-2-x86_64.hpkg" "$DL/vulkan_loader-1.4.367-3-x86_64.hpkg" "$DL/vulkan_loader-1.4.367-4-x86_64.hpkg" \
	"$DL/vulkan_tools-1.4.367-1-x86_64.hpkg" \
	"$DL/vulkanteapot-1.0.0-1-x86_64.hpkg" "$DL/vulkanteapot-1.0.0-2-x86_64.hpkg" "$DL/vulkanteapot-1.0.0-3-x86_64.hpkg" "$DL/vulkanteapot-1.0.0-4-x86_64.hpkg" "$DL/vulkanteapot-1.0.0-5-x86_64.hpkg"

python3 - "$PIN" <<'PY'
import pathlib, re, sys
path = pathlib.Path(sys.argv[1])
text = path.read_text(encoding="utf-8")
# The pin is shared build state. Another worktree may have left any Mesa,
# libdrm or LLVM runtime: an older one (25.3.6, llvm21) or a later one.
# Every revision becomes this branch's, up or down (#5248), before the
# older 25.3.6 steps below look at it. Mesa 22 is handled below.
MESA26 = (
    (r"\tmesa-(?!22\.)[0-9][0-9.]*-[0-9]+\n", "mesa-26.3.2-1"),
    (r"\tmesa_devel-(?!22\.)[0-9][0-9.]*-[0-9]+\n", "mesa_devel-26.3.2-1"),
    (r"\tmesa_lavapipe-[0-9][0-9.]*-[0-9]+\n", "mesa_lavapipe-26.3.2-1"),
    (r"\tmesa_radv-[0-9][0-9.]*-[0-9]+\n", "mesa_radv-26.3.2-1"),
    (r"\tlibdrm-[0-9][0-9.]*-[0-9]+\n", "libdrm-2.4.134-1"),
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
    "\tlibdrm-2.4.134-1\n"
    "\tmesa-26.3.2-1\n"
    "\tmesa_devel-26.3.2-1\n"
    "\tmesa_lavapipe-26.3.2-1\n"
    "\tmesa_radv-26.3.2-1\n"
    "\tvulkan_loader-1.4.367-5\n"
    "\tvulkan_tools-1.4.367-2\n"
    "\tvulkanteapot-1.0.0-6\n"
)
if old in text:
    text = text.replace(old, new, 1)
elif "\tmesa-25.3.6-1\n" in text and "\tmesa_zink-25.3.6-1\n" not in text:
    text = text.replace(
        "\tmesa-25.3.6-1\n",
        "\tlibdrm-2.4.124-7\n\tmesa_zink-25.3.6-1\n\tmesa_radv-25.3.6-14\n",
        1,
    )
elif "\tvulkan_tools-1.4.367-2\n" not in text and "\tvulkan_tools-1.4.367-1\n" not in text:
    anchor = "\tvulkan_loader-1.4.367-5\n"
    if anchor not in text:
        sys.exit("mesa pin block not found")
    text = text.replace(anchor, anchor + "\tvulkan_tools-1.4.367-2\n", 1)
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
text = re.sub(r"\tvulkan_loader-1\.4\.367-[0-9]+\n", "\tvulkan_loader-1.4.367-5\n",
    text)
if "\tmesa-25.3.6-7\n" not in text and "\tmesa-26.3.2-1\n" not in text:
    sys.exit("mesa 25.3.6-7 missing from the pin")
if "\tvulkanteapot-1.0.0-6\n" not in text and "\tvulkanteapot-1.0.0-5\n" not in text and "\tvulkanteapot-1.0.0-4\n" not in text and "\tvulkan_tools-1.4.367-2\n" in text:
    text = text.replace(
        "\tvulkan_tools-1.4.367-2\n",
        "\tvulkan_tools-1.4.367-2\n\tvulkanteapot-1.0.0-6\n",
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
if "\tmesa_radv-25.3.6-14\n" not in text and "\tmesa_radv-26.3.2-1\n" not in text:
    sys.exit("mesa_radv 25.3.6-14 missing from the pin")
# Mesa 26.3.2, libdrm 2.4.134 and LLVM 23 (#5248) replace the 25.3.6 set
# that the Mesa 22 replacement and the older steps above may have written.
text = pin_mesa26(text)
for pinned in ("mesa-26.3.2-1", "mesa_devel-26.3.2-1", "mesa_lavapipe-26.3.2-1",
        "mesa_radv-26.3.2-1", "libdrm-2.4.134-1", "llvm23_runtime-23.1.6-1"):
    if "\t%s\n" % pinned not in text:
        sys.exit("%s missing from the pin" % pinned)
text = text.replace("\tvulkan_loader-1.4.367-1\n", "\tvulkan_loader-1.4.367-5\n")
text = text.replace("\tvulkan_loader-1.4.367-2\n", "\tvulkan_loader-1.4.367-5\n")
text = text.replace("\tvulkan_loader-1.4.367-3\n", "\tvulkan_loader-1.4.367-5\n")
text = text.replace("\tvulkan_loader-1.4.367-4\n", "\tvulkan_loader-1.4.367-5\n")
text = text.replace("\tvulkan_tools-1.4.367-1\n", "\tvulkan_tools-1.4.367-2\n")
text = text.replace("\tvulkanteapot-1.0.0-1\n", "\tvulkanteapot-1.0.0-6\n")
text = text.replace("\tvulkanteapot-1.0.0-2\n", "\tvulkanteapot-1.0.0-6\n")
text = text.replace("\tvulkanteapot-1.0.0-3\n", "\tvulkanteapot-1.0.0-6\n")
text = text.replace("\tvulkanteapot-1.0.0-4\n", "\tvulkanteapot-1.0.0-6\n")
text = text.replace("\tvulkanteapot-1.0.0-5\n", "\tvulkanteapot-1.0.0-6\n")
if "\tvulkan_loader-1.4.367-5\n" not in text:
    sys.exit("vulkan loader pin missing")
for old in ("0.8.0-1", "0.8.0-2", "0.8.0-3", "0.8.0-4", "0.8.0-5",
        "0.8.0-6", "0.8.0-7"):
    text = text.replace("\tr5servo-%s\n" % old, "\tr5servo-0.9.0-1\n")
if "\tr5servo-0.9.0-1\n" not in text:
    text = text.replace(
        "\tvulkanteapot-1.0.0-6\n",
        "\tvulkanteapot-1.0.0-6\n\tr5servo-0.9.0-1\n",
        1,
    )
if "\tr5servo-0.9.0-1\n" not in text:
    sys.exit("r5servo pin missing")
# Any older vkquake2 revision becomes this one (1.5.10-3: error dialog, frame skip, glass status).
text = re.sub(r"\tvkquake2-1\.5\.10-[0-9]+\n", "\tvkquake2-1.5.10-3\n", text)
if "\tvkquake2-1.5.10-3\n" not in text:
    text = text.replace(
        "\tvulkanteapot-1.0.0-6\n",
        "\tvulkanteapot-1.0.0-6\n\tvkquake2-1.5.10-3\n",
        1,
    )
if "\tvkquake2-1.5.10-3\n" not in text:
    sys.exit("vkquake2 pin missing")
# R5 SDL3 (with VK_RFIVE_view_surface) and sdl2-compat replacing HaikuPorts libsdl2/libsdl3.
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

python3 - "$PIN" <<'PY'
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
if "\twpa_supplicant-2.11.r5.8-1\n" not in text:
    sys.exit("wpa_supplicant pin missing")
path.write_text(text, encoding="utf-8")
print("wpa_supplicant pin")
PY

python3 - "$PIN" <<'PY'
import pathlib, re, sys
path = pathlib.Path(sys.argv[1])
text = path.read_text(encoding="utf-8")
text, count = re.subn(r"\topenssl3-[^\n]+\n", "\topenssl3-3.5.9-1\n", text, count=1)
if count != 1:
    sys.exit("openssl3 pin not found")
text, count = re.subn(r"\topenssl3_devel-[^\n]+\n", "\topenssl3_devel-3.5.9-1\n", text, count=1)
if count != 1:
    sys.exit("openssl3_devel pin not found")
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

list="$(mktemp)"
if [[ -f "$CACHE" ]]; then
	"$REPO_TOOL" list -f "$CACHE" \
		| sed -n 's/^[[:space:]]*\(.*\.hpkg\)$/\1/p' \
		| grep -v -E '^(mesa|mesa_devel|mesa_swpipe|mesa_source)-22\.0\.5-3-' \
		| grep -v -E '^vulkan_loader-1\.4\.367-1-' \
		| grep -v -E '^mesa_radv-25\.3\.6-4-' \
		| grep -v -E '^(libsdl2|libsdl2_devel|libsdl3|libsdl3_devel)-' \
		| grep -v -E '^(openssl3|openssl3_devel|zstd|zstd_bin|zstd_devel|openssh|libedit|libedit_devel)-' \
		> "$list"
	cat > "$DL/r5-haikuports.repo.new.info" <<'EOF'
name HaikuPorts-BuildPackages
vendor "Haiku Project"
summary "The HaikuPorts/Build-Packages repository"
priority 1
baseurl https://eu.hpkg.haiku-os.org/haikuports/master/build-packages
identifier https://eu.hpkg.haiku-os.org/haikuports/master/build-packages/
architecture x86_64
EOF
	for name in "${hpinned[@]}"; do
		echo "$name" >> "$list"
	done
	# package_repo update reads the info next to its output file.
	"$REPO_TOOL" update -C "$DL" -q -t "$CACHE" "$OUT.new" "$list"
	r5_replace_if_changed "$OUT.new" "$OUT"
else
	# The extracted repository cache is not always on disk. The repo file
	# from the last successful pin still lists every other package, so
	# rebuild it from that list and the security packages fetched above.
	echo "haikuports cache missing; updating $OUT from itself" >&2
	if [[ -f "$OUT" ]]; then
		"$REPO_TOOL" list -f "$OUT" \
			| sed -n 's/^[[:space:]]*\(.*\.hpkg\)$/\1/p' \
			| grep -v -E '^(mesa|mesa_devel|mesa_swpipe|mesa_source)-22\.0\.5-3-' \
			| grep -v -E '^vulkan_loader-1\.4\.367-1-' \
			| grep -v -E '^mesa_radv-25\.3\.6-4-' \
			| grep -v -E '^(libsdl2|libsdl2_devel|libsdl3|libsdl3_devel)-' \
			| grep -v -E '^(openssl3|openssl3_devel|zstd|zstd_bin|zstd_devel|openssh|libedit|libedit_devel)-' \
			> "$list"
		cat > "$DL/r5-haikuports.repo.new.info" <<'EOF'
name HaikuPorts-BuildPackages
vendor "Haiku Project"
summary "The HaikuPorts/Build-Packages repository"
priority 1
baseurl https://eu.hpkg.haiku-os.org/haikuports/master/build-packages
identifier https://eu.hpkg.haiku-os.org/haikuports/master/build-packages/
architecture x86_64
EOF
		for name in "${hpinned[@]}"; do
			echo "$name" >> "$list"
		done
		updated="$DL/r5-haikuports.repo.new"
		"$REPO_TOOL" update -C "$DL" -q -t "$OUT" "$updated" "$list"
		r5_replace_if_changed "$updated" "$OUT"
	fi
fi
rm -f "$list"

# Official packages stay in a Haiku Project repository. R5 packages use
# another repository because package_repo rejects a mixed vendor.
cat > "$DL/r5-opengl.repo.info" <<'EOF'
name R5OpenGL
vendor "R5OS"
summary "R5OS OpenGL packages"
priority 1
baseurl https://eu.hpkg.haiku-os.org/haikuports/master/build-packages
identifier tag:r5os.local,2026:repositories/opengl/x86_64
architecture x86_64
EOF
# R5 builds vulkan_loader. The HaikuPorts copy stays out of this repository.
r5pkgs=()
for name in "${needed[@]}"; do
	r5pkgs+=("$DL/$name")
done
"$REPO_TOOL" create -q "$DL/r5-opengl.repo.info" "${r5pkgs[@]}"
# create always writes a file named "repo" next to the info file.
r5_replace_if_changed "$DL/repo" "$DL/r5-opengl.repo"
echo "repo $OUT"
echo "repo $DL/r5-opengl.repo"
"$REPO_TOOL" list -f "$OUT" | grep -E 'mesa|libglvnd|llvm2[0-9]' || echo "no mesa 22 in haikuports cache"
"$REPO_TOOL" list -f "$DL/r5-opengl.repo" | sed -n 's/^[[:space:]]*\(.*\.hpkg\)$/\1/p'
