#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 R5OS Contributors
# SPDX-License-Identifier: MIT
#
# Stick: plant the boot 1 settings (distro/graphics/boot/radeon_hd; for M11
# gpu_compositor true, gpu_debug true, gpu_selftest true) into r5-os-anyboot.iso, so the
# first boot runs the self-test with every GPU switch at its default.
# check, boot-next and check-user are in the image, from distro/graphics/boot
# (docs/STICK-BOOT-TOOLS.md).
# No periodic sync: rounds 3-5 synced to the stick every 2-30 s and every
# program stalled 10-25 s while it ran. check and check-user sync once at
# the end instead.
# Run in WSL after the anyboot jam, before write-stick.py.
# "plant-m10-stick.sh perf1" plants boot A of the GPU performance round 1
# stick instead (docs/design/GPU-ROUND1-STICK1.md): gpu_debug true and the
# marker r5_perf1_boot A, so a plain boot-next goes on with boot B.
# "plant-m10-stick.sh p6" plants sticks 2 and 3 of that round (boot-next,
# "GPU performance round 1, stick 3"; the same first starts): the HP's
# start 1 in radeon_hd (only the
# marker, every switch at its default) and the X1's start x1a in
# intel_extreme; each machine reads only its own driver's file.
# "plant-m10-stick.sh p7" plants the #5567 P6 stick: the HP's p7h and the
# X1's p7x, one start each with every P6 switch on (boot-next, "HP p7h").
set -eu
HAIKU=/home/nickr/r5os/haiku
IMG="$HAIKU/generated.x86_64/r5-os-anyboot.iso"
BFS="$HAIKU/generated.x86_64/objects/linux/x86_64/release/tools/bfs_shell/bfs_shell"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
STAGE=/tmp/m10-plant
rm -rf "$STAGE"
mkdir -p "$STAGE"
GIT="/mnt/c/Program Files/Git/bin/git.exe"
WINROOT=$(wslpath -w "$ROOT")
case ${1:-} in
perf1) printf 'gpu_debug true\nr5_perf1_boot A\n' > "$STAGE/radeon_hd" ;;
p6)
	printf 'gpu_debug true\ngpu_p6_boot 1\n' > "$STAGE/radeon_hd"
	printf '%s\n' intel_ring\ true intel_fence\ true intel_kernel\ true \
		gpu_render\ true gpu_selftest\ true gpu_present\ true gpu_opengl\ true \
		intel_power\ true \
		gpu_compositor\ true gpu_debug\ true gpu_lock_split\ false \
		gpu_sync_wake_exact\ false gpu_p6_boot\ x1a > "$STAGE/intel_extreme"
	;;
p6x1d)
	# #5614 round 4: an X1-only stick that starts at x1d (every Intel GPU
	# switch off, the same load as x1c); the HP file stays as for p6
	printf 'gpu_debug true\ngpu_p6_boot 1\n' > "$STAGE/radeon_hd"
	printf '%s\n' intel_ring\ false intel_fence\ false intel_kernel\ false \
		gpu_render\ false gpu_selftest\ false gpu_present\ false \
		gpu_opengl\ false intel_power\ false gpu_compositor\ false \
		gpu_debug\ true gpu_p6_boot\ x1d > "$STAGE/intel_extreme"
	;;
p6x1e)
	# #5614 round 5: an X1-only stick that starts at x1e1 (every Intel GPU
	# switch on, as x1a, the C-states as they are); boot-next writes the
	# C-state switches of x1e2 and x1e3 into the kernel settings
	printf 'gpu_debug true\ngpu_p6_boot 1\n' > "$STAGE/radeon_hd"
	printf '%s\n' intel_ring\ true intel_fence\ true intel_kernel\ true \
		gpu_render\ true gpu_selftest\ true gpu_present\ true gpu_opengl\ true \
		intel_power\ true \
		gpu_compositor\ true gpu_debug\ true gpu_lock_split\ false \
		gpu_sync_wake_exact\ false gpu_p6_boot\ x1e1 > "$STAGE/intel_extreme"
	;;
p6x1f)
	# #5614 round 6: an X1-only stick that starts at x1f1 (every Intel GPU
	# switch on, as x1e1, on one processor core: disable_smp below);
	# boot-next blocks the drivers of x1f2 and x1f3
	printf 'gpu_debug true\ngpu_p6_boot 1\n' > "$STAGE/radeon_hd"
	printf '%s\n' intel_ring\ true intel_fence\ true intel_kernel\ true \
		gpu_render\ true gpu_selftest\ true gpu_present\ true gpu_opengl\ true \
		intel_power\ true \
		gpu_compositor\ true gpu_debug\ true gpu_lock_split\ false \
		gpu_sync_wake_exact\ false gpu_p6_boot\ x1f1 > "$STAGE/intel_extreme"
	;;
p6x1g)
	# #5614 round 6 with the debug kernel: an X1-only stick that starts at
	# x1g1 (every Intel GPU switch on, everything on); boot-next turns off
	# everything only the X1 has for x1g2
	printf 'gpu_debug true\ngpu_p6_boot 1\n' > "$STAGE/radeon_hd"
	printf '%s\n' intel_ring\ true intel_fence\ true intel_kernel\ true \
		gpu_render\ true gpu_selftest\ true gpu_present\ true gpu_opengl\ true \
		intel_power\ true \
		gpu_compositor\ true gpu_debug\ true gpu_lock_split\ false \
		gpu_sync_wake_exact\ false gpu_p6_boot\ x1g1 > "$STAGE/intel_extreme"
	;;
