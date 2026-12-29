/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	The firmware that R5 gives to a maker's driver: only the files of
	distro/gpu-firmware/firmware.tsv, each exactly as it is there. The build makes
	the rows from that list (make-table.py). Knows nothing of Linux.
*/


#include <string.h>

#include <r5_sha256.h>

#include "r5_firmware_list.h"


static const struct {
	const char*	name;
	const char*	digest;
} kFiles[] = {
#include "r5_firmware_rows.h"
};


int
r5_firmware_is_known(const char* name, const void* data, unsigned long size)
{
	for (size_t i = 0; i < sizeof(kFiles) / sizeof(kFiles[0]); i++) {
		if (strcmp(kFiles[i].name, name) != 0)
			continue;
		return data == NULL || r5_sha256_matches((const uint8_t*)data, size,
			kFiles[i].digest);
	}
	return 0;
}
