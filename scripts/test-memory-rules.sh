#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Host unit test of the rules of R5 Memory (docs/design/PAIRS.md, "Tests"):
# distro/apps/memory/tests/memory_rules_test.cpp with MemoryPlay.cpp,
# the shared step to a display scale (distro/apps/doubles/GlassQuad.cpp) and
# the Game Kit's clock text (distro/game/lib/GameTime.cpp), built with
# AddressSanitizer and UBSan. Run it in WSL. Its last line is
# "memory_rules_test: ok" when all passed.
set -eu
cd "$(dirname "$0")/.."
out=/tmp/memory-rules-test-$$
g++ -std=c++17 -fsanitize=address,undefined -fno-sanitize-recover=all \
	-fno-omit-frame-pointer -g -O1 -Wall -Wextra \
	-I distro/apps/memory -I distro/apps/doubles -I distro/game/lib \
	distro/apps/memory/tests/memory_rules_test.cpp \
	distro/apps/memory/MemoryPlay.cpp \
	distro/apps/doubles/GlassQuad.cpp \
	distro/game/lib/GameTime.cpp -o "$out"
status=0
"$out" || status=$?
rm -f "$out"
exit "$status"
