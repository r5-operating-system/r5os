/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	installer-check: prints what SystemCheck finds on each disk, for the
	guest test (scripts/installer-next-to-guest.sh). It only reads; with
	--no-mount it does not mount either.

	installer-check [--no-mount] [<device path>]
*/


#include <stdio.h>
#include <string.h>

#include <DiskDevice.h>
#include <DiskDeviceRoster.h>
#include <Path.h>
#include <StringForSize.h>

#include "SystemCheck.h"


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
print_check(BDiskDevice& device, uint32 flags)
{
	BPath path;
	device.GetPath(&path);
	SystemCheck check(device.ID(), flags);
	printf("disk %s (%s)\n", path.Path(), size_text(device.Size()));
	if (check.InitCheck() != B_OK) {
		printf("  error: %s\n", strerror(check.InitCheck()));
		return;
	}
	const system_check_health& health = check.Health();
	printf("  health: media %s, read only %s, read errors %d, smart %s\n",
		strerror(health.mediaStatus), health.readOnly ? "yes" : "no",
		(int)health.readErrors, health.smartAvailable ? "yes" : "no");
	for (int32 i = 0; i < check.CountPartitions(); i++) {
		const system_check_partition* partition = check.PartitionAt(i);
		printf("  partition %d: %s, used %s, \"%s\" \"%s\" hiberfil \"%s\":",
			(int)partition->id, size_text(partition->size),
			size_text(partition->used), partition->contentType.String(),
			partition->volumeName.String(), partition->hiberHeader);
		print_flags(partition->flags);
		printf("\n");
	}
	for (int32 i = 0; i < check.CountSystems(); i++) {
		const system_check_system* system = check.SystemAt(i);
		printf("  system: %s (EFI folder \"%s\", partition %d)\n",
			system->name.String(), system->espFolder.String(),
			(int)system->partition);
	}
	const system_check_room* suggested = check.SuggestedRoom();
	for (int32 i = 0; i < check.CountRooms(); i++) {
		// One size_text() per printf(): its buffers are reused.
		const system_check_room* room = check.RoomAt(i);
		printf("  room%s: %s", room == suggested ? " (chosen)" : "",
			room->needsResize ? room->systemName.String() : "free space");
		printf(" %s", size_text(room->size));
		if (room->r5Maximum >= room->r5Minimum && room->r5Maximum > 0) {
			if (room->needsResize)
				printf(", other keeps %s", size_text(room->otherKeeps));
			printf(", R5 %s", size_text(room->r5Minimum));
			printf(" to %s", size_text(room->r5Maximum));
			printf(", suggested %s", size_text(room->r5Suggested));
		} else
			printf(", no room for R5");
		printf(": %s\n", verdict_name(room->verdict));
	}
	printf("  names: %s\n", check.SystemNames().String());
	printf("  verdict: %s (reasons 0x%x)\n", verdict_name(check.Verdict()),
		(unsigned)check.Reasons());
}


int
main(int argc, char** argv)
{
	uint32 flags = kSystemCheckMayMount;
	const char* only = NULL;
	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "--no-mount") == 0)
			flags &= ~kSystemCheckMayMount;
		else if (argv[i][0] != '-')
			only = argv[i];
		else {
			fprintf(stderr, "usage: %s [--no-mount] [<device path>]\n",
				argv[0]);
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
		print_check(device, flags);
		found++;
	}
	return found > 0 ? 0 : 1;
}
