/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Folder sizes for list view and the count line (docs/design/
 * TRACKER-2027.md, section 2).
 */


#include "FolderSizes.h"

#include <Application.h>
#include <Autolock.h>
#include <Directory.h>
#include <Entry.h>
#include <Locker.h>
#include <OS.h>

#include <fs_info.h>
#include <string.h>

#include <algorithm>
#include <deque>
#include <map>
#include <set>
#include <vector>

#include "FSUtils.h"
#include "Model.h"
#include "TrackerSettings.h"


namespace BPrivate {


struct FolderSize {
	folder_size_state	state;
	off_t				size;
	node_ref			parent;
	uint32				generation;
};


struct FolderSizeJob {
	node_ref			folder;
		// found again from its node when the job starts, so a folder that
		// was renamed or moved meanwhile is still counted (#4931, A15)
	uint32				generation;
};


static BLocker sLock("folder sizes");
static std::map<node_ref, FolderSize> sSizes;
static std::deque<FolderSizeJob> sQueue;
static thread_id sWorker = -1;
static uint32 sGeneration = 0;
// The folder being counted, and whether its count was thrown away. The
// count reads the flag without the lock, so it is an atomic.
static node_ref sCounting;
static int32 sCancelCounting = 0;
static bool sQuitting = false;

// Forget() finds the counted folders above a changed one in memory. Where
// that chain is not known, the rest is found on disk by a second thread,
// so a window never walks the disk for a stat notice.
static std::deque<node_ref> sForgetQueue;
static std::set<node_ref> sForgetPending;
static thread_id sForgetWorker = -1;
// The folder whose parents that thread is reading, for ForgetDevice().
static node_ref sForgetting;

// Sizes kept at most. Past this, the ones already known are dropped; they
// are counted again when they are shown again.
static const size_t kMaxFolderSizes = 20000;
// The parent folders a chain follows at most.
static const int32 kMaxFolderDepth = 256;
// Whether a disk is counted, decided once per disk (#4931, A19).
static std::map<dev_t, bool> sCountable;


// Network file systems: counting a folder there reads the whole tree over
// the network, so their folders show "-". A file system that says it is
// shared (B_FS_IS_SHARED) is left out too; this table holds the ones that
// do not say so. The only list of its kind in Tracker.
static const char* const kNetworkFileSystems[] = {
	"smbfs", "nfs", "nfs4", "netfs", "cifs", "websearchfs", NULL
};


// Called with sLock held.
static bool
counts_on_volume(dev_t device)
{
	std::map<dev_t, bool>::iterator known = sCountable.find(device);
	if (known != sCountable.end())
		return known->second;

	bool countable = false;
	fs_info info;
	if (fs_stat_dev(device, &info) == 0
		&& (info.flags & (B_FS_IS_READONLY | B_FS_IS_SHARED)) == 0) {
		countable = true;
		for (int32 i = 0; kNetworkFileSystems[i] != NULL; i++) {
			if (strcmp(info.fsh_name, kNetworkFileSystems[i]) == 0)
				countable = false;
		}
	}
	sCountable[device] = countable;
	return countable;
}


static inline bool
counting_canceled()
{
	return atomic_get(&sCancelCounting) != 0;
}


// The size in bytes, as a file's size is shown, so a folder and the files
// next to it add up in the count line (#4931, A18). A folder that cannot be
// read makes the whole count fail: "-", never a partial size (A11). Another
// disk mounted inside is not counted (A12), and a file that is removed
// while it is counted is simply left out (A13).
//
// A folder is open only while its names are read, never while the folders
// below it are counted, so a count never keeps a disk busy: it can be
// unmounted from Tracker, Deskbar, DriveSetup or a Terminal (A14).
//
// The folders still to read are a list, not a recursion, so a deep tree
// does not run out of stack. The names come many at a time, and each is
// read with one stat call.
static status_t
count_tree(const node_ref& top, off_t* size)
{
	static const size_t kDirentBufferSize = 8192;
	uint64 buffer[kDirentBufferSize / sizeof(uint64)];

	std::vector<node_ref> pending;
	pending.push_back(top);
	while (!pending.empty()) {
		node_ref folder = pending.back();
		pending.pop_back();

		BDirectory directory(&folder);
		status_t status = directory.InitCheck();
		if (status == B_ENTRY_NOT_FOUND && folder != top) {
			// the folder was removed while it waited
			continue;
		}
		if (status != B_OK)
			return status;

		int32 count;
		while ((count = directory.GetNextDirents((dirent*)buffer,
				kDirentBufferSize)) > 0) {
			dirent* entry = (dirent*)buffer;
			for (int32 i = 0; i < count; i++,
					entry = (dirent*)((uint8*)entry + entry->d_reclen)) {
				if (counting_canceled())
					return B_CANCELED;
				if (strcmp(entry->d_name, ".") == 0
					|| strcmp(entry->d_name, "..") == 0) {
					continue;
				}

				struct stat st;
				status = directory.GetStatFor(entry->d_name, &st);
				if (status == B_ENTRY_NOT_FOUND)
					continue;
				if (status != B_OK)
					return status;
				if (st.st_dev != folder.device)
					continue;

				if (S_ISDIR(st.st_mode))
					pending.push_back(node_ref(st.st_dev, st.st_ino));
				else if (S_ISREG(st.st_mode))
					*size += st.st_size;
			}
		}
		if (count < 0)
			return count;
	}
	return B_OK;
}


// Called with sLock held. Drops the sizes already known, so the map stays
// within kMaxFolderSizes; the ones being counted stay.
static void
trim_sizes()
{
	if (sSizes.size() < kMaxFolderSizes)
		return;

	std::map<node_ref, FolderSize>::iterator it = sSizes.begin();
	while (it != sSizes.end() && sSizes.size() > kMaxFolderSizes * 3 / 4) {
		if (it->second.state != kFolderSizeCounting)
			sSizes.erase(it++);
		else
			++it;
	}
}


// Called with sLock held. Drops the size of `folder`; returns whether there
// was one.
static bool
drop_size(const node_ref& folder)
{
	if (sSizes.erase(folder) == 0)
		return false;
	if (sCounting == folder)
		atomic_set(&sCancelCounting, 1);
	return true;
}


// Tells every window that the size of `folder` is gone, so it is counted
// again where it is shown.
static void
send_dropped(const std::vector<node_ref>& folders)
{
	for (size_t i = 0; i < folders.size(); i++) {
		BMessage message(kFolderSizeReady);
		message.AddNodeRef("node", &folders[i]);
		be_app_messenger.SendMessage(&message, (BHandler*)NULL, 0);
	}
}


// The second thread: the counted folders above a changed folder whose chain
// was not known in memory.
static status_t
forget_parents(void*)
{
	while (true) {
		node_ref start;
		{
			BAutolock lock(sLock);
			if (sForgetQueue.empty() || sQuitting) {
				sForgetQueue.clear();
				sForgetPending.clear();
				sForgetting = node_ref();
				sForgetWorker = -1;
				return B_OK;
			}
			start = sForgetQueue.front();
			sForgetQueue.pop_front();
			sForgetPending.erase(start);
			sForgetting = start;
		}

		std::vector<node_ref> chain;
		chain.push_back(start);
		BDirectory directory(&start);
		BEntry parent;
		while (directory.InitCheck() == B_OK && !directory.IsRootDirectory()
			&& directory.GetEntry(&parent) == B_OK
			&& parent.GetParent(&directory) == B_OK
			&& (int32)chain.size() < kMaxFolderDepth) {
			node_ref node;
			if (directory.GetNodeRef(&node) != B_OK)
				break;
			chain.push_back(node);
		}
		directory.Unset();

		std::vector<node_ref> dropped;
		{
			BAutolock lock(sLock);
			sForgetting = node_ref();
			for (size_t i = 0; i < chain.size(); i++) {
				if (drop_size(chain[i]))
					dropped.push_back(chain[i]);
			}
		}
		send_dropped(dropped);
	}
}


static status_t
count_folders(void*)
{
	while (true) {
		FolderSizeJob job;
		{
			BAutolock lock(sLock);
			if (sQueue.empty()) {
				sWorker = -1;
				return B_OK;
			}
			job = sQueue.front();
			sQueue.pop_front();
			std::map<node_ref, FolderSize>::iterator found
				= sSizes.find(job.folder);
			if (found == sSizes.end()
				|| found->second.state != kFolderSizeCounting
				|| found->second.generation != job.generation) {
				continue;
			}
			sCounting = job.folder;
			atomic_set(&sCancelCounting, 0);
		}

		off_t size = 0;
		status_t status = count_tree(job.folder, &size);

		bool ready = false;
		{
			BAutolock lock(sLock);
			sCounting = node_ref();
			std::map<node_ref, FolderSize>::iterator found
				= sSizes.find(job.folder);
			if (!counting_canceled() && found != sSizes.end()
				&& found->second.generation == job.generation) {
				found->second.state = status == B_OK
					? kFolderSizeKnown : kFolderSizeFailed;
				found->second.size = status == B_OK ? size : 0;
				ready = true;
			}
		}

		// through the messenger: Tracker may be quitting (#4931, A17)
		if (ready) {
			BMessage message(kFolderSizeReady);
			message.AddNodeRef("node", &job.folder);
			be_app_messenger.SendMessage(&message, (BHandler*)NULL, 0);
		}
	}
}


bool
FolderSizes::Enabled()
{
	return TrackerSettings().ShowFolderSizes();
}


folder_size_state
FolderSizes::Get(const Model* model, off_t* _size)
{
	if (_size != NULL)
		*_size = 0;
	if (model == NULL || !model->IsDirectory() || !Enabled())
		return kFolderSizeNotCounted;

	BAutolock lock(sLock);
	if (sQuitting || !counts_on_volume(model->NodeRef()->device))
		return kFolderSizeNotCounted;
	std::map<node_ref, FolderSize>::iterator found
		= sSizes.find(*model->NodeRef());
	if (found != sSizes.end()) {
		if (_size != NULL)
			*_size = found->second.size;
		return found->second.state;
	}

	trim_sizes();

	FolderSize entry;
	entry.state = kFolderSizeCounting;
	entry.size = 0;
	entry.parent.device = model->EntryRef()->device;
	entry.parent.node = model->EntryRef()->directory;
	entry.generation = ++sGeneration;
	sSizes[*model->NodeRef()] = entry;

	// The folder asked about last is in view now: count it first.
	FolderSizeJob job;
	job.folder = *model->NodeRef();
	job.generation = entry.generation;
	sQueue.push_front(job);

	if (sWorker < 0) {
		sWorker = spawn_thread(count_folders, "folder sizes",
			B_LOWEST_ACTIVE_PRIORITY, NULL);
		if (sWorker >= 0)
			resume_thread(sWorker);
	}
	return kFolderSizeCounting;
}


void
FolderSizes::Forget(const node_ref* folder)
{
	if (folder == NULL)
		return;

	BAutolock lock(sLock);
	// nothing counted: nothing to forget
	if (sSizes.empty() || sQuitting)
		return;

	// The folders above it hold its size too (#4931, A15). As far as they
	// were counted, each size knows its parent.
	node_ref node = *folder;
	for (int32 depth = 0; depth < kMaxFolderDepth; depth++) {
		std::map<node_ref, FolderSize>::iterator found = sSizes.find(node);
		if (found == sSizes.end())
			break;
		node_ref parent = found->second.parent;
		drop_size(node);
		if (parent.device != node.device || parent == node)
			return;
				// the top of this disk: sizes stop there
		node = parent;
	}

	// A folder in between was not counted. Only when this disk still has a
	// size above it can matter; the rest is found on disk by the second
	// thread.
	// The map is sorted by disk first.
	std::map<node_ref, FolderSize>::iterator first
		= sSizes.lower_bound(node_ref(node.device, 0));
	bool deviceCounted = first != sSizes.end()
		&& first->first.device == node.device;
	if (!deviceCounted || !sForgetPending.insert(node).second)
		return;

	sForgetQueue.push_back(node);
	if (sForgetWorker < 0) {
		sForgetWorker = spawn_thread(forget_parents, "folder size changes",
			B_LOW_PRIORITY, NULL);
		if (sForgetWorker >= 0)
			resume_thread(sForgetWorker);
		else {
			sForgetQueue.clear();
			sForgetPending.clear();
		}
	}
}


void
FolderSizes::ForgetDevice(dev_t device, bool wait)
{
	{
		BAutolock lock(sLock);
		std::map<node_ref, FolderSize>::iterator it = sSizes.begin();
		while (it != sSizes.end()) {
			if (it->first.device == device)
				sSizes.erase(it++);
			else
				++it;
		}
		sCountable.erase(device);
		if (sCounting.device == device)
			atomic_set(&sCancelCounting, 1);
		std::deque<node_ref>::iterator job = sForgetQueue.begin();
		while (job != sForgetQueue.end()) {
			if (job->device == device) {
				sForgetPending.erase(*job);
				job = sForgetQueue.erase(job);
			} else
				++job;
		}
	}

	// A count keeps folders on that disk open, and the disk would be busy
	// (#4931, A14). The count stops at its next file; wait for that.
	for (int32 i = 0; wait && i < 100; i++) {
		{
			BAutolock lock(sLock);
			if (sCounting.device != device && sForgetting.device != device)
				return;
		}
		snooze(10000);
	}
}


void
FolderSizes::Stop()
{
	thread_id worker;
	thread_id forgetWorker;
	{
		BAutolock lock(sLock);
		sQuitting = true;
		sQueue.clear();
		sForgetQueue.clear();
		sForgetPending.clear();
		atomic_set(&sCancelCounting, 1);
		worker = sWorker;
		forgetWorker = sForgetWorker;
	}
	status_t result;
	if (worker >= 0)
		wait_for_thread(worker, &result);
	if (forgetWorker >= 0)
		wait_for_thread(forgetWorker, &result);
}


void
FolderSizes::ForgetChildrenOf(const node_ref* parent)
{
	if (parent == NULL)
		return;
	BAutolock lock(sLock);
	std::map<node_ref, FolderSize>::iterator it = sSizes.begin();
	while (it != sSizes.end()) {
		if (it->second.parent == *parent) {
			if (sCounting == it->first)
				atomic_set(&sCancelCounting, 1);
			sSizes.erase(it++);
		} else
			++it;
	}
}


void
FolderSizes::CancelChildrenOf(const node_ref* parent)
{
	if (parent == NULL)
		return;

	std::vector<node_ref> dropped;
	{
		BAutolock lock(sLock);
		std::map<node_ref, FolderSize>::iterator it = sSizes.begin();
		while (it != sSizes.end()) {
			if (it->second.parent == *parent
				&& it->second.state == kFolderSizeCounting) {
				if (sCounting == it->first)
					atomic_set(&sCancelCounting, 1);
				dropped.push_back(it->first);
				sSizes.erase(it++);
			} else
				++it;
		}
		if (dropped.empty())
			return;

		// their jobs: a job whose size is gone would be skipped, but the
		// queue would keep growing with windows that open and close
		std::deque<FolderSizeJob>::iterator job = sQueue.begin();
		while (job != sQueue.end()) {
			if (sSizes.find(job->folder) == sSizes.end())
				job = sQueue.erase(job);
			else
				++job;
		}
	}

	// another window of the same folder asks for them again
	send_dropped(dropped);
}


} // namespace BPrivate