p6x1h)
	# #5614 stick 10 (#5626 with #5625, release kernel): one start per
	# machine with everything on. The HP's h1: every switch at its default
	# with gpu_debug; the X1's x1h: every Intel GPU switch on, as x1g1,
	# with the thermal and HWP line every 10 s (r5_thermal_stats below)
	printf 'gpu_debug true\ngpu_p6_boot h1\n' > "$STAGE/radeon_hd"
	printf '%s\n' intel_ring\ true intel_fence\ true intel_kernel\ true \
		gpu_render\ true gpu_selftest\ true gpu_present\ true gpu_opengl\ true \
		intel_power\ true \
		gpu_compositor\ true gpu_debug\ true gpu_lock_split\ false \
		gpu_sync_wake_exact\ false gpu_p6_boot\ x1h > "$STAGE/intel_extreme"
	;;
p7)
	# #5567 P6 stick: one start per machine with every P6 switch on and
	# gpu_debug. The HP's p7h is h1 with the switches; the X1's p7x is x1h
	# with the switches and gpu_app_server (A1's scanout on Intel needs it,
	# #5584), with the thermal and HWP line every 10 s (below)
	printf '%s\n' gpu_debug\ true gpu_compositor_scanout\ true \
		gpu_rect_compose\ true gpu_draw_two_runs\ true \
		gpu_lean_barriers\ true gpu_share_wait_us\ 1000 \
		gpu_p6_boot\ p7h > "$STAGE/radeon_hd"
	printf '%s\n' intel_ring\ true intel_fence\ true intel_kernel\ true \
		gpu_render\ true gpu_selftest\ true gpu_present\ true gpu_opengl\ true \
		intel_power\ true \
		gpu_compositor\ true gpu_debug\ true gpu_lock_split\ false \
		gpu_sync_wake_exact\ false gpu_compositor_scanout\ true \
		gpu_rect_compose\ true gpu_draw_two_runs\ true \
		gpu_lean_barriers\ true gpu_share_wait_us\ 1000 \
		gpu_app_server\ true gpu_p6_boot\ p7x > "$STAGE/intel_extreme"
	;;
'') "$GIT" -C "$WINROOT" show "HEAD:distro/graphics/boot/radeon_hd" > "$STAGE/radeon_hd" ;;
*)
	echo "plant-m10-stick: unknown stick '$1' (none, perf1, p6, p6x1d, p6x1e, p6x1f, p6x1g, p6x1h or p7)" >&2
	exit 1
	;;
esac
# Haiku's own switches (kernel debug.cpp, syslog_daemon syslog_output.cpp):
# a time on every syslog line, and room for a whole stick run (round 5 lost
# boot 1 when the 512 KiB log rotated). "true" must be written out.
# The kernel's own buffer (debug.cpp, at most 256 KiB, default 64 KiB):
# stick 74 lost every line before 0.35 s, the microcode lines with them.
printf 'syslog_time_stamps true
syslog_max_size 4M
syslog_buffer_size 262144
' > "$STAGE/kernel"
# x1f1 starts on one core (Haiku's safe mode switch, read by the boot
# loader from this file); boot-next takes it out for x1f2
if [ "${1:-}" = p6x1f ]; then
	echo 'disable_smp true' >> "$STAGE/kernel"
fi
# x1h: intel_pstates logs THERM_STATUS, PACKAGE_THERM_STATUS, HWP_STATUS
# and the HWP request every 10 s (#5614); boot-next takes it out after x1h
# (p7x as x1h)
if [ "${1:-}" = p6x1h ] || [ "${1:-}" = p7 ]; then
	echo 'r5_thermal_stats true' >> "$STAGE/kernel"
fi
"$BFS" --start-offset 6291456 "$IMG" <<EOT
mkdir myfs/system/settings/kernel
mkdir myfs/system/settings/kernel/drivers
rm myfs/system/settings/kernel/drivers/radeon_hd
rm myfs/system/settings/kernel/drivers/kernel
cp :$STAGE/radeon_hd myfs/system/settings/kernel/drivers/radeon_hd
cp :$STAGE/kernel myfs/system/settings/kernel/drivers/kernel
quit
EOT
names="radeon_hd kernel"
if [ -f "$STAGE/intel_extreme" ]; then
	"$BFS" --start-offset 6291456 "$IMG" <<EOT
rm myfs/system/settings/kernel/drivers/intel_extreme
cp :$STAGE/intel_extreme myfs/system/settings/kernel/drivers/intel_extreme
quit
EOT
	names="$names intel_extreme"
fi
# bfs_shell has no "put" (the old lines failed and still printed planted):
# read both files back and stop when they differ.
for name in $names; do
	got=$("$BFS" --start-offset 6291456 "$IMG" <<EOT 2>/dev/null
cat myfs/system/settings/kernel/drivers/$name
quit
EOT
)
	for line in $(tr ' ' '_' < "$STAGE/$name"); do
		if ! printf '%s\n' "$got" | tr ' ' '_' | grep -q -- "$line"; then
			echo "plant FAIL: $line is not in the image's $name" >&2
			exit 1
		fi
	done
done
echo planted
