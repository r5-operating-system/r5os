/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "SaveToDocuments.h"

#include <errno.h>
#include <fcntl.h>
#include <pwd.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <Catalog.h>
#include <Entry.h>
#include <Mime.h>
#include <Notification.h>
#include <TypeConstants.h>
#include <fs_attr.h>

#include <pr_server.h>


// The account that sent the job, written by print_server
// (R5_PSRV_SPOOL_ATTR_OWNER in <R5PrintServer.h>).
#ifndef R5_PSRV_SPOOL_ATTR_OWNER
#	define R5_PSRV_SPOOL_ATTR_OWNER "r5:owner"
#endif


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "PDF Writer"


/*!	A file name from a document name: no '/', no leading '.', not too
	long, never empty.
*/
static BString
file_name_for(const BString& documentName)
{
	BString name(documentName);
	name.ReplaceAll('/', '-');
	name.Trim();
	while (name.ByteAt(0) == '.')
		name.Remove(0, 1);
	if (name.EndsWith(".pdf") || name.EndsWith(".PDF"))
		name.Truncate(name.Length() - 4);
	if (name.Length() > 200)
		name.Truncate(200);
	if (name.Length() == 0)
		name = B_TRANSLATE("Document");
	return name;
}


SaveToDocuments::SaveToDocuments()
	:
	fFile(-1)
{
}


SaveToDocuments::~SaveToDocuments()
{
	if (fFile >= 0)
		close(fFile);
}


status_t
SaveToDocuments::Open(BFile* jobFile)
{
	// Whose job: the uid print_server wrote, else the spool file's owner.
	int32 owner = -1;
	if (jobFile->ReadAttr(R5_PSRV_SPOOL_ATTR_OWNER, B_INT32_TYPE, 0, &owner,
			sizeof(owner)) != sizeof(owner)) {
		struct stat st;
		if (jobFile->GetStat(&st) != B_OK)
			return B_ERROR;
		owner = (int32)st.st_uid;
	}
	struct passwd* account = getpwuid((uid_t)owner);
	if (account == NULL || account->pw_dir == NULL)
		return B_NAME_NOT_FOUND;
	gid_t group = account->pw_gid;

	BString documentName;
	jobFile->ReadAttrString(PSRV_SPOOL_ATTR_DESCRIPTION, &documentName);
	BString base = file_name_for(documentName);

	// The home, then Documents in it, each opened without following a
	// link and checked to belong to the account.
	int home = open(account->pw_dir, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
	if (home < 0)
		return B_FROM_POSIX_ERROR(errno);
	struct stat st;
	if (fstat(home, &st) != 0 || st.st_uid != (uid_t)owner) {
		close(home);
		return B_PERMISSION_DENIED;
	}

	if (mkdirat(home, "Documents", 0755) == 0)
		fchownat(home, "Documents", (uid_t)owner, group, AT_SYMLINK_NOFOLLOW);
	int documents = openat(home, "Documents",
		O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
	close(home);
	if (documents < 0)
		return B_FROM_POSIX_ERROR(errno);
	if (fstat(documents, &st) != 0 || st.st_uid != (uid_t)owner) {
		close(documents);
		return B_PERMISSION_DENIED;
	}

	// "Name.pdf", else "Name 2.pdf", "Name 3.pdf"...
	for (int i = 1; i < 1000 && fFile < 0; i++) {
		BString name(base);
		if (i > 1)
			name << " " << i;
		name << ".pdf";
		int file = openat(documents, name.String(),
			O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0644);
		if (file < 0) {
			if (errno == EEXIST)
				continue;
			close(documents);
			return B_FROM_POSIX_ERROR(errno);
		}
		fchown(file, (uid_t)owner, group);
		const char* type = "application/pdf";
		fs_write_attr(file, "BEOS:TYPE", B_MIME_STRING_TYPE, 0, type,
			strlen(type) + 1);
		fFile = file;
		fName = name;
		fPath = account->pw_dir;
		fPath << "/Documents/" << name;
	}
	close(documents);
	return fFile >= 0 ? B_OK : B_FILE_EXISTS;
}


ssize_t
SaveToDocuments::Read(void*, size_t)
{
	return B_NOT_SUPPORTED;
}


ssize_t
SaveToDocuments::Write(const void* buffer, size_t size)
{
	if (fFile < 0)
		return B_NO_INIT;
	ssize_t written = write(fFile, buffer, size);
	return written < 0 ? B_FROM_POSIX_ERROR(errno) : written;
}


void
SaveToDocuments::Notify()
{
	if (fPath.Length() == 0)
		return;

	BNotification notification(B_INFORMATION_NOTIFICATION);
	notification.SetGroup(B_TRANSLATE("Printers"));
	notification.SetTitle(B_TRANSLATE("Saved as PDF"));
	BString text(B_TRANSLATE("%file% is in Documents."));
	text.ReplaceAll("%file%", fName);
	notification.SetContent(text);
	entry_ref ref;
	if (get_ref_for_path(fPath.String(), &ref) == B_OK)
		notification.SetOnClickFile(&ref);
	notification.Send(5000000);
}
