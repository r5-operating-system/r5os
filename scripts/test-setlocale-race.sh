#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Host test for issue #5620: setlocale() from several threads, with
# ThreadSanitizer and AddressSanitizer (scripts/icu-locale-host). Also: fork()
# meanwhile, names kept after their thread ended, newlocale() and freelocale()
# in a loop, a "C" locale that several threads share, and every allocation
# failing once. The last line is the time of mbrtowc() without ICU, and of
# strcoll() with the stand-in's comparison. Takes about 20 seconds.
#
#   scripts/test-setlocale-race.sh           this tree: must pass
#   scripts/test-setlocale-race.sh <dir>     the files in <dir> instead, from
#                                            before the fix
set -u
root=$(cd "$(dirname "$0")/.." && pwd)
host=$root/scripts/icu-locale-host
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
libroot=$root/distro/rest/src/system/libroot
headers=$root/distro/rest/headers/private/libroot/locale
mkdir "$out/src"
# Only these files: the others next to them are for the real ICU.
for file in "$libroot"/add-ons/icu/{ICUCategoryData,ICUCollateData}.cpp \
	"$libroot"/add-ons/icu/{ICULocaleBackend,ICUThreadLocalStorageValue}.cpp \
	"$libroot"/posix/locale/{LocaleBackend,locale_t}.cpp \
	"$root"/distro/kernel/src/system/libroot/posix/locale/setlocale.cpp \
	"$headers"/{ICUCategoryData,ICUCollateData,ICULocaleBackend}.h \
	"$headers"/{ICUThreadLocalStorageValue,LocaleBackend}.h; do
	[ $# -gt 0 ] && file=$1/$(basename "$file")
	cp "$file" "$out/src/" || exit 1
done
build() {
	g++ -std=c++17 -g -O2 $2 -pthread -w \
		-I"$out/src" -I"$host/include" \
		-include "$host/include/SupportDefs.h" \
		-o "$out/$1" "$host/locale_race.cpp" "$out"/src/*.cpp \
		> "$out/$1.build" 2>&1 \
		|| { echo "FAIL $1: does not build"; head -20 "$out/$1.build"; }
}
run() {
	# TSan does not start with the largest address randomization.
	if TSAN_OPTIONS="halt_on_error=1 exitcode=66" \
		setarch -R "$out/$1" "$2" > "$out/$1.$2" 2>&1; then
		echo "$1: $(tr '\n' ' ' < "$out/$1.$2")"
	else
		echo "FAIL $1 $2: $(grep -m 4 -E 'ERROR|WARNING|FAIL|#[0-3] ' \
			"$out/$1.$2" | tr -s ' ' | tr '\n' '|')"
		touch "$out/failed"
	fi
}
build thread -fsanitize=thread &
build address -fsanitize=address &
build plain "" &
wait
[ -x "$out/thread" ] && [ -x "$out/address" ] && [ -x "$out/plain" ] || exit 1
run thread race & run address race & wait
for test in fork names objects shared memory; do run address $test & done
wait
run thread names; run thread objects; run thread shared
run plain fork
run plain speed
[ ! -e "$out/failed" ]
