/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _TRACKER_RENAME_MANY_H
#define _TRACKER_RENAME_MANY_H


// Renaming many files at once (docs/design/TRACKER-2027.md, section 3b):
// F2 with several files selected edits the name of the first one, and what
// is typed is used for all of them, numbered in the window's order, each
// keeping its own extension. A "#" sets where the number goes and how many
// digits it has ("IMG_###" gives IMG_001). Enter renames all of them, Esc
// changes nothing, and so does leaving the field. A name that is taken
// skips that number, and Edit > Undo puts all of them back in one step.


#include <String.h>


namespace BPrivate {


class BPoseView;

// To the pose view after a key in the name field: update the hint line.
const uint32 kRenameManyChanged = 'R5rm';


void		rename_many_begin(BPoseView* view);
bool		rename_many_active(const BPoseView* view);
void		rename_many_end(BPoseView* view);
// Enter was pressed in the field: only then does StopEdit() rename.
void		rename_many_confirm(const BPoseView* view);

// The first file's name without its extension, to start the field with.
BString		rename_many_first_base(const BPoseView* view);
// "8 files: Holiday 1.jpg … Holiday 8.jpg · Enter renames, Esc cancels"
void		rename_many_update_hint(BPoseView* view, const char* pattern);
status_t	rename_many_commit(BPoseView* view, const char* pattern);


} // namespace BPrivate

using namespace BPrivate;


#endif	// _TRACKER_RENAME_MANY_H
