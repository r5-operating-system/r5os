#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Host tests of Red Rocks (docs/design/RED-ROCKS.md, "Tests"): the engine
# without the system, with files that the tests make themselves. Built with
# AddressSanitizer and UBSan. Run it in WSL. The last lines are
# "files_test: ok" and "play_test: ok" when all passed.
set -eu
cd "$(dirname "$0")/../distro/apps/redrocks"
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
export out
printf '%s\n' engine/*.cpp tests/*.cpp | xargs -P "$(nproc)" -I{} sh -c '
	g++ -std=c++17 -fsanitize=address,undefined -fno-sanitize-recover=all \
		-fno-omit-frame-pointer -g -O1 -Wall -Wextra -I engine -c {} \
		-o "$out/$(basename {} .cpp).o"'
status=0
for test in files_test play_test; do
	objects=$(ls "$out"/*.o | grep -v '_test\.o$')
	g++ -fsanitize=address,undefined "$out/$test.o" $objects -o "$out/$test"
	"$out/$test" || status=$?
done
exit "$status"
