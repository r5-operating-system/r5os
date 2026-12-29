/*
 * Copyright 2011, Jérôme Duval, korli@users.berlios.de.
 * Copyright 2014 Haiku, Inc. All rights reserved.
 *
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Jérôme Duval, korli@users.berlios.de
 *		John Scipione, jscipione@gmail.com
 */


#include "Utility.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "exfat_update.h"
// SPDX-SnippetEnd


status_t
get_volume_name(struct exfat_entry* entry, char* name, size_t length)
{
	if (entry == NULL || name == NULL)
		return B_BAD_VALUE;

	if (entry->type == EXFAT_ENTRY_TYPE_NOT_IN_USE)
		strlcpy(name, "", length);
	else if (entry->type == EXFAT_ENTRY_TYPE_LABEL) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (entry->volume_label.length > B_COUNT_OF(entry->volume_label.name))
			return B_BAD_DATA;
		// The entry can be in a block of the block cache that is only read. A
		// change there would go to the disk with the next change of the block.
		uint16 label[B_COUNT_OF(entry->volume_label.name)];
		memcpy(label, entry->volume_label.name, sizeof(label));
		exfat_repair_name(label, entry->volume_label.length);
		ssize_t utf8Length = utf16le_to_utf8(label, entry->volume_label.length,
			name, length);
		// SPDX-SnippetEnd
		if (utf8Length < 0)
			return (status_t)utf8Length;
	} else
		return B_NAME_NOT_FOUND;

	return B_OK;
}


void
get_default_volume_name(off_t partitionSize, char* name, size_t length)
{
	off_t divisor = 1ULL << 40;
	char unit = 'T';
	if (partitionSize < divisor) {
		divisor = 1UL << 30;
		unit = 'G';
		if (partitionSize < divisor) {
			divisor = 1UL << 20;
			unit = 'M';
		}
	}

	double size = double((10 * partitionSize + divisor - 1) / divisor);
		// %g in the kernel does not support precision...

	snprintf(name, length, "%g%ciB ExFAT Volume", size / 10, unit);
}
