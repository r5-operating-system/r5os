/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	installer-check: prints what BSystemCheck (libr5storage.so) finds on
	each disk, for the guest test (scripts/installer-next-to-guest.sh). It
	only reads; with --no-mount it does not mount either. --resize-dry-run
	also runs ntfsresize's minimum and its dry run (--no-action) for the
	room chosen in advance; it never runs the real resize. --hold tests that
	nobody can mount an NTFS partition that a program holds, or change the
	partitions around it; it mounts read-only, and changes nothing.

	installer-check [--no-mount] [--resize-dry-run] [<device path>]
	installer-check --hold <partition device path>
*/


#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <DiskDevice.h>
#include <DiskDeviceRoster.h>
#include <fs_volume.h>
#include <Path.h>
#include <R5Storage.h>
#include <StringForSize.h>

#include <ddm_userland_interface_defs.h>
#include <r5_devfs_defs.h>
#include <syscalls.h>

#include "NtfsResize.h"

using namespace BStorageKit;


static const char* kVerdicts[] = {
	"possible", "no other system", "disk problem", "encrypted",
	"not shut down", "not inspected", "dynamic disk", "read only", "no partition slot",
	"no start partition", "space unknown", "cannot shrink",
	"too little room"
};


static const char*
verdict_name(int32 verdict)
{
	if (verdict < 0
		|| verdict >= (int32)(sizeof(kVerdicts) / sizeof(kVerdicts[0]))) {
		return "?";
	}
	return kVerdicts[verdict];
}


static const char*
size_text(off_t bytes)
{
	// A ring of buffers, so a few sizes fit in one printf(); callers keep
	// it to at most two per call.
	static char buffers[8][64];
	static int next = 0;
	char* buffer = buffers[next++ % 8];
	if (bytes < 0)
		return "unknown";
	return string_for_size((double)bytes, buffer, 64);
}


static void
print_flags(uint32 flags)
{
	static const char* kNames[] = {
		"ntfs", "windows-folder", "bitlocker", "hibernated",
		"cached-metadata", "journal-not-clean", "ext", "btrfs", "swap",
		"luks", "esp", "msr", "recovery", "dynamic", "other-system",
		"read-error", "read-only", "not-inspected"
	};
	for (size_t i = 0; i < sizeof(kNames) / sizeof(kNames[0]); i++) {
		if ((flags & (1U << i)) != 0)
			printf(" %s", kNames[i]);
	}
}


static void
print_progress(float percent, const char* line, void* cookie)
{
	if (percent < 0)
		printf("    | %s\n", line);
}


static void
dry_run(const system_check_room* room)
{
	BDiskDeviceRoster roster;
	BDiskDevice device;
	BPartition* partition = NULL;
	BPath path;
	if (roster.GetPartitionWithID(room->source, &device, &partition) != B_OK
		|| partition->GetPath(&path) != B_OK) {
		printf("  dry run: no partition\n");
		return;
	}
	if (partition->IsMounted()) {
		printf("  dry run: skipped, %s is mounted\n", path.Path());
		return;
	}
	off_t minimum = 0;
	BString log;
	status_t status = install_ntfs_minimum_size(path.Path(), &minimum, &log);
	printf("  minimum: %s (%s)\n", size_text(status == B_OK ? minimum : -1),
		strerror(status));
	off_t newSize = (room->size - room->r5_suggested) / (1024 * 1024)
		* (1024 * 1024);
	printf("  dry run to %s:\n", size_text(newSize));
	status = install_ntfs_resize_dry_run(path.Path(), newSize, print_progress,
		NULL, &log);
	printf("  dry run: %s\n", status == B_OK ? "ok" : strerror(status));
}


