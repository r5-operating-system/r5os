#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Compiles the layer of docs/design/GPU-LINUX-CORE.md with Haiku's own compiler
# and headers, the way a kernel add-on is compiled, and links it against the
# kernel. A name that the kernel does not have stops it. It runs nothing: what
# the layer does is tested by scripts/test-linux-layer.sh.
#   scripts/check-linux-layer-haiku.sh [-o folder] [-d folder]
#       [Haiku tree that was built once]
# It only reads that tree; everything it makes is in a folder of its own.
# With -o it also makes the driver and the program that run the tests of the
# layer on R5 itself, for scripts/linux-layer-root.sh.
# With -d and LINUX_SRC it leaves R5's driver with Intel's core there, intel_gpu.
# The kernel's headers come from distro/ first, as they are in the next build. A
# function that is new in distro/kernel is not in the kernel that was built:
# KERNEL_NEW="name ..." allows it, and says so. What is linked that way cannot be
# loaded ("wrong type": the name has no type), so -o and -d refuse it. They need a
# Haiku tree whose kernel was built with this distro/kernel.
# With LINUX_SRC=<Linux's source> the sharing of buffers, Linux's own DRM core and
# TTM are in it too, with R5's "there is no screen", and after that the cores of
# i915, of i915 with the screens (i915_screen), of amdgpu and of xe. CORES="amdgpu"
# builds only that one.
# The build of the system makes intel_gpu, intel_gpu_screen and amd_gpu with it as well
# (apply-gpu-maker.py and MakerDriver.jam), in two steps, so that a new kernel does
# not compile the maker's files again. Both give the compiler of the same build in
# R5_CC, one driver in CORES, and a file in R5_OBJECT:
#   without R5_KERNEL     compiles, checks the licences, and leaves all in R5_OBJECT
#   with R5_KERNEL and R5_GLUE, and -d
#                         links the driver from it against that kernel
set -eu
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
LAYER="$ROOT/distro/graphics/linux-layer"
PORTED="$ROOT/distro/third_party/linux-layer"
SHELL_FILES="$ROOT/distro/graphics/gpu-shell"
DRIVER_FILES="$ROOT/distro/graphics/gpu-driver"
TESTS=
DRIVERS=
while getopts o:d: option; do
	case "$option" in
		o) TESTS="$OPTARG";;
		d) DRIVERS="$OPTARG";;
		*) exit 2;;
	esac
done
shift $((OPTIND - 1))
if [ -n "$TESTS$DRIVERS" ] && [ -n "${KERNEL_NEW:-}" ]; then
	echo "KERNEL_NEW is set: R5 could not load what -o and -d make." \
		"Give a Haiku tree whose kernel has $KERNEL_NEW." >&2
	exit 2
fi
HAIKU="${1:-$HOME/r5os/haiku}"
BUILT="$HAIKU/generated.x86_64"
OBJECTS="$BUILT/objects/haiku/x86_64/release/system"
CC="${R5_CC:-$BUILT/cross-tools-x86_64/bin/x86_64-unknown-haiku-gcc}"
KERNEL="${R5_KERNEL:-$OBJECTS/kernel/kernel.so}"
GLUE="${R5_GLUE:-$OBJECTS/glue/haiku_version_glue.o}"
NEEDS=("$CC" "$KERNEL" "$GLUE")
COMPILES=
LINKS=
if [ -n "${R5_OBJECT:-}" ]; then
	if [ -z "${R5_KERNEL:-}" ]; then
		COMPILES=1
		NEEDS=("$CC")
	else
		LINKS=1
		NEEDS+=("$R5_OBJECT")
	fi
fi
for file in "${NEEDS[@]}"; do
	[ -e "$file" ] || { echo "not there: $file" >&2; exit 2; }
done
OUT="$(mktemp -d)"
trap 'rm -rf "$OUT"' EXIT

# Linux and Haiku use some names for different things, such as add_timer().
# For a name that both have, the kernel gives an add-on its own and says nothing
# (elf_resolve_symbol()), so no file here may define a name of the kernel.
NM="${CC%gcc}nm"
if [ -z "$COMPILES" ]; then
	"$NM" -D --defined-only "$KERNEL" | awk 'NF == 3 { sub("@.*", "", $3); print $3 }' \
		| sort -u > "$OUT/kernel.txt"
	grep -qx mutex_init "$OUT/kernel.txt" \
		|| { echo "cannot read the kernel's names" >&2; exit 2; }
