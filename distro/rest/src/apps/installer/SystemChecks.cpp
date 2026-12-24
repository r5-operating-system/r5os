/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "SystemChecks.h"

#include <new>
#include <string.h>
#include <syslog.h>

#include <Catalog.h>
#include <List.h>
#include <Message.h>
#include <Messenger.h>

#include <R5InstallerDeskbar.h>
#include <R5Storage.h>

#include "InstallLog.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "InstallerWindow"


// The disks the check thread looks at, and where it sends the answers.
struct install_check_job {
	BMessenger			target;
	int32*				stop;
	BMessage			disks;
		// "disk" and "layout", one of each per disk
};


/*!	Sends the check thread's answer to the window. The window waits for
	this thread in SystemChecks::Stop(), also in its destructor, while it
	reads no messages; a send without a time-out would wait for ever when
	the window's queue is full (disk and roster notices come in while a
	check mounts). So it tries in steps and gives up once the window asked
	it to stop: the answer is not needed then.
*/
static void
install_check_send(install_check_job* job, BMessage* message)
{
	static const bigtime_t kStep = 250000;
	while (job->target.SendMessage(message, (BHandler*)NULL, kStep)
			== B_TIMED_OUT) {
		if (atomic_get(job->stop) != 0)
			return;
	}
}


/*!	"Windows", "Windows and Ubuntu", "Windows, Ubuntu and Fedora" (P22),
	through the catalog.
*/
BString
install_system_list(const BStringList& names)
{
	int32 count = names.CountStrings();
	if (count == 0)
		return BString();
	BString list = names.StringAt(0);
	for (int32 i = 1; i < count; i++) {
		BString pattern = i == count - 1
			? B_TRANSLATE_COMMENT("%1 and %2", "The last two names in a list "
				"of operating systems: \"Windows and Ubuntu\"")
			: B_TRANSLATE_COMMENT("%1, %2", "Two names in a list of "
				"operating systems: \"Windows, Ubuntu\"");
		// One pass over the pattern: a name that holds "%2" stays as it is.
		BString joined;
		for (int32 j = 0; j < pattern.Length(); j++) {
			if (pattern[j] == '%' && j + 1 < pattern.Length()
				&& (pattern[j + 1] == '1' || pattern[j + 1] == '2')) {
				joined << (pattern[j + 1] == '1'
					? list : names.StringAt(i));
				j++;
			} else
				joined << pattern[j];
		}
		list = joined;
	}
	return list;
}


// #pragma mark - SystemChecks


SystemChecks::SystemChecks()
	:
	fThread(-1),
	fStop(0)
{
}


SystemChecks::~SystemChecks()
{
	Stop();
}


