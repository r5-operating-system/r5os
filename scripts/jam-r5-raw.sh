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
printf '%s\n' "$rev" > "$HAIKU/generated.x86_64/build/haiku-revision"
printf '%s\n' \
	'#ifndef R5_OS_VERSION_H' \
	'#define R5_OS_VERSION_H' \
	"#define R5_OS_VERSION \"${ver}\"" \
	"#define R5_OS_BUILD ${build}" \
	"#define R5_OS_BUILD_DATE \"${stamp}\"" \
	'#endif' > "$HAIKU/headers/private/system/r5_os_version.h"
rm -f "$HAIKU/generated.x86_64/build/last-built-revision"

# About bakes What's new into a resource. The resource rule follows
# AboutSystem.rdef, not the text file, so touch the rdef after the copy.
sed 's/\r$//' "$WIN/distro/WHATSNEW" > "$HAIKU/src/apps/aboutsystem/r5_whatsnew.txt"
touch "$HAIKU/src/apps/aboutsystem/AboutSystem.rdef"

cd "$HAIKU/generated.x86_64"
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
jam -q -j"$jobs" "$profile" "${extra[@]}"
jam_exit=$?
echo jam_exit=$jam_exit
if [[ "$jam_exit" -eq 0 ]]; then
	if ! "$WIN/scripts/install-mesa-packages.sh"; then
		echo mesa_exit=1
		exit 1
	fi
	echo mesa_exit=0
fi
exit "$jam_exit"
