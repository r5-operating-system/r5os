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

#include <deque>
#include <map>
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
// The folder being counted, and whether its count was thrown away.
static node_ref sCounting;
static volatile bool sCancelCounting = false;
static bool sQuitting = false;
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


// The size in bytes, as a file's size is shown, so a folder and the files
// next to it add up in the count line (#4931, A18). A folder that cannot be
// read makes the whole count fail: "-", never a partial size (A11). Another
// disk mounted inside is not counted (A12), and a file that is removed
// while it is counted is simply left out (A13).
//
// A folder is open only while its names are read, never while the folders
// below it are counted, so a count never keeps a disk busy: it can be
// unmounted from Tracker, Deskbar, DriveSetup or a Terminal (A14).
static status_t
count_tree(const node_ref& folder, off_t* size)
{
	std::vector<node_ref> subfolders;
	{
		BDirectory directory(&folder);
		status_t status = directory.InitCheck();
		if (status != B_OK)
			return status;

		BEntry entry;
		while ((status = directory.GetNextEntry(&entry)) == B_OK) {
			if (sCancelCounting)
				return B_CANCELED;

			struct stat st;
			status = entry.GetStat(&st);
			if (status == B_ENTRY_NOT_FOUND)
				continue;
			if (status != B_OK)
				return status;
			if (st.st_dev != folder.device)
				continue;

			if (S_ISDIR(st.st_mode))
				subfolders.push_back(node_ref(st.st_dev, st.st_ino));
			else if (S_ISREG(st.st_mode))
				*size += st.st_size;
		}
		if (status != B_ENTRY_NOT_FOUND)
			return status;
	}

	for (size_t i = 0; i < subfolders.size(); i++) {
		status_t status = count_tree(subfolders[i], size);
		if (status == B_ENTRY_NOT_FOUND) {
			// the folder was removed while it waited
			continue;
		}
		if (status != B_OK)
			return status;
	}
	return B_OK;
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
			sCancelCounting = false;
		}

		off_t size = 0;
		status_t status = count_tree(job.folder, &size);

		bool ready = false;
		{
			BAutolock lock(sLock);
			sCounting = node_ref();
			std::map<node_ref, FolderSize>::iterator found
				= sSizes.find(job.folder);
			if (!sCancelCounting && found != sSizes.end()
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
	{
		// nothing counted: no walk on disk for every change
		BAutolock lock(sLock);
		if (sSizes.empty())
			return;
	}

	// The folders above it hold its size too (#4931, A15). They are found
	// on disk, as a folder in between may not have been counted.
	std::vector<node_ref> chain;
	chain.push_back(*folder);
	BDirectory directory(folder);
	BEntry parent;
	while (directory.InitCheck() == B_OK && !directory.IsRootDirectory()
		&& directory.GetEntry(&parent) == B_OK
		&& parent.GetParent(&directory) == B_OK && chain.size() < 256) {
		node_ref node;
		if (directory.GetNodeRef(&node) != B_OK)
			break;
		chain.push_back(node);
	}

	BAutolock lock(sLock);
	for (size_t i = 0; i < chain.size(); i++) {
		if (sSizes.erase(chain[i]) > 0 && sCounting == chain[i])
			sCancelCounting = true;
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
			sCancelCounting = true;
	}

	// A count keeps folders on that disk open, and the disk would be busy
	// (#4931, A14). The count stops at its next file; wait for that.
	for (int32 i = 0; wait && i < 100; i++) {
		{
			BAutolock lock(sLock);
			if (sCounting.device != device)
				return;
		}
		snooze(10000);
	}
}


void
FolderSizes::Stop()
{
	thread_id worker;
	{
		BAutolock lock(sLock);
		sQuitting = true;
		sQueue.clear();
		sCancelCounting = true;
		worker = sWorker;
	}
	if (worker >= 0) {
		status_t result;
		wait_for_thread(worker, &result);
	}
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
				sCancelCounting = true;
			sSizes.erase(it++);
		} else
			++it;
	}
}


} // namespace BPrivate