fi
no_name_of_the_kernel()
{
	[ -z "$COMPILES" ] || return 0
	local both
	# An inline function of Haiku's C++ headers (weak, _Z...) is the same in both.
	both="$("$NM" --defined-only -g "$@" \
		| awk 'NF == 3 && !($2 == "W" && $3 ~ /^_Z/) { print $3 }' | sort -u \
		| comm -12 - "$OUT/kernel.txt")"
	if [ -n "$both" ]; then
		echo "names that the kernel has too:" $both >&2
		exit 1
	fi
}

# link <name> <objects and flags>, as the rule KernelAddon
link()
{
	local name="$1"
	shift
	"$CC" -shared -nostdlib -Xlinker -soname="$name" \
		-Bsymbolic-functions -Wl,--hash-style=sysv -z max-page-size=0x1000 \
		"$("$CC" -print-file-name=crtbeginS.o)" \
		"$GLUE" "$@" "$KERNEL" \
		"$("$CC" -print-file-name=crtendS.o)" -o "$OUT/$name"
	local missing
	missing="$("$NM" -D --undefined-only "$OUT/$name" \
		| awk '$1 == "U" { sub("@.*", "", $2); print $2 }' | sort -u \
		| comm -23 - "$OUT/kernel.txt" \
		| grep -vxF -f <(printf '%s\n' ${KERNEL_NEW:-} "") || true)"
	if [ -n "$missing" ]; then
		echo "names that the kernel does not have:" $missing >&2
		exit 1
	fi
}

# try_link <what it is> <name> <objects and flags>: only to see whether it links.
# Not in the build of the system, which links the driver itself.
try_link()
{
	local what="$1" name="$2"
	shift 2
	[ -z "$COMPILES" ] || return 0
	link "$name" "$@"
	echo "$what: $(size "$OUT/$name" | awk 'NR == 2 { print $1 }') bytes of code"
}

DRIVER_NAMES="api_version find_device init_driver init_hardware publish_devices
	r5_driver_stays uninit_driver _gSharedObjectHaikuABI _gSharedObjectHaikuVersion"
# link_driver <name> <objects>: the add-on that R5 loads
link_driver()
{
	local name="$1" shown
	shift
	no_name_of_the_kernel "$@"
	# The kernel looks up the names of an add-on in the add-on itself, and the core
	# has thousands. Only the hooks of a driver and what the kernel reads are shown.
	printf '{ global: %s local: *; };\n' "$(printf '%s; ' $DRIVER_NAMES)" \
		> "$OUT/names_$name"
	link "$name" -Wl,--version-script="$OUT/names_$name" "$@"
	shown="$("$NM" -D --defined-only "$OUT/$name" | awk '{ print $NF }' | sort)"
	if [ "$shown" != "$(printf '%s\n' $DRIVER_NAMES | sort)" ]; then
		echo "$name shows other names than the hooks of a driver:" $shown >&2
		exit 1
	fi
	echo "R5's driver $name links against Haiku's kernel:" \
		"$(size "$OUT/$name" | awk 'NR == 2 { print $1 }') bytes of code"
	[ -z "$DRIVERS" ] || { mkdir -p "$DRIVERS"; cp "$OUT/$name" "$DRIVERS/"; }
}

if [ -n "$LINKS" ]; then
	case "$CORES" in
		amdgpu) link_driver amd_gpu "$R5_OBJECT";;
		i915) link_driver intel_gpu "$R5_OBJECT";;
		i915_screen) link_driver intel_gpu_screen "$R5_OBJECT";;
		*) echo "no driver of R5 in the system for: $CORES" >&2; exit 2;;
	esac
	exit 0
fi

