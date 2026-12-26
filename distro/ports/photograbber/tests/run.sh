#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# The camera protocol (Ptp.cpp) and the names of files (Photo.cpp), on the
# build computer, with AddressSanitizer and UBSan.
# Run in WSL. The last line is "ptp_test: ok" when all passed.
set -eu
cd "$(dirname "$0")/.."
out="$(mktemp)"
trap 'rm -f "$out"' EXIT
g++ -std=c++17 -fsanitize=address,undefined -fno-sanitize-recover=all \
	-fno-omit-frame-pointer -g -O1 -Wall -Wextra -I src \
	tests/ptp_test.cpp -o "$out"
"$out"
