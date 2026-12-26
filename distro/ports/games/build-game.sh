#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Build one game of R5's store, or all seven:
#   build-game.sh flood | hexvexed | nonogram | peggy | rockfall | snake |
#                 untangle | all
# What each comes from: README.md beside this script. Licences:
# docs/LICENSING.md, "Seven small games".
#
# Run in WSL after a Haiku build that has this repository's libr5ui (it links
# the built libraries). Output: distro/packages/x86_64/<game>-<ver>-<rev>
# -x86_64.hpkg and, for the three puzzles, the source archive beside it.
# Publishing follows distro/packages/README.md and needs the owner's OK.
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../../.." && pwd)"
HAIKU=${HAIKU:-$HOME/r5os/haiku}
SRCROOT=${SRCROOT:-$HOME/r5os/games-build}
OUT_DIR=${OUT_DIR:-$ROOT/distro/packages/x86_64}

GAME=${1:-}
if [[ "$GAME" == all ]]; then
	for game in flood hexvexed nonogram peggy rockfall snake untangle; do
		HERE="$HERE" bash "$0" "$game"
	done
	exit 0
fi

# shellcheck source=distro/ports/games/games.ref
. <(tr -d '\r' < "$HERE/games.ref")

REV=1
# The first R5 build whose libr5ui has BAboutPanel::SetVersionNote().
HAIKU_REQUIRES='haiku >= r1~beta6_r5_10121'

PUZZLE=
	# the file of the puzzle collection
COPYRIGHTS=
case "$GAME" in
	flood)
		NAME=Flood VER=1.0 SIGNATURE=x-vnd.r5-Flood PUZZLE=flood
		SUMMARY="Give the whole field one color"
		DESCRIPTION="The area in the corner takes the color of any square that you click, and the squares of that color beside it join in. Give the whole field one color before your moves are used up."
		;;
	hexvexed)
		NAME=HexVexed VER=$HEXVEXED_VERSION.r5.1 SIGNATURE=x-vnd.wgp-HexVexed
		SUMMARY="Lay the tiles so that the numbers match"
		DESCRIPTION="Every tile has six sides with a number on each. Lay them in the grid so that all numbers side by side are the same. There are grids from 3 by 3 to 7 by 7."
		COPYRIGHTS='	"2007-2018 HaikuArchives"'
		URL=$HEXVEXED_URL
		;;
	nonogram)
		NAME=Nonogram VER=1.0 SIGNATURE=x-vnd.r5-Nonogram PUZZLE=pattern
		SUMMARY="Find the full squares with the numbers"
		DESCRIPTION="The numbers beside every row and column say how many full squares are in a group, in that order. Find out which squares are full. There are fields from 10 by 10 to 20 by 20."
		;;
	peggy)
		NAME=Peggy VER=$PEGGY_VERSION.r5.1 SIGNATURE=x-vnd.BlueSky-Peggy
		SUMMARY="Find the hidden row of colors"
		DESCRIPTION="Four colors are hidden. You have nine turns to find them, and after every turn you see how many are right."
		COPYRIGHTS='	"2021 Andi Machovec"'
		URL=$PEGGY_URL
		;;
	rockfall)
		NAME=Rockfall VER=1.0 SIGNATURE=x-vnd.r5-Rockfall
		SUMMARY="Break the rocks before they hit your ship"
		DESCRIPTION="Turn your ship, push it forward and shoot the rocks. Large ones break into smaller ones, and every wave has more of them."
		COPYRIGHTS='	"2024 Tsotchke"'
		URL=$ROCKFALL_URL
		;;
	snake)
		NAME=Snake VER=1.0 SIGNATURE=x-vnd.r5-Snake
		SUMMARY="Eat the eggs, and do not bite yourself"
		DESCRIPTION="The snake grows with every egg. It may leave the field on one side and comes back on the other. There are three speeds, each with its own high scores."
		COPYRIGHTS='	"2022 Alexey Kutepov"'
		URL=$SNAKE_URL
		;;
	untangle)
		NAME=Untangle VER=1.0 SIGNATURE=x-vnd.r5-Untangle PUZZLE=untangle
		SUMMARY="Move the points until no lines cross"
		DESCRIPTION="Points are connected by lines, all in a tangle. Drag the points until no line crosses another one. There is always a way."
		;;
	*)
		echo "usage: $0 flood|hexvexed|nonogram|peggy|rockfall|snake|untangle|all" >&2
		exit 1
		;;
