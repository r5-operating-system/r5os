#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Step G7 on hardware (docs/design/GODOT.md): Godot on the GPU, with no
# host attached. Put the template and the g1, g3, g5 and g7 folders in
# ~/godot and run this script from a Terminal on the desktop; it takes
# about 15 minutes and needs no keys. Every "godot-g7:" line goes to the
# screen, to /dev/dprintf (the syslog) and to ~/godot-g7/g7.log; the logs,
# the table and the shots stay in ~/godot-g7, which
# scripts/read-stick-logs.py copies from the stick.
#   GODOT  the template (default: godot.r5.template_debug.x86_64 next to this folder)
#   OUT    where everything goes (default: ~/godot-g7)
# 1. G1's 2D and 3D scenes and its window test on the GPU: Forward+ on
#    RADV and Compatibility on Zink, with G1's pixel checks.
# 2. Frame times on the GPU and on the CPU (Lavapipe and llvmpipe, chosen
#    per program by VK_ICD_FILENAMES and LIBGL_ALWAYS_SOFTWARE, so no extra
#    boot with "gpu false"): Forward+, Mobile and Compatibility at 640x360,
#    1280x720 and 1920x1080, v-sync off. Each run checks its adapter:
#    RADV and Zink on the GPU, llvmpipe on the CPU.
# 3. The present modes on the GPU: FIFO keeps to the refresh rate, MAILBOX
#    is offered and runs.
# 4. No "device lost" in any log.
# 5. G3's tone and microphone test, for the ear (not counted in the result).
HERE="$(cd "$(dirname "$0")" && pwd)"
GODOT="${GODOT:-$HERE/../godot.r5.template_debug.x86_64}"
OUT="${OUT:-$HOME/godot-g7}"
G5="$HERE/../g5"
ICD=/boot/system/add-ons/vulkan/icd.d
GL="--rendering-method gl_compatibility --rendering-driver opengl3"

chmod +x "$GODOT" 2>/dev/null || true
rm -rf "${OUT:?}"
mkdir -p "$OUT"
say() { echo "$1"; echo "$1" > /dev/dprintf; echo "$1" >>"$OUT/g7.log"; }
tail_log() {
	tail -n 25 "$1" | while IFS= read -r line; do
		say "godot-g7: log $line"
	done
}
failures=0
fail() { failures=$((failures + 1)); }

say "godot-g7: version $("$GODOT" --headless --version 2>&1 | tail -1)"
for json in radeon_icd.json lvp_icd.json; do
	[ -f "$ICD/$json" ] || say "godot-g7: missing $ICD/$json"
done

# 1. G1 on the GPU. run-g1.sh prints its own godot-g1 lines; a FAIL among
# them is counted here.
for renderer in vulkan opengl3; do
	args=""
	[ "$renderer" = opengl3 ] && args="$GL"
	GODOT="$GODOT" OUT="$OUT/g1-$renderer" GODOT_ARGS="$args" sh "$HERE/../g1/run-g1.sh" \
		>"$OUT/g1-$renderer.txt" 2>&1
	bad=$(grep -c "FAIL" "$OUT/g1-$renderer.txt")
	adapter=$(grep -h "adapter" "$OUT/g1-$renderer.txt" | head -1)
	if [ "$bad" = 0 ] && grep -q "godot-g1: check 3d done ok" "$OUT/g1-$renderer.txt"; then
		say "godot-g7: g1 $renderer ok"
	else
		say "godot-g7: g1 $renderer FAIL ($bad FAIL lines, see g1-$renderer.txt)"
		grep "FAIL" "$OUT/g1-$renderer.txt" | head -10 | while IFS= read -r line; do
			say "godot-g7: g1 $line"
		done
		fail
	fi
	[ -n "$adapter" ] && say "godot-g7: g1 $renderer $adapter"
	for kind in 2d 3d; do
		frame="$(ls "$OUT/g1-$renderer"/g1_"$kind"[0-9]*.png 2>/dev/null | tail -1)"
		[ -n "$frame" ] && cp "$frame" "$OUT/g7-$renderer-$kind.png"
	done
done

