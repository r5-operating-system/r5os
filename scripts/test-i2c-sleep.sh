#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Host test of the I2C controller (pch_i2c) and of a touchpad on it (i2c_hid)
# around a sleep: what they set up again, and who does it (docs/POWER.md,
# section 6).
#
# HAIKU=<folder>: the Haiku tree, for the unchanged files of both drivers, when
# it is not in haiku/ of this checkout.
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
haiku=${HAIKU:-$root/haiku}
kernel=src/add-ons/kernel
if [ ! -f "$haiku/$kernel/drivers/input/i2c_hid/I2CHIDProtocol.h" ]; then
	echo "no i2c_hid driver in $haiku; name the Haiku tree: HAIKU=<folder> $0" >&2
	exit 1
fi
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT

# R5's files over Haiku's, as in the build.
input=$kernel/drivers/input
mkdir "$out/src"
cp "$haiku/$input"/hid_shared/* "$out/src"
cp "$haiku/$input"/i2c_hid/* \
	"$haiku/$kernel/busses/i2c/pch/pch_i2c_hardware.h" \
	"$haiku/headers/private/i2c/i2c.h" "$out/src"
for folder in rest/$input/hid_shared kernel/$input/hid_shared \
		kernel/$input/i2c_hid rest/$kernel/busses/i2c/pch; do
	cp "$root/distro/$folder"/* "$out/src"
done
cp "$root"/scripts/i2c-host/*.cpp "$out/src"
rm "$out/src/DeviceList.h"

# The stand-ins of the touch tests, without the ones that this test has real.
cp -r "$root/scripts/touch-host" "$out/touch"
rm "$out/touch/Driver.h" "$out/touch/HIDDevice.h"

for test in i2c_controller_test i2c_hid_test; do
	g++ -std=c++17 -Wall -Wno-unused -Wno-address-of-packed-member \
		-Wno-sign-compare -Wno-format -g -fsanitize=address,undefined \
		-I"$out/src" -I"$root/scripts/i2c-host" -I"$out/touch" \
		-idirafter "$root/distro/game/headers/private/device" \
		-idirafter "$haiku/headers/private/drivers" \
		-idirafter "$haiku/headers/os/drivers" \
		-idirafter "$haiku/headers/private/input" \
		-idirafter "$haiku/headers/private/interface" \
		-o "$out/$test" "$out/src/$test.cpp"
	"$out/$test"
done
