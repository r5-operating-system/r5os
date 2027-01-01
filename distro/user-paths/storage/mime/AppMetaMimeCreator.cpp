/*
 * Copyright 2002-2013, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Tyler Dauwalder
 *		Axel Dörfler, axeld@pinc-software.de
 *		Ingo Weinhold, ingo_weinhold@gmx.de
 */


#include <mime/AppMetaMimeCreator.h>

#include <stdlib.h>

#include <AppFileInfo.h>
#include <Bitmap.h>
#include <File.h>
#include <fs_attr.h>
#include <Message.h>
#include <MimeType.h>
#include <String.h>

#include <AutoLocker.h>
#include <mime/Database.h>
#include <mime/database_support.h>
#include <mime/DatabaseLocation.h>


namespace BPrivate {
namespace Storage {
namespace Mime {


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//!	The files that Do() asks which values a type has.
struct TypeNodes {
	BNode	own;
	BNode	below;

	status_t GetAttrInfo(const char* attribute, attr_info*) const
	{
		return DatabaseLocation::HaveAttribute(own, below, attribute)
			? B_OK : B_ENTRY_NOT_FOUND;
	}
};
// SPDX-SnippetEnd


AppMetaMimeCreator::AppMetaMimeCreator(Database* database,
	DatabaseLocker* databaseLocker, int32 force)
	:
	MimeEntryProcessor(database, databaseLocker, force)
{
}


AppMetaMimeCreator::~AppMetaMimeCreator()
{
}


status_t
AppMetaMimeCreator::Do(const entry_ref& entry, bool* _entryIsDir)
{
	BFile file;
	status_t status = file.SetTo(&entry, B_READ_ONLY | O_NOTRAVERSE);
	if (status < B_OK)
		return status;

	bool isDir = file.IsDirectory();
	if (_entryIsDir != NULL)
		*_entryIsDir = isDir;

	if (isDir || !file.IsFile())
		return B_OK;

	BAppFileInfo appInfo(&file);
	status = appInfo.InitCheck();
	if (status < B_OK)
		return status;

	// Read the app sig (which consequently keeps us from updating
	// non-applications, since we get an error if the file has no
	// app sig)
	BString signature;
	status = file.ReadAttrString("BEOS:APP_SIG", &signature);
	if (status != B_OK)
		return B_BAD_TYPE;

	if (!BMimeType::IsValid(signature))
		return B_BAD_TYPE;

	InstallNotificationDeferrer _(fDatabase, signature.String());

	if (!fDatabase->Location()->IsInstalled(signature)) {
		AutoLocker<DatabaseLocker> databaseLocker(fDatabaseLocker);
		fDatabase->Install(signature);
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// An account's file has only what was changed there; what it lacks is in
	// the system's file.
	TypeNodes typeNode;
	status = fDatabase->Location()->OpenTypeNodes(signature, typeNode.own,
		typeNode.below);
	if (status != B_OK)
		return status;

	// The bitmaps are made from the vector icon, and GetIcon() does that too.
	// An account does not keep them: they would stay old when the program gets
	// a new icon.
	bool needsBitmaps = true;
	if (fDatabase->Location()->KeepsOnlyChanges()) {
		uint8* vectorIcon = NULL;
		size_t vectorIconSize = 0;
		if (appInfo.GetIcon(&vectorIcon, &vectorIconSize) == B_OK) {
			needsBitmaps = false;
			free(vectorIcon);
		}
	}
// SPDX-SnippetEnd

	// Preferred App
	attr_info info;
	if (status == B_OK
		&& (fForce || typeNode.GetAttrInfo(kPreferredAppAttr, &info) != B_OK)) {
		AutoLocker<DatabaseLocker> databaseLocker(fDatabaseLocker);
		status = fDatabase->SetPreferredApp(signature, signature);
	}

	// Short Description (name of the application)
	if (status == B_OK
		&& (fForce
			|| typeNode.GetAttrInfo(kShortDescriptionAttr, &info) != B_OK)) {
		AutoLocker<DatabaseLocker> databaseLocker(fDatabaseLocker);
		status = fDatabase->SetShortDescription(signature, entry.name);
	}

	// App Hint
	if (status == B_OK
		&& (fForce || typeNode.GetAttrInfo(kAppHintAttr, &info) != B_OK)) {
		AutoLocker<DatabaseLocker> databaseLocker(fDatabaseLocker);
		status = fDatabase->SetAppHint(signature, &entry);
	}

	// Vector Icon
	if (status == B_OK
		&& (fForce || typeNode.GetAttrInfo(kIconAttr, &info) != B_OK)) {
		uint8* data = NULL;
		size_t size = 0;
		if (appInfo.GetIcon(&data, &size) == B_OK) {
			AutoLocker<DatabaseLocker> databaseLocker(fDatabaseLocker);
			status = fDatabase->SetIcon(signature, data, size);
			free(data);
		}
	}
	// Mini Icon
	BBitmap miniIcon(BRect(0, 0, 15, 15), B_BITMAP_NO_SERVER_LINK, B_CMAP8);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (status == B_OK && needsBitmaps
		&& (fForce || typeNode.GetAttrInfo(kMiniIconAttr, &info) != B_OK)) {
		if (appInfo.GetIcon(&miniIcon, B_MINI_ICON) == B_OK) {
			AutoLocker<DatabaseLocker> databaseLocker(fDatabaseLocker);
			status = fDatabase->SetIcon(signature, &miniIcon, B_MINI_ICON);
		}
	}
// SPDX-SnippetEnd
	// Large Icon
	BBitmap largeIcon(BRect(0, 0, 31, 31), B_BITMAP_NO_SERVER_LINK, B_CMAP8);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (status == B_OK && needsBitmaps
		&& (fForce || typeNode.GetAttrInfo(kLargeIconAttr, &info) != B_OK)) {
		if (appInfo.GetIcon(&largeIcon, B_LARGE_ICON) == B_OK) {
			AutoLocker<DatabaseLocker> databaseLocker(fDatabaseLocker);
			status = fDatabase->SetIcon(signature, &largeIcon, B_LARGE_ICON);
		}
	}
// SPDX-SnippetEnd

	// Supported Types
	bool setSupportedTypes = false;
	BMessage supportedTypes;
	if (status == B_OK
		&& (fForce
			|| typeNode.GetAttrInfo(kSupportedTypesAttr, &info) != B_OK)) {
		if (appInfo.GetSupportedTypes(&supportedTypes) == B_OK)
			setSupportedTypes = true;
	}

	// defer notifications for supported types
	const char* type;
	for (int32 i = 0; supportedTypes.FindString("types", i, &type) == B_OK; i++)
		fDatabase->DeferInstallNotification(type);

	// set supported types
	if (setSupportedTypes) {
		AutoLocker<DatabaseLocker> databaseLocker(fDatabaseLocker);
		status = fDatabase->SetSupportedTypes(signature, &supportedTypes, true);
	}

	// Icons for supported types
	for (int32 i = 0; supportedTypes.FindString("types", i, &type) == B_OK;
		 i++) {
		// vector icon
		uint8* data = NULL;
		size_t size = 0;
		if (status == B_OK
			&& appInfo.GetIconForType(type, &data, &size) == B_OK) {
			AutoLocker<DatabaseLocker> databaseLocker(fDatabaseLocker);
			status = fDatabase->SetIconForType(signature, type, data, size);
			free(data);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			if (fDatabase->Location()->KeepsOnlyChanges())
				continue;
// SPDX-SnippetEnd
		}
		// mini icon
		if (status == B_OK
			&& appInfo.GetIconForType(type, &miniIcon, B_MINI_ICON) == B_OK) {
			AutoLocker<DatabaseLocker> databaseLocker(fDatabaseLocker);
			status = fDatabase->SetIconForType(signature, type, &miniIcon,
				B_MINI_ICON);
		}
		// large icon
		if (status == B_OK
			&& appInfo.GetIconForType(type, &largeIcon, B_LARGE_ICON) == B_OK) {
			AutoLocker<DatabaseLocker> databaseLocker(fDatabaseLocker);
			status = fDatabase->SetIconForType(signature, type, &largeIcon,
				B_LARGE_ICON);
		}
	}

	// undefer notifications for supported types
	for (int32 i = 0; supportedTypes.FindString("types", i, &type) == B_OK; i++)
		fDatabase->UndeferInstallNotification(type);

	return status;
}


} // namespace Mime
} // namespace Storage
} // namespace BPrivate
