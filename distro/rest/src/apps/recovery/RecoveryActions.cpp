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

#include <Catalog.h>
#include <DateFormat.h>
#include <Directory.h>
#include <Entry.h>
#include <Message.h>
#include <Path.h>
#include <StringList.h>

#include <r5_os_version.h>

#include "CopyEngine.h"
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


status_t
recovery_erase_and_install(int32 partition, BMessenger target)
{
	// Filled in with the installer's WorkerThread filter once that file
	// can change (after #5057).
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
// administrator's home, the other people's homes in "users".
class HomeFilter : public CopyEngine::EntryFilter {
public:
	HomeFilter(bool skipUsers)
		:
		fSkipUsers(skipUsers)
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
		return true;
	}

private:
	bool	fSkipUsers;
};


struct CopyJob {
	HomeToCopyList*	homes;
	BString			targetRoot;
	BMessenger		target;
};


status_t
make_unique_folder(const char* parent, const char* name, BString& made)
{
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
		folderName.String(), folder);

	ProgressReporter reporter(job->target,
		new BMessage(kMsgRecoveryProgress));
	BStringList destinations;
	for (int32 i = 0; status == B_OK && i < job->homes->CountItems(); i++) {
		HomeToCopy* home = job->homes->ItemAt(i);
		BString destination;
		status = make_unique_folder(folder.String(), home->name.String(),
			destination);
		if (status != B_OK)
			break;
		destinations.Add(destination);
		HomeFilter filter(home->skipUsers);
		CopyEngine engine(&reporter, &filter);
		engine.ResetTargets(home->home.String());
		status = engine.CollectTargets(home->home.String());
	}

	if (status == B_OK) {
		reporter.StartTimer();
		for (int32 i = 0; status == B_OK && i < job->homes->CountItems();
				i++) {
			HomeToCopy* home = job->homes->ItemAt(i);
			BString destination = destinations.StringAt(i);
			HomeFilter filter(home->skipUsers);
			CopyEngine engine(&reporter, &filter);
			engine.ResetTargets(home->home.String());
			status = engine.Copy(home->home.String(), destination.String());
			syslog(status == B_OK ? LOG_INFO : LOG_ERR,
				"Recovery: copied %s to %s: %s\n", home->home.String(),
				destination.String(), strerror(status));
		}
	}

	BMessage done(kMsgRecoveryCopyDone);
	done.AddInt32("status", status);
	done.AddString("folder", folder);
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
