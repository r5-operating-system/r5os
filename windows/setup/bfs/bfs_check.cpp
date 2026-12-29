/*
 * SPDX-FileCopyrightText: 2008-2017 Axel Dörfler, axeld@pinc-software.de
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	BFS's own check of a mounted volume, without changing anything: the
	ioctls that bfs_shell's command_checkfs.cpp uses, for any mount point
	and with the result returned instead of only printed.
*/


#include "bfs_check.h"

#include "fssh_stdio.h"
#include "syscalls.h"

#include "bfs.h"
#include "bfs_control.h"


namespace FSShell {


fssh_status_t
r5_bfs_check(const char* mountPoint, BFSCheckResult& checkResult)
{
	memset(&checkResult, 0, sizeof(checkResult));

	int rootDir = _kern_open_dir(-1, mountPoint);
	if (rootDir < 0)
		return rootDir;

	struct check_control result;
	memset(&result, 0, sizeof(result));
	result.magic = BFS_IOCTL_CHECK_MAGIC;
	result.flags = 0;
		// Check only: no BFS_FIX_* flag.

	fssh_status_t status = _kern_ioctl(rootDir, BFS_IOCTL_START_CHECKING,
		&result, sizeof(result));
	if (status != B_OK) {
		_kern_close(rootDir);
		return status;
	}

	while (_kern_ioctl(rootDir, BFS_IOCTL_CHECK_NEXT_NODE, &result,
			sizeof(result)) == B_OK) {
		checkResult.nodes++;
		if (result.errors != 0) {
			checkResult.nodesWithErrors++;
			if (checkResult.nodesWithErrors <= 50) {
				fssh_dprintf("checkfs: %s (inode %" FSSH_B_PRIdINO
					"): errors 0x%" B_PRIx32 "\n", result.name, result.inode,
					result.errors);
			}
		}
	}

	status = _kern_ioctl(rootDir, BFS_IOCTL_STOP_CHECKING, &result,
		sizeof(result));
	_kern_close(rootDir);
	if (status != B_OK)
		return status;

	if ((result.errors & BFS_CHECK_INCOMPLETE) != 0) {
		fssh_dprintf("checkfs: not every node could be read\n");
		checkResult.nodesWithErrors++;
	}
	checkResult.missing = result.stats.missing;
	checkResult.alreadySet = result.stats.already_set;
	checkResult.freed = result.stats.freed;

	if (result.status == B_ENTRY_NOT_FOUND)
		result.status = B_OK;
	return result.status;
}


}	// namespace FSShell