C=()
for file in "$LAYER"/src/*.c "$PORTED"/src/*.c; do
	# these stand on files of Linux
	case "$(basename "$file")" in
		dma-buf.c|r5_drm_managed.c|r5_ttm_range.c) [ -n "${LINUX_SRC:-}" ] || continue;;
	esac
	C+=("$file")
done
mkdir "$OUT/linux" "$OUT/names"
LINUX_HEADERS=()
NO_SCREEN=()
if [ -n "${LINUX_SRC:-}" ]; then
	source "$ROOT/scripts/linux-layer-files.sh"
	for driver in ${CORES:-i915 i915_screen amdgpu xe}; do
		python3 "$ROOT/scripts/linux-core.py" headers "$LINUX_SRC" \
			"$(list_of "$driver")" "$OUT/linux"
	done
	C+=("${LINUX_FILES[@]}" "$LAYER"/drm/*.c)
	# i915 and the tests: intel_extreme keeps the screen. amdgpu brings its own.
	NO_SCREEN=("$LAYER/no_screen/r5_drm_no_screen.c")
	case " ${CORES:-i915} " in
		*" i915 "*) NO_SCREEN+=("$LAYER/no_screen/r5_i915_no_screen.c");;
	esac
fi
# add_names <files>: the names of Linux's headers, as in
# scripts/test-linux-layer.sh
# AMD's Display Core and Intel's xe have a <> around a header of their own
AMD_DC=drivers/gpu/drm/amd/display/dc
add_names()
{
	local name
	for name in $(sed -n 's/^#[ \t]*include[ \t]*<\([^>]*\/[^>]*\)>.*/\1/p' "$@" \
			"${LINUX_HEADERS[@]}" \
			$(find "$LAYER/include" "$PORTED/include" "$OUT/linux" -name '*.h') \
			| sort -u); do
		[ -e "$LAYER/include/$name" ] || [ -e "$PORTED/include/$name" ] \
			|| [ -e "$OUT/linux/$name" ] || [ -e "$OUT/linux/uapi/$name" ] \
			|| [ -e "$OUT/core/$AMD_DC/$name" ] \
			|| [ -e "$OUT/core/drivers/gpu/drm/xe/$name" ] \
			|| [ -e "$OUT/core/xe_generated/$name" ] \
			|| { mkdir -p "$OUT/names/$(dirname "$name")"; : > "$OUT/names/$name"; }
	done
}
add_names "${C[@]}" "${NO_SCREEN[@]}"

# HAIKU_KERNEL_CCFLAGS of build/jam/ArchitectureRules
# A thread of the kernel has 16 KiB of stack, so no function takes much of it.
KERNEL_FLAGS=(-O2 -MMD -Wall -Werror -Wframe-larger-than=1536 -ffreestanding -finline
	-fno-semantic-interposition -fno-tree-vectorize -fno-strict-aliasing
	-mno-red-zone -mno-avx -fno-omit-frame-pointer -D_KERNEL_MODE
	-ffile-prefix-map="$HOME/=" -ffile-prefix-map="$ROOT/=")
LAYER_HEADERS=(-I"$LAYER/include" -I"$PORTED/include")
HAIKU_HEADERS=(-I"$ROOT/distro/kernel/headers/private/kernel"
	-I"$HAIKU/build/config_headers")
for folder in private/kernel private/libroot private/shared private/system \
		private/system/arch/x86_64 private/kernel/arch/x86 \
		private/kernel/boot/platform/bios_ia32 private/kernel/util private; do
	HAIKU_HEADERS+=(-I"$HAIKU/headers/$folder")
done
for folder in "" add-ons device drivers interface kernel storage support; do
	HAIKU_HEADERS+=(-isystem "$HAIKU/headers/os/$folder")
done
HAIKU_HEADERS+=(-isystem "$HAIKU/headers/posix" -isystem "$HAIKU/headers")

# compile_c <file> <object> [flags]
compile_c()
{
	local file="$1" object="$2"
	shift 2
	"$CC" -std=gnu11 "${KERNEL_FLAGS[@]}" -Wno-unused-function -nostdinc \
		-isystem "$("$CC" -print-file-name=include)" "${LAYER_HEADERS[@]}" \
		-I"$OUT/linux" -I"$OUT/linux/uapi" -I"$OUT/names" \
		-include r5_linux.h "$@" \
		$([ -z "${LINUX_SRC:-}" ] || linux_flags "$file") -c "$file" -o "$object"
}

