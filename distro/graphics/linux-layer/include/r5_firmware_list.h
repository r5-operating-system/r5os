/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_FIRMWARE_LIST_H
#define R5_FIRMWARE_LIST_H


#ifdef __cplusplus
extern "C" {
#endif

/*	Where the maker's files are, in this order: what somebody added, then the
	packages. Below it the name that Linux asks for. */
#define R5_FIRMWARE_FOLDERS { \
	"/boot/system/non-packaged/data/firmware/", \
	"/boot/system/data/firmware/" \
}

/*	1 when the file is on R5's list and has exactly the contents that are written
	there. Without data: only whether the name is on it. */
int r5_firmware_is_known(const char* name, const void* data, unsigned long size);

#ifdef __cplusplus
}
#endif


#endif	/* R5_FIRMWARE_LIST_H */
