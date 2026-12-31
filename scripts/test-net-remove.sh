#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Removes network interfaces while sockets still have multicast groups on them
# (#6621): R5's real interface, routing, IPv4, IPv6, ARP and NDP code, on
# Linux. In WSL, about 20 seconds, no image needed; it uses R5's compiler and the Haiku
# headers of the build tree, which it only reads:
#
#   scripts/test-net-remove.sh
#
# SOURCE is another R5 tree to take the network code from. OLD=1 is for code
# from before #6621, which stops with a memory fault, as R5 did:
#
#   SOURCE=/path/to/older/tree OLD=1 scripts/test-net-remove.sh \
#     ipv6 ipv4 twice route down used held consumer late many
#
# The names run one part of the test each, so that one fault does not hide the
# next.

set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
haiku=${HAIKU:-$HOME/r5os/haiku}
source=${SOURCE:-$root}
tools=$haiku/generated.x86_64/cross-tools-x86_64
cross=$tools/bin/x86_64-unknown-haiku
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT

new=$source/distro/rest/src/add-ons/kernel/network
old=$haiku/src/add-ons/kernel/network
private=$haiku/headers/private
cxx=$(ls -d "$tools"/x86_64-unknown-haiku/include/c++/* | head -1)

includes=
for folder in "$source/distro/rest/headers/private/net" "$new/stack" "$old/stack" \
	"$old/protocols" "$source/distro/kernel/headers/private/kernel" \
	"$source/distro/kernel/headers/private" "$private/net" "$private/kernel" \
	"$private/kernel/arch/x86" "$private/kernel/util" \
	"$private/kernel/boot/platform/efi" "$private" "$private/system" \
	"$private/system/arch/x86_64" "$private/shared" \
	"$haiku/build/config_headers" "$("$cross-g++" -print-file-name=include)" \
	"$cxx" "$cxx/x86_64-unknown-haiku"; do
	includes="$includes -I$folder"
done

# object, file, more folders with headers
compile() {
	object=$1
	file=$2
	shift 2
	# shellcheck disable=SC2086
	"$cross-g++" -c -O1 -g -w -mcmodel=kernel -mno-red-zone -fno-pic \
		-fno-builtin -fno-exceptions -fno-rtti -fno-stack-protector \
		-nostdinc++ -D_KERNEL_MODE ${OLD:+-DOLD_SOURCE} "$@" $includes \
		"$file" -o "$out/$object.o"
}

# The file of the R5 tree, or Haiku's where R5 has none.
pick() {
	if [ -f "$new/$1" ]; then
		echo "$new/$1"
	else
		echo "$old/$1"
	fi
}

v4="-iquote $new/protocols/ipv4 -iquote $old/protocols/ipv4"
v6="-iquote $new/protocols/ipv6 -iquote $old/protocols/ipv6"
pids=
start() {
	compile "$@" &
	pids="$pids $!"
}
for name in interfaces datalink routes; do
	start "stack-$name" "$(pick "stack/$name.cpp")"
done
for name in ipv4 multicast ipv4_address; do
	# shellcheck disable=SC2086
	start "v4-$name" "$(pick "protocols/ipv4/$name.cpp")" $v4
done
for name in ipv6 multicast ipv6_address ipv6_utils; do
	# shellcheck disable=SC2086
	start "v6-$name" "$(pick "protocols/ipv6/$name.cpp")" $v6
done
# shellcheck disable=SC2086
start ndp "$(pick datalink_protocols/ipv6_datagram/ipv6_datagram.cpp)" $v6 \
	-iquote "$old/datalink_protocols/ipv6_datagram"
start arp "$(pick datalink_protocols/arp/arp.cpp)"
start stack-reference "$haiku/src/kits/support/Referenceable.cpp"
start test "$root/scripts/net-remove-host/net_remove_test.cpp"
for pid in $pids; do
	wait "$pid"
done

# Each add-on has names of its own that others have, too.
addon() {
	name=$1
	modules=$2
	shift 2
	ld -r --force-group-allocation -o "$out/$name.all" "$@"
	objcopy --redefine-sym module_dependencies="_dependencies_$name" \
		--redefine-sym modules="_modules_$name" "$out/$name.all"
	keep=
	for module in $modules "_dependencies_$name"; do
		keep="$keep --keep-global-symbol=$module"
	done
	# shellcheck disable=SC2086
	objcopy $keep "$out/$name.all" "$out/$name.part"
}
addon ipv4 "gIPv4Module" "$out"/v4-*.o
addon ipv6 "gIPv6Module" "$out"/v6-*.o
addon ndp "gIPv6DataLinkModule" "$out/ndp.o"
addon arp "_modules_arp" "$out/arp.o"
ld -r --force-group-allocation -o "$out/stack.part" "$out"/stack-*.o

for part in ipv4 ipv6 ndp arp stack; do
	objcopy --redefine-sym malloc=test_malloc --redefine-sym free=test_free \
		--redefine-sym realloc=test_realloc \
		--redefine-sym geteuid=test_geteuid \
		--redefine-sym debugger=test_debugger "$out/$part.part"
done
for part in ipv4 ipv6 ndp arp; do
	objcopy --redefine-sym "${part}_dependencies=_dependencies_$part" \
		--redefine-sym "${part}_modules=_modules_$part" "$out/test.o"
done

# What the test never reaches is not there, and has the address 0.
gcc -no-pie -static -o "$out/test" "$out/test.o" "$out"/*.part \
	-Wl,--unresolved-symbols=ignore-all 2> "$out/link.log" || {
	cat "$out/link.log"
	exit 1
}
status=0
for name in ${*:-""}; do
	[ -z "$name" ] || echo "INFO only: $name"
	result=0
	"$out/test" $name || result=$?
	if [ "$result" -gt 128 ]; then
		echo "FAIL the kernel would have stopped here (signal $((result - 128)))"
	fi
	[ "$result" -eq 0 ] || status=1
done
exit "$status"
