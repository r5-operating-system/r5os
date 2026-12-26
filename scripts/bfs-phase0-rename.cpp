// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// Renames the BFS volume on a device through the Storage Kit, as DriveSetup
// does: BPartition::ValidateSetContentName(), SetContentName() and
// CommitModifications(). Built and planted by scripts/bfs-phase0-test.py.
// Prints one line: "rename <status> <name read back>". With --raw first,
// ValidateSetContentName() is skipped, as a program that does not call it.
// With --kernel first, the Storage Kit is skipped too: the name goes
// straight to _kern_set_partition_content_name(), so that the file system's
// own checks (mounted, not cleanly unmounted) are what answers.


#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <DiskDevice.h>
#include <DiskDeviceRoster.h>
#include <Partition.h>
#include <String.h>

#include <ddm_userland_interface_defs.h>
#include <syscalls.h>


static user_partition_data*
find_partition(user_partition_data* data, partition_id id)
{
	if (data->id == id)
		return data;
	for (int32 i = 0; i < data->child_count; i++) {
		user_partition_data* found = find_partition(data->children[i], id);
		if (found != NULL)
			return found;
	}
	return NULL;
}


// The change counter the kernel expects, from the device's data.
static status_t
change_counter(partition_id deviceID, partition_id id, int32* _counter)
{
	size_t needed = 0;
	status_t status = _kern_get_disk_device_data(deviceID, false, NULL, 0,
		&needed);
	if (status != B_OK && status != B_BUFFER_OVERFLOW)
		return status;
	user_disk_device_data* data = (user_disk_device_data*)malloc(needed);
	if (data == NULL)
		return B_NO_MEMORY;
	status = _kern_get_disk_device_data(deviceID, false, data, needed,
		&needed);
	if (status == B_OK) {
		user_partition_data* partition = find_partition(
			&data->device_partition_data, id);
		if (partition != NULL)
			*_counter = partition->change_counter;
		else
			status = B_ENTRY_NOT_FOUND;
	}
	free(data);
	return status;
}


int
main(int argc, char** argv)
{
	bool raw = argc == 4 && !strcmp(argv[1], "--raw");
	bool kernel = argc == 4 && !strcmp(argv[1], "--kernel");
	if (raw || kernel) {
		argv++;
		argc--;
	}
	if (argc != 3) {
		fprintf(stderr, "usage: %s [--raw|--kernel] <device> <name>\n",
			argv[0]);
		return 2;
	}

	BDiskDeviceRoster roster;
	BDiskDevice device;
	BPartition* partition;
	status_t status = roster.GetPartitionForPath(argv[1], &device,
		&partition);
	if (status == B_OK && kernel) {
		int32 counter = 0;
		status = change_counter(device.ID(), partition->ID(), &counter);
		if (status == B_OK) {
			status = _kern_set_partition_content_name(partition->ID(),
				&counter, argv[2]);
		}
	} else if (status == B_OK)
		status = device.PrepareModifications();
	// As DriveSetup: the disk system cuts or refuses the name first.
	BString validated(argv[2]);
	if (status == B_OK && !kernel) {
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
