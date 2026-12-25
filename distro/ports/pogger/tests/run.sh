#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# What Pogger reads in a feed (FeedParser.cpp) and the text of an article
# (Sendan's HtmlToText.cpp), on the build computer, with AddressSanitizer and
# UBSan.
# Run in WSL. The last lines are "feed_parser_test: ok" and
# "html_to_text_test: ok" when all passed.
set -eu
cd "$(dirname "$0")/.."
out="$(mktemp)"
trap 'rm -f "$out"' EXIT
g++ -std=c++17 -fsanitize=address,undefined -fno-sanitize-recover=all \
	-fno-omit-frame-pointer -g -O1 -Wall -Wextra -I src \
	-I ../../third_party/pugixml tests/feed_parser_test.cpp -o "$out"
"$out"
g++ -std=c++17 -fsanitize=address,undefined -fno-sanitize-recover=all \
	-fno-omit-frame-pointer -g -O1 -Wall -Wextra -Wno-unused-function \
	-I tests/host -I ../../apps/sendan tests/html_to_text_test.cpp -o "$out"
"$out"
