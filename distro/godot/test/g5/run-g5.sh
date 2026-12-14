#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Step G5 in the guest, on the desktop: the Compatibility renderer (OpenGL
# in a BGLView) and the frame times of the three renderers. Put the
# template and the g1 and g5 folders in the home, then run this script from
# a Terminal. Every "godot-g5:" line also goes to /dev/dprintf, so the host
# sees it in the serial log.
#   GODOT  the template (default: godot.r5.template_debug.x86_64 next to this folder)
#   OUT    where logs and the table go (default: $TMPDIR/godot-g5)
#   KEEP   where the OpenGL screenshots are copied, g5-opengl-2d.png and
#          g5-opengl-3d.png (default: a folder "shots" next to the template)
# 1. G1's 2D and 3D scenes and its window test with OpenGL (run-g1.sh with
#    GODOT_ARGS; its "godot-g1:" lines check the pixels as for Vulkan).
# 2. Vulkan that cannot start falls back to OpenGL (Godot's project setting
#    rendering/rendering_device/fallback_to_opengl3, on by default).
# 3. Frame times: Forward+ and Mobile on Vulkan, Compatibility on OpenGL, at
#    640x360 and 1280x720, without v-sync; the table goes to $OUT/g5-table.md.
# 4. Compatibility with v-sync keeps to the screen's refresh rate (#5509).
HERE="$(cd "$(dirname "$0")" && pwd)"
GODOT="${GODOT:-$HERE/../godot.r5.template_debug.x86_64}"
OUT="${OUT:-${TMPDIR:-/tmp}/godot-g5}"
KEEP="${KEEP:-$(dirname "$GODOT")/shots}"
GL="--rendering-method gl_compatibility --rendering-driver opengl3"
say() { echo "$1"; echo "$1" > /dev/dprintf; }
pass() {
	grep "godot-g5:" "$1" | while IFS= read -r line; do
		say "$line"
	done
}
# The end of Godot's own output, for a run that failed: only the godot-g
# lines reach the host otherwise.
tail_log() {
	tail -n 25 "$1" | while IFS= read -r line; do
		say "godot-g5: log $line"
	done
}

chmod +x "$GODOT" 2>/dev/null || true
rm -rf "$OUT"
mkdir -p "$OUT"
say "godot-g5: version $("$GODOT" --headless --version 2>&1 | tail -1)"
failures=0

# 1. G1 with OpenGL. run-g1.sh says its own lines; the driver is in the
# "3d method" and "window start" lines.
GODOT="$GODOT" OUT="$OUT/g1" GODOT_ARGS="$GL" sh "$HERE/../g1/run-g1.sh"
say "godot-g5: g1 with opengl3 done (see the godot-g1 lines above)"
# The last frame of each scene, for a look by eye.
mkdir -p "$KEEP"
for kind in 2d 3d; do
	frame="$(ls "$OUT"/g1/g1_"$kind"[0-9]*.png 2>/dev/null | tail -1)"
	if [ -n "$frame" ] && cp "$frame" "$KEEP/g5-opengl-$kind.png"; then
		say "godot-g5: shot $KEEP/g5-opengl-$kind.png"
	else
		say "godot-g5: shot $kind missing"
	fi
done

# 2. No Vulkan driver: the Khronos loader finds no ICD, vkCreateInstance
# fails, and Godot starts on OpenGL instead.
VK_ICD_FILENAMES=/nonexistent.json VK_DRIVER_FILES=/nonexistent.json \
	"$GODOT" --path "$HERE" --rendering-method forward_plus --rendering-driver vulkan \
	--script res://g5_bench.gd -- --frames 10 --warmup 5 >"$OUT/fallback.log" 2>&1
pass "$OUT/fallback.log"
if grep -q "godot-g5: bench gl_compatibility opengl3 " "$OUT/fallback.log"; then
	say "godot-g5: fallback ok"
else
	say "godot-g5: fallback FAIL"
	tail_log "$OUT/fallback.log"
	failures=$((failures + 1))
fi

