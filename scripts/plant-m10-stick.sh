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
# stick instead (docs/archive/GPU-ROUND1-STICK1.md): gpu_debug true and the
# marker r5_perf1_boot A, so a plain boot-next goes on with boot B.
# "plant-m10-stick.sh p6" plants sticks 2 and 3 of that round (boot-next,
# "GPU performance round 1, stick 3"; the same first starts): start 1 in
# radeon_hd (only the marker, every switch at its default).
# "plant-m10-stick.sh p7" plants the #5567 P6 stick: the HP's p7h,
# one start with every P6 switch on (boot-next, "HP p7h").
# "plant-m10-stick.sh maker" plants a stick for an Intel card with what every R5 does:
# Intel's own driver has the card, with the screens, by default. "video" does the
# same with the engine for video on (step V1 of docs/design/VIDEO-DECODE.md).
# With FILMS=FOLDER it also puts the .mp4 and .webm films of that folder on the
# stick, and the command film-test, which compares them. With PLAY=FOLDER it puts
# the two films of make-play-films.sh there, and the command play-test, which
# plays them in MediaPlayer. PLAY works with "hang" too, when that has video on.
# "GPU_HANG=FILE plant-m10-stick.sh hang" is "maker" with two commands: gpu-check, which
# hangs the card and looks at restart and power off, and intel-next, which gives one
# start to intel_extreme to compare. FILE comes from check-linux-layer-haiku.sh -d.
# HANG_VIDEO=1 turns on video as well. OWN_COPY=intel_gpu_screen INTEL_GPU_SCREEN=FILE
# plants the driver for a test, with r5-screen-test beside it: "intel-next streaks" and
# "intel-next sleep" need both.
# "AMD_GPU=FILE plant-m10-stick.sh amd" plants the first picture of AMD's own
# driver (step L5 of docs/design/GPU-LINUX-CORE.md): radeon_hd is blocked, as
# "Turn off driver" in Device Manager does it, and app_server renders in software.
# "AMD_GPU=FILE plant-m10-stick.sh amd-flips" is the same with the card rendering
# the desktop, and every new picture shown with a flip.
# "PLAY=FOLDER plant-m10-stick.sh amd-default" asks whether AMD's own driver can be
# on by default, with the command amd-check: the driver is the one in the image, and
# no setting turns it or anything else on.
# "PLAY=FOLDER plant-m10-stick.sh amd-hdr" is the same stick with HDR for the desktop
# in Settings, Display, for "amd-check hdr". HDR itself is off until a person turns it on.
# FILMS and PLAY work here too; "amd-next video" turns the engine for video on.
# When the image has a driver in its own package already, as it has intel_gpu,
# intel_gpu_screen and amd_gpu, that one is used and FILE is left out: with two, R5
# keeps the first until the next start of the computer, and nothing says which.
# OWN_COPY="intel_gpu" plants a FILE that differs after all, and blocks the one of the
# image.
set -eu
HAIKU=$HOME/r5os/haiku
IMG="${IMG:-$HAIKU/generated.x86_64/r5-os-anyboot.iso}"
BFS="$HAIKU/generated.x86_64/objects/linux/x86_64/release/tools/bfs_shell/bfs_shell"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
STAGE=/tmp/m10-plant
rm -rf "$STAGE"
mkdir -p "$STAGE"
PACKAGE="$HAIKU/generated.x86_64/objects/linux/x86_64/release/tools/package/package"
# the driver that the stick is about, and the files that the image must not load
wants=
blocked=
GIT="/mnt/c/Program Files/Git/bin/git.exe"
WINROOT=$(wslpath -w "$ROOT")
case ${1:-} in
perf1) printf 'gpu_debug true\nr5_perf1_boot A\n' > "$STAGE/radeon_hd" ;;
p6) printf 'gpu_debug true\ngpu_p6_boot 1\n' > "$STAGE/radeon_hd" ;;
p7)
	# #5567 P6 stick: p7h is h1 with every P6 switch on and gpu_debug.
	printf '%s\n' gpu_debug\ true gpu_compositor_scanout\ true \
		gpu_rect_compose\ true gpu_draw_two_runs\ true \
		gpu_lean_barriers\ true gpu_share_wait_us\ 1000 \
		gpu_p6_boot\ p7h > "$STAGE/radeon_hd"
	;;
