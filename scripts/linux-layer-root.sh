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
# That is three rounds of all tests, under six minutes. Two small files in
# TESTS choose something else, when STAB_FILES names them, too:
#   STAB_FILES="linux_layer_run linux_layer_repeat"   after the rounds each part
#       again on its own, to find a leak: 17 minutes
#   STAB_FILES="linux_layer_run linux_layer_buffers"  no rounds, only what
#       buffers in a program's memory leave, in one program and in ten
#
# Every line for the host starts with "stab:". A line with FAIL is a failure.
say() { echo "stab: $*" > /dev/dprintf 2> /dev/null; }

FOLDER=/boot/home/users/user/stabtests
RUN=$FOLDER/linux_layer_run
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
if [ ! -e /tmp/linux_layer_desktop ]; then
	say "linux layer FAIL no desktop after $tries seconds, so no test ran"
	say "done"
	exit 1
fi
say "$($RUN quiet 15 2>&1 && echo nothing starts any more)"
$RUN programs

# A program that has a buffer at a new address needs a new page table there, and
# the kernel keeps it until the program ends. "areas" shows that without the
# layer, the rest with it: "free" has to come back when the program is gone. What
# the layer keeps for good comes with the first program that uses it.
if [ -e $FOLDER/linux_layer_buffers ]; then
	bad=0
	step() {
		text=$1
		shift
		out=$($RUN "$@" 2>&1)
		if [ $? != 0 ] || [ "$out" != passed ]; then
			say "linux layer FAIL $text: $out"
			bad=1
		fi
		sleep 1
		$RUN memory 0 "mark: $text is gone"
		$RUN programs
	}
	$RUN memory 0 "mark: the start"
	step "the program with areas" tables 20000
	step "the program with all tests" buffers all 3
	step "the program with ten rounds" buffers often 10
	for i in 1 2 3 4 5 6 7 8 9 10; do
		step "program $i of ten" buffers often 1
	done
	step "the last program" buffers often 1 last
	[ $bad = 0 ] && say "linux layer passed"
	say "done"
	exit
fi
repeats=0
[ -e $FOLDER/linux_layer_repeat ] && repeats=100

# The files of test_firmware(), in the place of /boot/system.
FILES=/tmp/linux_layer_test
mkdir -p $FILES/data/firmware/i915/bad.bin \
	$FILES/non-packaged/data/firmware/i915
printf 'of the system' > $FILES/data/firmware/i915/both.bin
printf 'own' > $FILES/non-packaged/data/firmware/i915/both.bin
printf 'one' > $FILES/data/firmware/i915/one.bin
printf 'one' > $FILES/data/firmware/i915/stranger.bin
printf 'own' > $FILES/data/firmware/i915/old.bin
printf 'older' > $FILES/non-packaged/data/firmware/i915/old.bin
printf 'other' > $FILES/data/firmware/i915/other.bin
printf 'secret' > $FILES/data/secret
: > $FILES/data/firmware/i915/empty.bin

before=$(sysinfo -mem 2> /dev/null | head -1)
# The driver logs the memory after each part of each of the three rounds. 0 is
# before the tests and 4 after the program is gone. With linux_layer_repeat each
# part then runs on its own, in three stretches of the same length ("again:"), at
# most 100 times each. The kernel's heap gives back what it can before each of
# those lines, so a leak makes "heap" or "stacks" grow with every stretch.
$RUN memory 0
out=$($RUN 20 $repeats 2>&1)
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
