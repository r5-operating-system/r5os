#!/bin/bash
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Step G6 (docs/design/GODOT.md): a game made elsewhere. Exports two of
# Godot's own demo games, "Platformer 3D" and "Dodge the Creeps", to .pck
# files with a Godot editor
# for Linux, the way a developer on Linux or Windows would, and puts it next
# to the G6 test in $GODOT_SRC/out/g6. Run it in WSL after
# scripts/build-godot.sh; distro/godot/BUILD.md, "Step G6 test", says how.
#
# The editor is built here from the same godot-r5 commit as R5's template
# (distro/godot/godot-r5.ref), for Linux and headless: Godot's Linux build
# loads its system libraries at run time (use_sowrap), so it needs no
# development packages, and nothing is downloaded but source.
#
# GODOT_SRC   R5's Godot build directory (default /home/nickr/r5os/godot-build)
# GODOT_JOBS  parallel jobs (default: the number of CPUs)
set -eu

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
GODOT_SRC="${GODOT_SRC:-/home/nickr/r5os/godot-build}"
GODOT_JOBS="${GODOT_JOBS:-$(nproc)}"
# shellcheck source=/dev/null
. "$ROOT/distro/godot/godot-r5.ref"

# The demos: godotengine/godot-demo-projects at one commit. Only used for
# this test, not shipped.
# 3d/platformer: MIT (the repository's LICENSE.md, Godot Engine
#   contributors), with the virtual joystick add-on by Marco F (MIT). Draws
#   with Forward+ (Vulkan) and uses Jolt Physics.
# 2d/dodge_the_creeps: code MIT (KidsCanCode, its LICENSE); images CC0
#   (Kenney, "Abstract Platformer"); music CC-BY 3.0 (HorrorPen, "House In
#   a Forest Loop"); font OFL 1.1 (Xolonium, Severin Meyer). Draws with the
#   Compatibility renderer (OpenGL, step G5).
DEMO_URL=https://github.com/godotengine/godot-demo-projects.git
DEMO_COMMIT=64e8cd6dd1495acf1dfa1461d632b9b18abeab0e
DEMO_GAMES="3d/platformer:platformer 2d/dodge_the_creeps:dodge_the_creeps"

VENV="$GODOT_SRC/venv"
if [ ! -x "$VENV/bin/scons" ]; then
	echo "missing: $VENV/bin/scons (run scripts/build-godot.sh first)" >&2
	exit 1
fi

# A checkout of its own, so the Linux build and R5's never share SCons
# state or generated files.
fetch() { # <dir> <url> <commit>
	if [ ! -d "$1/.git" ]; then
		rm -rf "${1:?}"
		git init -q "$1"
		git -C "$1" remote add origin "$2"
	fi
	if [ "$(git -C "$1" rev-parse -q --verify HEAD 2>/dev/null || true)" != "$3" ]; then
		git -C "$1" fetch -q --depth 1 origin "$3"
		git -C "$1" -c advice.detachedHead=false checkout -q --force FETCH_HEAD
	fi
	if [ "$(git -C "$1" rev-parse HEAD)" != "$3" ]; then
		echo "$1 is not at $3" >&2
		exit 1
	fi
}

EDITOR_SRC="$GODOT_SRC/godot-r5-linux-editor"
fetch "$EDITOR_SRC" "$GODOT_R5_URL" "$GODOT_R5_COMMIT"
EDITOR="$EDITOR_SRC/bin/godot.linuxbsd.editor.x86_64"
STAMP="$EDITOR_SRC/bin/built-from"
if [ ! -x "$EDITOR" ] || [ "$(cat "$STAMP" 2>/dev/null || true)" != "$GODOT_R5_COMMIT" ]; then
	# Headless only: no X11 or Wayland window, no sound, no accessibility
	# library (AccessKit is a separate download).
	(
		cd "$EDITOR_SRC"
		"$VENV/bin/scons" -j"$GODOT_JOBS" platform=linuxbsd target=editor arch=x86_64 \
			x11=no wayland=no alsa=no pulseaudio=no dbus=no speechd=no \
			fontconfig=no udev=no accesskit=no
	) 2>&1 | tee "$GODOT_SRC/build-linux-editor.log"
	status=${PIPESTATUS[0]}
	if [ "$status" != 0 ] || [ ! -x "$EDITOR" ]; then
		echo "the Linux editor did not build ($status); log: $GODOT_SRC/build-linux-editor.log" >&2
		exit 1
	fi
	echo "$GODOT_R5_COMMIT" >"$STAMP"
