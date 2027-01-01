/*
 * Copyright 2013-2014, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Ingo Weinhold <ingo_weinhold@gmx.de>
 */


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Before "Root.h": through Volume.h it brings BPackageKit's names in, and
// LocaleRoster.h's BPrivate would then be ambiguous.
#include <Catalog.h>
#include <Notification.h>
// SPDX-SnippetEnd

#include "Root.h"

#include <Directory.h>
#include <Entry.h>
#include <package/CommitTransactionResult.h>
#include <package/PackageDefs.h>
#include <Path.h>

#include <AutoDeleter.h>
#include <AutoLocker.h>
#include <Server.h>

#include <package/DaemonDefs.h>
#include <package/manager/Exceptions.h>

#include "Constants.h"
#include "DebugSupport.h"
#include "PackageManager.h"


using namespace BPackageKit::BPrivate;
using namespace BPackageKit::BManager::BPrivate;


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// The context of PackageManager's own warnings, so both share one
// notification group.
#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "PackageManager"
// SPDX-SnippetEnd


// #pragma mark - AbstractVolumeJob


struct Root::AbstractVolumeJob : public Job {
	AbstractVolumeJob(Volume* volume)
		:
		fVolume(volume)
	{
	}

	Volume* GetVolume() const
	{
		return fVolume;
	}

protected:
	Volume*	fVolume;
};


// #pragma mark - VolumeJob


struct Root::VolumeJob : public AbstractVolumeJob {
	VolumeJob(Volume* volume, void (Root::*method)(Volume*))
		:
		AbstractVolumeJob(volume),
		fMethod(method)
	{
	}

	virtual void Do()
	{
		(fVolume->GetRoot()->*fMethod)(fVolume);
	}

private:
	void	(Root::*fMethod)(Volume*);
};


// #pragma mark - ProcessNodeMonitorEventsJob


struct Root::ProcessNodeMonitorEventsJob : public VolumeJob {
	ProcessNodeMonitorEventsJob(Volume* volume, void (Root::*method)(Volume*))
		:
		VolumeJob(volume, method)
	{
		fVolume->PackageJobPending();
	}

	~ProcessNodeMonitorEventsJob()
	{
		fVolume->PackageJobFinished();
	}
};


// #pragma mark - CommitTransactionJob


struct Root::CommitTransactionJob : public AbstractVolumeJob {
	CommitTransactionJob(Root* root, Volume* volume, BMessage* message)
		:
		AbstractVolumeJob(volume),
		fRoot(root),
		fMessage(message)
	{
		fVolume->PackageJobPending();
	}

	~CommitTransactionJob()
	{
		fVolume->PackageJobFinished();
	}

	virtual void Do()
	{
		fRoot->_CommitTransaction(fVolume, fMessage.Get());
	}

private:
	Root*					fRoot;
	ObjectDeleter<BMessage>	fMessage;
};


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
static const uint32 kMsgR5CreateTransaction = 'r5ct';
// How often an admin request waits for the package jobs queued before it.
static const int32 kMaxPackageJobWaits = 20;


struct Root::AdminCommitTransactionJob : public AbstractVolumeJob {
	AdminCommitTransactionJob(Volume* volume, BMessage* request,
		uid_t senderUid, BMessage* reply, sem_id doneSem)
		:
		AbstractVolumeJob(volume),
		fRequest(request),
		fSenderUid(senderUid),
		fReply(reply),
		fDoneSem(doneSem)
	{
		fVolume->PackageJobPending();
	}

	~AdminCommitTransactionJob()
	{
		fVolume->PackageJobFinished();
		if (fDoneSem >= 0)
			release_sem(fDoneSem);
	}

	virtual void Do()
	{
		fVolume->HandleAdminCommitTransactionRequest(fRequest, fSenderUid,
			*fReply);
	}

private:
	BMessage*	fRequest;
	uid_t		fSenderUid;
	BMessage*	fReply;
	sem_id		fDoneSem;
};
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// #pragma mark - FirstBootTransactionJob