esac
if [[ -n "$PUZZLE" ]]; then
	COPYRIGHTS="	\"2004-2024 Simon Tatham and others\""
	URL=https://www.chiark.greenend.org.uk/~sgtatham/puzzles/
fi

# Shared by R5's games, compiled in (distro/apps/patience/Jamfile)
SHARED="Atlas BestTimesCard ControllerInput GameClock GameSettings
	GlassBoardView GlassQuad GlassTiles ScoreView VulkanRenderer"
# What the program of the collection needs beside the puzzle itself; nullfe.c
# is its own front end that draws nothing
PUZZLE_CORE="dsf malloc misc nullfe random sort tree234"
# libvulkan itself is opened at run time (distro/apps/doubles/Jamfile)
VULKAN=${VULKAN:-$HOME/r5os/mesa-build/vulkan-headers-r5/install/include}

GEN="$HAIKU/generated.x86_64"
CROSS="$GEN/cross-tools-x86_64"
CC="$CROSS/bin/x86_64-unknown-haiku-gcc"
CXX="$CROSS/bin/x86_64-unknown-haiku-g++"
STRIP="$CROSS/bin/x86_64-unknown-haiku-strip"
READELF="$CROSS/bin/x86_64-unknown-haiku-readelf"
TOOLS="$GEN/objects/linux/x86_64/release/tools"
PKG="$TOOLS/package/package"
RC="$TOOLS/rc/rc"
XRES="$TOOLS/xres"
MIMESET="$TOOLS/mimeset"
COLLECT="$TOOLS/locale/collectcatkeys"
LINK="$TOOLS/locale/linkcatkeys"
MIMEDB="$GEN/objects/common/data/mime_db/mime_db"
REL="$GEN/objects/haiku/x86_64/release"
export LD_LIBRARY_PATH="$GEN/objects/linux/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

for tool in "$CC" "$CXX" "$STRIP" "$READELF" "$PKG" "$RC" "$XRES" "$MIMESET" "$COLLECT" "$LINK"; do
	[[ -x "$tool" ]] || { echo "ERROR: missing $tool (build the Haiku tree first)" >&2; exit 1; }
done
for lib in "$REL/preferences/r5ui/libr5ui.so" "$REL/preferences/r5icons/libr5icons.so" \
		"$REL/preferences/r5game/libr5game.so" "$REL/kits/game/libgame.so" \
		"$REL/kits/locale/liblocalestub.a"; do
	[[ -e "$lib" ]] || { echo "ERROR: missing $lib (build the Haiku tree first)" >&2; exit 1; }
done
[[ -f "$VULKAN/vulkan/vulkan_r5.h" ]] || {
	echo "ERROR: missing $VULKAN/vulkan/vulkan_r5.h (build Mesa first)" >&2; exit 1; }

WORK="$SRCROOT/$GAME/work"
STAGE="$SRCROOT/$GAME/pkg"
OUT="$OUT_DIR/$GAME-${VER}-${REV}-x86_64.hpkg"
mkdir -p "$SRCROOT" "$OUT_DIR"
rm -rf "$WORK" "$STAGE"
mkdir -p "$WORK/src" "$WORK/shared" "$WORK/r5" "$WORK/obj" "$WORK/puzzles"

# --- source: the puzzle collection by its commit, R5's own files ---
if [[ -n "$PUZZLE" ]]; then
	CLONE="$SRCROOT/puzzles.git"
	if ! git -C "$CLONE" cat-file -e "$PUZZLES_COMMIT^{commit}" 2>/dev/null; then
		git init -q --bare "$CLONE"
		git -C "$CLONE" fetch -q --depth 1 "$PUZZLES_URL" "$PUZZLES_COMMIT"
	fi
	# Named by its commit, so git has checked every byte of it.
	ARCHIVE="$SRCROOT/puzzles-${PUZZLES_COMMIT:0:12}.tar.gz"
	git -C "$CLONE" archive --format=tar --prefix="puzzles/" "$PUZZLES_COMMIT" \
		| gzip -n > "$ARCHIVE"
	tar -xzf "$ARCHIVE" -C "$WORK/puzzles" --strip-components=1 --no-same-owner
