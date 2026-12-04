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
	entry_ref			entry;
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


class FolderSizeLoopControl : public CopyLoopControl {
public:
	virtual bool CheckUserCanceled()
	{
		return sCancelCounting;
	}
};


static bool
counts_on_volume(dev_t device)
{
	fs_info info;
	if (fs_stat_dev(device, &info) != 0)
		return false;
	if ((info.flags & B_FS_IS_READONLY) != 0)
		return false;

	static const char* kRemote[] = {
		"smbfs", "nfs", "nfs4", "netfs", "cifs", "websearchfs", NULL
	};
	for (int32 i = 0; kRemote[i] != NULL; i++) {
		if (strcmp(info.fsh_name, kRemote[i]) == 0)
			return false;
	}
	return true;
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
		int32 files = 0;
		int32 folders = 0;
		BDirectory directory(&job.entry);
		status_t status = directory.InitCheck();
		if (status == B_OK) {
			FolderSizeLoopControl control;
			status = FSRecursiveCalcSize(NULL, &control, &directory, &size,
				&files, &folders);
		}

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

		if (ready && be_app != NULL) {
			BMessage message(kFolderSizeReady);
			message.AddNodeRef("node", &job.folder);
			be_app->PostMessage(&message);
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
	if (!counts_on_volume(model->NodeRef()->device))
		return kFolderSizeNotCounted;

	BAutolock lock(sLock);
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
	job.entry = *model->EntryRef();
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
	if (sSizes.erase(*folder) > 0 && sCounting == *folder)
		sCancelCounting = true;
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
