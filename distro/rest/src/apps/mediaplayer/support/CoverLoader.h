/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The cover of a song: the picture in the file itself, or else the picture
 * that the player found beside it.
 */
#ifndef COVER_LOADER_H
#define COVER_LOADER_H


#include <Entry.h>
#include <Messenger.h>


enum {
	// "ref": the song, "cover": an archived BBitmap. No message without one.
	MSG_COVER_LOADED = 'cvld'
};


// Reads in a thread of its own and sends MSG_COVER_LOADED. image can be NULL.
status_t load_cover(const entry_ref& song, const entry_ref* image,
	const BMessenger& target);


#endif	// COVER_LOADER_H
