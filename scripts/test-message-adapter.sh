#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Host test of swap_data() and of old BeOS messages that are damaged (#6323,
# #6324): scripts/message-host/message_adapter_test.cpp. It reads headers and
# the host libraries of the last build from the Haiku tree, and changes nothing
# there. About 10 seconds.
#
#   scripts/test-message-adapter.sh          this tree: must pass
#   scripts/test-message-adapter.sh <dir>    ByteOrder.cpp and
#                                            MessageAdapter.cpp from <dir>
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
haiku=${HAIKU:-$HOME/r5os/haiku}
libraries=$haiku/generated.x86_64/objects/linux/lib
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
if [ $# -gt 0 ]; then
	cp "$1/ByteOrder.cpp" "$1/MessageAdapter.cpp" "$out/"
else
	cp "$root/distro/desktop/src/kits/support/ByteOrder.cpp" \
		"$root/distro/rest/src/kits/app/MessageAdapter.cpp" "$out/"
fi
cp "$root/scripts/message-host/message_adapter_test.cpp" "$out/"
includes="-I$out"
for folder in build build/os build/os/app build/os/interface build/os/support \
	build/os/storage build/os/kernel build/os/drivers build/private/app \
	build/private/support build/private/shared build/private/kernel \
	private private/app private/kernel private/shared; do
	includes="$includes -I$haiku/headers/$folder"
done
g++ -std=c++17 -w -DHAIKU_HOST_PLATFORM_LINUX \
	-include "$haiku/headers/build/BeOSBuildCompatibility.h" $includes \
	-o "$out/message_adapter_test" "$out"/*.cpp \
	-L"$libraries" -Wl,-rpath,"$libraries" -lbe_build -lroot_build
"$out/message_adapter_test"
