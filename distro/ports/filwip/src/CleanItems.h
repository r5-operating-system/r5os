/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What FilWip can erase.
 */
#ifndef CLEAN_ITEMS_H
#define CLEAN_ITEMS_H


#include <String.h>

#include <vector>

#include "Eraser.h"


enum clean_item {
	kItemTrash = 0,
	kItemQueries,
	kItemStoreFiles,
	kItemWebCache,
	kItemWebCookies,
	kItemWebHistory,
	kItemWebSession,
	kItemNetSurfCookies,
	kItemNetSurfHistory,
	kItemTerminalHistory,
	kItemPlaylist,
	kItemCount
};


struct CleanTarget {
	BString			path;
	Eraser::Kind	kind;
	BString			top;
	dev_t			device;
		// For a trash: from top on, every step to path is a real folder on
		// this device. No top for what is in the person's own folder.
};


// The name an item has in the settings; it never changes.
const char*	item_key(int32 item);
int32		item_for_key(const char* key);

BString		item_group(int32 item);
BString		item_name(int32 item);
// What it is, or what happens when it is erased.
BString		item_text(int32 item);
bool		item_is_default(int32 item);

// Whether the program it belongs to is there at all.
bool		item_exists(int32 item);
// The program that has to be closed first, "" when there is none. It would
// write the same files again when it closes.
BString		item_blocked_by(int32 item);

// Only this person's own places, asked from find_directory() each time.
void		get_item_targets(int32 item, std::vector<CleanTarget>& targets);


#endif	// CLEAN_ITEMS_H
