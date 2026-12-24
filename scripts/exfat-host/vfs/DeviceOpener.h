/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef EXFAT_VFS_DEVICE_OPENER_H
#define EXFAT_VFS_DEVICE_OPENER_H

#include "system_dependencies.h"

class DeviceOpener {
public:
	DeviceOpener(const char*, int mode) : fMode(mode) {}
	int			Device() const { return 3; }
	bool		IsReadOnly() const { return (fMode & O_RWMASK) == O_RDONLY; }
	void		Keep() {}
	void*		InitCache(off_t blocks, uint32 blockSize);
	status_t	GetSize(off_t* _size);
private:
	int			fMode;
};

#endif
