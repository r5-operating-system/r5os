#!/bin/bash
# Cross-build vkcube from Vulkan-Tools 1.4.367 and put it in vulkan_tools.
# Also refreshes r5-wsi-window-test.sh and r5-gl-test inside the vulkanteapot
# package (1.0.0-9). r5-gl-test links libglvnd (libEGL, libGL).
# VulkanTeapot gets its resources (icon, signature) from VulkanTeapot.rdef,
# and the package links it into the Deskbar's Demos menu, as Haiku does for
# GLTeapot.
# TEAPOT_ONLY=1 repacks only vulkanteapot and leaves vulkan_tools as it is.
# Apache-2.0 for cube.c. The window file is MIT.
set -eu
HAIKU=/home/nickr/r5os/haiku
SRCROOT=/home/nickr/r5os/mesa-build
REPO="$(cd "$(dirname "$0")/.." && pwd)"
BIN="$HAIKU/generated.x86_64/cross-tools-x86_64/bin"
CC="$BIN/x86_64-unknown-haiku-gcc"
CXX="$BIN/x86_64-unknown-haiku-g++"
STRIP="$BIN/x86_64-unknown-haiku-strip"
PKG="$HAIKU/generated.x86_64/objects/linux/x86_64/release/tools/package/package"
TOOLDIR="$HAIKU/generated.x86_64/objects/linux/x86_64/release/tools"
RC="$TOOLDIR/rc/rc"
XRES="$TOOLDIR/xres"
MIMESET="$TOOLDIR/mimeset"
MIMEDB="$HAIKU/generated.x86_64/objects/common/data/mime_db/mime_db"
export LD_LIBRARY_PATH="$HAIKU/generated.x86_64/objects/linux/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
TARBALL="$SRCROOT/Vulkan-Tools-1.4.367.tar.gz"
CUBE_SRC="$SRCROOT/Vulkan-Tools-1.4.367/cube"
SYS="$SRCROOT/sysroot"
HEADERS="$SRCROOT/vulkan-headers-r5/install/include"
WORK="$SRCROOT/vkcube-r5"
STAGE="$SRCROOT/vkcube-out"
# The base packages are pinned release assets (#4681), not git files.
TOOLS_SRC="$("$REPO/scripts/r5-packages.sh" path vulkan_tools-1.4.367-1-x86_64.hpkg)"
TEAPOT_SRC="$("$REPO/scripts/r5-packages.sh" path vulkanteapot-1.0.0-1-x86_64.hpkg)"
TOOLS="$REPO/distro/packages/x86_64/vulkan_tools-1.4.367-2-x86_64.hpkg"
TEAPOT="$REPO/distro/packages/x86_64/vulkanteapot-1.0.0-9-x86_64.hpkg"

if [[ ! -f "$CUBE_SRC/cube.c" ]]; then
	if [[ ! -f "$TARBALL" ]]; then
		curl -L --fail -o "$TARBALL" \
			"https://github.com/KhronosGroup/Vulkan-Tools/archive/refs/tags/v1.4.367.tar.gz"
	fi
	tar -xzf "$TARBALL" -C "$SRCROOT"
fi

rm -rf "$WORK"
mkdir -p "$WORK" "$STAGE"
cp -a "$CUBE_SRC/." "$WORK/"
python3 "$REPO/scripts/patch-vkcube.py" "$WORK"

cp -a "$REPO/distro/vulkan/include/vulkan/vulkan_r5.h" "$HEADERS/vulkan/vulkan_r5.h"
"$CC" -std=c11 -O2 -DVK_USE_PLATFORM_VIEW_RFIVE \
	-fmacro-prefix-map="$WORK/"= \
	-I"$HEADERS" -I"$SYS/develop/headers" -I"$WORK" \
	-c -o "$STAGE/cube.o" "$WORK/cube.c"
"$CXX" -std=c++17 -O2 \
	-fmacro-prefix-map="$REPO/"= \
	-I"$HEADERS" -I"$SYS/develop/headers" \
	-c -o "$STAGE/vkcube_r5.o" "$REPO/distro/vulkan/vkcube_r5.cpp"
"$CXX" -o "$STAGE/vkcube" "$STAGE/cube.o" "$STAGE/vkcube_r5.o" \
	-L"$SYS/develop/lib" -lvulkan -lbe
"$STRIP" "$STAGE/vkcube"
if strings "$STAGE/vkcube" | grep -F -q /home/nickr; then
	echo "vkcube contains a host path" >&2
	exit 1
fi

TEA="$REPO/distro/apps/vulkanteapot"
# --window is on the Graphics Kit, which the image build makes.
KIT="$REPO/distro/graphics/lib"
R5GRAPHICS="$(find "$HAIKU/generated.x86_64/objects/haiku/x86_64/release/libs" \
	-name libr5graphics.so -print -quit)"
if [[ -z "$R5GRAPHICS" ]]; then
	echo "libr5graphics.so not found (build the image first)" >&2
	exit 1
fi
"$CXX" -std=c++17 -O2 -DVK_USE_PLATFORM_VIEW_RFIVE \
	-fmacro-prefix-map="$REPO/"= \
	-I"$HEADERS" -I"$SYS/develop/headers" -I"$TEA" \
	-c -o "$STAGE/VulkanTeapot.o" "$TEA/VulkanTeapot.cpp"
