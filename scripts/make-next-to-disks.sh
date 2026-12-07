#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Test disks for "Install next to Windows" (docs/design/INSTALLER.md,
# section 6 step 4): sparse raw images that QEMU attaches beside the R5
# image. Run in WSL (not in the shared Haiku tree); it needs sudo for the
# loop devices and sgdisk, mkfs.vfat, mkntfs (ntfs-3g), mkfs.ext4 and
# python3.
#
#   scripts/make-next-to-disks.sh <out dir>
#
# windows.img      100 GiB: EFI (Microsoft, ubuntu, HP), NTFS "Windows" 70 GiB
#                  with Windows/System32, ext4 "ubuntu" 12 GiB, swap 1 GiB,
#                  10 GiB free at the end.
#                  Expected: Windows and Ubuntu; free space too small; room
#                  next to Windows possible, suggested 64 GB; verdict possible.
# asleep.img       60 GiB: EFI (Microsoft), NTFS "Windows" 40 GiB with
#                  Windows/System32 and hiberfil.sys starting "HIBR", NTFS
#                  "Data" 15 GiB whose journal restart page says 2.0.
#                  Expected: hibernated on the first, cached-metadata on the
#                  second; verdict not shut down.
# bitlocker.img    40 GiB: EFI (Microsoft), a partition whose boot sector
#                  says "-FVE-FS-", 10 GiB free.
#                  Expected: bitlocker; verdict encrypted.
#
# The images are sparse; they take a few hundred MB on disk. The checks
# must not write: compare sha256sum of each image before and after the
# guest run.
set -euo pipefail

OUT="${1:?usage: $0 <out dir>}"
mkdir -p "$OUT"
for tool in sgdisk mkfs.vfat mkntfs mkfs.ext4 mkswap python3 losetup; do
	command -v "$tool" > /dev/null || { echo "ERROR: $tool missing" >&2; exit 1; }
done
MNT="$(mktemp -d)"
LOOP=""
cleanup() {
	mountpoint -q "$MNT" && sudo umount "$MNT"
	[[ -n "$LOOP" ]] && sudo losetup -d "$LOOP" 2> /dev/null || true
	rmdir "$MNT" 2> /dev/null || true
}
trap cleanup EXIT

attach() {
	LOOP="$(sudo losetup --find --show --partscan "$1")"
	sudo partprobe "$LOOP" 2> /dev/null || true
	sleep 1
}

detach() {
	sudo losetup -d "$LOOP"
	LOOP=""
}

# EFI partition with the given folders under EFI (one file in each).
make_esp() {
	local part="$1"; shift
	sudo mkfs.vfat -F 32 -n EFI "$part" > /dev/null
	sudo mount "$part" "$MNT"
	for folder in "$@"; do
		sudo mkdir -p "$MNT/EFI/$folder"
		echo "test" | sudo tee "$MNT/EFI/$folder/loader.efi" > /dev/null
	done
	[[ " $* " == *" Microsoft "* ]] && sudo mkdir -p "$MNT/EFI/Microsoft/Boot" \
		&& echo "test" | sudo tee "$MNT/EFI/Microsoft/Boot/bootmgfw.efi" > /dev/null
	sudo umount "$MNT"
}

# NTFS with Windows/System32 (and a hiberfil.sys header when asked).
make_ntfs() {
	local part="$1" label="$2" windows="$3" hiber="$4"
	sudo mkntfs -Q -L "$label" "$part" > /dev/null
	if [[ "$windows" == yes || -n "$hiber" ]]; then
		sudo mount -t ntfs-3g "$part" "$MNT" 2> /dev/null \
			|| sudo mount -t ntfs3 "$part" "$MNT"
		[[ "$windows" == yes ]] && sudo mkdir -p "$MNT/Windows/System32"
		if [[ -n "$hiber" ]]; then
			python3 -c "import sys; sys.stdout.buffer.write(b'$hiber' + bytes(4092))" \
				| sudo tee "$MNT/hiberfil.sys" > /dev/null
		fi
		sudo umount "$MNT"
	fi
}

