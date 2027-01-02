// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// The little of the kernel that display_audio.cpp uses, for
// scripts/test-hda-screens.sh, on top of the stand-ins of scripts/sleep-host.
#ifndef HDA_HOST_KERNEL_EXPORT_H
#define HDA_HOST_KERNEL_EXPORT_H

#include <lock.h>

enum { B_BAD_VALUE = -40, B_ENTRY_NOT_FOUND = -41, B_BAD_DATA = -42 };
enum { B_MODULE_INIT = 1, B_MODULE_UNINIT = 2 };

struct module_info {
	const char*	name;
	uint32		flags;
	status_t	(*std_ops)(int32, ...);
};

#endif