# compile_cpp <file> <object> [flags]
compile_cpp()
{
	local file="$1" object="$2"
	shift 2
	"$CC" "${KERNEL_FLAGS[@]}" -fno-exceptions -fno-use-cxa-atexit \
		-Wno-multichar -Wmissing-declarations "${LAYER_HEADERS[@]}" \
		"${HAIKU_HEADERS[@]}" "$@" -c "$file" -o "$object"
}

# wait_for_room: not more compilers at once than half the processors, because the
# build of the system has its own next to these.
MOST=$(( ($(nproc) + 1) / 2 ))
wait_for_room()
{
	while [ "$(jobs -rp | wc -l)" -ge "$MOST" ]; do
		sleep 0.05
	done
}

jobs=()
for file in "${C[@]}"; do
	wait_for_room
	compile_c "$file" "$OUT/$(basename "$file" .c).o" &
	jobs+=($!)
done
mkdir "$OUT/no_screen"
for file in "${NO_SCREEN[@]}"; do
	wait_for_room
	compile_c "$file" "$OUT/no_screen/$(basename "$file" .c).o" &
	jobs+=($!)
done
# the firmware that R5 has, for r5_firmware_list.cpp
python3 "$ROOT/distro/gpu-firmware/make-table.py" \
	"$ROOT/distro/gpu-firmware/firmware.tsv" "$OUT/r5_firmware_rows.h"
