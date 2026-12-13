#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Writes the files of scripts/iso-guest.sh (#4977) into OUTDIR (WSL):
#   iso-test-tool  scripts/iso-test-tool.c, cross-built for R5 (x86_64);
#   iso-test.iso   an ISO 9660 image with Rock Ridge, made with xorriso,
#                  volume name R5ISOTEST. Every file in it is owned by root
#                  (uid 0, gid 0) and readable by everyone:
#                    readme.txt          "hello from the iso"
#                    folder/inner.txt    "inner"
#                    rootshell           iso-test-tool, mode 4755 (setuid root)
#                    rootscript.sh       "#!/bin/sh" + "id -u", mode 4755
#
# Usage: scripts/make-iso-test.sh OUTDIR
set -eu

OUT="${1:?usage: make-iso-test.sh OUTDIR}"
HAIKU="${HAIKU:-/home/nickr/r5os/haiku}"
WIN="$(cd "$(dirname "$0")/.." && pwd)"
CC="$HAIKU/generated.x86_64/cross-tools-x86_64/bin/x86_64-unknown-haiku-gcc"

command -v xorriso > /dev/null || { echo "xorriso is missing"; exit 1; }
mkdir -p "$OUT"
"$CC" -O2 -Wall -o "$OUT/iso-test-tool" "$WIN/scripts/iso-test-tool.c"

tree="$(mktemp -d)"
trap 'rm -rf "$tree"' EXIT
mkdir "$tree/folder"
echo "hello from the iso" > "$tree/readme.txt"
echo "inner" > "$tree/folder/inner.txt"
cp "$OUT/iso-test-tool" "$tree/rootshell"
printf '#!/bin/sh\nid -u\n' > "$tree/rootscript.sh"

rm -f "$OUT/iso-test.iso"
xorriso -outdev "$OUT/iso-test.iso" -volid R5ISOTEST -rockridge on \
	-map "$tree" / \
	-chown_r 0 / -- -chgrp_r 0 / -- \
	-chmod_r 0755 / -- \
	-chmod 0644 /readme.txt /folder/inner.txt -- \
	-chmod 04755 /rootshell /rootscript.sh -- \
	-commit
xorriso -indev "$OUT/iso-test.iso" -find / -exec lsdl -- 2> /dev/null
echo "wrote $OUT/iso-test-tool and $OUT/iso-test.iso"
