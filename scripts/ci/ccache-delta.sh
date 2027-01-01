#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# A pull request keeps only its own ccache entries, not a second copy of
# main's (docs/design/CI-COMPILE.md, "Caches"):
#
#   ccache-delta.sh mark <ccache dir> <list>       after main's cache is restored
#   ccache-delta.sh merge <delta dir> <ccache dir> put the pull request's own back
#   ccache-delta.sh take <ccache dir> <list> <delta dir>
#                                                  after the build: what main's
#                                                  cache did not have
set -euo pipefail
case "${1:-}" in
mark)
	mkdir -p "$2"
	(cd "$2" && find . -type f | LC_ALL=C sort) > "$3"
	echo "ccache-delta: main's cache has $(wc -l < "$3") files"
	;;
merge)
	if [[ -d "$2" ]] && [[ -n "$(ls -A "$2")" ]]; then
		mkdir -p "$3"
		cp -a "$2/." "$3/"
		echo "ccache-delta: $(find "$2" -type f | wc -l) files of this pull request put back"
	fi
	;;
take)
	rm -rf "$4"
	mkdir -p "$4"
	(cd "$2" && find . -type f | LC_ALL=C sort) \
		| LC_ALL=C comm -13 "$3" - \
		| grep -v -E '(^|/)(stats|stats\.lock|.*\.lock|CACHEDIR\.TAG)$' \
		> "$4.list" || true
	(cd "$2" && tar -cf - -T "$4.list") | (cd "$4" && tar -xf -)
	echo "ccache-delta: $(wc -l < "$4.list") files new in this pull request" \
		"($(du -sh "$4" | cut -f1))"
	rm -f "$4.list"
	;;
*)
	echo "usage: $0 mark|merge|take ..." >&2
	exit 2
	;;
esac