# Sets the version of the NTFS journal's first restart page to 2.0, what
# Windows writes when Fast Startup keeps metadata. Same layout as
# system_check_ntfs_journal() in distro/rest/src/apps/installer/SystemCheck.cpp.
patch_journal_2_0() {
	sudo python3 - "$1" <<'PY'
import struct, sys
dev = sys.argv[1]
with open(dev, "r+b") as f:
    boot = f.read(512)
    assert boot[3:11] == b"NTFS    "
    sector = struct.unpack_from("<H", boot, 0x0b)[0]
    spc = boot[0x0d]
    spc = spc if spc <= 0x80 else 1 << (256 - spc)
    cluster = sector * spc
    rec = struct.unpack_from("<b", boot, 0x40)[0]
    rec = 1 << -rec if rec < 0 else rec * cluster
    mft = struct.unpack_from("<Q", boot, 0x30)[0]
    f.seek(mft * cluster + 2 * rec)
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
    # mkntfs leaves the journal empty (0xff), so write both restart pages:
    # "RSTR", update sequence at 0x1e (9 entries, number 1), page sizes
    # 4096, restart area at 0x30, version 2.0; in the area the client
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
        f.seek(lcn * cluster + offset)
        f.write(page)
print("journal restart pages written, version 2.0")
PY
}

GiB=$((1024 * 1024 * 1024))

# ---- windows.img ----
img="$OUT/windows.img"
rm -f "$img"; truncate -s $((100 * GiB)) "$img"
sgdisk -Z "$img" > /dev/null
sgdisk -n 1:0:+256M -t 1:EF00 -c 1:EFI \
	-n 2:0:+16M -t 2:0C01 -c 2:"Microsoft reserved" \
	-n 3:0:+70G -t 3:0700 -c 3:Windows \
	-n 4:0:+12G -t 4:8300 -c 4:ubuntu \
	-n 5:0:+1G -t 5:8200 -c 5:swap "$img" > /dev/null
attach "$img"
make_esp "${LOOP}p1" Microsoft ubuntu HP
make_ntfs "${LOOP}p3" Windows yes ""
sudo mkfs.ext4 -q -L ubuntu "${LOOP}p4"
sudo mkswap -L swap "${LOOP}p5" > /dev/null
detach

# ---- asleep.img ----
img="$OUT/asleep.img"
rm -f "$img"; truncate -s $((60 * GiB)) "$img"
sgdisk -Z "$img" > /dev/null
sgdisk -n 1:0:+256M -t 1:EF00 -c 1:EFI \
	-n 2:0:+40G -t 2:0700 -c 2:Windows \
	-n 3:0:+15G -t 3:0700 -c 3:Data "$img" > /dev/null
attach "$img"
make_esp "${LOOP}p1" Microsoft
make_ntfs "${LOOP}p2" Windows yes "HIBR"
make_ntfs "${LOOP}p3" Data no ""
patch_journal_2_0 "${LOOP}p3"
detach

# ---- bitlocker.img ----
img="$OUT/bitlocker.img"
rm -f "$img"; truncate -s $((40 * GiB)) "$img"
sgdisk -Z "$img" > /dev/null
sgdisk -n 1:0:+256M -t 1:EF00 -c 1:EFI \
	-n 2:0:+29G -t 2:0700 -c 2:Windows "$img" > /dev/null
attach "$img"
make_esp "${LOOP}p1" Microsoft
# A boot sector as BitLocker leaves it: jump, "-FVE-FS-", 0x55aa.
sudo python3 - "${LOOP}p2" <<'PY'
import sys
s = bytearray(512)
s[0:3] = b"\xeb\x58\x90"
s[3:11] = b"-FVE-FS-"
s[510:512] = b"\x55\xaa"
with open(sys.argv[1], "r+b") as f:
    f.write(s)
PY
detach

sha256sum "$OUT"/*.img | tee "$OUT/before.sha256"
echo "Done. Attach with: -drive file=$OUT/windows.img,format=raw,if=virtio (and the others)."
