#!/bin/sh
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# STAB_ROOT of the test of the Linux layer (distro/graphics/linux-layer) in
# R5's own kernel. Runs as root. In WSL, with an image of the same tree:
#
#   scripts/check-linux-layer-haiku.sh -o TESTS
#   STAB_ROOT=scripts/linux-layer-root.sh STAB_GUEST=scripts/linux-layer-guest.sh \
#   STAB_DRIVERS=linux_layer_test STAB_FILES=linux_layer_run \
#   STAB_DEVICES=edu,dma_mask=0xffffffff \
#   scripts/qemu-stability-tests.py IMAGE OUT TESTS
#
# Every line for the host starts with "stab:". A line with FAIL is a failure.
say() { echo "stab: $*" > /dev/dprintf 2> /dev/null; }

# The desktop first: the tests share the memory with a working session.
tries=0
while ! ps | grep -q '/Deskbar$\|/Deskbar ' && [ $tries -lt 300 ]; do
	sleep 1
	tries=$((tries + 1))
done
sleep 10

# The files of test_firmware(), in the place of /boot/system.
FILES=/tmp/linux_layer_test
mkdir -p $FILES/data/firmware/i915/bad.bin \
	$FILES/non-packaged/data/firmware/i915
printf 'of the system' > $FILES/data/firmware/i915/both.bin
printf 'own' > $FILES/non-packaged/data/firmware/i915/both.bin
printf 'one' > $FILES/data/firmware/i915/one.bin
printf 'secret' > $FILES/data/secret
: > $FILES/data/firmware/i915/empty.bin

RUN=/boot/home/users/user/stabtests/linux_layer_run
before=$(sysinfo -mem 2> /dev/null | head -1)
ls /dev/misc > /dev/null
# The driver logs the memory after each part of each of the three rounds. A
# leak makes the third round lose as much as the second. 0 is before the
# tests and 4 after the program is gone.
$RUN memory 0
out=$($RUN 20 2>&1)
status=$?
sleep 5
$RUN memory 4
if [ $status = 0 ] && [ "$out" = passed ]; then
	say "linux layer passed"
else
	say "linux layer FAIL $status: $out"
fi
# The numbers are for a reader: the rest of the system uses memory, too.
say "linux layer memory before: $before"
say "linux layer memory after: $(sysinfo -mem 2> /dev/null | head -1)"
say "done"