# 3. Frame times, v-sync off.
for size in 640x360 1280x720; do
	for renderer in "forward_plus vulkan" "mobile vulkan" "gl_compatibility opengl3"; do
		set -- $renderer
		log="$OUT/bench-$1-$size.log"
		"$GODOT" --path "$HERE" --rendering-method "$1" --rendering-driver "$2" \
			--resolution "$size" --disable-vsync --script res://g5_bench.gd >"$log" 2>&1
		code=$?
		pass "$log"
		if ! grep -q "godot-g5: bench $1 $2 " "$log"; then
			# Godot's exit code 1 is Main::setup() or Main::start() failing
			# (godot_r5.cpp). Its output says why; then one more try shows
			# whether the failure comes back.
			say "godot-g5: bench $1 $2 $size FAIL exit $code"
			tail_log "$log"
			mv "$log" "$OUT/bench-$1-$size-failed.log"
			"$GODOT" --verbose --path "$HERE" --rendering-method "$1" --rendering-driver "$2" \
				--resolution "$size" --disable-vsync --script res://g5_bench.gd >"$log" 2>&1
			code=$?
			pass "$log"
			if grep -q "godot-g5: bench $1 $2 " "$log"; then
				say "godot-g5: bench $1 $2 $size retry ok (the first try failed, see above)"
			else
				say "godot-g5: bench $1 $2 $size retry FAIL exit $code"
				tail_log "$log"
			fi
			failures=$((failures + 1))
		fi
	done
done

# 4. Compatibility with v-sync on, at 640x360. The cap shows only when
# OpenGL is faster than the screen without v-sync.
log="$OUT/bench-vsync.log"
"$GODOT" --path "$HERE" $GL --resolution 640x360 --script res://g5_bench.gd >"$log" 2>&1
pass "$log"
free="$(grep -h "godot-g5: bench gl_compatibility opengl3 640x360 vsync off" "$OUT"/bench-*.log | head -1)"
capped="$(grep -h "godot-g5: bench gl_compatibility opengl3 640x360 vsync on" "$log" | head -1)"
verdict="$(echo "$free|$capped" | awk -F'|' '{
	n = split($1, a, " "); m = split($2, b, " ")
	for (i = 1; i < n; i++) if (a[i] == "fps") free = a[i + 1]
	for (i = 1; i < m; i++) { if (b[i] == "fps") fps = b[i + 1]; if (b[i] == "refresh") hz = b[i + 1] }
	if (fps == "" || hz == "" || free == "") print "FAIL no numbers"
	else if (free + 0 <= hz * 1.1) print "not shown: " free " fps without v-sync is not above " hz " Hz"
	else if (fps + 0 <= hz * 1.05) print "ok " fps " fps at " hz " Hz (" free " fps without v-sync)"
	else print "FAIL " fps " fps at " hz " Hz"
}')"
say "godot-g5: vsync cap $verdict"
case "$verdict" in FAIL*) failures=$((failures + 1)) ;; esac

# The table for docs/design/GODOT.md.
{
	echo "| Renderer | Driver | Size | Median ms | p95 ms | FPS | Frames | Adapter |"
	echo "|---|---|---|---|---|---|---|---|"
	grep -h "godot-g5: bench .* vsync off" "$OUT"/bench-*.log | awk '{
		adapter = ""
		for (i = 1; i <= NF; i++) {
			if ($i == "frames") frames = $(i + 1)
			if ($i == "median") median = $(i + 1)
			if ($i == "p95") p95 = $(i + 1)
			if ($i == "fps") fps = $(i + 1)
			if ($i == "adapter") for (j = i + 1; j <= NF; j++) adapter = adapter (adapter == "" ? "" : " ") $j
		}
		printf "| %s | %s | %s | %s | %s | %s | %s | %s |\n", $3, $4, $5, median, p95, fps, frames, adapter
	}'
} >"$OUT/g5-table.md"
while IFS= read -r line; do
	say "godot-g5: table $line"
done <"$OUT/g5-table.md"

if [ "$failures" = 0 ]; then
	say "godot-g5: done ok"
else
	say "godot-g5: done FAIL $failures"
fi
