#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Host AddressSanitizer and UBSan fuzz for the ALAC decoder of
# airplay_server (N2 of the network audit, Dec 2026). Run it in WSL; it
# builds only distro/airplay/third_party/alac.c and the harness, in /tmp.
# Usage: fuzz-airplay.sh [seconds]
# The log is generated/airplay/fuzz-alac.log. Its last line is
# "alac_fuzz: <seconds>s 0 crashes" when nothing failed.
set -eu
cd "$(dirname "$0")/.."
seconds="${1:-60}"
out="/tmp/airplay-alac-fuzz-$$"
# The 2005 decoder shifts negative samples left and lets predictor sums
# wrap, as every ALAC decoder of its age; that is arithmetic, not memory,
# and UBSan would stop on the first one. Shift counts out of range, bounds
# and everything else stay checked.
flags="-std=c11 -fsanitize=address,undefined
	-fno-sanitize=shift-base,signed-integer-overflow
	-fno-sanitize-recover=all
	-fno-omit-frame-pointer -g -O1 -I distro/airplay/third_party"
gcc $flags distro/airplay/third_party/alac.c scripts/airplay-alac-fuzz.c \
	-o "$out"
mkdir -p generated/airplay
log="generated/airplay/fuzz-alac.log"
# The decoder prints a FIXME line on stderr for every unknown prediction
# type, so stderr is dropped; the sanitizers write to their own file.
san="/tmp/airplay-alac-san-$$"
status=0
ASAN_OPTIONS="log_path=$san" \
UBSAN_OPTIONS="log_path=$san:print_stacktrace=1" \
	"$out" "$seconds" > "$log" 2>/dev/null || status=$?
cat "$san".* >> "$log" 2>/dev/null || true
rm -f "$out" "$san".*
tail -n 20 "$log"
exit "$status"