"$CXX" -std=c++17 -O2 -DVK_USE_PLATFORM_VIEW_RFIVE \
	-fmacro-prefix-map="$REPO/"= \
	-I"$HEADERS" -I"$SYS/develop/headers" -I"$TEA" -I"$KIT" \
	-c -o "$STAGE/VulkanWindow.o" "$TEA/VulkanWindow.cpp"
"$CXX" -std=c++17 -O2 \
	-fmacro-prefix-map="$REPO/"= \
	-I"$SYS/develop/headers" -I"$TEA" \
	-c -o "$STAGE/r5_pixels.o" "$TEA/r5_pixels.c"
"$CXX" -o "$STAGE/VulkanTeapot" \
	"$STAGE/VulkanTeapot.o" "$STAGE/VulkanWindow.o" "$STAGE/r5_pixels.o" \
	"$R5GRAPHICS" -L"$SYS/develop/lib" -lvulkan -lbe
"$STRIP" "$STAGE/VulkanTeapot"
"$RC" -o "$STAGE/VulkanTeapot.rsrc" "$TEA/VulkanTeapot.rdef"
"$XRES" -o "$STAGE/VulkanTeapot" "$STAGE/VulkanTeapot.rsrc"
if strings "$STAGE/VulkanTeapot" | grep -F -q /home/nickr; then
	echo "VulkanTeapot contains a host path" >&2
	exit 1
fi

GLT="$REPO/distro/graphics/src/bin/r5-gl-test"
"$CXX" -std=c++17 -O2 \
	-fmacro-prefix-map="$REPO/"= \
	-I"$SYS/include" -I"$TEA" -I"$REPO/distro/graphics/headers/private/r5gpu" \
	-c -o "$STAGE/r5-gl-test.o" "$GLT/r5-gl-test.cpp"
"$CXX" -o "$STAGE/r5-gl-test" "$STAGE/r5-gl-test.o" "$STAGE/r5_pixels.o" \
	-L"$SYS/lib" -lEGL -lGL -lbe
"$STRIP" "$STAGE/r5-gl-test"
if strings "$STAGE/r5-gl-test" | grep -F -q /home/nickr; then
	echo "r5-gl-test contains a host path" >&2
	exit 1
fi

repack() {
	local src="$1"
	local dest="$2"
	local root="$3"
	local hook="$4"
	rm -rf "$root"
	mkdir -p "$root"
	"$PKG" extract -C "$root" "$src"
	"$hook" "$root"
	rm -f "$dest"
	"$PKG" create -C "$root" "$dest"
}

add_vkcube() {
	mkdir -p "$1/bin"
	cp -a "$STAGE/vkcube" "$1/bin/vkcube"
	chmod 755 "$1/bin/vkcube"
	python3 - "$1/.PackageInfo" <<'PY'
import pathlib, sys
path = pathlib.Path(sys.argv[1])
text = path.read_text()
old = 'Prints the Vulkan devices the loader can open. On this image that is Lavapipe, the Mesa software driver, until a GPU ICD exists.'
new = 'vulkaninfo prints the Vulkan devices the loader can open. vkcube draws in an R5 window through VK_RFIVE_view_surface and keeps vkcube\'s own device choice.'
if old in text:
    text = text.replace(old, new, 1)
if "cmd:vkcube" not in text:
    text = text.replace("\tcmd:vulkaninfo = 1.4.367\n",
                        "\tcmd:vulkaninfo = 1.4.367\n\tcmd:vkcube = 1.4.367\n", 1)
text = text.replace("version\t\t\t1.4.367-1", "version\t\t\t1.4.367-2")
path.write_text(text)
PY
}

add_script() {
	mkdir -p "$1/bin"
	cp -a "$STAGE/VulkanTeapot" "$1/bin/VulkanTeapot"
	chmod 755 "$1/bin/VulkanTeapot"
	# The icon and the signature become attributes, as jam's MimeSet does.
	"$MIMESET" -f --mimedb "$MIMEDB" "$1/bin/VulkanTeapot"
	mkdir -p "$1/data/deskbar/menu/Demos"
	ln -sfn ../../../../bin/VulkanTeapot "$1/data/deskbar/menu/Demos/VulkanTeapot"
	cp -a "$STAGE/r5-gl-test" "$1/bin/r5-gl-test"
	chmod 755 "$1/bin/r5-gl-test"
	python3 - "$REPO/distro/graphics/src/bin/r5-wsi-window-test/r5-wsi-window-test.sh" "$1/bin/r5-wsi-window-test.sh" <<'PY'
import pathlib, sys
text = pathlib.Path(sys.argv[1]).read_text().replace("\r\n", "\n").replace("\r", "\n")
pathlib.Path(sys.argv[2]).write_text(text)
PY
	chmod 755 "$1/bin/r5-wsi-window-test.sh"
	python3 - "$1/.PackageInfo" <<'PY'
import pathlib, sys
path = pathlib.Path(sys.argv[1])
text = path.read_text()
text = text.replace("version\t\t\t1.0.0-1", "version\t\t\t1.0.0-9")
text = text.replace("vulkanteapot = 1.0.0-1", "vulkanteapot = 1.0.0-9")
path.write_text(text)
PY
}

if [[ "${TEAPOT_ONLY:-0}" != 1 ]]; then
	repack "$TOOLS_SRC" "$TOOLS" "$SRCROOT/vulkan-tools-pkg" add_vkcube
fi
repack "$TEAPOT_SRC" "$TEAPOT" "$SRCROOT/teapot-pkg" add_script
echo "packed vkcube and the window script"