static void
print_check(BDiskDevice& device, uint32 flags, bool resizeDryRun)
{
	BPath path;
	if (device.GetPath(&path) != B_OK || path.Path() == NULL) {
		printf("disk %" B_PRId32 ": no path\n", device.ID());
		return;
	}
	BSystemCheck check(device.ID(), flags);
	printf("disk %s (%s)\n", path.Path(), size_text(device.Size()));
	if (check.InitCheck() != B_OK) {
		printf("  error: %s\n", strerror(check.InitCheck()));
		return;
	}
	const system_check_health& health = check.Health();
	printf("  health: media %s, read only %s, read errors %d, smart %s\n",
		strerror(health.media_status), health.read_only ? "yes" : "no",
		(int)health.read_errors, health.smart_available ? "yes" : "no");
	for (int32 i = 0; i < check.CountPartitions(); i++) {
		const system_check_partition* partition = check.PartitionAt(i);
		printf("  partition %d: %s, used %s, \"%s\" \"%s\" hiberfil \"%s\":",
			(int)partition->id, size_text(partition->size),
			size_text(partition->used), partition->content_type.String(),
			partition->volume_name.String(), partition->hiber_header);
		print_flags(partition->flags);
		printf("\n");
	}
	for (int32 i = 0; i < check.CountSystems(); i++) {
		const system_check_system* system = check.SystemAt(i);
		printf("  system: %s (EFI folder \"%s\", partition %d)\n",
			system->name.String(), system->esp_folder.String(),
			(int)system->partition);
	}
	const system_check_room* suggested = check.SuggestedRoom();
	for (int32 i = 0; i < check.CountRooms(); i++) {
		// One size_text() per printf(): its buffers are reused.
		const system_check_room* room = check.RoomAt(i);
		printf("  room%s: %s", room == suggested ? " (chosen)" : "",
			room->needs_resize ? room->system_name.String() : "free space");
		printf(" %s", size_text(room->size));
		if (room->r5_maximum >= room->r5_minimum && room->r5_maximum > 0) {
			if (room->needs_resize)
				printf(", other keeps %s", size_text(room->other_keeps));
			printf(", R5 %s", size_text(room->r5_minimum));
			printf(" to %s", size_text(room->r5_maximum));
			printf(", suggested %s", size_text(room->r5_suggested));
		} else
			printf(", no room for R5");
		printf(": %s\n", verdict_name(room->verdict));
	}
	printf("  names: %s\n", check.SystemNames().String());
	printf("  verdict: %s (reasons 0x%x)\n", verdict_name(check.Verdict()),
		(unsigned)check.Reasons());
	if (resizeDryRun && suggested != NULL && suggested->needs_resize
		&& check.Verdict() == B_SYSTEM_CHECK_POSSIBLE) {
		dry_run(suggested);
	}
}


static bool
check_status(const char* what, status_t status, status_t expected)
{
	printf("hold: %s %s: %s\n", status == expected ? "ok" : "FAILED", what,
		strerror(status));
	return status == expected;
}


/*!	A mount that works is undone at once. */
static status_t
try_mount(const char* device)
{
	static const char* kPoint = "/tmp/installer-check-hold";
	if (mkdir(kPoint, 0700) != 0 && errno != EEXIST)
		return errno;
	dev_t volume = fs_mount_volume(kPoint, device, "ntfs", B_MOUNT_READ_ONLY,
		NULL);
	status_t status = volume < 0 ? (status_t)volume
		: fs_unmount_volume(kPoint, 0);
	rmdir(kPoint);
	return status;
}


static const user_partition_data*
find_partition(const user_partition_data* partition, partition_id id)
{
	if (partition->id == id)
		return partition;
	for (int32 i = 0; i < partition->child_count; i++) {
		const user_partition_data* found
			= find_partition(partition->children[i], id);
		if (found != NULL)
			return found;
	}
	return NULL;
}


/*!	Asks for a check of the partition table that \a device is in. That needs
	the table for itself, as adding and removing a partition does, but it writes
	nothing. Most tables cannot be checked: that is another error than B_BUSY.
*/
static status_t
try_table(const char* device)
{
	BDiskDeviceRoster roster;
	BDiskDevice disk;
	BPartition* partition = NULL;
	status_t status = roster.GetPartitionForPath(device, &disk, &partition);
	if (status != B_OK)
		return status;
	if (partition->Parent() == NULL)
		return B_BAD_VALUE;
	const partition_id table = partition->Parent()->ID();

	size_t size = 0;
	_kern_get_disk_device_data(table, false, NULL, 0, &size);
	user_disk_device_data* data = (user_disk_device_data*)malloc(size);
	if (data == NULL)
		return B_NO_MEMORY;
	status = _kern_get_disk_device_data(table, false, data, size, &size);
	if (status == B_OK) {
		const user_partition_data* found
			= find_partition(&data->device_partition_data, table);
		if (found != NULL) {
			int32 changeCounter = found->change_counter;
			status = _kern_repair_partition(table, &changeCounter, true);
		} else
			status = B_ENTRY_NOT_FOUND;
	}
	free(data);
	return status;
}


