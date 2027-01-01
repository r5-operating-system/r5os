#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Host test of which certificate BSecureSocket accepts for a host name or an IP
# address (issue #6450): scripts/secure-socket-host/test.cpp, with the OpenSSL 3
# of this PC. Without its headers, those of the Haiku tree are used.
#
#   scripts/test-secure-socket.sh          this tree: must pass
#   scripts/test-secure-socket.sh --old    as it was: every host is a name
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
haiku=${HAIKU:-$HOME/r5os/haiku}
source="$root/distro/rest/src/kits/network/libnetapi/SecureSocket.cpp"
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT

if [ "${1:-}" = --old ]; then
	cat > "$out/tested.h" <<END
static bool
set_expected_peer(SSL* ssl, const char* host)
{
	return SSL_set_tlsext_host_name(ssl, host) == 1
		&& X509_VERIFY_PARAM_set1_host(SSL_get0_param(ssl), host, 0) == 1;
}
END
else
	awk '
		{ lines[NR] = $0 }
		/^set_expected_peer\(SSL\* ssl, const char\* host\)$/ { first = NR - 1 }
		first && !last && /^}$/ { last = NR }
		END {
			if (!first || !last)
				exit 1
			for (i = first; i <= last; i++)
				print lines[i]
		}' "$source" > "$out/tested.h"
fi

flags=()
if [ ! -f /usr/include/openssl/ssl.h ]; then
	headers=$(ls -d "$haiku"/generated.x86_64/build_packages/openssl3-*/develop/headers \
		| sort -V | tail -1)
	mkdir "$out/include"
	ln -s "$headers/openssl" "$out/include/openssl"
	flags=(-I"$out/include")
fi
"${CXX:-g++}" -std=c++17 -g -Wall -Wno-deprecated-declarations \
	-fsanitize=address,undefined -I"$out" "${flags[@]}" \
	"$root/scripts/secure-socket-host/test.cpp" -l:libssl.so.3 \
	-l:libcrypto.so.3 -o "$out/test"
timeout 60 "$out/test"
