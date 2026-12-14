/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * See <mime/MimeRequest.h>. Root services audit R9 (9 Dec 2026): the
 * registrar runs as uid 0 and wrote every person's MIME changes, into the
 * database of the person whose desktop was shown, for anyone who asked. A
 * person's program now writes its own database itself; the registrar only
 * refreshes what it keeps for that account.
 */


#include <mime/MimeRequest.h>

#include <new>

#include <Entry.h>
#include <Locker.h>
#include <OS.h>
#include <RegistrarDefs.h>
#include <String.h>

#include <mime/AppMetaMimeCreator.h>
#include <mime/Database.h>
#include <mime/database_support.h>
#include <mime/MimeEntryProcessor.h>
#include <mime/MimeInfoUpdater.h>
#include <mime/MimeSnifferAddonManager.h>
#include <mime/TextSnifferAddon.h>

#include <pthread.h>


namespace BPrivate {
namespace Storage {
namespace Mime {


static const int32 kMaxNotices = 64;


status_t
apply_set_param(Database& database, const BMessage& request)
{
	const char* type;
	int32 which;
	status_t err = request.FindString("type", &type);
	if (err == B_OK)
		err = request.FindInt32("which", &which);
	if (err != B_OK)
		return err;

	switch (which) {
		case B_REG_MIME_APP_HINT:
		{
			entry_ref ref;
			err = request.FindRef("app hint", &ref);
			if (err == B_OK)
				err = database.SetAppHint(type, &ref);
			return err;
		}

		case B_REG_MIME_ATTR_INFO:
		{
			BMessage info;
			err = request.FindMessage("attr info", &info);
			if (err == B_OK)
				err = database.SetAttrInfo(type, &info);
			return err;
		}

		case B_REG_MIME_DESCRIPTION:
		{
			bool isLong;
			const char* description;
			err = request.FindBool("long", &isLong);
			if (err == B_OK)
				err = request.FindString("description", &description);
			if (err == B_OK) {
				err = isLong
					? database.SetLongDescription(type, description)
					: database.SetShortDescription(type, description);
			}
			return err;
		}

		case B_REG_MIME_FILE_EXTENSIONS:
		{
			BMessage extensions;
			err = request.FindMessage("extensions", &extensions);
			if (err == B_OK)
				err = database.SetFileExtensions(type, &extensions);
			return err;
		}

		case B_REG_MIME_ICON:
		case B_REG_MIME_ICON_FOR_TYPE:
		{
			const void* data;
			ssize_t dataSize;
			int32 size;
			err = request.FindData("icon data", B_RAW_TYPE, &data, &dataSize);
			if (err == B_OK)
				err = request.FindInt32("icon size", &size);
			if (err != B_OK)
				return err;
			if (which == B_REG_MIME_ICON_FOR_TYPE) {
				const char* fileType;
				err = request.FindString("file type", &fileType);
				if (err == B_OK) {
					err = size == -1
						? database.SetIconForType(type, fileType, data,
							dataSize)
						: database.SetIconForType(type, fileType, data,
							dataSize, (icon_size)size);
				}
				return err;
			}
			return size == -1
				? database.SetIcon(type, data, dataSize)
				: database.SetIcon(type, data, dataSize, (icon_size)size);
		}

		case B_REG_MIME_PREFERRED_APP:
		{
			const char* signature;
			int32 verb;
			err = request.FindString("signature", &signature);
			if (err == B_OK)
				err = request.FindInt32("app verb", &verb);
			if (err == B_OK)
				err = database.SetPreferredApp(type, signature, (app_verb)verb);
			return err;
		}

		case B_REG_MIME_SNIFFER_RULE:
		{
			const char* rule;
			err = request.FindString("sniffer rule", &rule);
			if (err == B_OK)
				err = database.SetSnifferRule(type, rule);
			return err;
		}

		case B_REG_MIME_SUPPORTED_TYPES:
		{
			BMessage types;
			bool fullSync = true;
			err = request.FindMessage("types", &types);
			if (err == B_OK)
				err = request.FindBool("full sync", &fullSync);
			if (err == B_OK)
				err = database.SetSupportedTypes(type, &types, fullSync);
			return err;
		}
	}
	return B_BAD_VALUE;
}


status_t
apply_delete_param(Database& database, const BMessage& request)
{
	const char* type;
	int32 which;
	status_t err = request.FindString("type", &type);
	if (err == B_OK)
		err = request.FindInt32("which", &which);
	if (err != B_OK)
		return err;

	switch (which) {
		case B_REG_MIME_APP_HINT:
			return database.DeleteAppHint(type);

		case B_REG_MIME_ATTR_INFO:
			return database.DeleteAttrInfo(type);

		case B_REG_MIME_DESCRIPTION:
		{
			bool isLong;
			err = request.FindBool("long", &isLong);
			if (err == B_OK) {
				err = isLong ? database.DeleteLongDescription(type)
					: database.DeleteShortDescription(type);
			}
			return err;
		}

		case B_REG_MIME_FILE_EXTENSIONS:
			return database.DeleteFileExtensions(type);

		case B_REG_MIME_ICON:
		case B_REG_MIME_ICON_FOR_TYPE:
		{
			int32 size;
			err = request.FindInt32("icon size", &size);
			if (err != B_OK)
				return err;
			if (which == B_REG_MIME_ICON_FOR_TYPE) {
				const char* fileType;
				err = request.FindString("file type", &fileType);
				if (err == B_OK) {
					err = size == -1
						? database.DeleteIconForType(type, fileType)
						: database.DeleteIconForType(type, fileType,
							(icon_size)size);
				}
				return err;
			}
			return size == -1 ? database.DeleteIcon(type)
				: database.DeleteIcon(type, (icon_size)size);
		}

		case B_REG_MIME_PREFERRED_APP:
		{
			int32 verb;
			err = request.FindInt32("app verb", &verb);
			if (err == B_OK)
				err = database.DeletePreferredApp(type, (app_verb)verb);
			return err;
		}

		case B_REG_MIME_SNIFFER_RULE:
			return database.DeleteSnifferRule(type);

		case B_REG_MIME_SUPPORTED_TYPES:
		{
			bool fullSync;
			err = request.FindBool("full sync", &fullSync);
			if (err == B_OK)
				err = database.DeleteSupportedTypes(type, fullSync);
			return err;
		}
	}
	return B_BAD_VALUE;
}


bool
is_mime_change_request(uint32 what)
{
	switch (what) {
		case B_REG_MIME_INSTALL:
		case B_REG_MIME_DELETE:
		case B_REG_MIME_SET_PARAM:
		case B_REG_MIME_DELETE_PARAM:
		case B_REG_MIME_UPDATE_MIME_INFO:
		case B_REG_MIME_CREATE_APP_META_MIME:
			return true;
	}
	return false;
}


namespace {


//!	Keeps the notices the database would send to its watchers.
class NoticeCollector : public Database::NotificationListener {
public:
	NoticeCollector()
		:
		fCount(0)
	{
	}