maker|video|hang)
	# No setting turns the driver on: the stick has what every R5 has. INTEL_GPU and
	# INTEL_GPU_SCREEN are add-ons that check-linux-layer-haiku.sh -d builds from this
	# tree. They go in non-packaged: the boot menu's "Disable user add-ons" leaves
	# them out.
	wants=intel_gpu_screen
	"$GIT" -C "$WINROOT" show "HEAD:distro/graphics/boot/radeon_hd" > "$STAGE/radeon_hd"
	printf 'gpu_debug true\n' > "$STAGE/intel_extreme"
	if [ "$1" = hang ]; then
		[ -f "${GPU_HANG:-}" ] || { echo "plant FAIL: GPU_HANG is no file" >&2; exit 1; }
		cp "$GPU_HANG" "$STAGE/r5-gpu-hang"
		tr -d '\r' < "$ROOT/distro/graphics/boot/gpu-check" > "$STAGE/gpu-check"
		chmod 755 "$STAGE/r5-gpu-hang" "$STAGE/gpu-check"
		tr -d '\r' < "$ROOT/distro/graphics/boot/intel-next" > "$STAGE/intel-next"
		chmod 755 "$STAGE/intel-next"
		if [ -n "${INTEL_GPU_SCREEN:-}" ]; then
			# "intel-next streaks": the test that the same build makes beside it
			test="$(dirname "$INTEL_GPU_SCREEN")/r5-screen-test"
			[ -f "$test" ] || { echo "plant FAIL: no $test" >&2; exit 1; }
			cp "$test" "$STAGE/r5-screen-test"
			chmod 755 "$STAGE/r5-screen-test"
			tr -d '\r' < "$ROOT/distro/graphics/boot/r5-screen-test.launch" \
				> "$STAGE/r5-screen-test.launch"
		fi
	fi
	if [ "$1" = video ] || [ -n "${HANG_VIDEO:-}" ]; then
		echo 'gpu_maker_video true' >> "$STAGE/intel_extreme"
	fi
	[ -z "${INTEL_GPU:-}" ] || cp "$INTEL_GPU" "$STAGE/intel_gpu"
	[ -z "${INTEL_GPU_SCREEN:-}" ] || cp "$INTEL_GPU_SCREEN" "$STAGE/intel_gpu_screen"
	;;
amd | amd-flips)
	# With "amd" only the screen is new, so the card does not render the desktop.
	# AMD_GPU is the add-on that check-linux-layer-haiku.sh -d builds from this
	# tree, and goes where intel_gpu goes. The image must be from this tree too:
	# app_server needs its r5_screen.accelerant.
	wants=amd_gpu
	# A flip needs app_server's buffer on the card and the copy with Vulkan. Both are
	# on by themselves only for a card of the release. amd-next has the same names.
	draws=false
	[ "$1" = amd ] || draws=true
	printf '%s\n' gpu_maker_core\ true gpu_debug\ true gpu_present\ $draws \
		gpu_opengl\ $draws gpu_compositor\ $draws gpu_app_server\ $draws \
		gpu_compositor_scanout\ $draws gpu_page_flip\ $draws \
		> "$STAGE/radeon_hd"
	tr -d '\r' < "$ROOT/distro/graphics/boot/amd-next" > "$STAGE/amd-next"
	chmod 755 "$STAGE/amd-next"
	# The file of the start's steps (StartTrail.cpp), at its full length already: a
	# file that a start makes can be gone when the power is cut.
	head -c 262144 /dev/zero | tr '\0' '\n' > "$STAGE/start.txt"
	blocked=add-ons/kernel/drivers/bin/radeon_hd
	[ -z "${AMD_GPU:-}" ] || cp "$AMD_GPU" "$STAGE/amd_gpu"
	;;
amd-default | amd-hdr)
	printf 'gpu_debug true\n' > "$STAGE/radeon_hd"
	[ "$1" = amd-default ] || echo 'gpu_hdr_desktop true' >> "$STAGE/radeon_hd"
	[ -n "${PLAY:-}" ] || { echo "plant FAIL: PLAY is no folder" >&2; exit 1; }
	tr -d '\r' < "$ROOT/distro/graphics/boot/amd-check" > "$STAGE/amd-check"
	chmod 755 "$STAGE/amd-check"
	head -c 262144 /dev/zero | tr '\0' '\n' > "$STAGE/start.txt"
	;;
