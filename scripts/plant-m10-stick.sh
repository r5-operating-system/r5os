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
# "plant-m10-stick.sh p7" plants the #5567 P6 stick: the HP's p7h,
# one start with every P6 switch on (boot-next, "HP p7h"; P6 on Intel is
# off, #5649).
# "plant-m10-stick.sh i8" plants the I8 stick (boot-next, "The I8 stick").
# "plant-m10-stick.sh intel" plants a stick to use, not to measure: the
# Intel GPU switches on by name, without a self-test or a boot-next
# marker; the AMD laptop keeps every switch at its default.
# "INTEL_GPU=FILE plant-m10-stick.sh maker" plants the first start of the GPU
# Driver Kit: Intel's own core draws, on the Intel laptop only. "video" does the
# same with the engine for video on (step V1 of docs/design/VIDEO-DECODE.md).
# With FILMS=FOLDER it also puts the .mp4 and .webm films of that folder on the
# stick, and the command film-test, which compares them. With PLAY=FOLDER it puts
# the two films of make-play-films.sh there, and the command play-test, which
# plays them in MediaPlayer. PLAY works with "hang" too, when that has video on.
# "INTEL_GPU=FILE GPU_HANG=FILE plant-m10-stick.sh hang" is "maker" with the command
# gpu-check, which hangs the card and looks at restart and power off. Both files
# come from check-linux-layer-haiku.sh -d. HANG_VIDEO=1 turns on video as well.
# INTEL_GPU_SCREEN=FILE adds intel_gpu_screen, which has Intel's own screen code too
# (step L4b), and the command intel-next that turns it on for the next start.
# "AMD_GPU=FILE plant-m10-stick.sh amd" plants the first picture of AMD's own
# driver (step L5 of docs/design/GPU-LINUX-CORE.md): radeon_hd is blocked, as
# "Turn off driver" in Device Manager does it, and app_server draws in software.
# "AMD_GPU=FILE plant-m10-stick.sh amd-flips" is the same with the card drawing
# the desktop, and every new picture shown with a flip.
# FILMS and PLAY work here too; "amd-next video" turns the engine for video on.
set -eu
HAIKU=/home/nickr/r5os/haiku
IMG="${IMG:-$HAIKU/generated.x86_64/r5-os-anyboot.iso}"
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
	# #5567 P6 stick: HP-only (P6 on Intel is off, #5649). The HP's p7h is
	# h1 with every P6 switch on and gpu_debug.
	printf '%s\n' gpu_debug\ true gpu_compositor_scanout\ true \
		gpu_rect_compose\ true gpu_draw_two_runs\ true \
		gpu_lean_barriers\ true gpu_share_wait_us\ 1000 \
		gpu_p6_boot\ p7h > "$STAGE/radeon_hd"
	;;
i8)
	# The I8 stick (boot-next, "The I8 stick"): the AMD laptop's draw
	# compare on RADV and the Intel laptop's start 1
	printf 'gpu_debug true\ngpu_i8_boot r\n' > "$STAGE/radeon_hd"
	printf '%s\n' intel_ring\ true intel_fence\ true intel_kernel\ true \
		gpu_render\ true gpu_selftest\ true gpu_present\ true gpu_opengl\ true \
		intel_power\ true \
		gpu_compositor\ true gpu_i8_boot\ 1 > "$STAGE/intel_extreme"
	;;
intel)
	"$GIT" -C "$WINROOT" show "HEAD:distro/graphics/boot/radeon_hd" > "$STAGE/radeon_hd"
	printf '%s\n' intel_ring\ true intel_fence\ true intel_kernel\ true \
		gpu_render\ true gpu_present\ true gpu_opengl\ true \
		intel_power\ true gpu_compositor\ true > "$STAGE/intel_extreme"
	;;