/*!	Puts SystemCheck's answers on the disks of the last scan: the names on
	the disk card and the overview (B8, P7, P21). A system found only by
	the check (a Windows that is not mounted, a Linux by its start folder)
	makes the disk one with another system, as the scan's own finds do.
*/
void
SystemChecks::Apply(DiskList& disks)
{
	for (int32 i = 0; i < disks.CountDisks(); i++) {
		InstallDisk* disk = disks.DiskAt(i);
		install_system_names* entry = NULL;
		for (int32 j = 0; j < fNames.CountItems(); j++) {
			install_system_names* item = fNames.ItemAt(j);
			if (item->disk == disk->id && item->layout == disk->layout) {
				entry = item;
				break;
			}
		}
		if (entry == NULL || !entry->checked || entry->names.IsEmpty())
			continue;
		disk->systems = entry->names;
		disk->contents = install_system_list(entry->names);
		bool onlyWindows = true;
		for (int32 j = 0; j < entry->names.CountStrings(); j++) {
			if (entry->names.StringAt(j) != "Windows")
				onlyWindows = false;
		}
		if (entry->names.HasString("Windows"))
			disk->hasWindows = true;
		// Next to Windows, as DiskList::Scan() decides: Windows alone, and
		// the scan found no other system either (a Windows the scan did not
		// see makes otherSystem true only here).
		disk->nextToWindows = disk->supported && onlyWindows
			&& disk->hasWindows
			&& disk->hasESP && (disk->nextToWindows || !disk->otherSystem);
		if (!disk->otherSystem || !disk->nextToWindows) {
			// "Choose a partition myself" stays gray on a disk with another
			// system (owner, 7 Dec 2026), as DiskList::Scan() decides; next
			// to Windows its free space can still be used (owner, 14 Dec
			// 2026).
			disk->otherSystem = true;
			for (int32 j = 0; j < disk->partitions.CountItems(); j++) {
				InstallPartition* card = disk->partitions.ItemAt(j);
				bool usable = (card->freeSpace || card->earlierR5)
					&& disk->nextToWindows;
				card->selectable = usable && card->fits;
				card->tooSmall = usable && !card->fits;
			}
		}
		// Windows keeps its session while it sleeps, with this disk's
		// layout in it: nothing on the disk is changed then.
		disk->windowsAsleep = entry->asleep && disk->nextToWindows;
		for (int32 j = 0; disk->windowsAsleep
				&& j < disk->partitions.CountItems(); j++) {
			disk->partitions.ItemAt(j)->selectable = false;
			disk->partitions.ItemAt(j)->tooSmall = false;
		}
	}
}


/*!	Starts SystemCheck for the disks of the last scan whose layout it has
	not seen. It mounts NTFS and EFI partitions read-only and unmounts them
	again; the scan that follows such a mount finds the layout here and
	does not start it again. Nothing runs without \a mayStart: while
	installing or while DriveSetup is open.
*/
void
SystemChecks::Start(const DiskList& disks, const BMessenger& target,
	bool mayStart)
{
	for (int32 i = 0; i < disks.CountDisks(); i++) {
		InstallDisk* disk = disks.DiskAt(i);
		bool known = false;
		for (int32 j = 0; j < fNames.CountItems(); j++) {
			install_system_names* item = fNames.ItemAt(j);
			if (item->disk == disk->id && item->layout == disk->layout) {
				known = true;
				break;
			}
		}
		if (known)
			continue;
		install_system_names* entry = new(std::nothrow) install_system_names;
		if (entry == NULL)
			return;
		entry->disk = disk->id;
		entry->layout = disk->layout;
		entry->asleep = false;
		entry->started = false;
		entry->checked = false;
		if (!fNames.AddItem(entry)) {
			delete entry;
			return;
		}
	}
	if (fThread >= 0 || !mayStart)
		return;

	install_check_job* job = new(std::nothrow) install_check_job;
	if (job == NULL)
		return;
	job->target = target;
	job->stop = &fStop;
	BList started;
	for (int32 i = 0; i < disks.CountDisks(); i++) {
		InstallDisk* disk = disks.DiskAt(i);
		for (int32 j = 0; j < fNames.CountItems(); j++) {
			install_system_names* item = fNames.ItemAt(j);
			if (item->disk != disk->id || item->layout != disk->layout
				|| item->started) {
				continue;
			}
			job->disks.AddInt32("disk", item->disk);
			job->disks.AddString("layout", item->layout);
			item->started = true;
			started.AddItem(item);
		}
	}
	if (started.IsEmpty()) {
		delete job;
		return;
	}
	atomic_set(&fStop, 0);
	fThread = spawn_thread(&_Thread, R5_INSTALLER_CHECK_THREAD,
		B_LOW_PRIORITY, job);
	if (fThread < 0 || resume_thread(fThread) != B_OK) {
		install_log("SystemCheck: could not start: %s",
			strerror(fThread < 0 ? fThread : B_ERROR));
		if (fThread >= 0)
			kill_thread(fThread);
		fThread = -1;
		delete job;
		for (int32 i = 0; i < started.CountItems(); i++)
			((install_system_names*)started.ItemAt(i))->started = false;
	}
}


