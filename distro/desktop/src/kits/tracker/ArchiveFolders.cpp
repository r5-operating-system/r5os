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
#include <NodeInfo.h>
#include <ObjectList.h>
#include <Path.h>
#include <String.h>
#include <Volume.h>

#include <R5Archive.h>
#include <R5Icons.h>

#include <new>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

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


// The archive's MIME type, as Tracker shows it; else the one of the format
// its contents are.
static void
archive_type(const entry_ref& ref, BString& type)
{
	char mimeType[B_MIME_TYPE_LENGTH];
	BNode node(&ref);
	BNodeInfo info(&node);
	if (node.InitCheck() == B_OK && info.GetType(mimeType) == B_OK) {
		type = mimeType;
		return;
	}
	archive_format_info format;
	BArchiveRoster* roster = BArchiveRoster::Default();
	if (roster != NULL && roster->Identify(&ref, &format) == B_OK)
		type = format.mime_type;
	else
		type = "application/zip";
}


// The archive's name without the extension of its format: "Photos" for
// "Photos.tar.gz", not "Photos.tar".
static BString
name_without_extension(const entry_ref& ref)
{
	BString name(ref.name);
	BArchiveRoster* roster = BArchiveRoster::Default();
	int32 longest = 0;
	int32 count = roster != NULL ? roster->CountFormats() : 0;
	for (int32 i = 0; i < count; i++) {
		archive_format_info info;
		if (roster->GetFormatInfo(i, &info) != B_OK)
			continue;
		BString extensions(info.extensions);
		int32 start = 0;
		while (start < extensions.Length()) {
			int32 end = extensions.FindFirst(' ', start);
			if (end < 0)
				end = extensions.Length();
			BString extension;
			extensions.CopyInto(extension, start, end - start);
			start = end + 1;
			extension.Prepend(".");
			int32 length = extension.Length();
			if (length > 1 && length > longest && name.Length() > length
				&& strcasecmp(name.String() + name.Length() - length,
					extension.String()) == 0)
				longest = length;
		}
	}
	if (longest > 0)
		name.Truncate(name.Length() - longest);
	else {
		int32 dot = name.FindLast('.');
		if (dot > 0)
			name.Truncate(dot);
	}
	return name;
}


bool
IsArchiveVolume(dev_t device)
{
	return device >= 0 && r5_archive_is_volume(device);
}


// Where the volume of an archive is mounted.
static status_t
volume_root(dev_t device, BPath& path)
{
	BVolume volume(device);
	BDirectory directory;
	BEntry entry;
	status_t status = volume.GetRootDirectory(&directory);
	if (status == B_OK)
		status = directory.GetEntry(&entry);
	if (status == B_OK)
		status = entry.GetPath(&path);
	return status;
}


// The archive that "path" is in, where that archive is mounted, and what
// comes after the mount point ("" at the root, else "/folder/...").
static bool
archive_of_path(const char* path, entry_ref* archive, BString* inside)
{
	if (path == NULL || path[0] != '/')
		return false;
	struct stat st;
	if (stat(path, &st) != 0 || !IsArchiveVolume(st.st_dev)
		|| r5_archive_volume_source(st.st_dev, archive) != B_OK)
		return false;
	BPath root;
	if (volume_root(st.st_dev, root) != B_OK)
		return false;
	size_t length = strlen(root.Path());
	if (strncmp(path, root.Path(), length) != 0
		|| (path[length] != '\0' && path[length] != '/'))
		return false;
	inside->SetTo(path + length);
	return true;
}


