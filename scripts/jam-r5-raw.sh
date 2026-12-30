#!/usr/bin/env bash
set -uo pipefail
WIN="$(cd "$(dirname "$0")/.." && pwd)"
HAIKU="$WIN/haiku"
# One build at a time in the shared WSL tree (build-lock.sh).
. "$WIN/scripts/build-lock.sh"
export PATH="/usr/bin:/bin:$HOME/bin:$PATH"

"$WIN/scripts/pin-mesa-packages.sh" || exit 1
for name in check.sh m8-run m8-boot2 m8-show; do
	sh -n "$WIN/distro/graphics/boot/$name" || exit 1
	echo "sh -n $name"
done

ver="$(sed -n '/^[[:space:]]*[^#[:space:]]/p' "$WIN/distro/VERSION" | head -1 | tr -d '\r' | tr -d '[:space:]')"
build="$(sed -n '/^[[:space:]]*[^#[:space:]]/p' "$WIN/distro/BUILD" | head -1 | tr -d '\r' | tr -d '[:space:]')"
stamp="$(TZ=Europe/Amsterdam date '+%-d %b %Y, %H:%M')"
rev="r5-${build}-${ver}"  # as scripts/r5-version.sh --revision
tr -d '\r' < "$WIN/distro/UserBuildConfig" | sed "s/^HAIKU_REVISION = .*/HAIKU_REVISION = ${rev} ;/" > "$HAIKU/build/jam/UserBuildConfig"
mkdir -p "$HAIKU/generated.x86_64/build" "$HAIKU/headers/private/system"
# Write a file only when its content differs, so jam does not see a new
# time (#4968). haiku-revision is an input of every package's
# -package-info: rewriting it remade all 10 system packages and the image
# on every build. jam gets HAIKU_REVISION below, so it takes
# DetermineHaikuRevision2, which does not depend on the tree's .git/index.
r5_write_if_changed() {
	local tmp
	tmp="$(mktemp)"
	cat > "$tmp"
	if cmp -s "$tmp" "$1" 2>/dev/null; then
		rm -f "$tmp"
		return 1
	fi
	mv -f "$tmp" "$1"
	chmod 644 "$1"
	return 0
}
printf '%s\n' "$rev" | r5_write_if_changed "$HAIKU/generated.x86_64/build/haiku-revision" || true
printf '%s\n' \
	'#ifndef R5_OS_VERSION_H' \
	'#define R5_OS_VERSION_H' \
	"#define R5_OS_VERSION \"${ver}\"" \
	"#define R5_OS_BUILD ${build}" \
	'#endif' | r5_write_if_changed "$HAIKU/headers/private/system/r5_os_version.h" || true
# The build date is a data file the image puts in
# /boot/system/non-packaged/data/r5/build-date (distro/UserBuildConfig);
# Settings > Information reads it. In the header it changed every minute
# and compiled five programs again on every build (#4968, owner 12 Dec
# 2026). Only the image takes the new file.
printf '%s\n' "$stamp" > "$HAIKU/generated.x86_64/build/r5-build-date"
rm -f "$HAIKU/generated.x86_64/build/last-built-revision"

# About bakes What's new into a resource. The resource rule follows
# AboutSystem.rdef, not the text file, so touch the rdef after a copy that
# changed the text, and only then (#4968).
if sed 's/\r$//' "$WIN/distro/WHATSNEW" \
		| r5_write_if_changed "$HAIKU/src/apps/aboutsystem/r5_whatsnew.txt"; then
	touch "$HAIKU/src/apps/aboutsystem/AboutSystem.rdef"
fi

. "$WIN/scripts/haiku-build-dir.sh"
r5_enter_haiku_build_dir "$HAIKU" || exit 1
# One job per core; R5_JAM_JOBS overrides it (for example 1 to read an error).
jobs="${R5_JAM_JOBS:-$(nproc)}"
profile="@r5-raw"
kdebug_level=0
extra=()
for arg in "$@"; do
	case "$arg" in
		--debug|@r5-debug)
			profile="@r5-debug"
			kdebug_level=2
			;;
		@r5-*)
			profile="$arg"
			;;
		*)
			extra+=("$arg")
			;;
	esac
done
if [[ "${R5_KERNEL_DEBUG:-0}" == "1" ]]; then
	kdebug_level=2
fi
kdebug_hdr="$HAIKU/build/config_headers/r5_kdebug_level.h"
tmp_kdebug="$(mktemp)"
printf '#define KDEBUG_LEVEL %s\n' "$kdebug_level" > "$tmp_kdebug"
if ! cmp -s "$tmp_kdebug" "$kdebug_hdr" 2>/dev/null; then
	mv "$tmp_kdebug" "$kdebug_hdr"
else
	rm -f "$tmp_kdebug"
fi
# Record the tree as jam sees it, after the files written above: the next
# apply checks the tree against this record (tree-owner.sh begin).
bash "$WIN/scripts/tree-owner.sh" seal "$WIN" || exit 1
echo "jam jobs=$jobs profile=$profile kdebug_level=$kdebug_level extra=${extra[*]:-}"
jam -q -j"$jobs" -sHAIKU_REVISION="$rev" "$profile" "${extra[@]}"
jam_exit=$?
echo jam_exit=$jam_exit
if [[ "$jam_exit" -eq 0 ]]; then
	# The image this jam made: the profile names it. A jam with an extra
	# target builds no image, so there is nothing to check.
	if [[ ${#extra[@]} -ne 0 ]]; then
		echo "mesa check skipped: jam target ${extra[*]}, no image built"
	elif ! "$WIN/scripts/install-mesa-packages.sh" "$profile"; then
		echo mesa_exit=1
		exit 1
	fi
	echo mesa_exit=0
	# R5 must know its own loader (#5930).
	if [[ ${#extra[@]} -eq 0 ]] \
			&& ! python3 "$WIN/scripts/check-loader-mark.py"; then
		echo loader_mark_exit=1
		exit 1
	fi
	# An interrupt saves only the x87 and SSE registers (#6451).
	if [[ ${#extra[@]} -eq 0 ]] \
			&& ! HAIKU="$HAIKU" bash "$WIN/scripts/check-kernel-avx.sh"; then
		echo kernel_avx_exit=1
		exit 1
	fi
fi
exit "$jam_exit"
