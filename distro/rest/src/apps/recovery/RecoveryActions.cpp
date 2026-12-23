/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "RecoveryActions.h"

#include <errno.h>
#include <new>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <syslog.h>
#include <time.h>
#include <unistd.h>

#include <Catalog.h>
#include <DateFormat.h>
#include <Directory.h>
#include <DiskDevice.h>
#include <DiskDeviceRoster.h>
#include <Entry.h>
#include <fs_info.h>
#include <Message.h>
#include <Partition.h>
#include <Path.h>
#include <StringList.h>
#include <Volume.h>

#include <r5_os_version.h>

#include "CopyEngine.h"
#include "HomeArchive.h"
#include "ProgressReporter.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "RecoveryActions"


// #pragma mark - X1 updater (stubs)


// TODO(X1 updater, docs/design/X1-TEST-UPDATER.md): replace each stub with
// the call of the updater's interface when it lands. They are listed in the
// pull request of the recovery partition.


bool
recovery_started_by_itself()
{
	return false;
}


status_t
recovery_start_state_next(const char* mainRoot, const char* stateFolder)
{
	syslog(LOG_WARNING, "Recovery: roll back to %s needs the boot counter "
		"of the R5 updater, which is not in this build\n", stateFolder);
	return B_NOT_SUPPORTED;
}


status_t
recovery_install_offline(const char* mainRoot, const char* sourceRoot)
{
	syslog(LOG_WARNING, "Recovery: restore needs the offline install of "
		"the R5 updater, which is not in this build\n");
	return B_NOT_SUPPORTED;
}


status_t
recovery_newest_build(BString& version)
{
	version.Truncate(0);
	return B_NOT_SUPPORTED;
}


status_t
recovery_install_newest(const char* mainRoot)
{
	syslog(LOG_WARNING, "Recovery: the newest build needs the update "
		"service of the R5 updater, which is not in this build\n");
	return B_NOT_SUPPORTED;
}


BString
recovery_own_version()
{
	// The product name is not translated (AGENTS.md, "Name").
	BString version;
	version.SetToFormat("R5 Operating System %s Build %d", R5_OS_VERSION,
		(int)R5_OS_BUILD);
	return version;
}


// #pragma mark - copying homes


namespace {


// Everything under a home, except special files and, for the
// administrator's home, the other people's homes in "users". On a drive
// that cannot hold links (FAT, exFAT) the links are left out and counted,
// instead of stopping the whole copy at the first one (audit A5). A link
// is never followed: CopyEngine copies it as a link.
class HomeFilter : public CopyEngine::EntryFilter {
public:
	HomeFilter(bool skipUsers, bool skipLinks, int32* skipped)
		:
		fSkipUsers(skipUsers),
		fSkipLinks(skipLinks),
		fSkipped(skipped)
	{
	}

