#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Host unit test of the helper logic of R5 Sudoku (docs/design/SUDOKU.md):
# distro/desktop/src/apps/sudoku/tests/sudoku_play_test.cpp with SudokuPlay.cpp,
# built with AddressSanitizer and UBSan. Run it in WSL. Its last line is
# "sudoku_play_test: ok" when all passed.
set -eu
cd "$(dirname "$0")/.."
out=/tmp/sudoku-play-test-$$
g++ -std=c++17 -fsanitize=address,undefined -fno-sanitize-recover=all \
	-fno-omit-frame-pointer -g -O1 -Wall -Wextra \
	-I distro/desktop/src/apps/sudoku -I distro/apps/doubles \
	distro/desktop/src/apps/sudoku/tests/sudoku_play_test.cpp \
	distro/desktop/src/apps/sudoku/SudokuPlay.cpp \
	distro/apps/doubles/GlassQuad.cpp -o "$out"
status=0
"$out" || status=$?
rm -f "$out"
exit "$status"
