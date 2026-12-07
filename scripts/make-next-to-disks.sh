#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Test disks for "Install next to Windows" (docs/design/INSTALLER.md,
# section 6 step 4): sparse raw images that QEMU attaches beside the R5
# image. Runs in WSL as a normal user: no sudo, no loop devices, no
# mkntfs. It needs sgdisk, mtools (mformat, mmd, mcopy), mke2fs, mkswap and
# python3. WSL has no mkntfs, so the NTFS partitions are formatted by R5
# itself in a first QEMU boot. Three steps:
#
#   1. scripts/make-next-to-disks.sh <out dir>
#        partition tables, EFI partitions, ext4, swap, the BitLocker
#        sector; the NTFS partitions stay empty.
#   2. QEMU with the three disks, scripts/installer-next-to-guest.sh as
#        the root script and an empty file next-to-prepare planted with
#        TRTEST_EXTRA (see that script):
#        R5 formats the NTFS partitions (mkfs -t ntfs) and writes
#        Windows/System32 and hiberfil.sys, then unmounts them.
#   3. scripts/make-next-to-disks.sh --finish <out dir>
#        writes the Fast Startup journal page on asleep.img's "Data" and
#        before.sha256.
#   Then the check run: scripts/installer-next-to-guest.sh in QEMU on a
#   fresh copy of the R5 image, without next-to-prepare, and
#   compare sha256sum of each image with before.sha256 (the checks must
#   not write).
#
# windows.img      100 GiB: EFI (Microsoft, ubuntu, HP), NTFS "Windows" 70 GiB
#                  with Windows/System32, ext4 "ubuntu" 12 GiB, swap 1 GiB,
#                  10 GiB free at the end.
#                  Expected: Windows and Ubuntu; free space too small; room
#                  next to Windows possible; 64 GB does not fit there, so
#                  the suggestion is R5's maximum (70 GiB - used - 20 GB,
#                  about 55 GB); verdict possible.
# asleep.img       60 GiB: EFI (Microsoft), NTFS "Windows" 40 GiB with
#                  Windows/System32 and hiberfil.sys starting "HIBR", NTFS
#                  "Data" 15 GiB whose journal restart page says 2.0.
#                  Expected: hibernated on the first, cached-metadata on the
#                  second; verdict not shut down.
# bitlocker.img    40 GiB: EFI (Microsoft), a partition whose boot sector
#                  says "-FVE-FS-", 10 GiB free.
#                  Expected: bitlocker; verdict encrypted.
#
# The images are sparse; they take a few hundred MB on disk.
set -euo pipefail

FINISH=0
if [[ "${1:-}" == --finish ]]; then
	FINISH=1
	shift
fi
OUT="${1:?usage: $0 [--finish] <out dir>}"
mkdir -p "$OUT"
for tool in sgdisk mformat mmd mcopy mke2fs mkswap python3; do
	command -v "$tool" > /dev/null || { echo "ERROR: $tool missing" >&2; exit 1; }
done
export MTOOLS_SKIP_CHECK=1

# Byte offset and size of partition <n> of <image>, from sgdisk.
part_offset() {
	local first
	first="$(sgdisk -i "$2" "$1" | awk '/^First sector:/ { print $3 }')"
	echo $((first * 512))
}
part_size() {
	local first last
	first="$(sgdisk -i "$2" "$1" | awk '/^First sector:/ { print $3 }')"
	last="$(sgdisk -i "$2" "$1" | awk '/^Last sector:/ { print $3 }')"
	echo $(((last - first + 1) * 512))
}

