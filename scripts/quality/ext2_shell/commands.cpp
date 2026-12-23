/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


// Extra commands of the ext2 host test: the plain system calls. The shell's own
// mv moves into an existing directory, and its rm looks before it removes.


#include <stdlib.h>

#include "fssh.h"
#include "fssh_errors.h"
#include "fssh_node_monitor.h"
#include "fssh_stat.h"
#include "syscalls.h"


namespace FSShell {


static fssh_status_t
command_rename(int argc, const char* const* argv)
{
	if (argc != 3)
		return FSSH_B_BAD_VALUE;
	return _kern_rename(-1, argv[1], -1, argv[2]);
}


static fssh_status_t
command_rmdir(int argc, const char* const* argv)
{
	if (argc != 2)
		return FSSH_B_BAD_VALUE;
	return _kern_remove_dir(-1, argv[1]);
}


static fssh_status_t
command_truncate(int argc, const char* const* argv)
{
	if (argc != 3)
		return FSSH_B_BAD_VALUE;
	struct fssh_stat stat = {};
	stat.fssh_st_size = strtoll(argv[2], NULL, 10);
	return _kern_write_stat(-1, argv[1], false, &stat, sizeof(stat),
		FSSH_B_STAT_SIZE);
}


static fssh_status_t
command_unlink(int argc, const char* const* argv)
{
	if (argc != 2)
		return FSSH_B_BAD_VALUE;
	return _kern_unlink(-1, argv[1]);
}


void
register_additional_commands()
{
	CommandManager::Default()->AddCommand(command_rename, "rename",
		"rename(2)");
	CommandManager::Default()->AddCommand(command_rmdir, "rmdir",
		"rmdir(2)");
	CommandManager::Default()->AddCommand(command_truncate, "truncate",
		"truncate(2)");
	CommandManager::Default()->AddCommand(command_unlink, "unlink",
		"unlink(2)");
}


}	// namespace FSShell