static status_t
mount_and_open(void* data)
{
	MountJob* job = (MountJob*)data;

	// By its contents too: a .tar.gz has the type of a plain .gz, which is
	// not an archive and opens in its own program, as do formats that
	// Settings, Archives does not open as a folder.
	status_t status = B_OK;
	archive_format_info info;
	BArchiveRoster* roster = BArchiveRoster::Default();
	if (roster == NULL || roster->Identify(&job->ref, &info) != B_OK
		|| !roster->OpensAsFolder(info.name))
		status = B_NOT_SUPPORTED;

	dev_t device = -1;
	if (status == B_OK)
		status = r5_archive_mount(&job->ref, &device);
	entry_ref root;
	if (status == B_OK) {
		BPath path;
		status = volume_root(device, path);
		if (status == B_OK)
			status = get_ref_for_path(path.Path(), &root);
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


bool
ArchiveDisplayPath(const char* path, BString& display)
{
	entry_ref archive;
	BString inside;
	BPath archivePath;
	if (!archive_of_path(path, &archive, &inside)
		|| archivePath.SetTo(&archive) != B_OK)
		return false;
	display = archivePath.Path();
	display << inside;
	return true;
}


bool
ArchiveRootParent(const char* path, BEntry* parent, node_ref* archive)
{
	entry_ref ref;
	BString inside;
	if (!archive_of_path(path, &ref, &inside) || !inside.IsEmpty())
		return false;
	BEntry entry(&ref);
	return entry.GetNodeRef(archive) == B_OK && entry.GetParent(parent) == B_OK;
}


struct PathJob {
	entry_ref	archive;
	BString		inside;
	BMessenger	window;
	int32		action;
};


static status_t
mount_and_switch(void* data)
{
	PathJob* job = (PathJob*)data;
	archive_format_info info;
	BArchiveRoster* roster = BArchiveRoster::Default();
	dev_t device = -1;
	BPath root;
	if (roster != NULL && roster->Identify(&job->archive, &info) == B_OK
		&& roster->OpensAsFolder(info.name)
		&& r5_archive_mount(&job->archive, &device) == B_OK
		&& volume_root(device, root) == B_OK) {
		// A folder that is not in the archive gives its root.
		BString target(root.Path());
		target << job->inside;
		entry_ref ref;
		BEntry entry(target.String());
		if (!entry.IsDirectory() || entry.GetRef(&ref) != B_OK)
			get_ref_for_path(root.Path(), &ref);
		BMessage message(kSwitchDirectory);
		message.AddRef("refs", &ref);
		message.AddInt32("action", job->action);
		if (job->window.SendMessage(&message) != B_OK)
			ReleaseArchiveVolume(device);
	}
	delete job;
	return B_OK;
}


bool
OpenArchivePath(const char* path, BWindow* window, int32 action)
{
	if (path == NULL || path[0] != '/' || window == NULL)
		return false;

	// The longest part of the path that exists must be a file; what
	// follows it is a folder inside that file.
	BString file(path);
	while (file.Length() > 1) {
		BEntry entry(file.String(), true);
		if (entry.Exists()) {
			if (!entry.IsFile())
				return false;
			PathJob* job = new(std::nothrow) PathJob;
			if (job == NULL || entry.GetRef(&job->archive) != B_OK) {
				delete job;
				return false;
			}
			job->inside = path + file.Length();
			job->window = BMessenger(window);
			job->action = action;
			thread_id thread = spawn_thread(&mount_and_switch,
				"open archive path", B_NORMAL_PRIORITY, job);
			if (thread < 0 || resume_thread(thread) != B_OK) {
				delete job;
				return false;
			}
			return true;
		}
		int32 slash = file.FindLast('/');
		if (slash <= 0)
			return false;
		file.Truncate(slash);
	}
	return false;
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

	// The archive's name without its extension (".zip", ".tar.gz"), next to
	// the archive.
	BString name = name_without_extension(archive);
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
RefuseDropIntoArchive(dev_t device)
{
	// With the archive's name (owner, 7 Dec 2026).
	entry_ref archive;
	BString text;
	if (r5_archive_volume_source(device, &archive) == B_OK) {
		text = B_TRANSLATE("\"%name\" opens read-only. To change it, unpack "
			"it first.");
		text.ReplaceFirst("%name", archive.name);
	} else {
		text = B_TRANSLATE("An archive opens read-only. To change it, unpack "
			"it first.");
	}
	BAlert* alert = new BAlert("", text.String(),
		B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL, B_INFO_ALERT);
	alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
	// Not waited for: the window that refused the drop goes on drawing and
	// answering while the alert is up.
	alert->Go(NULL);
}


BBitmap*
ArchiveMark(dev_t device, float side)
{
	entry_ref archive;
	BString type("application/zip");
	if (r5_archive_volume_source(device, &archive) == B_OK)
		archive_type(archive, type);
	return r5_mime_icon_bitmap(type.String(), side);
}


}	// namespace BPrivate