# 2. Frame times. One bench run: <where> <method> <driver> <size> [args...]
bench() {
	where=$1 method=$2 driver=$3 size=$4
	shift 4
	log="$OUT/bench-$where-$method-$size$(echo "$*" | tr ' ' '_').log"
	if [ "$where" = cpu ]; then
		VK_ICD_FILENAMES="$ICD/lvp_icd.json" VK_DRIVER_FILES="$ICD/lvp_icd.json" \
		LIBGL_ALWAYS_SOFTWARE=1 \
			"$GODOT" --path "$G5" --rendering-method "$method" --rendering-driver "$driver" \
			--resolution "$size" "$@" >"$log" 2>&1
	else
		"$GODOT" --path "$G5" --rendering-method "$method" --rendering-driver "$driver" \
			--resolution "$size" "$@" >"$log" 2>&1
	fi
	code=$?
	line="$(grep -h "godot-g5: bench $method $driver " "$log" | tail -1)"
	if [ -z "$line" ]; then
		say "godot-g7: bench $where $method $size FAIL exit $code"
		tail_log "$log"
		fail
		return
	fi
	say "godot-g7: $where ${line#godot-g5: }"
	adapter="${line##* adapter }"
	case "$where:$driver:$adapter" in
	gpu:vulkan:*RADV*|gpu:opengl3:*zink*|cpu:*:*llvmpipe*) ;;
	*)
		say "godot-g7: bench $where $method $size FAIL adapter '$adapter'"
		fail
		;;
	esac
	echo "$where $line" >>"$OUT/bench.txt"
}
for where in gpu cpu; do
	for size in 640x360 1280x720 1920x1080; do
		for renderer in "forward_plus vulkan" "mobile vulkan" "gl_compatibility opengl3"; do
			# shellcheck disable=SC2086
			set -- $renderer
			bench "$where" "$1" "$2" "$size" --disable-vsync
		done
	done
done

# 3. Present modes on the GPU, Forward+ at 1280x720.
bench gpu forward_plus vulkan 1280x720 -- --vsync-mode fifo
bench gpu forward_plus vulkan 1280x720 -- --vsync-mode mailbox
fifo="$(grep -h "^gpu .* forward_plus vulkan 1280x720 vsync on .* present fifo " "$OUT/bench.txt" | tail -1)"
mailbox="$(grep -h "^gpu .* forward_plus vulkan 1280x720 vsync on .* present mailbox " "$OUT/bench.txt" | tail -1)"
verdict="$(echo "$fifo" | awk '{
	for (i = 1; i < NF; i++) { if ($i == "fps") fps = $(i + 1); if ($i == "refresh") hz = $(i + 1) }
	if (fps == "" || hz == "") print "FAIL no numbers"
	else if (fps + 0 <= hz * 1.05) print "ok " fps " fps at " hz " Hz"
	else print "FAIL " fps " fps at " hz " Hz"
}')"
say "godot-g7: present fifo $verdict"
case "$verdict" in FAIL*) fail ;; esac
if [ -n "$mailbox" ]; then
	say "godot-g7: present mailbox ok $(echo "$mailbox" | awk '{for (i = 1; i < NF; i++) if ($i == "fps") print $(i + 1) " fps"}')"
else
	say "godot-g7: present mailbox FAIL (not offered, or the run failed)"
	fail
fi

# 4. Device lost, in every log of this run.
lost="$(grep -l -i -E "device lost|device_lost" "$OUT"/*.log "$OUT"/*.txt 2>/dev/null | tr '\n' ' ')"
if [ -z "$lost" ]; then
	say "godot-g7: device lost none"
else
	say "godot-g7: device lost FAIL in $lost"
	fail
fi

# The table for docs/design/GODOT.md.
{
	echo "| Where | Renderer | Size | Median ms | p95 ms | FPS | Adapter |"
	echo "|---|---|---|---|---|---|---|"
	grep " vsync off " "$OUT/bench.txt" | awk '{
		adapter = ""
		for (i = 1; i <= NF; i++) {
			if ($i == "median") median = $(i + 1)
			if ($i == "p95") p95 = $(i + 1)
			if ($i == "fps") fps = $(i + 1)
			if ($i == "adapter") for (j = i + 1; j <= NF; j++) adapter = adapter (adapter == "" ? "" : " ") $j
		}
		printf "| %s | %s | %s | %s | %s | %s | %s |\n", $1, $4, $6, median, p95, fps, adapter
	}'
} >"$OUT/g7-table.md"
while IFS= read -r line; do
	say "godot-g7: table $line"
done <"$OUT/g7-table.md"

# 5. Sound, by ear: G3 plays a tone of a few seconds through the speakers,
# then records from the microphone.
say "godot-g7: sound: listen now, a tone plays"
GODOT="$GODOT" OUT="$OUT/g3" sh "$HERE/../g3/run-g3.sh" >"$OUT/g3.txt" 2>&1
grep "godot-g3:" "$OUT/g3.txt" | while IFS= read -r line; do
	say "godot-g7: $line"
done
# Not counted: whether a microphone works depends on the machine's sound
# driver, and the tone is judged by ear.
say "godot-g7: sound $(grep -h "godot-g3: done" "$OUT/g3.txt" | tail -1) (not counted; did you hear the tone?)"

if [ "$failures" = 0 ]; then
	say "godot-g7: done ok"
else
	say "godot-g7: done FAIL $failures"
fi
