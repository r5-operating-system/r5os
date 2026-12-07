/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _TRACKER_FOLDER_SIZES_H
#define _TRACKER_FOLDER_SIZES_H


// Folder sizes in list view and in the count line (docs/design/
// TRACKER-2027.md, section 2). A size is counted once in the background, at
// low priority, in bytes as a file's size is shown, and kept
// while Tracker runs. When a count is done, Tracker refreshes the pose of
// that folder in every window.


#include <Node.h>


namespace BPrivate {


class Model;


enum folder_size_state {
	kFolderSizeKnown = 0,
	kFolderSizeCounting,
	kFolderSizeNotCounted,
		// a network share, a read-only disk, or the setting is off: "–"
	kFolderSizeFailed
		// the walk failed: "–", never a partial size (#4627)
};


// To be_app when a count is done: "node" (node_ref) of the folder.
const uint32 kFolderSizeReady = 'R5fz';

// Marks the stat notice Tracker sends a window for a counted folder, so it
// does not throw away the size it just got.
#define kFolderSizeNoticeField "r5:folder_size"


class FolderSizes {
public:
	// The size of the folder of `model`. Starts a count when it is not known
	// yet; the folders asked about last are counted first.
	static	folder_size_state	Get(const Model* model, off_t* _size);

	// The folder changed: count it again when it is next asked for.
	static	void				Forget(const node_ref* folder);
	// A window of `parent` opened: count its folders again.
	static	void				ForgetChildrenOf(const node_ref* parent);
	// The window of `parent` closed: its folders that are still waiting
	// for a count are not counted. Sizes already known stay.
	static	void				CancelChildrenOf(const node_ref* parent);
	// The disk is about to be unmounted, or was unmounted elsewhere: stop
	// counting there and forget its sizes. With `wait`, until the count
	// has let go of the disk.
	static	void				ForgetDevice(dev_t device, bool wait = true);
	// Tracker quits: stop counting and wait for the count thread.
	static	void				Stop();

	static	bool				Enabled();
};


} // namespace BPrivate

using namespace BPrivate;


#endif	// _TRACKER_FOLDER_SIZES_H