for file in "$LAYER"/haiku/*.cpp "$PORTED"/haiku/*.cpp; do
	wait_for_room
	compile_cpp "$file" "$OUT/$(basename "$file" .cpp).o" \
		-I"$OUT" -I"$ROOT/distro/graphics/headers/private/r5gpu" &
	jobs+=($!)
done
# R5's shell, between the calls of a program and the core of a driver. It knows
# nothing of the layer.
mkdir "$OUT/shell"
for file in "$SHELL_FILES"/*.cpp; do
	wait_for_room
	compile_cpp "$file" "$OUT/shell/$(basename "$file" .cpp).o" \
		-I"$ROOT/distro/graphics/headers/private/r5gpu" &
	jobs+=($!)
done
failed=0
for job in "${jobs[@]}"; do
	wait "$job" || failed=1
done
[ "$failed" = 0 ] || exit 1
NO_SCREEN=("${NO_SCREEN[@]/%.c/.o}")
NO_SCREEN=("${NO_SCREEN[@]/#"$LAYER"/"$OUT"}")

no_name_of_the_kernel "$OUT"/*.o "${NO_SCREEN[@]}" "$OUT"/shell/*.o
try_link "the shell links against Haiku's kernel" gpu_shell "$OUT"/shell/*.o

# check_licences <folder>: of every file that the compiler read for the objects in
# it. Haiku's own headers may name their licence without the text.
check_licences()
{
	python3 "$ROOT/scripts/linux-core.py" deps "$1" \
		--toolchain "$(dirname "$("$CC" -print-file-name=include)")" \
		--toolchain "$OUT/names" --haiku "$HAIKU" \
		--haiku "$ROOT/distro/kernel/headers"
}
# nothing of a core or of the tests is there yet
check_licences "$OUT"
try_link "the layer links against Haiku's kernel: ${#jobs[@]} files" linux_layer \
	"$OUT"/*.o "${NO_SCREEN[@]}"
[ -z "${KERNEL_NEW:-}" ] || echo "not in the kernel that was built, allowed: $KERNEL_NEW." \
	"R5 cannot load an add-on that was linked this way"

VULKAN_HEADERS="${VULKAN_HEADERS:-$HOME/r5os/mesa-build/vulkan-headers-r5/install/include}"
# The driver of the screen shares the card through this header.
SHARE_HEADER="${SHARE_HEADER:-$ROOT/distro/graphics/headers/private/graphics/intel_extreme}"
# r5_driver <core> <name> <files for the maker> <objects>: the add-on that R5 loads,
# or all of it in one object
r5_driver()
{
	local core="$1" name="$2" maker="$3" file objects=() shell=("$OUT"/shell/*.o)
	shift 3
	mkdir "$OUT/driver_$name"
	# with what only a test stick has (linux-layer-files.sh)
	case " ${I915_FLAGS[*]} " in
		*" -DR5_SCREEN_TEST "*) maker="$maker ScreenTest"
			# and this one lets r5-screen-test make pictures for the screen
			compile_cpp "$SHELL_FILES/File.cpp" "$OUT/driver_$name/File.o" \
				-I"$ROOT/distro/graphics/headers/private/r5gpu" "${I915_FLAGS[@]}"
			shell=("${shell[@]/#"$OUT/shell/File.o"/"$OUT/driver_$name/File.o"}");;
	esac
	for file in Driver StartCheck StartTrail StartWatch Tested VideoStart $maker; do
		objects+=("$OUT/driver_$name/$file.o")
		compile_cpp "$DRIVER_FILES/$file.cpp" "$OUT/driver_$name/$file.o" \
			-I"$ROOT/distro/graphics/headers/private/r5gpu" -I"$SHELL_FILES" \
			-I"$LAYER/$core" -I"$LAYER/screen" -I"$SHARE_HEADER" "${I915_FLAGS[@]}"
	done
	check_licences "$OUT/driver_$name"
	objects=("$OUT"/*.o "${screen[@]}" "${shell[@]}" "$@" "${objects[@]}")
	if [ -n "$COMPILES" ]; then
		"${CC%gcc}ld" -r "${objects[@]}" -o "$OUT/whole"
		mv "$OUT/whole" "$R5_OBJECT"
		echo "$name is compiled: ${#objects[@]} objects"
	else
		link_driver "$name" "${objects[@]}"
	fi
}

# check_core <driver>: the core of Intel's or AMD's driver on top of it, with R5's
# files in the place of the GPL ones. Only built and linked.
check_core()
{
	local driver="$1" file object objects=() screen=()
	case "$driver" in
		i915) screen=("${NO_SCREEN[@]}");;
		# xe without its screen code: only what DRM asks for
		xe) screen=("$OUT/no_screen/r5_drm_no_screen.o");;
	esac
	core_tree "$driver"
	# all that is there: a file of R5 can include one of Linux
	add_names $(find "$OUT/core/drivers/gpu/drm" -name '*.c') \
		"${CORE_FILES[@]}" "${CORE_HEADERS[@]}"
	mkdir "$OUT/$driver"
	for file in "${CORE_FILES[@]}"; do
		object="${file#"$OUT/core/drivers/gpu/drm/"}"
		object="$OUT/$driver/$(echo "${object%.c}" | tr / _).o"
		objects+=("$object")
		wait_for_room
		compile_c "$file" "$object" &
	done
	wait
	# the compiler leaves no object after an error
	for object in "${objects[@]}"; do
		[ -e "$object" ] || failed=1
	done
	[ "$failed" = 0 ] || exit 1
	check_licences "$OUT/$driver"
	no_name_of_the_kernel "${objects[@]}"
	try_link "$driver links against Haiku's kernel: ${#objects[@]} files" \
		"linux_$driver" "$OUT"/*.o "${screen[@]}" "$OUT"/shell/*.o "${objects[@]}"
	if [ "$driver" = amdgpu ]; then
		r5_driver amdgpu amd_gpu "Amd Screen HDRTest" "${objects[@]}"
	elif [ "$driver" = i915_screen ]; then
		r5_driver i915 intel_gpu_screen "IntelScreen IntelSound Screen HDRTest" "${objects[@]}"
		[ -z "$COMPILES" ] || return 0
		# for a test stick only, with the headers of Vulkan that app_server has
		if [ -d "$VULKAN_HEADERS" ]; then
			"${CC%gcc}g++" -O2 -Wall -Wextra -Wno-missing-field-initializers -Werror \
				-I"$ROOT/distro/graphics/headers/private/r5gpu" \
				-I"$ROOT/distro/app_server/compositor" -I"$VULKAN_HEADERS" \
				"$DRIVER_FILES/test/r5-screen-test.cpp" -o "$OUT/r5-screen-test"
			[ -z "$DRIVERS" ] || cp "$OUT/r5-screen-test" "$DRIVERS/"
		else
			echo "NOT BUILT: r5-screen-test, there is no $VULKAN_HEADERS"
		fi
	elif [ "$driver" = xe ]; then
		r5_driver xe intel_xe Xe "${objects[@]}"
	elif [ -e "$SHARE_HEADER/intel_extreme_share.h" ]; then
		r5_driver i915 intel_gpu Intel "${objects[@]}"
		[ -z "$COMPILES" ] || return 0
		# for a test stick only (plant-m10-stick.sh)
		"${CC%gcc}g++" -O2 -Wall -Wextra -Werror \
			-I"$ROOT/distro/graphics/headers/private/r5gpu" \
			"$DRIVER_FILES/test/r5-gpu-hang.cpp" -o "$OUT/r5-gpu-hang"
		[ -z "$DRIVERS" ] || cp "$OUT/r5-gpu-hang" "$DRIVERS/"
	else
		echo "NOT BUILT: R5's driver intel_gpu, there is no intel_extreme_share.h"
		[ -z "$DRIVERS" ] || exit 1
	fi
}
if [ -n "${LINUX_SRC:-}" ]; then
	for driver in ${CORES:-i915 i915_screen amdgpu xe}; do
		check_core "$driver"
	done
fi
[ -n "$TESTS" ] || exit 0

# The tests of the PC, with kernel.cpp in the place of host*.c. What it counts
# and limits goes through it.
FROM="$ROOT/scripts/linux-layer-test"
mkdir -p "$OUT/test" "$TESTS"
FILES=("$FROM"/{test,names,amd,calculate,promises,memory,card,files,mmap,qemu_card}.c)
FLAGS=(-DTEST_IN_KERNEL)
CLOCKS=()
if [ -n "${LINUX_SRC:-}" ]; then
	FILES+=("$FROM"/{linux,drm,share,core,ttm,screen}.c)
	FLAGS+=(-DR5_WITH_LINUX)
	# the same objects for the kernel and for the program
	amd_clocks "$OUT/clocks" "$CC" "${KERNEL_FLAGS[@]}"
	check_licences "$OUT/clocks"
	CLOCKS=("$OUT"/clocks/*.o)
fi
add_names "${FILES[@]}"
jobs=()
for file in "${FILES[@]}"; do
	compile_c "$file" "$OUT/test/$(basename "$file" .c).o" "${FLAGS[@]}" &
	jobs+=($!)
done
compile_cpp "$FROM/kernel.cpp" "$OUT/test/kernel.o" &
jobs+=($!)
# with the list of the test, as on the PC
python3 "$ROOT/distro/gpu-firmware/make-table.py" "$FROM/firmware.tsv" \
	"$OUT/test/r5_firmware_rows.h"
compile_cpp "$LAYER/haiku/r5_firmware_list.cpp" "$OUT/r5_firmware_list.o" \
	-I"$OUT/test" -I"$ROOT/distro/graphics/headers/private/r5gpu" &
jobs+=($!)
"${CC%gcc}g++" -O2 -Wall -Werror -MMD -MF "$OUT/test/run.d" \
	"${FLAGS[@]}" "$FROM/run.cpp" "${CLOCKS[@]}" -o "$TESTS/linux_layer_run" &
jobs+=($!)
for job in "${jobs[@]}"; do
	wait "$job" || failed=1
done
[ "$failed" = 0 ] || exit 1
check_licences "$OUT/test"
WRAP=()
for name in $(sed -n 's/^WRAPPED([^,]*, \([a-z_]*\),.*/\1/p' "$FROM/kernel.cpp"); do
	WRAP+=("-Wl,--wrap=lx_haiku_$name")
done
for name in $(sed -n 's/^WRAPPED_KERNEL([^,]*, \([a-z_]*\),.*/\1/p' "$FROM/kernel.cpp"); do
	WRAP+=("-Wl,--wrap=$name")
done
link linux_layer_test "${WRAP[@]}" "$OUT"/*.o "${NO_SCREEN[@]}" "$OUT"/test/*.o "${CLOCKS[@]}"
cp "$OUT/linux_layer_test" "$TESTS/"
# see scripts/linux-layer-root.sh
echo yes > "$TESTS/linux_layer_repeat"
echo yes > "$TESTS/linux_layer_buffers"
echo "the tests for R5 are in $TESTS (${#WRAP[@]} calls counted)"