fi
echo "editor: $("$EDITOR" --headless --version 2>&1 | tail -1)"

# Only the demo's folder (and the files at the top, with the licence): a
# sparse checkout, whose other files are not even fetched.
DEMOS="$GODOT_SRC/godot-demo-projects"
if [ ! -d "$DEMOS/.git" ]; then
	rm -rf "${DEMOS:?}"
	git init -q "$DEMOS"
	git -C "$DEMOS" remote add origin "$DEMO_URL"
	git -C "$DEMOS" config remote.origin.partialclonefilter blob:none
	git -C "$DEMOS" config remote.origin.promisor true
fi
# shellcheck disable=SC2046
git -C "$DEMOS" sparse-checkout set --cone $(for g in $DEMO_GAMES; do echo "${g%%:*}"; done)
if [ "$(git -C "$DEMOS" rev-parse -q --verify HEAD 2>/dev/null || true)" != "$DEMO_COMMIT" ]; then
	git -C "$DEMOS" fetch -q --depth 1 --filter=blob:none origin "$DEMO_COMMIT"
	git -C "$DEMOS" -c advice.detachedHead=false checkout -q --force FETCH_HEAD
fi
if [ "$(git -C "$DEMOS" rev-parse HEAD)" != "$DEMO_COMMIT" ]; then
	echo "$DEMOS is not at $DEMO_COMMIT" >&2
	exit 1
fi

OUT="$GODOT_SRC/out/g6"
mkdir -p "$OUT"
cp "$DEMOS/LICENSE.md" "$OUT/godot-demo-projects-LICENSE.md"

# Each game is exported from a copy, so the checkout stays as fetched. The
# preset is the one Godot's editor writes for "Linux" with "Export PCK/ZIP".
# Godot 4 imports the assets first (--import), then exports the pack only:
# no export template is needed for that (editor_node.cpp, pack_only).
for g in $DEMO_GAMES; do
	path="${g%%:*}"
	name="${g#*:}"
	if [ ! -f "$DEMOS/$path/project.godot" ]; then
		echo "$DEMOS has no $path at $DEMO_COMMIT" >&2
		exit 1
	fi
	WORK="$GODOT_SRC/g6-export-$name"
	rm -rf "${WORK:?}"
	cp -r "$DEMOS/$path" "$WORK"
	cat >"$WORK/export_presets.cfg" <<'EOF'
[preset.0]

name="Linux"
platform="Linux"
runnable=true
dedicated_server=false
custom_features=""
export_filter="all_resources"
include_filter=""
exclude_filter=""
export_path=""

[preset.0.options]
EOF
	rm -f "${OUT:?}/${name:?}.pck"
	"$EDITOR" --headless --path "$WORK" --import >"$GODOT_SRC/g6-import-$name.log" 2>&1 || true
	"$EDITOR" --headless --path "$WORK" --export-pack "Linux" "$OUT/$name.pck" \
		>"$GODOT_SRC/g6-export-$name.log" 2>&1 || true
	if [ ! -s "$OUT/$name.pck" ]; then
		echo "the export of $path failed; logs: $GODOT_SRC/g6-import-$name.log, $GODOT_SRC/g6-export-$name.log" >&2
		tail -20 "$GODOT_SRC/g6-export-$name.log" >&2
		exit 1
	fi
	cp "$WORK/README.md" "$OUT/$name-README.md"
	if [ -f "$WORK/LICENSE" ]; then
		cp "$WORK/LICENSE" "$OUT/$name-LICENSE"
	fi
	rm -rf "${WORK:?}"
	echo "exported: $OUT/$name.pck ($(stat -c %s "$OUT/$name.pck") bytes)"
done
