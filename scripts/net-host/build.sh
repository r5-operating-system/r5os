# shellcheck shell=sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Sourced by a host test: net_host_build <program> <sources> compiles them for
# Linux together with BHttpRequest, BJson and the parts in this folder. The
# sources are copied with the line ends of Unix by the test itself. $root is
# the R5 tree, $haiku the Haiku tree, $out a folder that the test removes.

net_host_build() {
	program=$1
	shift
	parts=$out/net-host
	mkdir -p "$parts/include/openssl"
	for file in "$root"/scripts/net-host/include/*.h; do
		tr -d '\r' < "$file" > "$parts/include/$(basename "$file")"
	done
	tr -d '\r' < "$root/scripts/net-host/include/openssl/sha.h" \
		> "$parts/include/openssl/sha.h"
	services=distro/network/src/kits/network/libnetservices
	for file in "$root/scripts/net-host/HostParts.cpp" "$root/scripts/net-host/HostParts.h" \
		"$root/$services/HttpRequest.cpp" "$root/$services/NetworkRequest.cpp" \
		"$root/distro/network/headers/private/netservices/NetworkRequest.h" \
		"$root/distro/rest/src/kits/shared/Json.cpp" \
		"$root/distro/admin/R5Admin.h" "$root/distro/security/R5Security.h"; do
		tr -d '\r' < "$file" > "$parts/$(basename "$file")"
	done
	# a set of signals is a number in Haiku only
	sed -i 's/action.sa_mask = 0;/sigemptyset(\&action.sa_mask);/' "$parts/NetworkRequest.cpp"
	kit=$haiku/src/kits/network
	for name in UrlRequest UrlResult UrlContext HttpHeaders HttpForm HttpResult HttpTime \
		HttpAuthentication NetworkCookie NetworkCookieJar UrlProtocolListener; do
		cp "$kit/libnetservices/$name.cpp" "$parts/"
	done
	cp "$kit/libnetservices/NetworkCookieJarPrivate.h" "$parts/"
	cp "$kit/libnetapi/DynamicBuffer.cpp" "$kit/libnetapi/NetBuffer.cpp" \
		"$haiku/src/kits/shared/JsonMessageWriter.cpp" "$haiku/src/kits/shared/JsonEvent.cpp" \
		"$haiku/src/kits/shared/JsonEventListener.cpp" "$haiku/src/kits/shared/JsonWriter.cpp" \
		"$haiku/src/kits/shared/HashString.cpp" "$haiku/src/kits/shared/md5.cpp" \
		"$haiku/src/kits/support/DateTime.cpp" "$parts/"
	includes="-I$parts/include -I$parts -I$out"
	for folder in build build/os build/os/app build/os/interface build/os/support \
		build/os/storage build/os/kernel build/os/locale build/private/app \
		build/private/support build/private/shared build/private/kernel \
		private/netservices private/shared private/support private private/net os/net os/support \
		os/locale; do
		includes="$includes -I$haiku/headers/$folder"
	done
	libraries=$haiku/generated.x86_64/objects/linux/lib
	# shellcheck disable=SC2086
	printf '%s\n' "$parts"/*.cpp "$@" | xargs -P "$(nproc)" -I{} sh -c \
		'g++ -std=gnu++17 -g -O1 -w -ffunction-sections -DHAIKU_HOST_PLATFORM_LINUX -DHAIKU_TARGET_PLATFORM_LIBBE_TEST "$@" -c -o "$0.o" "$0"' \
		{} -include "$haiku/headers/build/BeOSBuildCompatibility.h" $includes
	# The names of days and months in DateTime.cpp need the Locale Kit. Nobody
	# calls them here, so they are left out.
	g++ -Wl,--gc-sections -o "$program" "$parts"/*.o "$out"/*.o -L"$libraries" \
		-Wl,-rpath,"$libraries" -lbe_build -lroot_build -lpthread
}
