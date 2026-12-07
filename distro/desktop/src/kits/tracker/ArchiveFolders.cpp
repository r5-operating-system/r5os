/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "ArchiveFolders.h"

#include <Alert.h>
#include <Application.h>
#include <Autolock.h>
#include <Bitmap.h>
#include <Catalog.h>
#include <Directory.h>
#include <FilePanel.h>
#include <Locale.h>
#include <Locker.h>
#include <Messenger.h>
#include <ObjectList.h>
#include <Path.h>
#include <String.h>
#include <Volume.h>

#include <R5Archive.h>
#include <R5Icons.h>

#include <new>
#include <stdlib.h>
#include <string.h>

#include "Commands.h"
#include "ContainerWindow.h"
#include "FSUtils.h"
#include "Model.h"
#include "Tracker.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "ArchiveFolders"


using namespace BArchiveKit;


namespace BPrivate {


struct MountJob {
	entry_ref	ref;
};


bool
IsArchiveVolume(dev_t device)
{
	return device >= 0 && r5_archive_is_volume(device);
}


static status_t
mount_and_open(void* data)
{
	MountJob* job = (MountJob*)data;
	dev_t device;
	status_t status = r5_archive_mount(&job->ref, &device);
	entry_ref root;
	if (status == B_OK) {
		BVolume volume(device);
		BDirectory directory;
		BEntry entry;
		status = volume.GetRootDirectory(&directory);
		if (status == B_OK)
			status = directory.GetEntry(&entry);
		if (status == B_OK)
			status = entry.GetRef(&root);
	}

	if (status == B_OK) {
		BMessage open(B_REFS_RECEIVED);
		open.AddRef("refs", &root);
		be_app_messenger.SendMessage(&open);
	} else {
		// As before archives opened as folders: in their own program.
		BMessage refs(B_REFS_RECEIVED);
		refs.AddRef("refs", &job->ref);
		TrackerLaunch(&refs, false, true);
	}
	delete job;
	return B_OK;
}


bool
OpenArchiveAsFolder(const entry_ref* ref, const char* mimeType)
{
	if (ref == NULL || mimeType == NULL || mimeType[0] == '\0')
		return false;

	// By the type, not by the contents: an OpenDocument file or a Word
	// document is a zip too, and opens in its own program.
	BArchiveRoster* roster = BArchiveRoster::Default();
	if (roster == NULL)
		return false;
	bool asFolder = false;
	int32 count = roster->CountFormats();
	for (int32 i = 0; i < count; i++) {
		archive_format_info info;
		if (roster->GetFormatInfo(i, &info) != B_OK)
			continue;
		if (strcasecmp(info.mime_type, mimeType) == 0) {
			asFolder = roster->OpensAsFolder(info.name);
			break;
		}
	}
	if (!asFolder)
		return false;

	MountJob* job = new(std::nothrow) MountJob;
	if (job == NULL)
		return false;
	job->ref = *ref;
	thread_id thread = spawn_thread(&mount_and_open, "open archive",
		B_NORMAL_PRIORITY, job);
	if (thread < 0 || resume_thread(thread) != B_OK) {
		delete job;
		return false;
	}
	return true;
}


void
NoteArchiveWindowGone(dev_t device, BWindow* window)
{
	if (!IsArchiveVolume(device) || dynamic_cast<TTracker*>(be_app) == NULL)
		return;
	BMessage message(kArchiveWindowGone);
	message.AddInt32("device", device);
	message.AddPointer("window", window);
	be_app->PostMessage(&message);
}


static status_t
release_volume(void* data)
{
	r5_archive_release((dev_t)(addr_t)data);
	return B_OK;
}


void
ReleaseArchiveVolume(dev_t device)
{
	thread_id thread = spawn_thread(&release_volume, "release archive",
		B_LOW_PRIORITY, (void*)(addr_t)device);
	if (thread >= 0)
		resume_thread(thread);
}


// One panel for every archive window. Each window runs on its own thread,
// so creating, setting up and showing the panel happen under this lock.
static BFilePanel* sExtractPanel = NULL;
static BLocker sExtractPanelLock("extract panel");


void
ShowExtractAllPanel(BContainerWindow* window)
{
	if (window == NULL || window->TargetModel() == NULL)
		return;
	dev_t device = window->TargetModel()->NodeRef()->device;
	entry_ref archive;
	if (r5_archive_volume_source(device, &archive) != B_OK)
		return;

	// The zip's name without ".zip", next to the zip.
	BString name(archive.name);
	int32 dot = name.FindLast('.');
	if (dot > 0)
		name.Truncate(dot);
	BEntry entry(&archive);
	BEntry parent;
	entry_ref parentRef;
	if (entry.GetParent(&parent) != B_OK || parent.GetRef(&parentRef) != B_OK)
		return;

	BAutolock lock(sExtractPanelLock);
	if (sExtractPanel == NULL) {
		sExtractPanel = new(std::nothrow) BFilePanel(B_SAVE_PANEL, NULL, NULL,
			B_DIRECTORY_NODE, false, NULL, NULL, true, true);
		if (sExtractPanel == NULL)
			return;
	}
	BMessage message(kExtractAllTo);
	message.AddInt32("device", device);
	sExtractPanel->SetMessage(&message);
	sExtractPanel->SetTarget(BMessenger(window));
	sExtractPanel->SetPanelDirectory(&parentRef);
	sExtractPanel->SetSaveText(name.String());
	sExtractPanel->SetButtonLabel(B_DEFAULT_BUTTON, B_TRANSLATE("Extract"));
	if (sExtractPanel->Window() != NULL && sExtractPanel->Window()->Lock()) {
		sExtractPanel->Window()->SetTitle(B_TRANSLATE("Extract all"));
		sExtractPanel->Window()->Unlock();
	}
	sExtractPanel->Show();
}


void
ExtractAll(BContainerWindow* window, BMessage* message)
{
	(void)window;
	entry_ref directoryRef;
	const char* name;
	int32 device;
	if (message->FindRef("directory", &directoryRef) != B_OK
		|| message->FindString("name", &name) != B_OK
		|| message->FindInt32("device", &device) != B_OK
		|| !IsArchiveVolume(device))
		return;

	BDirectory directory(&directoryRef);
	BEntry target(&directory, name);
	status_t status = directory.InitCheck();
	if (status == B_OK && target.Exists()) {
		// Into a folder that is already there, with the conflict question
		// for files that are there too.
		if (!target.IsDirectory())
			status = B_FILE_EXISTS;
	} else if (status == B_OK)
		status = directory.CreateDirectory(name, NULL);
	if (status == B_OK)
		status = target.SetTo(&directory, name);
	if (status != B_OK) {
		BString text(B_TRANSLATE("The folder \"%name\" could not be made."));
		text.ReplaceFirst("%name", name);
		BAlert* alert = new BAlert("", text.String(), B_TRANSLATE("OK"),
			NULL, NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT);
		alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
		alert->Go(NULL);
		return;
	}

	BVolume volume(device);
	BDirectory root;
	if (volume.GetRootDirectory(&root) != B_OK)
		return;
	BObjectList<entry_ref, true>* list = new BObjectList<entry_ref, true>(20);
	entry_ref ref;
	while (root.GetNextRef(&ref) == B_OK)
		list->AddItem(new entry_ref(ref));

	// In the copy queue, as any copy (TRACKER-2027.md, 3c).
	FSMoveToFolder(list, new BEntry(target), kCopySelectionTo);
}


void
RefuseDropIntoArchive()
{
	BAlert* alert = new BAlert("",
		B_TRANSLATE("A zip opens read-only. To change it, unpack it first."),
		B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL, B_INFO_ALERT);
	alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
	// Not waited for: the window that refused the drop goes on drawing and
	// answering while the alert is up.
	alert->Go(NULL);
}


BBitmap*
ArchiveMark(float side)
{
	return r5_mime_icon_bitmap("application/zip", side);
}


}	// namespace BPrivate
