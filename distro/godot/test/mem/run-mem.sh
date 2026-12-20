#!/bin/bash
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
#
# Issue #5534 in the guest: where the Godot editor's memory goes. Copy
# scripts/build-godot.sh's out folder into the home, then run this script
# from a Terminal on the desktop:
#   run-mem.sh [variant ...]
# Each variant opens the editor on a fresh copy of mem/project; the plug-in
# in addons/mem prints Godot's own counters at four moments (ready, idle,
# redraw, scene) and this script logs the editor's areas (listarea) at the
# same moments: the total, and the areas grouped by name, biggest first.
# Every "godot-mem:" line also goes to /dev/dprintf (the serial log).
# Variants (default: all but tracking, in this order):
#   vulkan    Forward+ on Vulkan (Lavapipe), as the editor starts by default
#   tracking  (not in the default list) vulkan with --extra-gpu-memory-tracking: the driver's host
#             memory by Vulkan object type (pipelines, shaders, ...)
#   headless  no window and no renderer: the editor's own data
#   threads1  vulkan with one Lavapipe thread (LP_NUM_THREADS=1)
#   nocache   vulkan without Mesa's shader cache and Godot's pipeline cache
#   mobile    the Mobile renderer on Vulkan
#   opengl    the Compatibility renderer on OpenGL (llvmpipe)
#   firstuse  (not in the default list) vulkan, timing the first frames that
#             need new pipelines: the 3D editor, fog, SSR, particles (#5545)
#   EDITOR    the editor (default: godot.r5.editor.x86_64 next to this folder)
HERE="$(cd "$(dirname "$0")" && pwd)"
EDITOR="${EDITOR:-$HERE/../godot.r5.editor.x86_64}"
say() { echo "$1"; echo "$1" > /dev/dprintf; }
failed=0
fail() { say "godot-mem: FAIL $1"; failed=1; }
chmod +x "$EDITOR" 2>/dev/null || true
OUT="${TMPDIR:-/tmp}/godot-mem"
rm -rf "$OUT"
mkdir -p "$OUT"

# The areas of a team (listarea), in MiB: the total, then the areas grouped
# by name (digits dropped, every thread stack in one group), biggest first:
# size, in RAM, how many. listarea's last seven columns are size, alloc.,
# #-cow, #-in, #-out, lock, prot (hex for the first two); the name, which
# may have spaces, comes before the address. The four biggest areas follow
# one by one.
memory_report() { # <variant> <moment> <team>
	local who="$1 $2"
	listarea "$3" 2>/dev/null | awk -v who="$who" '
		function hex(s,   i, v) {
			v = 0; s = tolower(s); sub(/^0x/, "", s)
			for (i = 1; i <= length(s); i++)
				v = v * 16 + index("0123456789abcdef", substr(s, i, 1)) - 1
			return v
		}
		NF >= 10 && $1 ~ /^[0-9]+$/ {
			size = hex($(NF - 6)); ram = hex($(NF - 5))
			name = $2
			for (i = 3; i <= NF - 8; i++) name = name " " $i
			total += size; in_ram += ram; n++
			group = name
			if (group ~ /_stack$/) group = "(thread stacks)"
			gsub(/[0-9]+/, "#", group)
			gsize[group] += size; gram[group] += ram; gn[group]++
			if (size >= 16 * 1048576)
				printf "%d godot-mem: memory %s big %d MiB (%d MiB in RAM) %s\n", size, who, size / 1048576, ram / 1048576, name
		}
		END {
			printf "999999999999999 godot-mem: memory %s total %d MiB in %d areas, %d MiB in RAM\n", who, total / 1048576, n, in_ram / 1048576
			for (g in gsize)
				if (gsize[g] >= 1048576)
					printf "%d godot-mem: memory %s group %d MiB (%d MiB in RAM) x%d %s\n", gsize[g] + 1, who, gsize[g] / 1048576, gram[g] / 1048576, gn[g], g
		}' | sort -rn | cut -d' ' -f2- | head -40
	listarea 2>/dev/null | head -1 | sed "s/^/godot-mem: memory $who system /"
}

run_variant() { # <variant>
	local variant="$1" work="$OUT/$1" log="$OUT/$1.log" team start args=() envs=()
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
	team=$!
	start=$(date +%s)
	local seen=0 finished=0 total line
	while kill -0 "$team" 2>/dev/null; do
		if [ $(($(date +%s) - start)) -gt 600 ]; then
			fail "$variant timeout"
			kill "$team" 2>/dev/null
			break
		fi
		total=$(wc -l <"$log")
		if [ "$total" -gt "$seen" ]; then
			while IFS= read -r line; do
				case "$line" in
				*"godot-mem: ask memory "*)
					set -- ${line#*ask memory }
					memory_report "$variant" "$1" "$2" | while IFS= read -r m; do say "$m"; done
					;;
				*"godot-mem: finished"*) finished=1; say "$line" ;;
				*"godot-mem"*|*"SCRIPT ERROR"*|*"Parse Error"*|*"ERROR:"*) say "$line" ;;
				esac
			done < <(sed -n "$((seen + 1)),${total}p" "$log")
			seen=$total
		fi
		sleep 1
	done
	wait "$team" 2>/dev/null
	if [ "$finished" = 1 ]; then
		say "godot-mem: ok $variant ran to the end in $(($(date +%s) - start)) s"
	else
		fail "$variant ended early; last lines:"
		tail -20 "$log" | while IFS= read -r line; do say "godot-mem: log $variant: $line"; done
	fi
	rm -rf "$work"
}

say "godot-mem: editor $(ls -l "$EDITOR" 2>&1)"
say "godot-mem: system $(uname -a)"
variants=("$@")
[ ${#variants[@]} = 0 ] && variants=(vulkan headless threads1 nocache mobile opengl)
for v in "${variants[@]}"; do
	run_variant "$v"
done
[ "$failed" = 0 ] && say "godot-mem: done ok" || say "godot-mem: done failed"
exit "$failed"