maker|video|hang)
	# The first start of the GPU Driver Kit on the Intel laptop (step L4 of
	# docs/design/GPU-LINUX-CORE.md): Intel's own core draws, so R5's own
	# drawing side is off. INTEL_GPU is the add-on that
	# check-linux-layer-haiku.sh -d builds from this tree. It goes in
	# non-packaged: the boot menu's "Disable user add-ons" leaves it out.
	[ -f "${INTEL_GPU:-}" ] || { echo "plant FAIL: INTEL_GPU is no file" >&2; exit 1; }
	"$GIT" -C "$WINROOT" show "HEAD:distro/graphics/boot/radeon_hd" > "$STAGE/radeon_hd"
	printf '%s\n' gpu_maker_core\ true gpu_debug\ true intel_ring\ false \
		intel_fence\ false intel_kernel\ false gpu_present\ true \
		gpu_opengl\ true gpu_compositor\ true > "$STAGE/intel_extreme"
	if [ "$1" = hang ]; then
		[ -f "${GPU_HANG:-}" ] || { echo "plant FAIL: GPU_HANG is no file" >&2; exit 1; }
		cp "$GPU_HANG" "$STAGE/r5-gpu-hang"
		tr -d '\r' < "$ROOT/distro/graphics/boot/gpu-check" > "$STAGE/gpu-check"
		chmod 755 "$STAGE/r5-gpu-hang" "$STAGE/gpu-check"
		if [ -n "${INTEL_GPU_SCREEN:-}" ]; then
			# off until "intel-next screen", after the last start of gpu-check
			echo 'gpu_maker_screen false' >> "$STAGE/intel_extreme"
			cp "$INTEL_GPU_SCREEN" "$STAGE/intel_gpu_screen"
			tr -d '\r' < "$ROOT/distro/graphics/boot/intel-next" > "$STAGE/intel-next"
			chmod 755 "$STAGE/intel-next"
		fi
	fi
	if [ "$1" = video ] || [ -n "${HANG_VIDEO:-}" ]; then
		echo 'gpu_maker_video true' >> "$STAGE/intel_extreme"
	fi
	cp "$INTEL_GPU" "$STAGE/intel_gpu"
	;;
amd | amd-flips)
	# With "amd" only the screen is new, so the card does not draw the desktop.
	# AMD_GPU is the add-on that check-linux-layer-haiku.sh -d builds from this
	# tree, and goes where intel_gpu goes. The image must be from this tree too:
	# app_server needs its r5_screen.accelerant.
	[ -f "${AMD_GPU:-}" ] || { echo "plant FAIL: AMD_GPU is no file" >&2; exit 1; }
	draws=false
	[ "$1" = amd ] || draws=true
	printf '%s\n' gpu_maker_core\ true gpu_debug\ true gpu_present\ $draws \
		gpu_opengl\ $draws gpu_compositor\ $draws gpu_page_flip\ $draws \
		> "$STAGE/radeon_hd"
	tr -d '\r' < "$ROOT/distro/graphics/boot/amd-next" > "$STAGE/amd-next"
	chmod 755 "$STAGE/amd-next"
	# The file of the start's steps (StartTrail.cpp), at its full length already: a
	# file that a start makes can be gone when the power is cut.
	head -c 262144 /dev/zero | tr '\0' '\n' > "$STAGE/start.txt"
	printf 'Package haiku {\n\tBlockedEntries {\n\t\t%s\n\t}\n}\n' \
		add-ons/kernel/drivers/bin/radeon_hd > "$STAGE/packages"
	cp "$AMD_GPU" "$STAGE/amd_gpu"
	;;
'') "$GIT" -C "$WINROOT" show "HEAD:distro/graphics/boot/radeon_hd" > "$STAGE/radeon_hd" ;;
*)
	echo "plant-m10-stick: unknown stick '$1' (none, perf1, p6, p6x1d, p6x1e, p6x1f, p6x1g, p6x1h, p7, i8, intel, maker, video, hang, amd or amd-flips)" >&2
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
for gpu in intel_gpu intel_gpu_screen amd_gpu; do
	[ -f "$STAGE/$gpu" ] || continue
	D=myfs/system/non-packaged/add-ons/kernel/drivers
	"$BFS" --start-offset 6291456 "$IMG" <<EOT
mkdir myfs/system/non-packaged
mkdir myfs/system/non-packaged/add-ons
mkdir myfs/system/non-packaged/add-ons/kernel
mkdir $D
mkdir $D/bin
mkdir $D/dev
mkdir $D/dev/graphics
rm $D/bin/$gpu
rm $D/dev/graphics/$gpu
cp :$STAGE/$gpu $D/bin/$gpu
ln -s ../../bin/$gpu $D/dev/graphics/$gpu
cp $D/bin/$gpu :$STAGE/$gpu.back
ls $D/dev/graphics
quit
EOT
	cmp "$STAGE/$gpu" "$STAGE/$gpu.back" || { echo "plant FAIL: $gpu differs" >&2; exit 1; }
done
if [ -f "$STAGE/packages" ]; then
	"$BFS" --start-offset 6291456 "$IMG" <<EOT
rm myfs/system/settings/packages
cp :$STAGE/packages myfs/system/settings/packages
cp myfs/system/settings/packages :$STAGE/packages.back
mkdir myfs/system/non-packaged/bin
rm myfs/system/non-packaged/bin/amd-next
cp :$STAGE/amd-next myfs/system/non-packaged/bin/amd-next
cp myfs/system/non-packaged/bin/amd-next :$STAGE/amd-next.back
mkdir myfs/system/var
mkdir myfs/system/var/log
mkdir myfs/system/var/log/r5-gpu
rm myfs/system/var/log/r5-gpu/start.txt
cp :$STAGE/start.txt myfs/system/var/log/r5-gpu/start.txt
cp myfs/system/var/log/r5-gpu/start.txt :$STAGE/start.txt.back
quit
EOT
	for name in packages amd-next start.txt; do
		cmp "$STAGE/$name" "$STAGE/$name.back" \
			|| { echo "plant FAIL: $name differs" >&2; exit 1; }
	done