void
SystemChecks::SetResult(const BMessage* message)
{
	partition_id disk = message->GetInt32("disk", -1);
	const char* layout = message->GetString("layout", "");
	for (int32 i = 0; i < fNames.CountItems(); i++) {
		install_system_names* item = fNames.ItemAt(i);
		if (item->disk != disk || item->layout != layout)
			continue;
		item->checked = true;
		item->asleep = message->GetBool("asleep", false);
		item->names.MakeEmpty();
		const char* name;
		for (int32 j = 0; message->FindString("name", j, &name) == B_OK; j++)
			item->names.Add(name);
		break;
	}
}


/*!	The thread said it is done: what \a message names is waited for, unless
	Stop() did that already.
*/
void
SystemChecks::ThreadDone(const BMessage* message)
{
	if (fThread >= 0 && message->GetInt32("thread", -1) == fThread) {
		status_t result;
		wait_for_thread(fThread, &result);
		fThread = -1;
	}
}


/*!	Stops the check thread before the worker writes and before the window
	goes. The disk being checked is finished first, so what it mounted is
	unmounted again; the disks it did not reach are checked at the next
	scan.
*/
void
SystemChecks::Stop()
{
	atomic_set(&fStop, 1);
	if (fThread >= 0) {
		status_t result;
		wait_for_thread(fThread, &result);
		fThread = -1;
	}
	for (int32 i = 0; i < fNames.CountItems(); i++) {
		install_system_names* item = fNames.ItemAt(i);
		if (!item->checked)
			item->started = false;
	}
}


/*!	The check thread: one SystemCheck per disk, one log line each with the
	time it took. Only reads; SystemCheck unmounts what it mounted, also
	when a check fails.
*/
status_t
SystemChecks::_Thread(void* data)
{
	install_check_job* job = (install_check_job*)data;
	partition_id disk;
	for (int32 i = 0; job->disks.FindInt32("disk", i, &disk) == B_OK; i++) {
		if (atomic_get(job->stop) != 0)
			break;
		bigtime_t start = system_time();
		BStorageKit::BSystemCheck check(disk,
			BStorageKit::B_SYSTEM_CHECK_MAY_MOUNT);
		bigtime_t took = (system_time() - start) / 1000;

		BMessage reply(kMsgSystemsChecked);
		reply.AddInt32("disk", disk);
		reply.AddString("layout", job->disks.GetString("layout", i, ""));
		BString names;
		for (int32 j = 0; check.InitCheck() == B_OK
				&& j < check.CountSystems(); j++) {
			const char* name = check.SystemAt(j)->name.String();
			reply.AddString("name", name);
			if (j > 0)
				names << ", ";
			names << name;
		}
		reply.AddInt32("status", check.InitCheck());
		bool asleep = check.InitCheck() == B_OK && (check.Reasons()
			& (1U << BStorageKit::B_SYSTEM_CHECK_NOT_SHUT_DOWN)) != 0;
		reply.AddBool("asleep", asleep);
		if (asleep) {
			install_log("SystemCheck: disk %" B_PRId32 ": Windows is "
				"hibernated or was shut down with Fast Startup", disk);
		}
		syslog(LOG_INFO, "Installer: SystemCheck: disk %" B_PRId32 " took %"
			B_PRIdBIGTIME " ms, %s: %s", disk, took,
			strerror(check.InitCheck()),
			names.Length() > 0 ? names.String() : "no other system");
		install_log("SystemCheck: disk %" B_PRId32 " took %" B_PRIdBIGTIME
			" ms, %s: %s", disk, took, strerror(check.InitCheck()),
			names.Length() > 0 ? names.String() : "no other system");
		install_check_send(job, &reply);
	}
	BMessage done(kMsgChecksDone);
	done.AddInt32("thread", find_thread(NULL));
	install_check_send(job, &done);
	delete job;
	return B_OK;
}
