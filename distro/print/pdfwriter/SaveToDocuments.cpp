/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "SaveToDocuments.h"

#include <pwd.h>

#include <Catalog.h>
#include <Directory.h>
#include <Entry.h>
#include <NodeInfo.h>
#include <Notification.h>
#include <Path.h>
#include <R5Storage.h>
#include <TypeConstants.h>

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
{
}


SaveToDocuments::~SaveToDocuments()
{
}


/*!	A folder that is opened and belongs to the account: never one that
	belongs to someone else, wherever a link pointed.
*/
static bool
owned_by(const BDirectory& folder, uid_t owner)
{
	uid_t folderOwner;
	return folder.InitCheck() == B_OK && folder.GetOwner(&folderOwner) == B_OK
		&& folderOwner == owner;
}


status_t
SaveToDocuments::Open(BFile* jobFile)
{
	// Whose job: the uid print_server wrote, else the spool file's owner.
	int32 owner = -1;
	if (jobFile->ReadAttr(R5_PSRV_SPOOL_ATTR_OWNER, B_INT32_TYPE, 0, &owner,
			sizeof(owner)) != sizeof(owner)) {
		uid_t fileOwner;
		if (jobFile->GetOwner(&fileOwner) != B_OK)
			return B_ERROR;
		owner = (int32)fileOwner;
	}
	// Never -1: to libr5storage that means print_server's own home.
	if (owner < 0)
		return B_NAME_NOT_FOUND;
	struct passwd* account = getpwuid((uid_t)owner);
	if (account == NULL)
		return B_NAME_NOT_FOUND;
	gid_t group = account->pw_gid;

	BString documentName;
	jobFile->ReadAttrString(PSRV_SPOOL_ATTR_DESCRIPTION, &documentName);
	BString base = file_name_for(documentName);

	// Documents in the account's home, made when it is missing
	// (libr5storage checks that the home and the folder belong to the
	// account). Checked again here once it is open, because the files are
	// made in this open folder.
	BPath documentsPath;
	status_t status = r5_find_documents_directory(&documentsPath, true,
		(uid_t)owner);
	if (status != B_OK)
		return status;
	BDirectory documents(documentsPath.Path());
	if (!owned_by(documents, (uid_t)owner))
		return B_PERMISSION_DENIED;

	// "Name.pdf", else "Name 2.pdf", "Name 3.pdf"... A new file each time
	// (never one that was there, so not a link either).
	for (int i = 1; i < 1000; i++) {
		BString name(base);
		if (i > 1)
			name << " " << i;
		name << ".pdf";
		status = documents.CreateFile(name.String(), &fFile, true);
		if (status == B_FILE_EXISTS)
			continue;
		if (status != B_OK)
			return status;
		fFile.SetOwner((uid_t)owner);
		fFile.SetGroup(group);
		fFile.SetPermissions(S_IRUSR | S_IWUSR | S_IRGRP | S_IROTH);
		BNodeInfo(&fFile).SetType("application/pdf");
		fName = name;
		BPath path(&documents, name.String());
		fPath = path.Path();
		return B_OK;
	}
	return B_FILE_EXISTS;
}


ssize_t
SaveToDocuments::Read(void*, size_t)
{
	return B_NOT_SUPPORTED;
}


ssize_t
SaveToDocuments::Write(const void* buffer, size_t size)
{
	if (fFile.InitCheck() != B_OK)
		return B_NO_INIT;
	return fFile.Write(buffer, size);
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
