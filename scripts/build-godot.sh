#!/bin/bash
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Build Godot for R5 from godot-r5 (github.com/r5-operating-system/godot-r5)
# at the commit pinned in distro/godot/godot-r5.ref. docs/design/GODOT.md
# has the plan; distro/godot/BUILD.md says how to run this.
#
# The export template, template_debug: headless (step G0) and with a
# window drawn with Vulkan (step G1), with input and game controllers (G2),
# sound (G3) and the Compatibility renderer, OpenGL (G5).
#
# GODOT_SRC   R5's Godot build directory (default /home/nickr/r5os/godot-build):
#             the checkout, SCons and the output stay there.
# HAIKU       the Haiku tree whose cross compiler and R5 libraries are used
#             (default /home/nickr/r5os/haiku). This script does not write it.
# GODOT_R5_DIR  a godot-r5 checkout to build instead of the pinned commit
#             (to try a change before it is pinned).
# GODOT_TARGET  template_debug (default), template_release or editor; the
#             templates package needs both templates (distro/godot/pack-godot.sh).
# GODOT_PACKAGE  yes: build what the packages ship (distro/godot/pack-godot.sh)
#             into $GODOT_SRC/out/package: a release build as Godot makes
#             its own (production=yes: no debug symbols, full link-time
#             optimization), and the templates with Godot's default
#             disable_path_overrides=yes (a game runs only its own pack, not
#             --path, --main-pack or --script). Without it the build is the
#             test build in $GODOT_SRC/out (no LTO, overrides on). Switching
#             between the two rebuilds everything (the options change the
#             flags of every file).
# GODOT_JOBS  parallel jobs (default: the number of CPUs).
set -eu

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
GODOT_SRC="${GODOT_SRC:-/home/nickr/r5os/godot-build}"
HAIKU="${HAIKU:-/home/nickr/r5os/haiku}"
GODOT_TARGET="${GODOT_TARGET:-template_debug}"
GODOT_PACKAGE="${GODOT_PACKAGE:-no}"
case "$GODOT_PACKAGE" in
	yes) PATH_OVERRIDES_OFF=yes; PRODUCTION=yes ;;
	no) PATH_OVERRIDES_OFF=no; PRODUCTION=no ;;
	*) echo "GODOT_PACKAGE is yes or no" >&2; exit 2 ;;
esac
# The editor always runs a project given with --path; the option only
# applies to the templates.
if [ "$GODOT_TARGET" = editor ]; then
	PATH_OVERRIDES_OFF=no
fi
GODOT_JOBS="${GODOT_JOBS:-$(nproc)}"
# shellcheck source=/dev/null
. "$ROOT/distro/godot/godot-r5.ref"

CROSS="$HAIKU/generated.x86_64/cross-tools-x86_64"
LIBS="$HAIKU/generated.x86_64/objects/haiku/x86_64/release"
for need in "$CROSS/bin/x86_64-unknown-haiku-g++" "$CROSS/sysroot" "$LIBS"; do
	if [ ! -e "$need" ]; then
		echo "missing: $need (build the Haiku tree first)" >&2
		exit 1
	fi
done
R5STORAGE="$(find "$LIBS" -name libr5storage.so -print -quit)"
if [ -z "$R5STORAGE" ]; then
	echo "libr5storage.so not found under $LIBS (build the image first)" >&2
	exit 1
fi
# R5's Game Kit (BGameController), for game controllers (step G2).
R5GAME="$(find "$LIBS" -name libr5game.so -print -quit)"
if [ -z "$R5GAME" ]; then
	echo "libr5game.so not found under $LIBS (build the image first)" >&2
	exit 1
fi
# R5's Power Kit (BPowerHold), to keep the screen on (#5542).
R5POWER="$(find "$LIBS" -name libr5power.so -print -quit)"
if [ -z "$R5POWER" ]; then
	echo "libr5power.so not found under $LIBS (build the image first)" >&2
	exit 1
fi

# OpenGL for the Compatibility renderer (step G5): BGLView's header and
# libGL (libglvnd, which holds BGLView) from the Mesa package the image
# installs (distro/packages/packages.sha256), as the jam unpacked it.
MESA_HPKG="$(awk '$1 ~ /^mesa-[0-9].*\.hpkg$/ && $3 == "image" {print $1}' "$ROOT/distro/packages/packages.sha256" | head -1)"
MESA="$HAIKU/generated.x86_64/build_packages/${MESA_HPKG%.hpkg}"
for need in "$MESA/develop/headers/os/opengl/GLView.h" "$MESA/develop/lib/libGL.so"; do
	if [ -z "$MESA_HPKG" ] || [ ! -e "$need" ]; then
		echo "missing: $need (the image's Mesa package; build the image first)" >&2
		exit 1
	fi
done

mkdir -p "$GODOT_SRC"
if [ -n "${GODOT_R5_DIR:-}" ]; then
	SRC="$GODOT_R5_DIR"
	echo "godot-r5: $SRC (not the pinned commit)"
else
	SRC="$GODOT_SRC/godot-r5"
	if [ ! -d "$SRC/.git" ]; then
		rm -rf "$SRC"
		git init -q "$SRC"
		git -C "$SRC" remote add origin "$GODOT_R5_URL"
	fi
	if [ "$(git -C "$SRC" rev-parse -q --verify HEAD 2>/dev/null || true)" != "$GODOT_R5_COMMIT" ]; then
		git -C "$SRC" fetch -q --depth 1 origin "$GODOT_R5_COMMIT"
		git -C "$SRC" -c advice.detachedHead=false checkout -q --force FETCH_HEAD
	fi
	if [ "$(git -C "$SRC" rev-parse HEAD)" != "$GODOT_R5_COMMIT" ]; then
		echo "godot-r5 is not at $GODOT_R5_COMMIT" >&2
		exit 1
	fi
	echo "godot-r5: $GODOT_R5_COMMIT"
