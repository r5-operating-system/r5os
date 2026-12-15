#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Step G7 on hardware (docs/design/GODOT.md): Godot on the GPU, with no
# host attached. Put the template and the g1, g3, g5 and g7 folders in
# ~/godot and run this script from a Terminal on the desktop:
#   sh ~/godot/g7/run-g7.sh
# It takes about 10 minutes and needs no keys; a run that hangs is stopped
# after 2 to 4 minutes and counts as a FAIL. Every "godot-g7:" line goes to
# the screen, to /dev/dprintf (the syslog) and to ~/godot-g7/g7.log; the
# logs, the table and the shots stay in ~/godot-g7, which
# scripts/read-stick-logs.py copies from the stick.
#   GODOT  the template (default: godot.r5.template_debug.x86_64 next to this folder)
#   OUT    where everything goes (default: ~/godot-g7)
# 1. G1's 2D and 3D scenes and its window test on the GPU: Forward+ on
#    RADV and Compatibility on Zink on RADV, with G1's pixel checks.
# 2. Frame times on the GPU and on the CPU (Lavapipe and llvmpipe, chosen
#    per program by VK_ICD_FILENAMES and LIBGL_ALWAYS_SOFTWARE, so no extra
#    boot with "gpu false"): Forward+, Mobile and Compatibility at 640x360,
#    1280x720 and 1920x1080, v-sync off. Each run checks its adapter:
#    RADV and Zink on RADV on the GPU, llvmpipe on the CPU.
# 3. The present modes on the GPU: FIFO keeps to the refresh rate, MAILBOX
#    is offered and runs.
# 4. No "device lost" in any log.
# 5. G3's tone and microphone test, for the ear (only a hang is counted).

# The CPU runs set these per program; none may come from the Terminal.
unset GALLIUM_DRIVER LIBGL_ALWAYS_SOFTWARE VK_ICD_FILENAMES VK_DRIVER_FILES \
	MESA_LOADER_DRIVER_OVERRIDE

HERE="$(cd "$(dirname "$0")" && pwd)"
GODOT="${GODOT:-$HERE/../godot.r5.template_debug.x86_64}"
OUT="${OUT:-$HOME/godot-g7}"
G5="$HERE/../g5"
ICD=/boot/system/add-ons/vulkan/icd.d
GL="--rendering-method gl_compatibility --rendering-driver opengl3"
# Seconds before a run is stopped (each can be set from the Terminal): one
# bench run on the GPU, one on the CPU, and the whole of run-g1.sh (whose
# own Godot runs stop after 120) and run-g3.sh.
LIMIT_GPU="${LIMIT_GPU:-120}"
LIMIT_CPU="${LIMIT_CPU:-240}"
LIMIT_G1="${LIMIT_G1:-600}"
LIMIT_G3="${LIMIT_G3:-180}"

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
# limited <seconds> <command...>: runs the command for at most that long.
# A watchdog stops it (TERM, then KILL 5 seconds later) and leaves a mark,
# so after the call "$timeout" is 1 when the run was stopped.
limited() {
	limit=$1
	shift
	mark="$OUT/.timeout"
	rm -f "$mark"
	"$@" &
	pid=$!
	( sleep "$limit"; touch "$mark"; kill "$pid" 2>/dev/null; sleep 5; kill -9 "$pid" 2>/dev/null ) &
	dog=$!
	wait "$pid"
	code=$?
	kill "$dog" 2>/dev/null
	timeout=0
	if [ -f "$mark" ]; then
		timeout=1
		rm -f "$mark"
	fi
	return $code
}

