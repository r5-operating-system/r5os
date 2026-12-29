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
#   STAB_DEADLINE=1800 scripts/qemu-stability-tests.py IMAGE OUT TESTS
#   python3 scripts/linux-layer-memory.py OUT/serial.log
#
# Every line for the host starts with "stab:". A line with FAIL is a failure.
say() { echo "stab: $*" > /dev/dprintf 2> /dev/null; }

RUN=/boot/home/users/user/stabtests/linux_layer_run
ls /dev/misc > /dev/null
$RUN programs

# The desktop first: the tests share the memory with a working session. That
# there is a Deskbar is not enough: on 29 Dec 2026 Tracker started in the middle
# of the first round, and its memory looked like that of a test.
# scripts/linux-layer-guest.sh makes the file. Then wait until nothing starts
# any more; the log shows meanwhile what the desktop takes without a test.
tries=0
while [ ! -e /tmp/linux_layer_desktop ] && [ $tries -lt 300 ]; do
	sleep 1
	tries=$((tries + 1))
done
[ -e /tmp/linux_layer_desktop ] || say "no desktop after $tries seconds"
say "$($RUN quiet 15 2>&1 && echo the desktop is ready)"
$RUN programs

# The files of test_firmware(), in the place of /boot/system.
FILES=/tmp/linux_layer_test
mkdir -p $FILES/data/firmware/i915/bad.bin \
	$FILES/non-packaged/data/firmware/i915
printf 'of the system' > $FILES/data/firmware/i915/both.bin
printf 'own' > $FILES/non-packaged/data/firmware/i915/both.bin
printf 'one' > $FILES/data/firmware/i915/one.bin
printf 'secret' > $FILES/data/secret
: > $FILES/data/firmware/i915/empty.bin

before=$(sysinfo -mem 2> /dev/null | head -1)
# The driver logs the memory after each part of each of the three rounds. 0 is
# before the tests and 4 after the program is gone. After the rounds each part
# runs on its own, in three stretches of the same length ("again:"), at most 100
# times each. The kernel's heap gives back what it can before each of those
# lines, so a leak makes "heap" or "stacks" grow with every stretch.
$RUN memory 0
out=$($RUN 20 100 2>&1)
status=$?
sleep 5
$RUN memory 4
$RUN programs
if [ $status = 0 ] && [ "$out" = passed ]; then
	say "linux layer passed"
else
	say "linux layer FAIL $status: $out"
fi
# The numbers are for a reader: the rest of the system uses memory, too.
say "linux layer memory before: $before"
say "linux layer memory after: $(sysinfo -mem 2> /dev/null | head -1)"
say "done"