# EFI partition <n> of <image> with the given folders under EFI (one file
# in each), through mtools on the image file.
make_esp() {
	local img="$1" n="$2"; shift 2
	local offset size target
	offset="$(part_offset "$img" "$n")"
	size="$(part_size "$img" "$n")"
	target="$img@@$offset"
	mformat -i "$target" -T $((size / 512)) -h 64 -s 32 -F -v EFI ::
	mmd -i "$target" ::/EFI
	local file
	file="$(mktemp)"
	echo "test" > "$file"
	for folder in "$@"; do
		mmd -i "$target" "::/EFI/$folder"
		mcopy -i "$target" "$file" "::/EFI/$folder/loader.efi"
	done
	if [[ " $* " == *" Microsoft "* ]]; then
		mmd -i "$target" ::/EFI/Microsoft/Boot
		mcopy -i "$target" "$file" ::/EFI/Microsoft/Boot/bootmgfw.efi
	fi
	rm -f "$file"
}

# ext4 in partition <n> of <image>, written in place (mke2fs -E offset).
make_ext4() {
	local img="$1" n="$2" label="$3"
	local offset size
	offset="$(part_offset "$img" "$n")"
	size="$(part_size "$img" "$n")"
	mke2fs -F -q -t ext4 -L "$label" -E offset="$offset" "$img" \
		"$((size / 1024))k"
}

# Linux swap in partition <n> of <image>: mkswap on a sparse file of the
# same size, copied in (the partitions are 1 MiB aligned).
make_swap() {
	local img="$1" n="$2" label="$3"
	local offset size tmp
	offset="$(part_offset "$img" "$n")"
	size="$(part_size "$img" "$n")"
	tmp="$(mktemp)"
	truncate -s "$size" "$tmp"
	mkswap -L "$label" "$tmp" > /dev/null
	dd if="$tmp" of="$img" bs=1M seek=$((offset / 1048576)) count=1 \
		conv=notrunc status=none
	rm -f "$tmp"
}

# Sets the version of the NTFS journal's first restart page to 2.0, what
# Windows writes when Fast Startup keeps metadata, on partition <n> of
# <image> (formatted by R5 in step 2). Same layout as
# system_check_ntfs_journal() in distro/rest/src/apps/installer/SystemCheck.cpp.
patch_journal_2_0() {
	python3 - "$1" "$(part_offset "$1" "$2")" <<'PY'
import struct, sys
img, base = sys.argv[1], int(sys.argv[2])
with open(img, "r+b") as f:
    f.seek(base)
    boot = f.read(512)
    if boot[3:11] != b"NTFS    ":
        sys.exit("ERROR: no NTFS on the Data partition; run step 2 first")
    sector = struct.unpack_from("<H", boot, 0x0b)[0]
    spc = boot[0x0d]
    spc = spc if spc <= 0x80 else 1 << (256 - spc)
    cluster = sector * spc
    rec = struct.unpack_from("<b", boot, 0x40)[0]
    rec = 1 << -rec if rec < 0 else rec * cluster
    mft = struct.unpack_from("<Q", boot, 0x30)[0]
    f.seek(base + mft * cluster + 2 * rec)
    r = bytearray(f.read(rec))
    assert r[:4] == b"FILE"
    usa_ofs, usa_cnt = struct.unpack_from("<HH", r, 4)
    for i in range(1, usa_cnt):
        r[i * 512 - 2:i * 512] = r[usa_ofs + 2 * i:usa_ofs + 2 * i + 2]
    off = struct.unpack_from("<H", r, 0x14)[0]
    lcn = None
    while off + 16 <= rec:
        typ, length = struct.unpack_from("<II", r, off)
        if typ == 0xffffffff:
            break
        if typ == 0x80 and r[off + 8] and r[off + 9] == 0:
            p = off + struct.unpack_from("<H", r, off + 0x20)[0]
            h = r[p]
            lb, ob = h & 15, h >> 4
            lcn = int.from_bytes(r[p + 1 + lb:p + 1 + lb + ob], "little", signed=True)
            break
        off += length
    assert lcn
    # A fresh volume's journal is empty (0xff), so write both restart
    # pages: "RSTR", update sequence at 0x1e (9 entries, number 1), page
    # sizes 4096, restart area at 0x30, version 2.0; in the area the client
    # in-use list 0xffff and the clean flag, as after a Fast Startup.
    page = bytearray(4096)
    page[0:4] = b"RSTR"
    struct.pack_into("<HH", page, 4, 0x1e, 9)
    struct.pack_into("<II", page, 0x10, 4096, 4096)
    struct.pack_into("<Hhh", page, 0x18, 0x30, 0, 2)
    struct.pack_into("<QHHHH", page, 0x30, 0, 1, 0, 0xffff, 0x0002)
    struct.pack_into("<H", page, 0x1e, 1)
    for i in range(1, 9):
        struct.pack_into("<H", page, 0x1e + 2 * i, 0)
        struct.pack_into("<H", page, i * 512 - 2, 1)
    for offset in (0, 4096):
        f.seek(base + lcn * cluster + offset)
        f.write(page)
print("journal restart pages written, version 2.0")
PY
}