//!	Commits a volume's first boot transaction (#5395), as a package job.
struct Root::FirstBootTransactionJob : public AbstractVolumeJob {
	FirstBootTransactionJob(Volume* volume)
		:
		AbstractVolumeJob(volume)
	{
		fVolume->PackageJobPending();
	}

	~FirstBootTransactionJob()
	{
		fVolume->PackageJobFinished();
	}

	virtual void Do()
	{
		fVolume->CommitFirstBootTransaction();
	}
};


// #pragma mark - QueuePassedJob


/*!	Marks a point in the job queue: it releases its semaphore when the jobs
	queued before it have run (or when it is dropped). Not a volume job, so
	_DeleteVolume() does not drop it.
*/
struct QueuePassedJob : public Job {
	QueuePassedJob(sem_id sem)
		:
		fSem(sem)
	{
	}

	~QueuePassedJob()
	{
		release_sem(fSem);
	}

	virtual void Do()
	{
	}

private:
	sem_id	fSem;
};
// SPDX-SnippetEnd


// #pragma mark - VolumeJobFilter


struct Root::VolumeJobFilter : public ::JobQueue::Filter {
	VolumeJobFilter(Volume* volume)
		:
		fVolume(volume)
	{
	}

	virtual bool FilterJob(Job* job)
	{
		AbstractVolumeJob* volumeJob = dynamic_cast<AbstractVolumeJob*>(job);
		return volumeJob != NULL && volumeJob->GetVolume() == fVolume;
	}

private:
	Volume*	fVolume;
};


// #pragma mark - Root


Root::Root()
	:
	fLock("packagefs root"),
	fNodeRef(),
	fIsSystemRoot(false),
	fPath(),
	fSystemVolume(NULL),
	fHomeVolume(NULL),
	fJobQueue(),
	fJobRunner(-1)
{
}


Root::~Root()
{
	fJobQueue.Close();

	if (fJobRunner >= 0)
		wait_for_thread(fJobRunner, NULL);
}


status_t
Root::Init(const node_ref& nodeRef, bool isSystemRoot)
{
	fNodeRef = nodeRef;
	fIsSystemRoot = isSystemRoot;

	// init members and spawn job runner thread
	status_t error = fJobQueue.Init();
	if (error != B_OK)
		RETURN_ERROR(error);

	error = fLock.InitCheck();
	if (error != B_OK)
		RETURN_ERROR(error);

	fJobRunner = spawn_thread(&_JobRunnerEntry, "job runner", B_NORMAL_PRIORITY,
		this);
	if (fJobRunner < 0)
		RETURN_ERROR(fJobRunner);

	// get the path
	BDirectory directory;
	error = directory.SetTo(&fNodeRef);
	if (error != B_OK) {
		ERROR("Root::Init(): failed to open directory: %s\n", strerror(error));
		RETURN_ERROR(error);
	}

	BEntry entry;
	error = directory.GetEntry(&entry);

	BPath path;
	if (error == B_OK)
		error = entry.GetPath(&path);

	if (error != B_OK) {
		ERROR("Root::Init(): failed to get directory path: %s\n",
			strerror(error));
		RETURN_ERROR(error);
	}

	fPath = path.Path();
	if (fPath.IsEmpty())
		RETURN_ERROR(B_NO_MEMORY);

	resume_thread(fJobRunner);

	return B_OK;
}


status_t
Root::RegisterVolume(Volume* volume)
{
	AutoLocker<BLocker> locker(fLock);

	Volume** volumeToSet = _GetVolume(volume->MountType());
	if (volumeToSet == NULL)
		return B_BAD_VALUE;

	if (*volumeToSet != NULL) {
		ERROR("Root::RegisterVolume(): can't register volume at \"%s\", since "
			"there's already volume at \"%s\" with the same type.\n",
			volume->Path().String(), (*volumeToSet)->Path().String());
		return B_BAD_VALUE;
	}

	*volumeToSet = volume;
	volume->SetRoot(this);

	// queue a job for reading the volume's packages
	status_t error = _QueueJob(
		new(std::nothrow) VolumeJob(volume, &Root::_InitPackages));
	if (error != B_OK) {
		volume->SetRoot(NULL);
		*volumeToSet = NULL;
		return error;
	}

	return B_OK;
}


