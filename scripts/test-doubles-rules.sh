#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Host unit test of the rules of Doubles (docs/design/DOUBLES.md, "Tests"):
# distro/apps/doubles/tests/doubles_rules_test.cpp with Board.cpp and
# GlassQuad.cpp (the board at a display scale), built with AddressSanitizer and UBSan. Run it in WSL. Its last line is
# "doubles_rules_test: ok" when all passed.
set -eu
cd "$(dirname "$0")/.."
out=/tmp/doubles-rules-test-$$
g++ -std=c++17 -fsanitize=address,undefined -fno-sanitize-recover=all \
	-fno-omit-frame-pointer -g -O1 -Wall -Wextra \
	-I distro/apps/doubles \
	distro/apps/doubles/tests/doubles_rules_test.cpp \
	distro/apps/doubles/Board.cpp \
	distro/apps/doubles/GlassQuad.cpp -o "$out"
status=0
"$out" || status=$?
rm -f "$out"
exit "$status"