fi

# R5's Vulkan window extension (VK_RFIVE_view_surface) next to Godot's
# bundled Vulkan headers: vulkan_r5.h includes "vulkan_core.h" from its own
# folder, as in the other R5 builds (distro/sdl3/build-sdl3.sh,
# distro/apps/pebble3d/build-wavepebble3d.sh).
cp "$ROOT/distro/vulkan/include/vulkan/vulkan_r5.h" "$SRC/thirdparty/vulkan/include/vulkan/vulkan_r5.h"

# SCons 4.4 or newer and Python 3.10 or newer (Godot's SConstruct). A
# private virtual environment, so the system's Python stays as it is.
# When python3-venv (ensurepip) is missing and cannot be installed, make the
# environment without pip and use the pip of the user's own site.
VENV="$GODOT_SRC/venv"
if [ ! -x "$VENV/bin/scons" ]; then
	if [ ! -x "$VENV/bin/python" ]; then
		if ! python3 -m venv "$VENV" 2>/dev/null; then
			rm -rf "$VENV"
			echo "python3 -m venv failed; making it without pip"
			python3 -m venv --without-pip --system-site-packages "$VENV"
		fi
	fi
	if [ -x "$VENV/bin/pip" ]; then
		"$VENV/bin/pip" install -q "scons>=4.4"
	else
		"$VENV/bin/python" -m pip install -q "scons>=4.4"
	fi
fi
"$VENV/bin/scons" --version | grep -m1 "SCons:" || true

# disable_path_overrides=no (the test build): the test template runs a
# project folder with --path and --script. The packaged templates keep
# Godot's default, yes: a game runs only its own pack (GODOT_PACKAGE).
# production=yes (GODOT_PACKAGE): Godot's release settings; the R5 platform
# turns its lto=auto into full LTO with GCC (platform/r5/detect.py).
# module_raycast_enabled=no: Embree does not know Haiku (platform/r5/README.md).
cd "$SRC"
build_start=$(date +%s)
"$VENV/bin/scons" -j"$GODOT_JOBS" \
	platform=r5 arch=x86_64 target="$GODOT_TARGET" \
	r5_cross_tools="$CROSS" \
	r5_lib_path="$(dirname "$R5STORAGE"):$(dirname "$R5GAME"):$(dirname "$R5POWER"):$MESA/develop/lib" \
	r5_include_path="$ROOT/distro/storage:$ROOT/distro/game/lib:$ROOT/distro/power/lib" \
	r5_gl_include_path="$MESA/develop/headers/os/opengl" \
	disable_path_overrides="$PATH_OVERRIDES_OFF" \
	production="$PRODUCTION" \
	module_raycast_enabled=no \
	2>&1 | tee "$GODOT_SRC/build-$GODOT_TARGET.log"
status=${PIPESTATUS[0]}
if [ "$status" != 0 ]; then
	echo "scons failed ($status); log: $GODOT_SRC/build-$GODOT_TARGET.log" >&2
	exit "$status"
fi

echo "scons took $(( $(date +%s) - build_start )) s with -j$GODOT_JOBS"

OUT="$GODOT_SRC/out"
BINARY_OUT="$OUT"
if [ "$GODOT_PACKAGE" = yes ]; then
	BINARY_OUT="$OUT/package"
fi
mkdir -p "$BINARY_OUT"
cp "$SRC/bin/godot.r5.$GODOT_TARGET.x86_64" "$BINARY_OUT/"
# The commit the binary was built from, "-dirty" when tracked files of the
# checkout were changed (pack-godot.sh takes only a clean, matching one).
stamp="$(git -C "$SRC" rev-parse HEAD 2>/dev/null || echo unknown)"
if [ -n "$(git -C "$SRC" status --porcelain --untracked-files=no 2>/dev/null)" ]; then
	stamp="$stamp-dirty"
fi
echo "$stamp" >"$BINARY_OUT/godot.r5.$GODOT_TARGET.x86_64.commit"
cp "$SRC/LICENSE.txt" "$SRC/COPYRIGHT.txt" "$OUT/"
# g6 gets its games from scripts/godot-g6-export.sh, run after this script.
rm -rf "$OUT/g0" "$OUT/g1" "$OUT/g2" "$OUT/g3" "$OUT/g4" "$OUT/g5" "$OUT/g6" "$OUT/g7" \
	"$OUT/e0" "$OUT/e1" "$OUT/e2" "$OUT/e3"
cp -r "$ROOT/distro/godot/test/g0" "$ROOT/distro/godot/test/g1" "$ROOT/distro/godot/test/g2" \
	"$ROOT/distro/godot/test/g3" "$ROOT/distro/godot/test/g4" "$ROOT/distro/godot/test/g5" \
	"$ROOT/distro/godot/test/g6" "$ROOT/distro/godot/test/g7" "$ROOT/distro/godot/test/e0" \
	"$ROOT/distro/godot/test/e1" "$ROOT/distro/godot/test/e2" "$ROOT/distro/godot/test/e3" "$OUT/"
# The editor memory test (#5534), run by mem/run-mem.sh beside the editor.
rm -rf "$OUT/mem"
cp -r "$ROOT/distro/godot/test/mem" "$OUT/"
# E4: the templates package test; distro/godot/pack-godot.sh makes it.
rm -rf "$OUT/e4"
cp -r "$ROOT/distro/godot/test/e4" "$OUT/"
echo "built: $BINARY_OUT/godot.r5.$GODOT_TARGET.x86_64 ($stamp)"
ls -l "$BINARY_OUT/godot.r5.$GODOT_TARGET.x86_64"