void
Root::UnregisterVolume(Volume* volume)
{
	AutoLocker<BLocker> locker(fLock);

	Volume** volumeToSet = _GetVolume(volume->MountType());
	if (volumeToSet == NULL || *volumeToSet != volume) {
		ERROR("Root::UnregisterVolume(): can't unregister unknown volume at "
			"\"%s.\n", volume->Path().String());
		return;
	}

	*volumeToSet = NULL;

	// Use the job queue to delete the volume to make sure there aren't any
	// pending jobs that reference the volume.
	_QueueJob(new(std::nothrow) VolumeJob(volume, &Root::_DeleteVolume));
}


Volume*
Root::FindVolume(dev_t deviceID) const
{
	AutoLocker<BLocker> locker(fLock);

	Volume* volumes[] = { fSystemVolume, fHomeVolume };
	for (size_t i = 0; i < sizeof(volumes) / sizeof(volumes[0]); i++) {
		Volume* volume = volumes[i];
		if (volume != NULL && volume->DeviceID() == deviceID)
			return volume;
	}

	return NULL;
}


Volume*
Root::GetVolume(BPackageInstallationLocation location)
{
	switch ((BPackageInstallationLocation)location) {
		case B_PACKAGE_INSTALLATION_LOCATION_SYSTEM:
			return fSystemVolume;
		case B_PACKAGE_INSTALLATION_LOCATION_HOME:
			return fHomeVolume;
		default:
			return NULL;
	}
}


