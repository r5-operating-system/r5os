#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Host test of BBufferIO::SetSize(), BNetBuffer::AppendMessage() and
# BMimeType::SetTo() (#6329): scripts/kits-host/kits_test.cpp. It reads headers,
# DynamicBuffer.cpp and the host libraries of the last build from the Haiku tree,
# and changes nothing there. About 10 seconds.
#
#   scripts/test-kits-merge.sh          this tree: must pass
#   scripts/test-kits-merge.sh <dir>    BufferIO.cpp, NetBuffer.cpp and
#                                       MimeType.cpp from <dir>
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
haiku=${HAIKU:-$HOME/r5os/haiku}
libraries=$haiku/generated.x86_64/objects/linux/lib
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
if [ $# -gt 0 ]; then
	cp "$1/BufferIO.cpp" "$1/NetBuffer.cpp" "$1/MimeType.cpp" "$out/"
else
	cp "$root/distro/desktop/src/kits/support/BufferIO.cpp" \
		"$root/distro/rest/src/kits/network/libnetapi/NetBuffer.cpp" \
		"$root/distro/rest/src/kits/storage/MimeType.cpp" "$out/"
fi
# The rest of BMimeType needs the MIME database.
awk '/^(status_t|void)$/ { type = $0; next }
	/^BMimeType::(SetTo|Unset)\(/ { print type; copying = 1 }
	{ type = "" }
	copying { print }
	copying && /^}/ { copying = 0 }' "$out/MimeType.cpp" \
	> "$out/mime_functions.h"
rm "$out/MimeType.cpp"
[ "$(grep -c '^BMimeType::' "$out/mime_functions.h")" -eq 2 ]
cp "$haiku/src/kits/network/libnetapi/DynamicBuffer.cpp" \
	"$haiku/headers/private/net/DynamicBuffer.h" \
	"$haiku/headers/os/net/NetBuffer.h" \
	"$root/scripts/kits-host/kits_test.cpp" "$out/"
includes="-I$out"
for folder in build build/os build/os/app build/os/interface build/os/support \
	build/os/storage build/os/kernel build/os/drivers build/private/app \
	build/private/support build/private/shared private/shared; do
	includes="$includes -I$haiku/headers/$folder"
done
g++ -std=c++17 -w -fsanitize=address -DHAIKU_HOST_PLATFORM_LINUX \
	-include "$haiku/headers/build/BeOSBuildCompatibility.h" $includes \
	-o "$out/kits_test" "$out"/*.cpp \
	-L"$libraries" -Wl,-rpath,"$libraries" -lbe_build -lroot_build
ASAN_OPTIONS=detect_leaks=0 "$out/kits_test"
