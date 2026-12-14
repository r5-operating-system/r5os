// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// Renames the BFS volume on a device through the Storage Kit, as DriveSetup
// does: BPartition::ValidateSetContentName(), SetContentName() and
// CommitModifications(). Built and planted by scripts/bfs-phase0-test.py.
// Prints one line: "rename <status> <name read back>". With --raw first,
// ValidateSetContentName() is skipped, as a program that does not call it.


#include <stdio.h>
#include <string.h>

#include <DiskDevice.h>
#include <DiskDeviceRoster.h>
#include <Partition.h>


int
main(int argc, char** argv)
{
	bool raw = argc == 4 && !strcmp(argv[1], "--raw");
	if (raw) {
		argv++;
		argc--;
	}
	if (argc != 3) {
		fprintf(stderr, "usage: %s [--raw] <device> <name>\n", argv[0]);
		return 2;
	}

	BDiskDeviceRoster roster;
	BDiskDevice device;
	BPartition* partition;
	status_t status = roster.GetPartitionForPath(argv[1], &device,
		&partition);
	if (status == B_OK)
		status = device.PrepareModifications();
	// As DriveSetup: the disk system cuts or refuses the name first.
	BString validated(argv[2]);
	if (status == B_OK) {
		if (!raw)
			status = partition->ValidateSetContentName(&validated);
		if (status == B_OK)
			status = partition->SetContentName(validated.String());
		if (status == B_OK)
			status = device.CommitModifications(true);
		else
			device.CancelModifications();
	}

	BString name("-");
	BDiskDevice again;
	BPartition* partitionAgain;
	if (roster.GetPartitionForPath(argv[1], &again, &partitionAgain) == B_OK)
		name = partitionAgain->ContentName();

	printf("rename %" B_PRId32 " %s\n", status, name.String());
	return status == B_OK ? 0 : 1;
}