'') "$GIT" -C "$WINROOT" show "HEAD:distro/graphics/boot/radeon_hd" > "$STAGE/radeon_hd" ;;
*)
	echo "plant-m10-stick: unknown stick '$1' (none, perf1, p6, p7, maker, video, hang, amd, amd-flips, amd-default or amd-hdr)" >&2
	exit 1
	;;
esac
# One copy of each driver: the image's, or FILE with the image's blocked.
D=myfs/system/non-packaged/add-ons/kernel/drivers
if [ -n "$wants" ]; then
	mkdir "$STAGE/haiku"
	name=$(printf 'ls myfs/system/packages\nquit\n' \
		| "$BFS" --start-offset 6291456 "$IMG" 2> /dev/null \
		| grep -o 'haiku-r1~[^ ]*-x86_64\.hpkg' | sort -u)
	[ "$(echo "$name" | wc -w)" = 1 ] \
		|| { echo "plant FAIL: which package is the system? '$name'" >&2; exit 1; }
	printf 'cp myfs/system/packages/%s :%s\nquit\n' "$name" "$STAGE/haiku.hpkg" \
		| "$BFS" --start-offset 6291456 "$IMG" > /dev/null
	LD_LIBRARY_PATH="$HAIKU/generated.x86_64/objects/linux/lib" "$PACKAGE" extract \
		-C "$STAGE/haiku" "$STAGE/haiku.hpkg" add-ons/kernel/drivers/bin
	rm "$STAGE/haiku.hpkg"
	[ -f "$STAGE/haiku/add-ons/kernel/drivers/bin/radeon_hd" ] \
		|| { echo "plant FAIL: no drivers in $name" >&2; exit 1; }
fi
for gpu in intel_gpu intel_gpu_screen amd_gpu; do
	own="$STAGE/haiku/add-ons/kernel/drivers/bin/$gpu"
	if [ ! -f "$own" ]; then
		[ "$gpu" != "$wants" ] || [ -f "$STAGE/$gpu" ] || {
			echo "plant FAIL: the image has no $gpu, and no file was given" >&2
			exit 1
		}
		continue
	fi
	if [ -f "$STAGE/$gpu" ] && ! cmp -s "$STAGE/$gpu" "$own"; then
		case " ${OWN_COPY:-} " in
		*" $gpu "*)
			echo "$gpu: your file, and the image's own is blocked"
			blocked="$blocked add-ons/kernel/drivers/bin/$gpu"
			blocked="$blocked add-ons/kernel/drivers/dev/graphics/$gpu"
			continue
			;;
		esac
		echo "$gpu: your file DIFFERS from the image's own and is left out" \
			"(OWN_COPY=$gpu plants it)"
	fi
	echo "$gpu: the image's own"
	rm -f "$STAGE/$gpu"
	# the test asks a driver that was built with it
	[ "$gpu" != intel_gpu_screen ] || rm -f "$STAGE/r5-screen-test"*
	# of an earlier run on this image
	printf 'rm %s\nrm %s\nquit\n' "$D/dev/graphics/$gpu" "$D/bin/$gpu" \
		| "$BFS" --start-offset 6291456 "$IMG" > /dev/null 2>&1
done
if [ -n "$blocked" ]; then
	{
		printf 'Package haiku {\n\tBlockedEntries {\n'
		printf '\t\t%s\n' $blocked
		printf '\t}\n}\n'
	} > "$STAGE/packages"
fi
# Haiku's own switches (kernel debug.cpp, syslog_daemon syslog_output.cpp):
# a time on every syslog line, and room for a whole stick run (round 5 lost
# boot 1 when the 512 KiB log rotated). "true" must be written out.
# The kernel's own buffer (debug.cpp, at most 256 KiB, default 64 KiB):
# stick 74 lost every line before 0.35 s, the microcode lines with them.
printf 'syslog_time_stamps true
syslog_max_size 4M
syslog_buffer_size 262144
' > "$STAGE/kernel"
# intel_pstates and the CPPC code log their state every 10 s (#5614)
if [ "${1:-}" = p7 ]; then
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
# an image has none of its own; one of an earlier run would block a driver
"$BFS" --start-offset 6291456 "$IMG" <<EOT
rm myfs/system/settings/packages
quit
EOT
if [ -f "$STAGE/packages" ]; then
	"$BFS" --start-offset 6291456 "$IMG" <<EOT
