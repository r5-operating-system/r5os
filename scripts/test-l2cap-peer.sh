#!/bin/bash
# SPDX-License-Identifier: MIT
# Copyright 2026 R5 Operating System Contributors
#
# Host test of the peer address that an accepted Classic L2CAP channel hands
# to accept() (l2cap/l2cap_peer.h, G4 of #5516), with AddressSanitizer and
# UBSan. Run it in WSL. The last line is "l2cap_peer_test: ok" when
# everything passed.
set -eu
cd "$(dirname "$0")/.."
L=distro/kernel/src/add-ons/kernel/network/protocols/bluetooth/l2cap
out=/tmp/l2cap-peer-test-$$

# The copied header must keep the real struct's fields.
fields() {
	sed -n '/^struct sockaddr_l2cap {/,/^};/p' "$1" | sed 's,/\*.*\*/,,' \
		| tr -s ' \t' ' ' | sed 's/ *$//'
}
real=${HAIKU_TREE:-haiku}/headers/os/bluetooth/L2CAP/btL2CAP.h
if [ -f "$real" ]; then
	if ! diff <(fields "$real") \
			<(fields scripts/bt-host/l2cap-peer/bluetooth/L2CAP/btL2CAP.h); then
		echo "l2cap_peer_test: FAIL the copied btL2CAP.h differs from $real"
		exit 1
	fi
else
	echo "l2cap_peer_test: note: no $real here, header fields not compared"
fi
g++ -std=c++17 -O1 -g -Wall -Wextra -fsanitize=address,undefined \
	-fno-sanitize-recover=all -I scripts/bt-host/l2cap-peer -I "$L" \
	scripts/bt-l2cap-peer-test.cpp -o "$out"
status=0
"$out" || status=$?
rm -f "$out"
exit "$status"
