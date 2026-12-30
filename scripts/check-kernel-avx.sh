#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Looks in the built AMD64 kernel and all its add-ons for instructions that use
# more than the x87 and SSE registers: AVX, AVX-512, AMX (issue #6451). An
# interrupt in the kernel saves only x87 and SSE, so such code could lose its
# registers halfway. It reads the objects and changes nothing. jam-r5-raw.sh
# runs it after each image; it takes less than half a minute.
#
#   scripts/check-kernel-avx.sh                 the last build of the Haiku tree
#   scripts/check-kernel-avx.sh <path> ...      other files or folders
#
# Modules that are built elsewhere are not among the objects: give their path.
# For VirtualBox (vboxguest, vboxdev, vboxsf, vboxvideo) that is
# src/add-ons/kernel/r5_vbox_guest/stage/binaries/<module> in the Haiku tree.
#
# The _vzero* stubs in the kernel are data (.rodata), which patches the way back
# to a program; they are not looked at.
set -eu
haiku=${HAIKU:-$HOME/r5os/haiku}
generated=${GENERATED:-$haiku/generated.x86_64}
tools=$generated/cross-tools-x86_64/bin/x86_64-unknown-haiku-
objects=$generated/objects/haiku/x86_64/release
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
if [ $# -eq 0 ]; then
	set -- "$objects/system/kernel" "$objects/add-ons/kernel"
fi

cat > "$work/scan" <<END
#!/bin/bash
# prints the lines of one file that use such an instruction
[ "\$(head -c 4 "\$1" | tail -c 3)" = ELF ] || exit 0
echo x >> "$work/seen"
"${tools}objdump" -d --no-show-raw-insn "\$1" 2>/dev/null | awk -v file="\$1" '
	/^[0-9a-f]+ </ { name = \$2; next }
	{
		sub(/^[^\t]*\t/, "")
		sub(/<[^>]*>/, "")
		if (/^(lock |rep |\{[a-z0-9]+\} )*v[a-z0-9]+[ \t].*%[xyz]mm/ || /%[yz]mm/ \
			|| /^v(zeroall|zeroupper|ldmxcsr|stmxcsr)/ || /%k[0-7]/ \
			|| /^(ldtilecfg|sttilecfg|tilezero|tilerelease|tileload|tilestore|tdp)/)
			print file ": " name " " \$0
	}'
END
chmod +x "$work/scan"

# first: does it see them at all?
cat > "$work/control.S" <<'END'
	vzeroupper
	vmovdqu (%rdi), %ymm1
	vpxor %xmm1, %xmm2, %xmm3
	vaddps %zmm1, %zmm2, %zmm3
	kmovq %k1, %rax
	pxor %xmm0, %xmm0
	fxsaveq (%rdi)
	vmcall
	call volatile_tile
END
"${tools}gcc" -c "$work/control.S" -o "$work/control.o"
if [ "$("$work/scan" "$work/control.o" | wc -l)" -ne 5 ]; then
	echo "check-kernel-avx: the search itself does not work" >&2
	exit 2
fi
rm -f "$work/seen"

find "$@" -type f -size +0 -print0 \
	| nice xargs -0 -P 4 -n 1 "$work/scan" > "$work/found"
count=$(wc -l < "$work/seen" 2>/dev/null || echo 0)
if [ "$count" -eq 0 ]; then
	echo "check-kernel-avx: nothing to look at in $*" >&2
	exit 2
fi
if [ -s "$work/found" ]; then
	head -40 "$work/found"
	echo "FAIL kernel-avx: $count objects, $(wc -l < "$work/found") instructions"
	exit 1
fi
echo "PASS kernel-avx: $count objects, no AVX"
