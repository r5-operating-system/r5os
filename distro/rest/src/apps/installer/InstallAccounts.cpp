/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#include "InstallAccounts.h"

#include <errno.h>
#include <string.h>
#include <sys/stat.h>

#include <Directory.h>
#include <File.h>
#include <Message.h>
#include <Messenger.h>
#include <Path.h>
#include <R5Admin.h>
#include <R5Security.h>
#include <String.h>
#include <StringList.h>
#include <SudoProtocol.h>

// Haiku's private BCopyEngine (headers/private/storage), not the
// installer's own "CopyEngine.h".
#include <CopyEngine.h>

#include "InstallLog.h"


const char* const kR5ShadowPath = "system/settings/etc/shadow";
// The home of the image's account and of the people made on the medium, as
// sudo_server's kMsgSudoInstallAccount tells them apart (home layout,
// 9 Dec 2026: every person under /boot/home/users).
static const char* kR5AdminHome = "/boot/home/users/user";
static const char* kR5PeopleHomes = "/boot/home/users";


/*!	A small file at \a path under \a root, with \a mode; the folder on the
	way is made. A file that is there is replaced in one step with
	r5_admin_replace_file() (libr5admin): a new file made with \a mode
	from the start, never through a link, synced, then renamed over the old
	one. So shadow is never readable by others for a moment, and a cut-off
	write leaves the old file (installer and recovery audit A13).
*/
status_t
r5_write_text_file(const BPath& root, const char* path, const char* text,
	mode_t mode)
{
	BPath file(root.Path(), path);
	status_t status = file.InitCheck();
	if (status != B_OK)
		return status;
	BPath parent;
	if (file.GetParent(&parent) == B_OK)
		create_directory(parent.Path(), 0755);
	return r5_admin_replace_file(file.Path(), text, strlen(text), mode);
}


/*!	The lines of a small text file at \a path under \a root, without the
	empty one after the last new line. ENOENT when there is no file.
*/
static status_t
r5_read_lines(const BPath& root, const char* path, BStringList& lines)
{
	lines.MakeEmpty();
	BPath file(root.Path(), path);
	BFile source(file.Path(), B_READ_ONLY);
	status_t status = source.InitCheck();
	if (status != B_OK)
		return status;
	off_t size = 0;
	status = source.GetSize(&size);
	if (status != B_OK)
		return status;
	if (size > 1024 * 1024)
		return B_BAD_DATA;
	BString text;
	char* buffer = text.LockBuffer(size + 1);
	if (buffer == NULL)
		return B_NO_MEMORY;
	ssize_t bytesRead = source.ReadAt(0, buffer, size);
	text.UnlockBuffer(bytesRead > 0 ? bytesRead : 0);
	if (bytesRead < 0)
		return (status_t)bytesRead;
	if (!text.Split("\n", false, lines))
		return B_NO_MEMORY;
	while (lines.CountStrings() > 0
		&& lines.StringAt(lines.CountStrings() - 1).IsEmpty()) {
		lines.Remove(lines.CountStrings() - 1);
	}
	return B_OK;
}


/*!	Every line of \a shadow with an empty password gets "!", a locked
	password that nothing matches. True when a line changed.
*/
static bool
r5_lock_empty_lines(BStringList& shadow)
{
	bool changed = false;
	for (int32 i = 0; i < shadow.CountStrings(); i++) {
		BStringList fields;
		shadow.StringAt(i).Split(":", false, fields);
		if (fields.CountStrings() < 2 || !fields.StringAt(1).IsEmpty())
			continue;
		fields.Replace(1, "!");
		shadow.Replace(i, fields.Join(":"));
		changed = true;
	}
	return changed;
}


/*!	Every account in the shadow file under \a root with an empty password
	gets "!", a locked password that nothing matches. For a disk whose
	account step failed (installer security audit L6). B_OK when there is
	no shadow file.
*/
status_t
r5_lock_empty_passwords(const BPath& root)
{
	BStringList shadow;
	status_t status = r5_read_lines(root, kR5ShadowPath, shadow);
	if (status == ENOENT)
		return B_OK;
	if (status != B_OK)
		return status;
	if (!r5_lock_empty_lines(shadow))
		return B_OK;
	BString text = shadow.Join("\n");
	text << '\n';
	return r5_write_text_file(root, kR5ShadowPath, text.String(), 0600);
}


/*!	The shadow file of \a source, written under \a target with every
	account without a password locked, before the copy of an install
	(installer security audit L6). B_OK when the source has none, and when
	the target already has one: EntryFilter keeps an existing account file
	(issue #68); an install formats the partition first, so it has none.
*/
status_t
r5_write_locked_shadow(const BPath& source, const BPath& target)
{
	BPath existing(target.Path(), kR5ShadowPath);
	struct stat st;
	if (existing.InitCheck() == B_OK && lstat(existing.Path(), &st) == 0)
		return B_OK;
	BStringList shadow;
	status_t status = r5_read_lines(source, kR5ShadowPath, shadow);
	if (status == ENOENT)
		return B_OK;
	if (status != B_OK)
		return status;
	r5_lock_empty_lines(shadow);

	// The folders on the way are made as the copy would make them, with
	// the source's attributes, owner and mode (BCopyEngine without
	// COPY_RECURSIVELY copies the folder, not what is in it); the copy
	// keeps a folder that is there. Like the installer's own copy engine,
	// an attribute that cannot be copied does not stop the install; it is
	// logged.
	class AttributeErrorsLogged : public BPrivate::BCopyEngine::BController {
	public:
		virtual bool AttributeFinished(const char* path,
			const char* attribute, uint32 attributeType, status_t error)
		{
			if (error != B_OK) {
				install_log("Copy: attribute \"%s\" of %s: %s", attribute,
					path, strerror(error));
			}
			return true;
		}
	};
	AttributeErrorsLogged controller;
	BPrivate::BCopyEngine folderEngine(0);
	folderEngine.SetController(&controller);
	static const char* const kFolders[] = {
		"system", "system/settings", "system/settings/etc"
	};
	for (size_t i = 0; i < sizeof(kFolders) / sizeof(kFolders[0]); i++) {
		BPath sourceFolder(source.Path(), kFolders[i]);
		BPath targetFolder(target.Path(), kFolders[i]);
		if ((status = sourceFolder.InitCheck()) != B_OK
			|| (status = targetFolder.InitCheck()) != B_OK) {
			return status;
		}
		if (lstat(targetFolder.Path(), &st) == 0)
			continue;
		status = folderEngine.CopyEntry(sourceFolder.Path(),
			targetFolder.Path());
		if (status != B_OK)
			return status;
	}
	BString text = shadow.Join("\n");
	text << '\n';
	return r5_write_text_file(target, kR5ShadowPath, text.String(), 0600);
}