void
Root::HandleRequest(BMessage* message)
{
	ObjectDeleter<BMessage> messageDeleter(message);

	// get the location and the volume
	int32 location;
	if (message->FindInt32("location", &location) != B_OK
		|| location < 0
		|| location >= B_PACKAGE_INSTALLATION_LOCATION_ENUM_COUNT) {
		return;
	}

	AutoLocker<BLocker> locker(fLock);

	Volume* volume = GetVolume((BPackageInstallationLocation)location);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (volume == NULL) {
		// Since the home layout of 9 Dec 2026 there is no home packagefs,
		// so B_PACKAGE_INSTALLATION_LOCATION_HOME has no volume. A commit
		// gets a clear answer instead of no reply.
		if (message->what == B_MESSAGE_COMMIT_TRANSACTION) {
			BMessage reply(B_MESSAGE_COMMIT_TRANSACTION_REPLY);
			BCommitTransactionResult result(B_TRANSACTION_BAD_REQUEST);
			if (result.AddToMessage(reply) == B_OK) {
				message->SendReply(&reply, (BHandler*)NULL,
					kCommunicationTimeout);
			}
		}
		return;
	}
// SPDX-SnippetEnd

	switch (message->what) {
		case B_MESSAGE_GET_INSTALLATION_LOCATION_INFO:
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// The volume is registered before its packages are read
			// (_InitPackages() is a job). A request in between waits until
			// they are, and is answered in this thread then (#5393).
			if (volume->PackagesState() == Volume::kPackagesNotRead) {
				volume->DeferLocationInfoRequest(messageDeleter.Detach());
				break;
			}
// SPDX-SnippetEnd
			volume->HandleGetLocationInfoRequest(message);
			break;

		case B_MESSAGE_COMMIT_TRANSACTION:
		{
			// The B_MESSAGE_COMMIT_TRANSACTION request must be handled in the
			// job thread. But only queue a job, if there aren't package jobs
			// pending already.
			if (volume->IsPackageJobPending()) {
				BMessage reply(B_MESSAGE_COMMIT_TRANSACTION_REPLY);
				BCommitTransactionResult result(
					B_TRANSACTION_INSTALLATION_LOCATION_BUSY);
				if (result.AddToMessage(reply) == B_OK) {
					message->SendReply(&reply, (BHandler*)NULL,
						kCommunicationTimeout);
				}
				return;
			}

			CommitTransactionJob* job = new(std::nothrow) CommitTransactionJob(
				this, volume, message);
			if (job == NULL)
				return;

			messageDeleter.Detach();

			_QueueJob(job);
			break;
		}

		default:
			break;
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
static bool
sender_may_modify_location(BPackageInstallationLocation location,
	Volume* volume, const r5_admin_sender& sender)
{
	// The administrator prompt (2 Dec 2026): uid 0 or a Yes; group
	// "admin" alone is not enough. A home installation stays its owner's.
	if (r5_admin_sender_elevated(sender))
		return true;
	if (location == B_PACKAGE_INSTALLATION_LOCATION_HOME && volume != NULL) {
		BDirectory packagesDir;
		struct stat st;
		if (packagesDir.SetTo(&volume->PackagesDirectoryRef()) == B_OK
			&& packagesDir.GetStat(&st) == B_OK && st.st_uid == sender.uid) {
			return true;
		}
	}
	return false;
}


void
Root::HandleAdminRequest(BMessage* request, const r5_admin_sender& sender,
	BMessage& reply)
{
	int32 location;
	if (request->FindInt32("location", &location) != B_OK
		|| location < 0
		|| location >= B_PACKAGE_INSTALLATION_LOCATION_ENUM_COUNT) {
		reply.AddInt32("status", B_BAD_VALUE);
		return;
	}

	AutoLocker<BLocker> locker(fLock);

	Volume* volume = GetVolume((BPackageInstallationLocation)location);
	// This is the admin port's own thread, so it may wait. Until the
	// packages are read (#5393), and while package jobs queued before this
	// request still run, such as the first boot transaction or the changes
	// in the packages folder at startup, it waits until the job queue has
	// passed them, then looks the volume up again: it may have gone
	// meanwhile. A request does not get "busy" for work that was already
	// queued; only one that keeps getting new jobs after many rounds does.
	for (int32 round = 0; volume != NULL && round < kMaxPackageJobWaits
			&& (volume->PackagesState() == Volume::kPackagesNotRead
				|| volume->IsPackageJobPending()); round++) {
		sem_id passedSem = create_sem(0, "r5 package jobs passed");
		if (passedSem < 0) {
			reply.AddInt32("status", passedSem);
			return;
		}
		status_t queueError = _QueueJob(
			new(std::nothrow) QueuePassedJob(passedSem));
		locker.Unlock();
		if (queueError == B_OK) {
			while (acquire_sem(passedSem) == B_INTERRUPTED) {
			}
		}
		delete_sem(passedSem);
		locker.Lock();
		volume = GetVolume((BPackageInstallationLocation)location);
		if (queueError != B_OK)
			break;
	}
	if (volume == NULL) {
		reply.AddInt32("status", B_ENTRY_NOT_FOUND);
		return;
	}
	if (!volume->ArePackagesRead()) {
		reply.AddInt32("status", B_NOT_INITIALIZED);
		reply.AddString("error",
			"The installed packages could not be read.");
		return;
	}

	if (!sender_may_modify_location((BPackageInstallationLocation)location,
			volume, sender)) {
		if (request->what == B_MESSAGE_COMMIT_TRANSACTION) {
			reply.what = B_MESSAGE_COMMIT_TRANSACTION_REPLY;
			BCommitTransactionResult result(B_TRANSACTION_INTERNAL_ERROR);
			result.SetSystemError(B_NOT_ALLOWED);
			result.SetString1(
				"Only an administrator can install or update system packages.");
			result.AddToMessage(reply);
		} else {
			reply.AddInt32("status", B_NOT_ALLOWED);
			reply.AddString("error",
				"Only an administrator can install or update system packages.");
		}
		return;
	}

	if (request->what == kMsgR5CreateTransaction) {
		BString directoryName;
		int64 changeCount = 0;
		status_t error = volume->CreateAdminTransaction(sender.uid, sender.gid,
			directoryName, changeCount);
		reply.AddInt32("status", error);
		if (error == B_OK) {
			reply.AddString("directory name", directoryName);
			reply.AddInt64("change count", changeCount);
		}
		return;
	}

	if (request->what == B_MESSAGE_COMMIT_TRANSACTION) {
		reply.what = B_MESSAGE_COMMIT_TRANSACTION_REPLY;
		if (volume->IsPackageJobPending()) {
			BCommitTransactionResult result(
				B_TRANSACTION_INSTALLATION_LOCATION_BUSY);
			result.AddToMessage(reply);
			return;
		}

		sem_id doneSem = create_sem(0, "r5 package commit");
		if (doneSem < 0) {
			BCommitTransactionResult result(B_TRANSACTION_NO_MEMORY);
			result.AddToMessage(reply);
			return;
		}

		AdminCommitTransactionJob* job
			= new(std::nothrow) AdminCommitTransactionJob(volume, request,
				sender.uid, &reply, doneSem);
		if (job == NULL) {
			delete_sem(doneSem);
			BCommitTransactionResult result(B_TRANSACTION_NO_MEMORY);
			result.AddToMessage(reply);
			return;
		}

		status_t queueError = _QueueJob(job);
		locker.Unlock();
		if (queueError != B_OK) {
			delete_sem(doneSem);
			BCommitTransactionResult result(B_TRANSACTION_INTERNAL_ERROR);
			result.SetSystemError(queueError);
			result.AddToMessage(reply);
			return;
		}

		while (acquire_sem(doneSem) == B_INTERRUPTED) {
		}
		delete_sem(doneSem);
		return;
	}

	reply.AddInt32("status", B_BAD_VALUE);
}
// SPDX-SnippetEnd


void
Root::VolumeNodeMonitorEventOccurred(Volume* volume)
{
	_QueueJob(new(std::nothrow) ProcessNodeMonitorEventsJob(volume,
		&Root::_ProcessNodeMonitorEvents));
}


void
Root::LastReferenceReleased()
{
}


Volume**
Root::_GetVolume(PackageFSMountType mountType)
{
	switch (mountType) {
		case PACKAGE_FS_MOUNT_TYPE_SYSTEM:
			return &fSystemVolume;
		case PACKAGE_FS_MOUNT_TYPE_HOME:
			return &fHomeVolume;
		case PACKAGE_FS_MOUNT_TYPE_CUSTOM:
		default:
			return NULL;
	}
}


Volume*
Root::_NextVolumeFor(Volume* volume)
{
	if (volume == NULL)
		return NULL;

	PackageFSMountType mountType = volume->MountType();

	do {
		switch (mountType) {
			case PACKAGE_FS_MOUNT_TYPE_HOME:
				mountType = PACKAGE_FS_MOUNT_TYPE_SYSTEM;
				break;
			case PACKAGE_FS_MOUNT_TYPE_SYSTEM:
			case PACKAGE_FS_MOUNT_TYPE_CUSTOM:
			default:
				return NULL;
		}

		volume = *_GetVolume(mountType);
	} while (volume == NULL);

	return volume;
}


void
Root::_InitPackages(Volume* volume)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Requests wait for this result (#5393).
	status_t error = volume->InitPackages(this);
	volume->SetPackagesState(error == B_OK
		? Volume::kPackagesRead : Volume::kPackagesFailed);
	if (error != B_OK) {
		ERROR("Root::_InitPackages(): failed to read the packages of the "
			"volume at \"%s\": %s\n", volume->Path().String(),
			strerror(error));
	} else {
// SPDX-SnippetEnd
		AutoLocker<BLocker> locker(fLock);
		Volume* nextVolume = _NextVolumeFor(volume);
		Volume* nextNextVolume = _NextVolumeFor(nextVolume);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		// A volume whose packages are not read has no state to verify
		// against.
		if (nextNextVolume != NULL && !nextNextVolume->ArePackagesRead())
			nextNextVolume = NULL;
		if (nextVolume != NULL && !nextVolume->ArePackagesRead()) {
			nextVolume = nextNextVolume;
			nextNextVolume = NULL;
		}
// SPDX-SnippetEnd
		locker.Unlock();

		volume->InitialVerify(nextVolume, nextNextVolume);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		// The first boot transaction an installer asked for, now that the
		// packages are read (#5395).
		if (volume->HasFirstBootTransaction()) {
			status_t queueError = _QueueJob(
				new(std::nothrow) FirstBootTransactionJob(volume));
			if (queueError != B_OK) {
				ERROR("Root::_InitPackages(): could not queue the first "
					"boot processing of \"%s\": %s\n",
					volume->Path().String(), strerror(queueError));
			}
		}
// SPDX-SnippetEnd
	}
}


void
Root::_DeleteVolume(Volume* volume)
{
	// delete all pending jobs for that volume
	VolumeJobFilter filter(volume);
	fJobQueue.DeleteJobs(&filter);

	delete volume;
}


void
Root::_ProcessNodeMonitorEvents(Volume* volume)
{
	volume->ProcessPendingNodeMonitorEvents();

	if (!volume->HasPendingPackageActivationChanges())
		return;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Events only come after InitPackages() started watching. When it
	// failed, there is no active state to change (#5393).
	if (!volume->ArePackagesRead()) {
		volume->ClearPackageActivationChanges();
		return;
	}
// SPDX-SnippetEnd

	// If this is not the system root, just activate/deactivate the packages.
	if (!fIsSystemRoot) {
		volume->ProcessPendingPackageActivationChanges();
		return;
	}

	// For the system root do the full dependency analysis.

	PRINT("Root::_ProcessNodeMonitorEvents(): running package manager...\n");
	try {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		// #5553: the installed packages first, so a package whose
		// requirements are met is activated at once, also offline. Only
		// when that is not enough are the remote repositories refreshed,
		// on a new PackageManager (Init() runs once per manager).
		bool handled;
		{
			PackageManager localManager(this, volume);
			handled = localManager.HandleUserChangesLocally();
		}
		// INFORM, not PRINT: always in the syslog, so a test can tell the
		// two paths apart.
		if (handled) {
			INFORM("Root::_ProcessNodeMonitorEvents(): handled with the "
				"installed packages\n");
		} else {
			INFORM("Root::_ProcessNodeMonitorEvents(): requirements missing, "
				"adding the remote repositories\n");
			PackageManager packageManager(this, volume);
			packageManager.HandleUserChanges();
		}
// SPDX-SnippetEnd
	} catch (BNothingToDoException&) {
		PRINT("Root::_ProcessNodeMonitorEvents(): -> nothing to do\n");
	} catch (std::bad_alloc&) {
		_ShowError(
			"Insufficient memory while trying to apply package changes.");
	} catch (BFatalErrorException& exception) {
		if (exception.Error() == B_OK) {
			_ShowError(exception.Message());
		} else {
			_ShowError(BString().SetToFormat("%s: %s",
				exception.Message().String(), strerror(exception.Error())));
		}
		// TODO: Print exception.Details()?
	} catch (BAbortedByUserException&) {
		PRINT("Root::_ProcessNodeMonitorEvents(): -> aborted by user\n");
	}

	volume->ClearPackageActivationChanges();
}


void
Root::_CommitTransaction(Volume* volume, BMessage* message)
{
	volume->HandleCommitTransactionRequest(message);
}


status_t
Root::_QueueJob(Job* job)
{
	if (job == NULL)
		return B_NO_MEMORY;

	BReference<Job> jobReference(job, true);
	if (!fJobQueue.QueueJob(job)) {
		// job queue already closed
		return B_BAD_VALUE;
	}

	return B_OK;
}


/*static*/ status_t
Root::_JobRunnerEntry(void* data)
{
	return ((Root*)data)->_JobRunner();
}


status_t
Root::_JobRunner()
{
	while (Job* job = fJobQueue.DequeueJob()) {
		job->Do();
		job->ReleaseReference();
	}

	return B_OK;
}


/*static*/ void
Root::_ShowError(const char* errorMessage)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// package_daemon runs as uid 0. An alert stayed on the desktop that was
	// shown when the daemon first opened a window, which may be hidden or
	// belong to another person. The registrar sends a uid 0 notification to
	// the person on screen (docs/MULTIUSER.md), as PackageManager::Warn()
	// does.
	BNotification notification(B_ERROR_NOTIFICATION);
	notification.SetGroup(B_TRANSLATE("Package daemon"));
	notification.SetTitle(B_TRANSLATE("Package error"));
	notification.SetContent(errorMessage);
	notification.Send();
// SPDX-SnippetEnd

	ERROR("Root::_ShowError(): %s\n", errorMessage);
}
