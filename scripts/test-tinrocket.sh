#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Host tests of Tin Rocket (docs/design/TIN-ROCKET.md, "Tests"), built with
# AddressSanitizer and UBSan: reading the game files, damaged ones too, and
# the rules. All files and maps in them are made up; the tests need no copy
# of the game. Run it in WSL. Its last line is "test-tinrocket: ok" when all
# passed.
set -eu
cd "$(dirname "$0")/../distro/apps/tinrocket"
out=$(mktemp -d /tmp/tinrocket-tests-XXXXXX)
trap 'rm -rf "$out"' EXIT
# Everything that does not need the system: the files the program shares
# with these tests.
sources="Actor Canvas Creatures Field Game GameFiles GameTypes HeroMoves
	LevelMap LevelPlay MapPlay PictureSet ProgramFile Shots StubInstructions
	StubMachine ToneMixer ToneSet Unpack tests/MadeUpFiles
	tests/tinrocket_files_test tests/tinrocket_rules_test"
for source in $sources; do
	echo "$source"
done | xargs -P "$(nproc)" -I{} sh -c 'g++ -std=c++17 \
	-fsanitize=address,undefined -fno-sanitize-recover=all \
	-fno-omit-frame-pointer -g -O1 -Wall -Wextra -I . -I tests \
	-c "$1.cpp" -o "$2/$(basename "$1").o"' sh {} "$out"
for test in files rules; do
	mkdir "$out/$test"
	mv "$out/tinrocket_${test}_test.o" "$out/$test/"
done
for test in files rules; do
	g++ -fsanitize=address,undefined "$out"/*.o "$out/$test"/*.o \
		-o "$out/$test/run"
done
# The two next to each other.
"$out/files/run" &
files=$!
status=0
"$out/rules/run" || status=$?
wait "$files" || status=$?
[ "$status" = 0 ] || exit "$status"
echo "test-tinrocket: ok"
