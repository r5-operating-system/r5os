#!/bin/bash
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
#
# Host test of the NTFS driver (issues #6446 and #6447): the whole driver with
# its NTFS library, on a small volume in a file, with a made-up VFS around it
# (scripts/ntfs-host). It reads the unchanged files of the driver from the Haiku
# tree and changes nothing there. Less than a minute.
#
#   scripts/test-ntfs.sh                  this tree: must pass
#   scripts/test-ntfs.sh -s <dir>         kernel_interface.cpp, lowntfs.c, lowntfs.h
#                                         and ntfs.h from <dir>
#   scripts/test-ntfs.sh ... <part>       one part: memory, folders, open, names,
#                                         unsaved, busy, user, unmount, paths, rules,
#                                         short, full, deleted,
#                                         space or last
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
haiku=${HAIKU:-$HOME/r5os/haiku}
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
driver=src/add-ons/kernel/file_systems/ntfs
mkdir "$out/ntfs" "$out/stubs" "$out/stubs-cpp" "$out/o"
cp -r "$haiku/$driver/." "$out/ntfs/"
cp -r "$root/distro/rest/$driver/." "$out/ntfs/"
if [ "${1:-}" = -s ]; then
	for file in kernel_interface.cpp lowntfs.c lowntfs.h ntfs.h; do
		cp "$2/$file" "$out/ntfs/"
	done
	shift 2
fi

# the kernel's headers: host.h has what the driver needs of them
for header in KernelExport.h StorageDefs.h SupportDefs.h Drivers.h; do
	echo '#include "host.h"' > "$out/stubs/$header"
done
# Linux's own calls for disks, which device.c would use
mkdir "$out/stubs/sys" "$out/stubs/linux"
for header in sys/mount.h linux/hdreg.h linux/fs.h linux/fd.h; do
	: > "$out/stubs/$header"
done
mkdir -p "$out/stubs-cpp/util" "$out/stubs-cpp/file_systems" "$out/stubs-cpp/vm"
for header in dirent.h util/kernel_cpp.h util/AutoLock.h fs_cache.h fs_info.h \
		kernel.h vm/VMCache.h file_cache.h vfs.h lock.h fs_volume.h NodeMonitor.h \
		file_systems/DeviceOpener.h file_systems/fs_ops_support.h; do
	echo '#include "host.h"' > "$out/stubs-cpp/$header"
done
cp "$haiku/headers/private/shared/AutoDeleter.h" "$out/stubs-cpp/"

flags=(-g -O1 -w -Ulinux -fno-strict-aliasing -D_GNU_SOURCE -D__HAIKU__=1 -DHAVE_CONFIG_H=1
	-Dst_crtim=st_ctim -Datoul=atol -I"$out/stubs" -I"$root/scripts/ntfs-host" -I"$out/ntfs"
	-I"$out/ntfs/libntfs" -I"$out/ntfs/utils")
cat > "$out/compile" <<END
#!/bin/bash
set -e
object="$out/o/\$(basename "\$1").o"
case "\$1" in
	*.cpp) nice g++ -std=c++17 -I"$out/stubs-cpp" ${flags[*]@Q} -c "\$1" -o "\$object";;
	*) nice gcc -std=gnu11 -Wno-incompatible-pointer-types ${flags[*]@Q} -c "\$1" -o "\$object";;
esac
END
{
	for file in "$out"/ntfs/libntfs/*.c; do
		case "$(basename "$file")" in
			ioctl.c|win32_io.c) ;;
			*) echo "$file";;
		esac
	done
	for name in attrdef sd boot mkntfs utils; do
		echo "$out/ntfs/utils/$name.c"
	done
	echo "$out/ntfs/lowntfs.c"
	echo "$out/ntfs/kernel_interface.cpp"
	echo "$root/scripts/ntfs-host/ntfs_test.cpp"
	echo "$root/scripts/ntfs-host/link.cpp"
} | xargs -P 4 -n 1 bash "$out/compile"
g++ -Wl,--wrap=ntfs_delete,--wrap=ntfs_link,--wrap=ntfs_inode_lookup_by_name,--wrap=ntfs_index_remove -o "$out/ntfs_test" "$out"/o/*.o -lpthread
truncate -s 64M "$out/image"
timeout 120 "$out/ntfs_test" "$out/image" "$@"