cp :$STAGE/packages myfs/system/settings/packages
cp myfs/system/settings/packages :$STAGE/packages.back
quit
EOT
	cmp "$STAGE/packages" "$STAGE/packages.back" \
		|| { echo "plant FAIL: packages differs" >&2; exit 1; }
fi
if [ -f "$STAGE/amd-next" ]; then
	"$BFS" --start-offset 6291456 "$IMG" <<EOT
mkdir myfs/system/non-packaged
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
	for name in amd-next start.txt; do
		cmp "$STAGE/$name" "$STAGE/$name.back" \
			|| { echo "plant FAIL: $name differs" >&2; exit 1; }
	done
fi
if [ -f "$STAGE/amd-check" ]; then
	# Nothing of an earlier stick may be left in the image: a driver, a list of what
	# is hidden, or the mark of a start without a picture.
	N=myfs/system/non-packaged
	S=myfs/system/settings
	"$BFS" --start-offset 6291456 "$IMG" <<EOT
rm $S/packages
rm $S/kernel/drivers/radeon_hd_screen_start
rm $S/kernel/drivers/radeon_hd_video_start
rm $N/add-ons/kernel/drivers/bin/amd_gpu
rm $N/add-ons/kernel/drivers/dev/graphics/amd_gpu
mkdir $N
mkdir $N/bin
rm $N/bin/amd-next
rm $N/bin/amd-check
cp :$STAGE/amd-check $N/bin/amd-check
cp $N/bin/amd-check :$STAGE/amd-check.back
mkdir myfs/system/var
mkdir myfs/system/var/log
mkdir myfs/system/var/log/r5-gpu
rm myfs/system/var/log/r5-gpu/start.txt
cp :$STAGE/start.txt myfs/system/var/log/r5-gpu/start.txt
cp myfs/system/var/log/r5-gpu/start.txt :$STAGE/start.txt.back
quit
EOT
	for name in amd-check start.txt; do
		cmp "$STAGE/$name" "$STAGE/$name.back" \
			|| { echo "plant FAIL: $name differs" >&2; exit 1; }
	done
	# rm says nothing when a file stays
	for name in $S/packages $N/add-ons/kernel/drivers/dev/graphics/amd_gpu; do
		rm -f "$STAGE/left"
		"$BFS" --start-offset 6291456 "$IMG" > /dev/null 2>&1 <<EOT || true
cp $name :$STAGE/left
quit
EOT
		[ ! -s "$STAGE/left" ] || { echo "plant FAIL: $name is still there" >&2; exit 1; }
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
rm $N/r5-screen-test
rm myfs/system/non-packaged/data/launch/r5-screen-test.launch
quit
EOT
	cmp "$STAGE/intel-next" "$STAGE/intel-next.back" \
		|| { echo "plant FAIL: intel-next differs" >&2; exit 1; }
fi
if [ -f "$STAGE/r5-screen-test" ]; then
	N=myfs/system/non-packaged/bin
	"$BFS" --start-offset 6291456 "$IMG" <<EOT
cp :$STAGE/r5-screen-test $N/r5-screen-test
cp $N/r5-screen-test :$STAGE/r5-screen-test.back
mkdir myfs/system/non-packaged/data
mkdir myfs/system/non-packaged/data/launch
cp :$STAGE/r5-screen-test.launch myfs/system/non-packaged/data/launch/r5-screen-test.launch
cp myfs/system/non-packaged/data/launch/r5-screen-test.launch :$STAGE/r5-screen-test.launch.back
quit
EOT
	for name in r5-screen-test r5-screen-test.launch; do
		cmp "$STAGE/$name" "$STAGE/$name.back" \
			|| { echo "plant FAIL: $name differs" >&2; exit 1; }
	done
fi
if [ -n "${FILMS:-}" ] && { [ "${1:-}" = video ] || [ -f "$STAGE/amd-next" ]; }; then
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