/*!	The accounts on the recovery partition as the image ships them: the
	people made while R5 ran from the medium (a home in /boot/home/users,
	the guest included) are left out of passwd, group and shadow, as
	sudo_server leaves them out of a new disk (installer audit H2), and
	the image's account (/boot/home/users/user) has no password again, as in the
	image (distro/image/r5_late_image), which an installed R5 asks for at
	the first sign-in. So a Try R5 session never reaches recovery, and
	Erase starts R5 as on the first day.
*/
status_t
r5_reset_recovery_accounts(const BPath& root)
{
	static const char* kPasswd = "system/settings/etc/passwd";
	static const char* kGroup = "system/settings/etc/group";
	static const char* kShadow = "system/settings/etc/shadow";
	BString peoplePrefix(kR5PeopleHomes);
	peoplePrefix << '/';

	BStringList passwd;
	status_t status = r5_read_lines(root, kPasswd, passwd);
	if (status != B_OK)
		return status == ENOENT ? B_OK : status;
	BStringList dropped;
	BString admin;
	for (int32 i = 0; i < passwd.CountStrings(); i++) {
		BStringList fields;
		passwd.StringAt(i).Split(":", false, fields);
		if (fields.CountStrings() < 7)
			continue;
		const BString& home = fields.StringAt(5);
		if (home == kR5AdminHome && admin.IsEmpty())
			admin = fields.StringAt(0);
		else if (home == kR5PeopleHomes || home.StartsWith(peoplePrefix)) {
			dropped.Add(fields.StringAt(0));
			passwd.Remove(i--);
		}
	}
	BString text = passwd.Join("\n");
	text << '\n';
	status = r5_write_text_file(root, kPasswd, text.String(), 0644);
	if (status != B_OK)
		return status;

	BStringList group;
	status = r5_read_lines(root, kGroup, group);
	if (status == B_OK) {
		for (int32 i = 0; i < group.CountStrings(); i++) {
			BStringList fields;
			group.StringAt(i).Split(":", false, fields);
			if (fields.CountStrings() < 4)
				continue;
			BStringList members;
			fields.StringAt(3).Split(",", true, members);
			for (int32 j = 0; j < dropped.CountStrings(); j++)
				members.Remove(dropped.StringAt(j));
			fields.Replace(3, members.Join(","));
			group.Replace(i, fields.Join(":"));
		}
		text = group.Join("\n");
		text << '\n';
		status = r5_write_text_file(root, kGroup, text.String(), 0644);
	} else if (status == ENOENT)
		status = B_OK;
	if (status != B_OK)
		return status;

	BStringList shadow;
	status = r5_read_lines(root, kShadow, shadow);
	if (status == ENOENT)
		return B_OK;
	if (status != B_OK)
		return status;
	for (int32 i = 0; i < shadow.CountStrings(); i++) {
		BStringList fields;
		shadow.StringAt(i).Split(":", false, fields);
		if (fields.CountStrings() < 2)
			continue;
		if (dropped.HasString(fields.StringAt(0))) {
			shadow.Remove(i--);
			continue;
		}
		if (!admin.IsEmpty() && fields.StringAt(0) == admin) {
			fields.Replace(1, "");
			shadow.Replace(i, fields.Join(":"));
		}
	}
	text = shadow.Join("\n");
	text << '\n';
	return r5_write_text_file(root, kShadow, text.String(), 0600);
}


/*!	The administrator on the new disk (docs/design/INSTALLER.md, answers
	7, 11, 12): sudo_server writes passwd, group and shadow on the target.
	The password goes only into the message, never into a log.
*/
status_t
r5_create_account(const BPath& targetDirectory,
	const BMessage& choices)
{
	BMessage request(kMsgSudoInstallAccount);
	request.AddString("target", targetDirectory.Path());
	request.AddString("login", choices.GetString("login", ""));
	request.AddString("name", choices.GetString("name", ""));
	request.AddString("password", choices.GetString("password", ""));
	BMessage reply;
	status_t status = r5_admin_send(BMessenger(kSudoServerSignature),
		&request, &reply, 120 * 1000000LL);
	BSecurityKit::BSecureBuffer::WipeMessageField(request, "password");
	if (status == B_OK)
		status = reply.GetInt32("status", B_ERROR);
	install_log("Account \"%s\": %s", choices.GetString("login", ""),
		strerror(status));
	if (status != B_OK && reply.HasString("error"))
		install_log("Account: %s", reply.GetString("error", ""));
	return status;
}