	virtual status_t Notify(BMessage* message, const BMessenger& target)
	{
		if (fCount >= kMaxNotices)
			return B_OK;
		if (fNotices.AddMessage("r5:notice", message) == B_OK)
			fCount++;
		return B_OK;
	}

	void AddTo(BMessage& request) const
	{
		BMessage notice;
		for (int32 i = 0; fNotices.FindMessage("r5:notice", i, &notice) == B_OK;
				i++) {
			request.AddMessage("r5:notice", &notice);
		}
	}

private:
	BMessage	fNotices;
	int32		fCount;
};


class SimpleLocker : public MimeEntryProcessor::DatabaseLocker {
public:
	virtual bool Lock()
	{
		return fLock.Lock();
	}

	virtual void Unlock()
	{
		fLock.Unlock();
	}

private:
	BLocker		fLock;
};


static pthread_once_t sSnifferOnce = PTHREAD_ONCE_INIT;


static void
init_sniffer()
{
	// The same sniffers the registrar uses: the add-ons and text.
	if (MimeSnifferAddonManager::Default() != NULL
		|| MimeSnifferAddonManager::CreateDefault() != B_OK) {
		return;
	}
	MimeSnifferAddonManager::Default()->AddMimeSnifferAddon(
		new(std::nothrow) TextSnifferAddon(default_database_location()));
}


static MimeSniffer*
local_sniffer()
{
	pthread_once(&sSnifferOnce, &init_sniffer);
	return MimeSnifferAddonManager::Default();
}


//!	An update_mime_info() or create_app_meta_mime() in this program.
static status_t
run_update(uint32 what, const entry_ref& root, bool recursive, int32 force,
	const BMessenger& registrar, NoticeCollector& notices)
{
	// The notices travel with the request, as for the other local
	// requests (#5350): the registrar forwards them to the account's
	// watchers.
	Database database(default_database_location(), local_sniffer(),
		&notices);
	status_t status = database.InitCheck();
	if (status == B_OK)
		status = database.StartWatching(registrar);
	if (status != B_OK)
		return status;

	SimpleLocker locker;
	MimeEntryProcessor* processor;
	if (what == B_REG_MIME_CREATE_APP_META_MIME)
		processor = new(std::nothrow) AppMetaMimeCreator(&database, &locker,
			force);
	else
		processor = new(std::nothrow) MimeInfoUpdater(&database, &locker,
			force);
	if (processor == NULL)
		return B_NO_MEMORY;

	if (recursive)
		status = processor->DoRecursively(root);
	else {
		bool isDirectory;
		status = processor->Do(root, &isDirectory);
	}
	delete processor;
	return status;
}


struct UpdateJob {
	BMessage	request;
	BMessenger	registrar;
};


static status_t
update_thread(void* data)
{
	UpdateJob* job = (UpdateJob*)data;
	entry_ref root;
	bool recursive = false;
	int32 force = 0;
	status_t status = job->request.FindRef("entry", &root);
	job->request.FindBool("recursive", &recursive);
	job->request.FindInt32("force", &force);
	NoticeCollector notices;
	if (status == B_OK) {
		status = run_update(job->request.what, root, recursive, force,
			job->registrar, notices);
	}

	job->request.SetBool("r5:applied", true);
	job->request.SetInt32("r5:result", status);
	job->request.RemoveName("r5:notice");
	notices.AddTo(job->request);
	BMessage ignored;
	job->registrar.SendMessage(&job->request, &ignored);
	delete job;
	return B_OK;
}


}	// namespace


bool
handle_mime_request_locally(BMessage* request, BMessage* reply,
	const BMessenger& registrar)
{
	if (request == NULL || reply == NULL)
		return false;

	status_t status;
	switch (request->what) {
		case B_REG_MIME_INSTALL:
		case B_REG_MIME_DELETE:
		case B_REG_MIME_SET_PARAM:
		case B_REG_MIME_DELETE_PARAM:
		{
			NoticeCollector notices;
			Database database(default_database_location(), local_sniffer(),
				&notices);
			status = database.InitCheck();
			// The database sends its notices only to watchers; this one
			// is never written to, the collector keeps the notices.
			if (status == B_OK)
				status = database.StartWatching(registrar);
			if (status == B_OK) {
				const char* type;
				switch (request->what) {
					case B_REG_MIME_INSTALL:
					case B_REG_MIME_DELETE:
						status = request->FindString("type", &type);
						if (status == B_OK) {
							status = request->what == B_REG_MIME_INSTALL
								? database.Install(type)
								: database.Delete(type);
						}
						break;
					case B_REG_MIME_SET_PARAM:
						status = apply_set_param(database, *request);
						break;
					default:
						status = apply_delete_param(database, *request);
						break;
				}
			}
			request->SetBool("r5:applied", true);
			request->SetInt32("r5:result", status);
			request->RemoveName("r5:notice");
			notices.AddTo(*request);
			break;
		}

		case B_REG_MIME_SNIFF:
		{
			// Sniffing a file reads it: with the person's rights, here.
			entry_ref ref;
			if (request->FindRef("file ref", &ref) != B_OK)
				return false;
			Database database(default_database_location(), local_sniffer(),
				NULL);
			BString type;
			status = database.InitCheck();
			if (status == B_OK)
				status = database.GuessMimeType(&ref, &type);
			reply->what = B_REG_RESULT;
			if (status == B_OK)
				status = reply->AddString("mime type", type);
			reply->AddInt32("result", status);
			return true;
		}

		case B_REG_MIME_UPDATE_MIME_INFO:
		case B_REG_MIME_CREATE_APP_META_MIME:
		{
			entry_ref root;
			bool recursive = false;
			bool synchronous = false;
			int32 force = 0;
			status = request->FindRef("entry", &root);
			if (status == B_OK)
				status = request->FindBool("recursive", &recursive);
			if (status == B_OK)
				status = request->FindBool("synchronous", &synchronous);
			if (status == B_OK)
				status = request->FindInt32("force", &force);
			if (status == B_OK && !synchronous) {
				UpdateJob* job = new(std::nothrow) UpdateJob;
				if (job == NULL)
					status = B_NO_MEMORY;
				else {
					job->request = *request;
					job->registrar = registrar;
					thread_id thread = spawn_thread(update_thread,
						"update_mime_info (a)", B_LOW_PRIORITY, job);
					if (thread < 0) {
						delete job;
						status = thread;
					} else
						resume_thread(thread);
				}
				// The thread tells the registrar when it is done.
				reply->what = B_REG_RESULT;
				reply->AddInt32("result", status);
				return true;
			}
			NoticeCollector notices;
			if (status == B_OK) {
				status = run_update(request->what, root, recursive, force,
					registrar, notices);
			}
			request->SetBool("r5:applied", true);
			request->SetInt32("r5:result", status);
			request->RemoveName("r5:notice");
			notices.AddTo(*request);
			break;
		}

		default:
			return false;
	}

	reply->what = B_REG_RESULT;
	reply->AddInt32("result", status);
	return true;
}


}	// namespace Mime
}	// namespace Storage
}	// namespace BPrivate
