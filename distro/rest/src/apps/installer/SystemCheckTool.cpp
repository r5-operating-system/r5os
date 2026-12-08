/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	installer-check: prints what SystemCheck finds on each disk, for the
	guest test (scripts/installer-next-to-guest.sh). It only reads; with
	--no-mount it does not mount either. --resize-dry-run also runs
	ntfsresize's minimum and its dry run (--no-action) for the room chosen
	in advance; it never runs the real resize.
/*!	installer-check: prints what BSystemCheck (libr5storage.so) finds on
	each disk, for the guest test (scripts/installer-next-to-guest.sh). It
	only reads; with --no-mount it does not mount either.

	installer-check [--no-mount] [--resize-dry-run] [<device path>]
*/


#include <stdio.h>
#include <string.h>

#include <DiskDevice.h>
#include <DiskDeviceRoster.h>
#include <Path.h>
#include <R5Storage.h>
#include <StringForSize.h>

#include "NtfsResize.h"
#include "SystemCheck.h"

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
	off_t newSize = (room->size - room->r5Suggested) / (1024 * 1024)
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
	device.GetPath(&path);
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
	if (resizeDryRun && suggested != NULL && suggested->needsResize
		&& check.Verdict() == SYSTEM_CHECK_POSSIBLE) {
		dry_run(suggested);
	}
}


int
main(int argc, char** argv)
{
	uint32 flags = B_SYSTEM_CHECK_MAY_MOUNT;
	const char* only = NULL;
	bool resizeDryRun = false;
	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--no-mount") == 0)
			flags &= ~kSystemCheckMayMount;
		else if (strcmp(argv[i], "--resize-dry-run") == 0)
			resizeDryRun = true;
			flags &= ~B_SYSTEM_CHECK_MAY_MOUNT;
		else if (argv[i][0] != '-')
			only = argv[i];
		else {
			fprintf(stderr, "usage: %s [--no-mount] [--resize-dry-run] "
				"[<device path>]\n", argv[0]);
			return 2;
		}
	}

	BDiskDeviceRoster roster;
	BDiskDevice device;
	int found = 0;
	while (roster.GetNextDevice(&device) == B_OK) {
		BPath path;
		device.GetPath(&path);
		if (only != NULL && strcmp(path.Path(), only) != 0)
			continue;
		print_check(device, flags, resizeDryRun);
		found++;
	}
	return found > 0 ? 0 : 1;
}