fi
if [ -f "$STAGE/gpu-check" ]; then
	N=myfs/system/non-packaged/bin
	"$BFS" --start-offset 6291456 "$IMG" <<EOT
mkdir $N
rm $N/gpu-check
rm $N/r5-gpu-hang
cp :$STAGE/gpu-check $N/gpu-check
cp :$STAGE/r5-gpu-hang $N/r5-gpu-hang
cp $N/gpu-check :$STAGE/gpu-check.back
cp $N/r5-gpu-hang :$STAGE/r5-gpu-hang.back
quit
EOT
	for name in gpu-check r5-gpu-hang; do
		cmp "$STAGE/$name" "$STAGE/$name.back" \
			|| { echo "plant FAIL: $name differs" >&2; exit 1; }
	done
fi
if [ -f "$STAGE/intel-next" ]; then
	N=myfs/system/non-packaged/bin
	"$BFS" --start-offset 6291456 "$IMG" <<EOT
rm $N/intel-next
cp :$STAGE/intel-next $N/intel-next
cp $N/intel-next :$STAGE/intel-next.back
quit
EOT
	cmp "$STAGE/intel-next" "$STAGE/intel-next.back" \
		|| { echo "plant FAIL: intel-next differs" >&2; exit 1; }
fi
if [ -n "${FILMS:-}" ] && { [ "${1:-}" = video ] || [ "${1:-}" = amd ] \
		|| [ "${1:-}" = amd-flips ]; }; then
	N=myfs/system/non-packaged
	cp "$ROOT/distro/graphics/boot/film-test" "$STAGE/film-test"
	chmod 755 "$STAGE/film-test"
	{
		printf '%s\n' "mkdir $N/bin" "mkdir $N/data" "mkdir $N/data/r5-films" \
			"rm $N/bin/film-test" "cp :$STAGE/film-test $N/bin/film-test"
		for film in "$FILMS"/*.mp4 "$FILMS"/*.mp4.framemd5 \
			"$FILMS"/*.webm "$FILMS"/*.webm.framemd5; do
			[ -f "$film" ] || continue
			name=$(basename "$film")
			echo "rm $N/data/r5-films/$name"
			echo "cp :$film $N/data/r5-films/$name"
			echo "cp $N/data/r5-films/$name :$STAGE/$name"
		done
		echo "ls $N/bin"
		echo "ls $N/data/r5-films"
		echo quit
	} | "$BFS" --start-offset 6291456 "$IMG"
	for film in "$FILMS"/*.mp4 "$FILMS"/*.mp4.framemd5 \
		"$FILMS"/*.webm "$FILMS"/*.webm.framemd5; do
		[ -f "$film" ] || continue
		cmp "$film" "$STAGE/$(basename "$film")" \
			|| { echo "plant FAIL: $film differs" >&2; exit 1; }
	done
fi
if [ -n "${PLAY:-}" ]; then
	N=myfs/system/non-packaged
	tr -d '\r' < "$ROOT/distro/graphics/boot/play-test" > "$STAGE/play-test"
	chmod 755 "$STAGE/play-test"
	for film in play-h264-1080p.mp4 play-h265-10bit-1080p.mp4; do
		[ -f "$PLAY/$film" ] || { echo "plant FAIL: no $PLAY/$film" >&2; exit 1; }
	done
	{
		printf '%s\n' "mkdir $N/bin" "mkdir $N/data" "mkdir $N/data/r5-play" \
			"rm $N/bin/play-test" "cp :$STAGE/play-test $N/bin/play-test" \
			"cp $N/bin/play-test :$STAGE/play-test.back"
		for film in play-h264-1080p.mp4 play-h265-10bit-1080p.mp4; do
			echo "rm $N/data/r5-play/$film"
			echo "cp :$PLAY/$film $N/data/r5-play/$film"
			echo "cp $N/data/r5-play/$film :$STAGE/$film"
		done
		echo quit
	} | "$BFS" --start-offset 6291456 "$IMG"
	cmp "$STAGE/play-test" "$STAGE/play-test.back" \
		|| { echo "plant FAIL: play-test differs" >&2; exit 1; }
	for film in play-h264-1080p.mp4 play-h265-10bit-1080p.mp4; do
		cmp "$PLAY/$film" "$STAGE/$film" \
			|| { echo "plant FAIL: $film differs" >&2; exit 1; }
	done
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
