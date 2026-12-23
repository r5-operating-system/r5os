#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Go to the build folder of the Haiku tree to run jam there, under the
# tree's own path:
#
#   . scripts/haiku-build-dir.sh
#   r5_enter_haiku_build_dir <haiku tree> || exit 1
#
# haiku/ in a worktree is a link to the shared tree. jam puts the path it
# runs in into the build tools: the folder where they look for their
# libraries (RUNPATH, build/jam/BuildSetup) and, in libpackage_build.so, the
# license folder (src/build/libpackage/Jamfile). Run through the link, that
# was the worktree's path, and the tools stopped working when the worktree
# was removed (#5437). "cd -P" gives jam the path that stays.
#
# Tools an earlier build left with another path are removed, so jam links
# them again. After one build there are none. Call this under the build lock.
r5_enter_haiku_build_dir() {
	cd -P "$1/generated.x86_64" || return 1
	[[ -d objects/linux ]] || return 0
	local file stale=()
	while IFS= read -r -d '' file; do
		grep -q -a -F "$PWD/objects/linux/lib" "$file" || stale+=("$file")
	done < <(find objects/linux -type f -perm -u+x \
		-exec grep -l -Z -a -F /objects/linux/lib {} +)
	while IFS= read -r -d '' file; do
		grep -q -a -F "$PWD/../data/system/data" "$file" || stale+=("$file")
	done < <(find objects/linux -path '*/libpackage/PackageWriterImpl.o' -print0)
	if [[ ${#stale[@]} -ne 0 ]]; then
		echo "build tools with the path of another folder, made again:" \
			"${#stale[@]}"
		rm -f "${stale[@]}"
	fi
}
