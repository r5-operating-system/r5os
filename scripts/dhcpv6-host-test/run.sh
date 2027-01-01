#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
# Builds and runs the DHCPv6 reply host test with the host g++.
set -e
here=$(cd "$(dirname "$0")" && pwd)
src="$here/../../distro/network"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
# The test calls private members; a copy of the header makes them public.
sed 's/^private:/public:/' "$src/DHCPv6Client.h" > "$work/DHCPv6Client.h"
cp "$src/DHCPv6Client.cpp" "$src/RdnssList.h" "$work/"
g++ -std=c++17 -Wall -Wno-unused -Wno-multichar -Dsin6_len=sin6_flowinfo \
	-I"$work" -I"$here/stub" -o "$work/test" "$here/test_dhcpv6_reply.cpp"
"$work/test"
