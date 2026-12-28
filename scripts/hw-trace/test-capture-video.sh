#!/bin/bash
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# Dry run of the video step of capture-laptop.sh, without the hardware and
# without root. The real script runs with "only video" in the unpacked live
# system (its own bash, FFmpeg, zstd, strace and Python); /sys and the commands
# that touch the computer are replaced. The graphics card is played by the
# processor, so the videos really are decoded and compared.
#
# Usage: test-capture-video.sh <live root> <videos> <work directory>
#   live root: airootfs.sfs of the ISO, unpacked, with the packages of
#   make-laptop-stick.sh installed. videos: from make-video-tests.sh.
# Every case has to reach the end and to save everything it could make.
set -u
[ $# -eq 3 ] || { echo "usage: $0 <live root> <videos> <work directory>"; exit 1; }
ROOT=$1
VIDEO=$(cd "$2" && pwd)
WORK=$3
HERE=$(cd "$(dirname "$0")" && pwd)
bad=0

stub() { printf '#!/bin/bash\n%s\n' "$2" > "$C/bin/$1"; chmod +x "$C/bin/$1"; }

# run <case> <machine> <words>
run() {
	local name=$1 machine=$2 e
	shift 2
	C=$WORK/$name
	rm -rf "$C"
	mkdir -p "$C"/{bin,mnt/video,sys/kernel/{debug/dri/1,debug/dynamic_debug,irq}} \
		"$C"/sys/{power,firmware/acpi/{tables,interrupts},module/{drm,amdgpu,i915}/parameters} \
		"$C"/sys/{bus/pci/devices,class/dmi/id,devices/system/cpu,class/drm} \
		"$C"/sys/kernel/tracing/{per_cpu/cpu0,events,instances/r5lap/events}
	cp "$HERE/capture-laptop.sh" "$C/mnt/laptop.sh"
	cp "$HERE/laptop-tools.py" "$HERE/mask-capture.py" "$C/mnt/"
	# Two small videos are enough for the way through the script.
	ln "$VIDEO"/*1080p* "$C/mnt/video/" 2>/dev/null \
		|| cp "$VIDEO"/*1080p* "$C/mnt/video/"
	(cd "$C/mnt/video" && for e in h264-8bit vp9-10bit; do
		for x in mp4 webm; do
			[ -e "$e-1080p.$x" ] && ln "$e-1080p.$x" "$e-2160p.$x" \
				&& ln "$e-1080p.$x.framemd5" "$e-2160p.$x.framemd5"
		done
	done; sha256sum *.mp4 *.webm *.framemd5 > SHA256SUMS; echo test > made-with.txt)
	echo "[s2idle]" > "$C/sys/power/mem_sleep"
	echo 0-7 > "$C/sys/devices/system/cpu/online"
	echo "mmiotrace nop" > "$C/sys/kernel/tracing/available_tracers"
	mkfifo "$C/sys/kernel/tracing/trace_pipe"
	head -c 4096 /dev/urandom > "$C/sys/kernel/debug/dri/1/amdgpu_ring_vcn_dec"
	for e in amdgpu/amdgpu_iv amdgpu/amdgpu_device_wreg i915/i915_request_add; do
		mkdir -p "$C/sys/kernel/tracing/instances/r5lap/events/$e"
		echo 0 > "$C/sys/kernel/tracing/instances/r5lap/events/$e/enable"
	done
	echo "vendor_id : $machine" > "$C/cpuinfo"
	echo "copytoram log_buf_len=16M modprobe.blacklist=amdgpu,i915" > "$C/cmdline"
	for e in mount umount dmesg systemctl systemd-inhibit pacman-key setterm; do
		stub $e 'echo "'$e' $*" >> /tmp/case/calls.txt'
	done
	stub mountpoint '[ "$2" = /mnt ] || [ "$2" = /sys/kernel/debug ] || [ "$2" = /sys/kernel/tracing ]'
	stub lsmod 'cat /tmp/case/modules 2>/dev/null; true'
	stub modprobe 'echo "modprobe $*" >> /tmp/case/calls.txt
N=/sys/kernel/debug/dri/1/name
case "$1" in -r) : > /tmp/case/modules; rm -f $N ;;
	amdgpu|i915) [ "$CASE" = no-driver ] && exit 1; echo "$1 1 0" >> /tmp/case/modules
	[ "$CASE" = dead-driver ] || [ "$CASE$2" = no-directpg_mask=0xffff3fff ] || echo "$1" > $N
	echo "0.0: write 0x3bcc" > /sys/kernel/tracing/trace_pipe & esac; true'
	stub rtcwake 'echo "rtcwake $*" >> /tmp/case/calls.txt; [ "$CASE" != no-sleep ]'
	stub pacman '[ "$1" = -Q ] && exec /usr/bin/pacman "$@"; echo "pacman $*" >> /tmp/case/calls.txt'
	stub sleep '[ "$1" = infinity ] && exit; exec /usr/bin/sleep 0.05'
	stub vulkaninfo 'echo "vulkaninfo $*"'
	stub vainfo 'echo "vainfo $*"'
	# The graphics card, played by the processor. A wrong picture: one that
	# went through a filter.
	stub ffmpeg 'a=(); hw=no
while [ $# -gt 0 ]; do
	case $1 in
		-init_hw_device|-hwaccel|-hwaccel_device|-hwaccel_output_format) hw=yes; shift ;;
		-vf) v=${2#hwdownload,}; [ "$CASE" = wrong-pictures ] && v="hue=h=20,$v"
			a+=(-vf "$v"); shift ;;
		-re) ;;
		-stream_loop) shift ;;
		*) a+=("$1") ;;
	esac
	shift
done
[ $hw = yes ] && [ "$CASE" = no-decoder ] && { echo "no Vulkan video"; exit 1; }
exec /usr/bin/ffmpeg "${a[@]}"'
	timeout 300 bwrap --unshare-user --uid 0 --gid 0 --unshare-pid \
		--ro-bind "$ROOT" / --proc /proc --dev /dev --tmpfs /tmp --tmpfs /run \
		--bind "$C/sys" /sys --bind "$C/mnt" /mnt --bind "$C" /tmp/case \
		--ro-bind "$C/cpuinfo" /proc/cpuinfo --ro-bind "$C/cmdline" /proc/cmdline \
		--dir /dev/disk/by-label --symlink /dev/null /dev/disk/by-label/R5TRACE \
		--symlink /dev/null /dev/kmsg --setenv CASE "$name" \
		--setenv PATH /tmp/case/bin:/usr/bin --setenv HOME /tmp \
		bash -c 'script -qec "bash /mnt/laptop.sh '"$*"'; exec sleep 1" /dev/null' \
		> "$C/screen.txt" 2>&1 < /dev/null
	echo "exit $?" >> "$C/screen.txt"
	OUTDIR=$(echo "$C"/mnt/out-laptop-*-1)
}

# expect <what> <pattern> <file>
expect() {
	if grep -aq -- "$2" "$3" 2>/dev/null; then
		echo "  ok   $1"
	else
		echo "  FAIL $1 ($3)"
		bad=1
	fi
}
absent() {
	if grep -aq -- "$2" "$3" 2>/dev/null; then
		echo "  FAIL $1 ($3)"
		bad=1
	else
		echo "  ok   $1"
	fi
}

done_all() {
	expect "reaches the end" "Done. Type: poweroff" "$C/screen.txt"
	absent "no error of the shell" "unbound variable\|syntax error\|command not found\|unexpected" "$C/screen.txt"
	expect "short list saved" . "$OUTDIR/video/parts.txt"
	expect "log saved" "^end$" "$OUTDIR/last-save.txt"
}

echo "== normal"
run normal AuthenticAMD only video
done_all
expect "driver as Linux loads it" "^modprobe amdgpu$" "$C/calls.txt"
expect "direct start" "modprobe amdgpu pg_mask=0xffff3fff" "$C/calls.txt"
expect "video after it" "5-direct h264-8bit-1080p.mp4: 120 of 120" "$OUTDIR/video/parts.txt"
expect "all pictures the same" "files h264-8bit-1080p.mp4: 120 of 120" "$OUTDIR/video/parts.txt"
expect "10 bit too" "files vp9-10bit-1080p.webm: 120 of 120" "$OUTDIR/video/parts.txt"
expect "after the sleep" "4-after-sleep h264-8bit-1080p.mp4: 120 of 120" "$OUTDIR/video/parts.txt"
expect "sleep while playing" "playsleep h264-8bit-1080p.mp4: 120 of 120" "$OUTDIR/video/parts.txt"
expect "ring contents as text" "^000000 " "$OUTDIR/video/2-first/amdgpu_ring_vcn_dec.txt"
expect "system calls" "ioctl\|mmap" "$OUTDIR/video/streams/h264-8bit-1080p.mp4.strace.txt"
expect "speed" "bench: utime" "$OUTDIR/video/speed/h264-8bit-2160p.mp4.gpu-fast.txt"
expect "two sleeps" "rtcwake" "$C/calls.txt"
for part in 1-load 2-first 3-sleep 4-after-sleep 5-direct; do
	[ -s "$OUTDIR/video/$part.mmio.zst" ] && echo "  ok   register file $part" \
		|| { echo "  FAIL register file $part"; bad=1; }
done

echo "== Intel"
run intel GenuineIntel only video
done_all
expect "driver with HuC" "modprobe i915 enable_guc=2" "$C/calls.txt"

echo "== wrong pictures"
run wrong-pictures AuthenticAMD only video
done_all
expect "wrong pictures are counted" "files h264-8bit-1080p.mp4: 0 of 120" "$OUTDIR/video/parts.txt"

echo "== no video decoder"
run no-decoder AuthenticAMD only video
done_all
expect "failure is named" "files h264-8bit-1080p.mp4: ffmpeg failed" "$OUTDIR/video/parts.txt"
expect "goes on to the last part" "playsleep: the video" "$OUTDIR/video/parts.txt"

echo "== the driver does not load"
run no-driver AuthenticAMD only video
done_all
expect "failure is named" "modprobe amdgpu failed" "$OUTDIR/video/parts.txt"

echo "== the driver gives up"
run dead-driver AuthenticAMD only video
done_all
expect "failure is named" "amdgpu did not start:" "$OUTDIR/video/parts.txt"
absent "does not go on" "rtcwake\|modprobe -r" "$C/calls.txt"

echo "== no direct start"
run no-direct AuthenticAMD only video
done_all
expect "failure is named" "direct: the engine did not start" "$OUTDIR/video/parts.txt"
expect "the rest is there" "playsleep h264-8bit-1080p.mp4: 120 of 120" "$OUTDIR/video/parts.txt"

echo "== the sleep fails"
run no-sleep AuthenticAMD only video
done_all
expect "goes on after it" "files vp9-10bit-2160p.webm: 120 of 120" "$OUTDIR/video/parts.txt"

echo "== parts left out"
run left-out AuthenticAMD only video notrace nosuspend noplaysleep
done_all
expect "says so" "trace: left out" "$OUTDIR/video/parts.txt"
absent "no sleep" "rtcwake" "$C/calls.txt"

[ $bad -eq 0 ] && echo "all cases passed"
exit $bad
