#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Host test of sound over HDMI and DisplayPort (docs/HDMI-AUDIO.md): what needs no
# hardware. See scripts/hda-host/hda_screens_test.cpp. Takes a few seconds.
#
# HAIKU=<folder>: the Haiku tree, for its header of the multi audio API, when it is
# not in haiku/ of this checkout.
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
haiku=${HAIKU:-$root/haiku}
media=$root/distro/media
if [ ! -f "$haiku/headers/private/audio/hmulti_audio.h" ]; then
	echo "no hmulti_audio.h in $haiku; name the Haiku tree: HAIKU=<folder> $0" >&2
	exit 1
fi
# On a Windows drive <string.h> would find the stand-in for <String.h>.
mkdir -p "$out/include/util"
cp "$root"/scripts/sleep-host/include/{lock,SleepHostStubs,SupportDefs}.h \
	"$root"/scripts/hda-host/include/*.h \
	"$haiku/headers/private/audio/hmulti_audio.h" \
	"$media/headers/os/drivers/DisplayAudio.h" \
	"$media"/src/add-ons/kernel/drivers/audio/hda/r5_hda_{eld,screens}.h \
	"$out/include"
cp "$root/scripts/hda-host/include/util/AutoLock.h" "$out/include/util"

for sanitizer in address,undefined thread; do
	g++ -std=c++17 -Wall -Wextra -Wno-multichar -g -pthread -fsanitize=$sanitizer \
		-I"$out/include" -o "$out/test" \
		"$root/scripts/hda-host/hda_screens_test.cpp" \
		"$media/src/add-ons/kernel/generic/display_audio/display_audio.cpp"
	echo "-- $sanitizer"
	"$out/test"
done