static bool
check_table(const char* what, const char* device, bool expectBusy)
{
	status_t status = try_table(device);
	const bool ok = (status == B_BUSY) == expectBusy
		&& status != B_ENTRY_NOT_FOUND && status != B_BAD_VALUE;
	printf("hold: %s %s: %s\n", ok ? "ok" : "FAILED", what, strerror(status));
	return ok;
}


/*!	A child with a copy of our descriptors, until it is killed. */
static pid_t
start_child()
{
	pid_t child = fork();
	if (child == 0) {
		while (true)
			pause();
	}
	return child;
}


static void
end_child(pid_t child)
{
	kill(child, SIGKILL);
	waitpid(child, NULL, 0);
}


/*!	What install_ntfs_shrink() counts on: a hold keeps mounts, other holds and
	changes of the partition table out, a child has it too, and it ends with the
	last program that has it, or when one of them says so.
*/
static int
test_hold(const char* device)
{
	bool ok = check_table("table before", device, false);
	int hold = install_ntfs_hold(device);
	if (!check_status("hold", hold < 0 ? hold : B_OK, B_OK))
		return 1;
	ok &= check_status("mount while held", try_mount(device), B_BUSY);
	ok &= check_table("table while held", device, true);
	int second = install_ntfs_hold(device);
	ok &= check_status("second hold", second < 0 ? second : B_OK, B_BUSY);
	if (second >= 0)
		close(second);

	pid_t child = start_child();
	close(hold);
	if (child < 0)
		return 1;
	ok &= check_status("mount while a child has it", try_mount(device), B_BUSY);
	end_child(child);
	// Its descriptors can be closed a moment after waitpid() returned.
	status_t status = B_BUSY;
	for (int i = 0; i < 50 && status == B_BUSY; i++) {
		if (i > 0)
			usleep(100000);
		status = try_mount(device);
	}
	ok &= check_status("mount after the child was killed", status, B_OK);

	hold = install_ntfs_hold(device);
	ok &= check_status("hold again", hold < 0 ? hold : B_OK, B_OK);
	if (hold >= 0) {
		child = start_child();
		ok &= child > 0;
		ok &= check_status("release",
			ioctl(hold, R5_DEVFS_RELEASE_PARTITION) == 0 ? B_OK : errno, B_OK);
		ok &= check_status("mount after the release", try_mount(device), B_OK);
		ok &= check_table("table after the release", device, false);
		if (child > 0)
			end_child(child);
		close(hold);
	}
	printf("hold: %s\n", ok ? "all passed" : "FAILED");
	return ok ? 0 : 1;
}


int
main(int argc, char** argv)
{
	if (argc == 3 && strcmp(argv[1], "--hold") == 0)
		return test_hold(argv[2]);

	uint32 flags = B_SYSTEM_CHECK_MAY_MOUNT;
	const char* only = NULL;
	bool resizeDryRun = false;
	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--no-mount") == 0)
			flags &= ~B_SYSTEM_CHECK_MAY_MOUNT;
		else if (strcmp(argv[i], "--resize-dry-run") == 0)
			resizeDryRun = true;
		else if (argv[i][0] != '-')
			only = argv[i];
		else {
			fprintf(stderr, "usage: %s [--no-mount] [--resize-dry-run] "
				"[<device path>]\n       %s --hold <partition>\n", argv[0],
				argv[0]);
			return 2;
		}
	}

	BDiskDeviceRoster roster;
	BDiskDevice device;
	int found = 0;
	while (roster.GetNextDevice(&device) == B_OK) {
		BPath path;
		if (device.GetPath(&path) != B_OK || path.Path() == NULL)
			continue;
		if (only != NULL && strcmp(path.Path(), only) != 0)
			continue;
		print_check(device, flags, resizeDryRun);
		found++;
	}
	return found > 0 ? 0 : 1;
}
