#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Host test for issue #5620: setlocale() from several threads, with
# ThreadSanitizer and with AddressSanitizer (scripts/icu-locale-host). Takes
# about 10 seconds.
#
#   scripts/test-setlocale-race.sh           this tree: must pass
#   scripts/test-setlocale-race.sh <dir>     the files in <dir> instead, from
#                                            before the fix: shows the race
set -u
root=$(cd "$(dirname "$0")/.." && pwd)
host=$root/scripts/icu-locale-host
if [ $# -gt 0 ]; then
	sources=$1 headers=$1 setlocale=$1/setlocale.cpp define=-DBEFORE_5620
else
	sources=$root/distro/rest/src/system/libroot/add-ons/icu
	headers=$root/distro/rest/headers/private/libroot/locale
	setlocale=$root/distro/kernel/src/system/libroot/posix/locale/setlocale.cpp
	define=-DAFTER_5620
fi
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
# Only these headers: the others next to them are for the real ICU.
cp "$headers"/ICUCategoryData.h "$headers"/ICUCollateData.h \
	"$headers"/ICUThreadLocalStorageValue.h "$out/" || exit 1
# Haiku's file, unchanged and not in distro/: a value per thread.
cat > "$out/tls.cpp" <<'END'
#include "ICUThreadLocalStorageValue.h"
namespace BPrivate { namespace Libroot {
ICUThreadLocalStorageValue::ICUThreadLocalStorageValue()
	: converter(NULL) { charset[0] = '\0'; }
ICUThreadLocalStorageValue::~ICUThreadLocalStorageValue()
	{ if (converter != NULL) ucnv_close(converter); }
status_t ICUThreadLocalStorageValue::GetInstanceForKey(pthread_key_t key,
	ICUThreadLocalStorageValue*& instance)
{
	void* value = pthread_getspecific(key);
	if (value == NULL)
		pthread_setspecific(key, value = new ICUThreadLocalStorageValue);
	instance = (ICUThreadLocalStorageValue*)value;
	return B_OK;
}
} }
END
run() {
	g++ -std=c++17 -g -O1 -fsanitize="$1" $define -pthread -w \
		-I"$host/include" -I"$out" -Dsetlocale=r5_setlocale \
		-include "$host/include/SupportDefs.h" \
		-o "$out/$1" "$host/locale_race.cpp" "$out/tls.cpp" "$setlocale" \
		"$sources/ICUCategoryData.cpp" "$sources/ICUCollateData.cpp" \
		|| { echo "FAIL $1: does not build"; return 1; }
	# TSan does not start with the largest address randomization.
	if TSAN_OPTIONS="halt_on_error=1 exitcode=66" \
		setarch -R "$out/$1" 3 > "$out/$1.log" 2>&1; then
		echo "$1: $(tail -1 "$out/$1.log")"
	else
		echo "FAIL $1: $(grep -m 3 -E 'ERROR|WARNING|FAIL|#[0-3] ' \
			"$out/$1.log" | tr -s ' ' | tr '\n' '|')"
		return 1
	fi
}
run thread & first=$!
run address & second=$!
status=0
wait $first || status=1
wait $second || status=1
exit $status