if [[ "$FINISH" == 1 ]]; then
	for name in windows asleep bitlocker; do
		[[ -f "$OUT/$name.img" ]] || { echo "ERROR: $OUT/$name.img missing" >&2; exit 1; }
	done
	patch_journal_2_0 "$OUT/asleep.img" 3
	sha256sum "$OUT"/*.img | tee "$OUT/before.sha256"
	echo "Done. Run the check: scripts/installer-next-to-guest.sh with the three disks."
	exit 0
fi

GiB=$((1024 * 1024 * 1024))

# ---- windows.img ----
img="$OUT/windows.img"
rm -f "$img"; truncate -s $((100 * GiB)) "$img"
sgdisk -Z "$img" > /dev/null 2>&1 || true
sgdisk -n 1:0:+256M -t 1:EF00 -c 1:EFI \
	-n 2:0:+16M -t 2:0C01 -c 2:"Microsoft reserved" \
	-n 3:0:+70G -t 3:0700 -c 3:Windows \
	-n 4:0:+12G -t 4:8300 -c 4:ubuntu \
	-n 5:0:+1G -t 5:8200 -c 5:swap "$img" > /dev/null
make_esp "$img" 1 Microsoft ubuntu HP
make_ext4 "$img" 4 ubuntu
make_swap "$img" 5 swap
# Partition 3 (NTFS "Windows"): formatted by R5 in step 2.

# ---- asleep.img ----
img="$OUT/asleep.img"
rm -f "$img"; truncate -s $((60 * GiB)) "$img"
sgdisk -Z "$img" > /dev/null 2>&1 || true
sgdisk -n 1:0:+256M -t 1:EF00 -c 1:EFI \
	-n 2:0:+40G -t 2:0700 -c 2:Windows \
	-n 3:0:+15G -t 3:0700 -c 3:Data "$img" > /dev/null
make_esp "$img" 1 Microsoft
# Partitions 2 and 3 (NTFS "Windows" and "Data"): formatted by R5 in step 2.

# ---- bitlocker.img ----
img="$OUT/bitlocker.img"
rm -f "$img"; truncate -s $((40 * GiB)) "$img"
sgdisk -Z "$img" > /dev/null 2>&1 || true
sgdisk -n 1:0:+256M -t 1:EF00 -c 1:EFI \
	-n 2:0:+29G -t 2:0700 -c 2:Windows "$img" > /dev/null
make_esp "$img" 1 Microsoft
# A boot sector as BitLocker leaves it: jump, "-FVE-FS-", 0x55aa.
python3 - "$img" "$(part_offset "$img" 2)" <<'PY'
import sys
s = bytearray(512)
s[0:3] = b"\xeb\x58\x90"
s[3:11] = b"-FVE-FS-"
s[510:512] = b"\x55\xaa"
with open(sys.argv[1], "r+b") as f:
    f.seek(int(sys.argv[2]))
    f.write(s)
PY

echo "Step 1 done. Step 2: boot QEMU with"
echo "  -drive file=$OUT/windows.img,format=raw,if=virtio (and asleep.img, bitlocker.img)"
echo "  and scripts/installer-next-to-guest.sh with next-to-prepare planted;"
echo "then step 3: $0 --finish $OUT"
