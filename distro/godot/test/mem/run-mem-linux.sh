#!/bin/bash
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Issue #5534 on Linux, for comparison with run-mem.sh: the same project and
# moments with Godot's Linux editor (built with X11 and Vulkan) on
# Lavapipe/llvmpipe. Needs a display (WSLg is fine).
#   run-mem-linux.sh <linux-editor> [variant ...]
# Same variants as run-mem.sh. Instead of listarea it reads
# /proc/<pid>/smaps: the total size and resident memory, then the mappings
# grouped by file (anonymous memory and the heap on their own), biggest
# resident first.
EDITOR="$1"
shift
HERE="$(cd "$(dirname "$0")" && pwd)"
say() { echo "$1"; }
failed=0
fail() { say "godot-mem: FAIL $1"; failed=1; }
OUT="$(mktemp -d "${TMPDIR:-/tmp}/godot-mem-XXXXXX")"
export VK_ICD_FILENAMES="${VK_ICD_FILENAMES:-/usr/share/vulkan/icd.d/lvp_icd.json}"
export LIBGL_ALWAYS_SOFTWARE=1 GALLIUM_DRIVER=llvmpipe

memory_report() { # <variant> <moment> <pid>
	local who="$1 $2"
	awk -v who="$who" '
		/^[0-9a-f]+-[0-9a-f]+ / {
			name = (NF >= 6) ? $6 : "[anon]"
			for (i = 7; i <= NF; i++) name = name " " $i
			sub(/.*\//, "", name)
			next
		}
		/^Size:/ { gsize[name] += $2 * 1024; total += $2 * 1024; n++ }
		/^Rss:/ { grss[name] += $2 * 1024; rss += $2 * 1024; gn[name]++ }
		END {
			printf "999999999999999 godot-mem: memory %s total %d MiB in %d mappings, %d MiB resident\n", who, total / 1048576, n, rss / 1048576
			for (g in grss)
				if (grss[g] >= 1048576)
					printf "%d godot-mem: memory %s group %d MiB (%d MiB resident) x%d %s\n", grss[g], who, gsize[g] / 1048576, grss[g] / 1048576, gn[g], g
		}' "/proc/$3/smaps" | sort -rn | cut -d' ' -f2- | head -25
}

run_variant() { # <variant>
	local variant="$1" work="$OUT/$1" log="$OUT/$1.log" pid start args=() envs=()
	cp -r "$HERE/project" "$work"
	case "$variant" in
	vulkan) ;;
	headless) args=(--headless) ;;
	threads1) envs=(LP_NUM_THREADS=1) ;;
	nocache)
		envs=(MESA_SHADER_CACHE_DISABLE=true)
		printf '\n[rendering]\n\nrendering_device/pipeline_cache/enable=false\n' >>"$work/project.godot"
		;;
	mobile) args=(--rendering-method mobile) ;;
	opengl) args=(--rendering-driver opengl3 --rendering-method gl_compatibility) ;;
	tracking) args=(--extra-gpu-memory-tracking) ;;
	firstuse) args=(-- --firstuse) ;;
	*) fail "unknown variant $variant"; return ;;
	esac
	say "godot-mem: variant $variant: ${envs[*]} $EDITOR -e --path $work ${args[*]}"
	env "${envs[@]}" "$EDITOR" -e --path "$work" "${args[@]}" >"$log" 2>&1 &
	pid=$!
	start=$(date +%s)
	local seen=0 finished=0 total line
	while kill -0 "$pid" 2>/dev/null; do
		if [ $(($(date +%s) - start)) -gt 600 ]; then
			fail "$variant timeout"
			kill "$pid" 2>/dev/null
			break
		fi
		total=$(wc -l <"$log")
		if [ "$total" -gt "$seen" ]; then
			while IFS= read -r line; do
				case "$line" in
				*"godot-mem: ask memory "*)
					set -- ${line#*ask memory }
					memory_report "$variant" "$1" "$2"
					;;
				*"godot-mem: finished"*) finished=1; say "$line" ;;
				*"godot-mem"*|*"SCRIPT ERROR"*|*"Parse Error"*) say "$line" ;;
				esac
			done < <(sed -n "$((seen + 1)),${total}p" "$log")
			seen=$total
		fi
		sleep 1
	done
	wait "$pid" 2>/dev/null
	if [ "$finished" = 1 ]; then
		say "godot-mem: ok $variant ran to the end in $(($(date +%s) - start)) s"
	else
		fail "$variant ended early; last lines:"
		tail -20 "$log" | sed "s/^/godot-mem: log $variant: /"
	fi
}

variants=("$@")
[ ${#variants[@]} = 0 ] && variants=(vulkan headless threads1 nocache mobile opengl)
for v in "${variants[@]}"; do
	run_variant "$v"
done
rm -rf "$OUT"
[ "$failed" = 0 ] && say "godot-mem: done ok" || say "godot-mem: done failed"
exit "$failed"