fi
for f in "$HERE/$GAME"/*.{cpp,h,rdef} "$HERE"/common/*.{cpp,h}; do
	tr -d '\r' < "$f" > "$WORK/src/$(basename "$f")"
done
[[ -n "$PUZZLE" ]] || rm "$WORK/src/PuzzleMaker.cpp"
for name in $SHARED; do
	for f in "$ROOT/distro/apps/doubles/$name".{cpp,h}; do
		tr -d '\r' < "$f" > "$WORK/shared/$(basename "$f")"
	done
done
tr -d '\r' < "$ROOT/distro/apps/doubles/doubles_spv.h" > "$WORK/shared/doubles_spv.h"
# Copies of the public headers, so that no path of this computer is in the
# program.
cp "$ROOT"/distro/ui/*.h "$ROOT"/distro/icons/*.h "$ROOT"/distro/game/lib/*.h "$WORK/r5/"

# --- build ---
MAPS=(-ffile-prefix-map="$WORK/=" -ffile-prefix-map="$HAIKU/="
	-ffile-prefix-map="$VULKAN/=")
CXXFLAGS=(--sysroot="$CROSS/sysroot" -std=c++17 -O2 -Wall -Wextra -Werror
	-Wno-multichar -Wno-unused-parameter
	-DGAME_VERSION="\"$VER\"" -I"$WORK/src" -I"$WORK/shared" -I"$WORK/r5"
	-I"$HAIKU/headers/private/interface" -I"$HAIKU/headers/private/shared"
	-isystem "$WORK/puzzles" -isystem "$VULKAN" -DVK_USE_PLATFORM_VIEW_RFIVE
	"${MAPS[@]}")
export CC CXX WORK
printf '%s\n' "$WORK"/src/*.cpp "$WORK"/shared/*.cpp \
	| xargs -P "$(nproc)" -I{} bash -c \
		'"$CXX" "${@:2}" -c -o "$WORK/obj/$(basename "$1" .cpp).o" "$1"' _ {} "${CXXFLAGS[@]}"
if [[ -n "$PUZZLE" ]]; then
	for name in $PUZZLE $PUZZLE_CORE; do
		"$CC" --sysroot="$CROSS/sysroot" -std=gnu11 -O2 "${MAPS[@]}" \
			-c -o "$WORK/obj/puzzle-$name.o" "$WORK/puzzles/$name.c"
	done
fi

LIBDIRS=()
for dir in preferences/r5ui preferences/r5icons preferences/r5game kits/tracker \
		kits/interface kits/game kits/locale kits system/libroot; do
	LIBDIRS+=(-L"$REL/$dir" -Wl,-rpath-link,"$REL/$dir")
done
mkdir -p "$STAGE/apps" "$STAGE/data/deskbar/menu/Applications" \
	"$STAGE/data/licenses" "$STAGE/data/locale/catalogs/$SIGNATURE" \
	"$STAGE/documentation/packages/$GAME"
APP="$STAGE/apps/$NAME"
"$CXX" --sysroot="$CROSS/sysroot" -Wl,--no-undefined "${LIBDIRS[@]}" \
	-o "$APP" "$WORK"/obj/*.o \
	-lr5ui -lr5icons -lr5game -lgame -llocalestub -lbe
"$STRIP" "$APP"

# --- the resources ---
"$RC" -o "$WORK/$NAME.rsrc" "$WORK"/src/*.rdef
"$XRES" -o "$APP" "$WORK/$NAME.rsrc"
"$MIMESET" --mimedb "$MIMEDB" -f "$APP"
ln -s "../../../../apps/$NAME" "$STAGE/data/deskbar/menu/Applications/$NAME"

# --- the translations ---
# -P: collectcatkeys does not read past the line marks of a preprocessor
"$CXX" "${CXXFLAGS[@]}" -DB_COLLECTING_CATKEYS -E -P "$WORK"/src/*.cpp > "$WORK/texts.pre"
"$COLLECT" -s "$SIGNATURE" -w -o "$WORK/en.catkeys" "$WORK/texts.pre"
(( $(wc -l < "$WORK/en.catkeys") > 15 )) || { echo "ERROR: the texts were not found" >&2; exit 1; }
mkdir "$WORK/none" "$WORK/locales"
	# none of the seven had translations that fit these texts
for language in de fr nl; do
	cat "$HERE/common/locales/$language.tsv" "$HERE/$GAME/locales/$language.tsv" \
		> "$WORK/locales/$language.tsv"
done
python3 -I "$ROOT/distro/ports/bemines/make-catalogs.py" "$WORK/en.catkeys" \
	"$WORK/none" "$WORK/locales" "$WORK/catkeys"
for keys in "$WORK"/catkeys/*.catkeys; do
	language="$(basename "$keys" .catkeys)"
	"$LINK" "$keys" -l "$language" -s "$SIGNATURE" \
		-o "$STAGE/data/locale/catalogs/$SIGNATURE/$language.catalog"
done

# --- checks on what was built ---
if grep -qa "/boot/home" "$APP"; then
	echo "ERROR: a fixed home folder is in the program; every person has their own" >&2
	exit 1
fi
if grep -qaF -e "$HOME/" -e "$WORK" "$APP"; then
	echo "ERROR: a path of the build computer is in the program" >&2
	exit 1
fi
needed="$("$READELF" -d "$APP" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p')"
for lib in $needed; do
	case "$lib" in
		libbe.so|libroot.so|libgame.so|libr5ui.so|libr5icons.so|libr5game.so|libstdc++.so.*|libgcc_s.so.*) ;;
		*) echo "ERROR: unexpected library $lib" >&2; exit 1 ;;
	esac
done

# --- package ---
{
	echo "$NAME for R5 Operating System."
	if [[ -n "$PUZZLE" ]]; then
		echo "The puzzles are made by $PUZZLE.c of Simon Tatham's Portable Puzzle"
		echo "Collection, unchanged: $PUZZLES_URL"
		echo "  commit $PUZZLES_COMMIT"
	else
		echo "The game it comes from: $URL"
	fi
	echo "R5's program and the build script: distro/ports/games in"
	echo "https://github.com/r5-operating-system/r5os"
} > "$STAGE/documentation/packages/$GAME/SOURCE.txt"
LICENSES='	"MIT"'
if [[ -n "$PUZZLE" ]]; then
	tr -d '\r' < "$WORK/puzzles/LICENCE" > "$STAGE/data/licenses/Simon Tatham's Puzzles"
	LICENSES+=$'\n''	"Simon Tatham'"'"'s Puzzles"'
else
	# the text of the game it comes from, with its copyright line
	tr -d '\r' < "$HERE/$GAME/LICENSE" > "$STAGE/data/licenses/$NAME"
	LICENSES+=$'\n'"	\"$NAME\""
fi

cat > "$STAGE/.PackageInfo" <<TEXT
name			$GAME
version			${VER}-${REV}
architecture		x86_64
summary			"$SUMMARY"
description		"$DESCRIPTION

This game is enhanced for R5 Operating System. It has the look of R5's own games."
packager		"R5 Operating System Contributors"
vendor			"R5 Operating System"
copyrights {
$COPYRIGHTS
	"2026 R5 Operating System Contributors"
}
licenses {
$LICENSES
}
urls {
	"$URL"
}
provides {
	$GAME = ${VER}
	app:$NAME = ${VER}
}
requires {
	${HAIKU_REQUIRES}
}
TEXT
rm -f "$OUT"
"$PKG" create -C "$STAGE" "$OUT"
[[ -z "$PUZZLE" ]] || cp -f "$ARCHIVE" "$OUT_DIR/"
"$PKG" list "$OUT"
echo "created $OUT"
sha256sum "$OUT"
