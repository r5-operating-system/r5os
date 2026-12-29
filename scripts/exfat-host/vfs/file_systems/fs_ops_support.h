/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef EXFAT_VFS_FS_OPS_SUPPORT_H
#define EXFAT_VFS_FS_OPS_SUPPORT_H

#include "system_dependencies.h"

inline int
open_mode_to_access(int openMode)
{
	switch (openMode & O_RWMASK) {
		case O_RDONLY:
			return R_OK;
		case O_WRONLY:
			return W_OK;
		default:
			return R_OK | W_OK;
	}
}

inline struct dirent*
next_dirent(struct dirent* entry, size_t nameLength, size_t& bufferRemaining)
{
	size_t length = offsetof(struct dirent, d_name) + nameLength + 1;
	length = (length + alignof(struct dirent) - 1)
		& ~(alignof(struct dirent) - 1);
	entry->d_reclen = (uint16)length;
	if (length >= bufferRemaining) {
		bufferRemaining = 0;
		return NULL;
	}
	bufferRemaining -= length;
	return (struct dirent*)((uint8*)entry + length);
}

#endif
