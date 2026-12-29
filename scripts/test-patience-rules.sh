#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Host unit test of the Klondike rules of R5 Patience (docs/design/
# PATIENCE.md, "Tests"): distro/apps/patience/tests/klondike_rules_test.cpp
# with Klondike.cpp, built with AddressSanitizer and UBSan. Run it in WSL.
# Its last line is "klondike_rules_test: ok" when all passed.
set -eu
cd "$(dirname "$0")/.."
out=/tmp/klondike-rules-test-$$
g++ -std=c++17 -fsanitize=address,undefined -fno-sanitize-recover=all \
	-fno-omit-frame-pointer -g -O1 -Wall -Wextra \
	-I distro/apps/patience \
	distro/apps/patience/tests/klondike_rules_test.cpp \
	distro/apps/patience/Klondike.cpp -o "$out"
status=0
"$out" || status=$?
rm -f "$out"
exit "$status"