# The template as an absolute path, so the G1 and G3 scripts find it from
# their own folders too.
case "$GODOT" in
/*) ;;
*) GODOT="$(cd "$(dirname "$GODOT")" && pwd)/$(basename "$GODOT")" ;;
esac

say "godot-g7: start, about 10 minutes, no keys needed"
say "godot-g7: template $GODOT"
say "godot-g7: folders in $(cd "$HERE/.." && pwd): $(ls "$HERE/.." | tr '\n' ' ')"
say "godot-g7: version $("$GODOT" --headless --version 2>&1 | tail -1)"
for script in g1/run-g1.sh g3/run-g3.sh g5/g5_bench.gd; do
	[ -f "$HERE/../$script" ] || say "godot-g7: missing $HERE/../$script"
done
gpu_icd=yes
cpu_icd=yes
if [ ! -f "$ICD/radeon_icd.json" ]; then
	say "godot-g7: gpu FAIL: $ICD/radeon_icd.json is missing, so Vulkan has no RADV; the GPU runs are skipped"
	gpu_icd=no
	fail
fi
if [ ! -f "$ICD/lvp_icd.json" ]; then
	say "godot-g7: cpu FAIL: $ICD/lvp_icd.json is missing, so Vulkan has no Lavapipe; the CPU runs are skipped"
	cpu_icd=no
	fail
fi

# 1. G1 on the GPU. run-g1.sh prints its own godot-g1 lines; a FAIL among
# them is counted here, and so is a run on the wrong renderer or adapter
# (Godot can fall back from Vulkan to OpenGL, and Mesa to llvmpipe).
if [ "$gpu_icd" = yes ]; then
	for renderer in vulkan opengl3; do
		txt="$OUT/g1-$renderer.txt"
		if [ "$renderer" = vulkan ]; then
			args=""
			want="godot-g1: 3d method forward_plus driver vulkan adapter .*RADV"
		else
			args="$GL"
			want="godot-g1: 3d method gl_compatibility driver opengl3 adapter .*zink.*RADV"
		fi
		limited "$LIMIT_G1" env GODOT="$GODOT" OUT="$OUT/g1-$renderer" GODOT_ARGS="$args" \
			/bin/sh "$HERE/../g1/run-g1.sh" >"$txt" 2>&1
		# Its exit code is that of its last line (a say), so only logged.
		g1_code=$?
		why=""
		[ "$timeout" = 1 ] && why="$why, run-g1.sh stopped after $LIMIT_G1 s"
		bad=$(grep -c "FAIL" "$txt")
		[ "$bad" != 0 ] && why="$why, $bad FAIL lines"
		grep -q "godot-g1: check 3d done ok" "$txt" || why="$why, no 3d pixel check ok"
		grep -q -E "$want" "$txt" || why="$why, not on the wanted renderer and adapter"
		grep -q "godot-g1: window api done ok" "$txt" || why="$why, window api not ok"
		grep -q "godot-g1: window exit 0" "$txt" || why="$why, window exit not 0"
		if [ -z "$why" ]; then
			say "godot-g7: g1 $renderer ok"
		else
			say "godot-g7: g1 $renderer FAIL (${why#, }; see g1-$renderer.txt)"
			# The end of run-g1.sh's output, so the syslog shows why.
			say "godot-g7: g1 $renderer run-g1.sh exit $g1_code, its last lines:"
			tail_log "$txt"
			fail
		fi
		grep -h "godot-g1: [23]d method" "$txt" | while IFS= read -r line; do
			say "godot-g7: g1 $renderer ${line#godot-g1: }"
		done
		for kind in 2d 3d; do
			frame="$(ls "$OUT/g1-$renderer"/g1_"$kind"[0-9]*.png 2>/dev/null | tail -1)"
			[ -n "$frame" ] && cp "$frame" "$OUT/g7-$renderer-$kind.png"
		done
	done
fi

# 2. Frame times. One bench run:
#   bench <where> <method> <driver> <size> <engine args> [user args...]
# The CPU runs measure for at most 15 seconds after 10 warm-up frames, so
# Lavapipe at 1920x1080 stays within a few minutes.
bench() {
	where=$1 method=$2 driver=$3 size=$4 engine=$5
	shift 5
	log="$OUT/bench-$where-$method-$size$(echo "$*" | tr ' ' '_').log"
	label="$where $method $size${*:+ $*}"
	if [ "$where" = cpu ]; then
		# shellcheck disable=SC2086
		limited "$LIMIT_CPU" env VK_ICD_FILENAMES="$ICD/lvp_icd.json" \
			VK_DRIVER_FILES="$ICD/lvp_icd.json" LIBGL_ALWAYS_SOFTWARE=1 \
			"$GODOT" --path "$G5" --rendering-method "$method" --rendering-driver "$driver" \
			--resolution "$size" $engine --script res://g5_bench.gd \
			-- --warmup 10 --seconds 15 "$@" >"$log" 2>&1
	else
		# shellcheck disable=SC2086
		limited "$LIMIT_GPU" "$GODOT" --path "$G5" --rendering-method "$method" \
			--rendering-driver "$driver" --resolution "$size" $engine \
			--script res://g5_bench.gd -- "$@" >"$log" 2>&1
	fi
	code=$?
	if [ "$timeout" = 1 ]; then
		say "godot-g7: bench $label FAIL timeout, stopped after $([ "$where" = cpu ] && echo "$LIMIT_CPU" || echo "$LIMIT_GPU") s"
		tail_log "$log"
		fail
		return
	fi
	line="$(grep -h "godot-g5: bench $method $driver " "$log" | tail -1)"
	if [ -z "$line" ]; then
		say "godot-g7: bench $label FAIL exit $code"
		tail_log "$log"
		fail
		return
	fi
	say "godot-g7: $where ${line#godot-g5: }"
	# #5548: the distribution of the frame times, and the first frames
	frames="$(grep -h "godot-g5: frames $method $driver " "$log" | tail -1)"
	[ -n "$frames" ] && say "godot-g7: $where ${frames#godot-g5: }"
	times="$(grep -h "godot-g5: frame-times $method $driver " "$log" | tail -1)"
	[ -n "$times" ] && say "godot-g7: $where ${times#godot-g5: }"
	adapter="${line##* adapter }"
	case "$where:$driver:$adapter" in
	gpu:vulkan:*RADV*|gpu:opengl3:*zink*RADV*|cpu:*:*llvmpipe*) ;;
	*)
		say "godot-g7: bench $label FAIL adapter '$adapter'"
		fail
		;;
	esac
	echo "$where $line" >>"$OUT/bench.txt"
}
for where in gpu cpu; do
	[ "$where" = gpu ] && [ "$gpu_icd" = no ] && continue
	[ "$where" = cpu ] && [ "$cpu_icd" = no ] && continue
	for size in 640x360 1280x720 1920x1080; do
		for renderer in "forward_plus vulkan" "mobile vulkan" "gl_compatibility opengl3"; do
			# shellcheck disable=SC2086
			set -- $renderer
			bench "$where" "$1" "$2" "$size" --disable-vsync
		done
	done
done

# 3. Present modes on the GPU, Forward+ at 1280x720. FIFO must keep to the
# refresh rate: not above it (no tearing past v-sync) and not far below
# it (this scene is light for the GPU). G5's bench prints the mode the
# swapchain got, read after the frames are drawn: Godot writes a fallback
# to FIFO back into the window's mode when it makes the swapchain.
if [ "$gpu_icd" = yes ]; then
	bench gpu forward_plus vulkan 1280x720 "" --vsync-mode fifo
	bench gpu forward_plus vulkan 1280x720 "" --vsync-mode mailbox
	fifo="$(grep -h "^gpu .* forward_plus vulkan 1280x720 vsync on .* present fifo " "$OUT/bench.txt" | tail -1)"
	mailbox="$(grep -h "^gpu .* forward_plus vulkan 1280x720 vsync on .* present mailbox " "$OUT/bench.txt" | tail -1)"
	verdict="$(echo "$fifo" | awk '{
		for (i = 1; i < NF; i++) { if ($i == "fps") fps = $(i + 1); if ($i == "refresh") hz = $(i + 1) }
		if (fps == "" || hz == "") print "FAIL no numbers"
		else if (fps + 0 > hz * 1.05) print "FAIL " fps " fps at " hz " Hz, above the refresh rate"
		else if (fps + 0 < hz * 0.9) print "FAIL " fps " fps at " hz " Hz, below 90% of the refresh rate"
		else print "ok " fps " fps at " hz " Hz"
	}')"
	say "godot-g7: present fifo $verdict"
	case "$verdict" in FAIL*) fail ;; esac
	if [ -n "$mailbox" ]; then
		say "godot-g7: present mailbox ok $(echo "$mailbox" | awk '{for (i = 1; i < NF; i++) if ($i == "fps") print $(i + 1) " fps"}')"
	else
		say "godot-g7: present mailbox FAIL (not offered, or the run failed)"
		fail
	fi
fi

# 5. Sound, by ear: G3 plays a tone of a few seconds through the speakers,
# then records from the microphone. It runs before the search for a lost
# device, so its log is searched too.
say "godot-g7: sound: listen now, a tone plays"
limited "$LIMIT_G3" env GODOT="$GODOT" OUT="$OUT/g3" /bin/sh "$HERE/../g3/run-g3.sh" >"$OUT/g3.txt" 2>&1
g3_code=$?
grep "godot-g3:" "$OUT/g3.txt" | while IFS= read -r line; do
	say "godot-g7: $line"
done
if ! grep -q "godot-g3: exit" "$OUT/g3.txt"; then
	# run-g3.sh did not get to its end: show why.
	say "godot-g7: sound run-g3.sh exit $g3_code without its end line"
	tail_log "$OUT/g3.txt"
fi
# Whether a microphone works depends on the machine's sound driver, and the
# tone is judged by ear, so only a hang counts.
if [ "$timeout" = 1 ] || grep -q "godot-g3: timeout" "$OUT/g3.txt"; then
	say "godot-g7: sound FAIL timeout"
	fail
else
	say "godot-g7: sound $(grep -h "godot-g3: done" "$OUT/g3.txt" | tail -1) (not counted; did you hear the tone?)"
fi

# 4. Device lost, in every log of this run, in every folder (G1's and G3's
# too), except this script's own log.
lost="$(grep -r -l -i -E "device lost|device_lost" --include='*.log' --include='*.txt' \
	--exclude=g7.log "$OUT" 2>/dev/null | tr '\n' ' ')"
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
	grep " vsync off " "$OUT/bench.txt" 2>/dev/null | awk '{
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

if [ "$failures" = 0 ]; then
	say "godot-g7: done ok"
else
	say "godot-g7: done FAIL $failures"
fi