	virtual bool ShouldCopyEntry(const BEntry& entry, const char* path,
		const struct stat& statInfo) const
	{
		if (S_ISBLK(statInfo.st_mode) || S_ISCHR(statInfo.st_mode)
			|| S_ISFIFO(statInfo.st_mode) || S_ISSOCK(statInfo.st_mode)) {
			return false;
		}
		if (fSkipUsers && strcmp(path, "users") == 0)
			return false;
		if (fSkipLinks && S_ISLNK(statInfo.st_mode)) {
			if (fSkipped != NULL)
				(*fSkipped)++;
			return false;
		}
		return true;
	}

private:
	bool	fSkipUsers;
	bool	fSkipLinks;
	int32*	fSkipped;
};


struct CopyJob {
	HomeToCopyList*	homes;
	BString			targetRoot;
	BMessenger		target;
};


/*!	A folder name made from a name in the untrusted passwd file of the R5
	volume (audit A4): no "/" or "\\", nothing FAT refuses, no control
	characters, no leading dot, so it can never be "..", a hidden folder or
	a path. Empty afterwards gives \a fallback, then "Home".
*/
BString
safe_folder_name(const char* name, const char* fallback)
{
	BString safe(name != NULL ? name : "");
	for (int32 i = 0; i < safe.Length(); i++) {
		unsigned char c = (unsigned char)safe.ByteAt(i);
		if (c < 0x20 || c == 0x7f || strchr("/\\:*?\"<>|", c) != NULL)
			safe.SetByteAt(i, '_');
	}
	safe.Trim();
	while (safe.ByteAt(0) == '.')
		safe.Remove(0, 1);
	safe.Trim();
	if (safe.CountChars() > 64)
		safe.TruncateChars(64);
	if (safe.IsEmpty()) {
		if (fallback != NULL && fallback[0] != '\0')
			return safe_folder_name(fallback, NULL);
		safe = "Home";
	}
	return safe;
}


status_t
make_unique_folder(const char* parent, const char* name, BString& made)
{
	// Only ever one folder inside "parent" (audit A4).
	if (name == NULL || name[0] == '\0' || strchr(name, '/') != NULL
		|| strcmp(name, ".") == 0 || strcmp(name, "..") == 0) {
		return B_BAD_VALUE;
	}
	for (int32 i = 1; i < 100; i++) {
		made = parent;
		made << '/' << name;
		if (i > 1)
			made << " (" << i << ')';
		if (mkdir(made.String(), 0755) == 0)
			return B_OK;
		if (errno != EEXIST)
			return errno;
	}
	return B_FILE_EXISTS;
}


status_t
copy_thread(void* data)
{
	CopyJob* job = (CopyJob*)data;

	// "R5 files 8 December": the folder the r5 screen names.
	BString day;
	BDateFormat format;
	format.SetDateFormat(B_LONG_DATE_FORMAT, "d MMMM");
	format.Format(day, time(NULL), B_LONG_DATE_FORMAT);
	BString folderName;
	folderName.SetToFormat(B_TRANSLATE("R5 files %s"), day.String());

	BString folder;
	status_t status = make_unique_folder(job->targetRoot.String(),
		safe_folder_name(folderName.String(), NULL).String(), folder);
	bool changed = status == B_OK;

	// Can the drive hold a link? FAT and exFAT cannot; then links are left
	// out instead of failing the copy (audit A5).
	bool skipLinks = false;
	// Without attributes the contents of People files and the state of mail
	// would be lost, and FAT refuses some names: a zip keeps everything.
	bool zip = !BVolume(dev_for_path(job->targetRoot.String())).KnowsAttr();
	if (status == B_OK && !zip) {
		BString probe(folder);
		probe << "/.r5-link-test";
		if (symlink("R5", probe.String()) == 0)
			unlink(probe.String());
		else {
			skipLinks = true;
			syslog(LOG_INFO, "Recovery: %s holds no links (%s), they are "
				"left out\n", job->targetRoot.String(), strerror(errno));
		}
	}
	int32 linksSkipped = 0;
	int32 attributesLeftOut = 0;
	BString tooLarge;
	for (int32 i = 0; status == B_OK && zip && i < job->homes->CountItems();
			i++) {
		HomeToCopy* home = job->homes->ItemAt(i);
		HomeFilter filter(home->skipUsers, false, NULL);
		status_t found = HomeArchive::FindTooLarge(folder.String(),
			home->home.String(), &filter, tooLarge);
		if (found == B_OK) {
			status = B_FILE_TOO_LARGE;
			changed = rmdir(folder.String()) != 0;
		} else if (found != B_ENTRY_NOT_FOUND) {
			status = found;
			tooLarge = "";
		}
	}

	ProgressReporter reporter(job->target,
		new BMessage(kMsgRecoveryProgress));
	BStringList destinations;
	off_t bytesNeeded = 0;
	for (int32 i = 0; status == B_OK && i < job->homes->CountItems(); i++) {
		HomeToCopy* home = job->homes->ItemAt(i);
		BString destination = safe_folder_name(home->name.String(), "Home");
		if (!zip) {
			status = make_unique_folder(folder.String(),
				BString(destination).String(), destination);
		}
		if (status != B_OK)
			break;
		destinations.Add(destination);
		HomeFilter filter(home->skipUsers, skipLinks, NULL);
		CopyEngine engine(&reporter, &filter);
		engine.ResetTargets(home->home.String());
		status = engine.CollectTargets(home->home.String());
		bytesNeeded += engine.BytesToCopy();
	}

	// Too large for the drive: say so now, and leave it as it was.
	off_t bytesFree = BVolume(dev_for_path(job->targetRoot.String()))
		.FreeBytes();
	bool doesNotFit = status == B_OK && bytesNeeded > bytesFree;
	if (doesNotFit) {
		status = B_DEVICE_FULL;
		for (int32 i = 0; !zip && i < destinations.CountStrings(); i++)
			rmdir(destinations.StringAt(i).String());
		changed = rmdir(folder.String()) != 0;
	}

	if (status == B_OK) {
		reporter.StartTimer();
		for (int32 i = 0; status == B_OK && i < job->homes->CountItems();
				i++) {
			HomeToCopy* home = job->homes->ItemAt(i);
			BString destination = destinations.StringAt(i);
			HomeFilter filter(home->skipUsers, skipLinks, &linksSkipped);
			if (zip) {
				HomeArchive archive(folder.String(), destination.String(),
					&reporter, &filter);
				status = archive.Write(home->home.String());
				attributesLeftOut += archive.CountAttributesLeftOut();
			} else {
				CopyEngine engine(&reporter, &filter);
				engine.ResetTargets(home->home.String());
				status = engine.Copy(home->home.String(),
					destination.String());
			}
			syslog(status == B_OK ? LOG_INFO : LOG_ERR,
				"Recovery: copied %s to %s: %s\n", home->home.String(),
				destination.String(), strerror(status));
		}
	}

	// The drive can only be taken out safely once it is unmounted: synced
	// and unmounted here, and the window says so only when that worked
	// (audit A14).
	bool unmounted = false;
	if (status == B_OK) {
		sync();
		BVolume volume(dev_for_path(job->targetRoot.String()));
		BDiskDeviceRoster roster;
		BDiskDevice device;
		BPartition* partition = NULL;
		status_t unmount = volume.InitCheck();
		if (unmount == B_OK) {
			unmount = roster.FindPartitionByVolume(volume, &device,
				&partition);
		}
		if (unmount == B_OK)
			unmount = partition->Unmount();
		unmounted = unmount == B_OK;
		syslog(unmounted ? LOG_INFO : LOG_WARNING, "Recovery: unmount %s: "
			"%s\n", job->targetRoot.String(), strerror(unmount));
	}

	BMessage done(kMsgRecoveryCopyDone);
	done.AddInt32("status", status);
	done.AddString("folder", folder);
	done.AddBool("unmounted", unmounted);
	done.AddInt32("links skipped", linksSkipped);
	done.AddBool("changed", changed);
	if (doesNotFit) {
		done.AddInt64("bytes needed", bytesNeeded);
		done.AddInt64("bytes free", bytesFree);
	}
	done.AddBool("zip", zip);
	done.AddInt32("attributes left out", attributesLeftOut);
	if (status == B_FILE_TOO_LARGE && !tooLarge.IsEmpty())
		done.AddString("too large", tooLarge);
	job->target.SendMessage(&done);

	delete job->homes;
	delete job;
	return status;
}


}	// namespace


status_t
recovery_copy_homes(HomeToCopyList* homes, const char* targetRoot,
	BMessenger target)
{
	CopyJob* job = new(std::nothrow) CopyJob;
	if (job == NULL) {
		delete homes;
		return B_NO_MEMORY;
	}
	job->homes = homes;
	job->targetRoot = targetRoot;
	job->target = target;

	thread_id thread = spawn_thread(copy_thread, "recovery copy",
		B_NORMAL_PRIORITY, job);
	if (thread < 0) {
		delete homes;
		delete job;
		return thread;
	}
	return resume_thread(thread);
}
