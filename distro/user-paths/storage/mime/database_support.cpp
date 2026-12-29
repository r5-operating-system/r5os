/*
 * Copyright 2002-2013, Haiku.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Tyler Dauwalder
 *		Ingo Weinhold <ingo_weinhold@gmx.de>
 */


#include <mime/database_support.h>

#if defined(__HAIKU__) && !defined(HAIKU_HOST_PLATFORM_HAIKU)
#	include <pthread.h>
#endif

#include <new>

#include <Bitmap.h>
#include <FindDirectory.h>
#include <Path.h>
#include <String.h>

#include <mime/DatabaseLocation.h>

#include <stdio.h>
#include <string.h>
#include <unistd.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <fcntl.h>
#include <limits.h>
#include <stdlib.h>
#include <sys/stat.h>
// SPDX-SnippetEnd


namespace BPrivate {
namespace Storage {
namespace Mime {


#define ATTR_PREFIX "META:"
#define MINI_ICON_ATTR_PREFIX ATTR_PREFIX "M:"
#define LARGE_ICON_ATTR_PREFIX ATTR_PREFIX "L:"

const char *kMiniIconAttrPrefix		= MINI_ICON_ATTR_PREFIX;
const char *kLargeIconAttrPrefix	= LARGE_ICON_ATTR_PREFIX;
const char *kIconAttrPrefix			= ATTR_PREFIX;

// attribute names
const char *kFileTypeAttr			= "BEOS:TYPE";
const char *kTypeAttr				= ATTR_PREFIX "TYPE";
const char *kAppHintAttr			= ATTR_PREFIX "PPATH";
const char *kAttrInfoAttr			= ATTR_PREFIX "ATTR_INFO";
const char *kShortDescriptionAttr	= ATTR_PREFIX "S:DESC";
const char *kLongDescriptionAttr	= ATTR_PREFIX "L:DESC";
const char *kFileExtensionsAttr		= ATTR_PREFIX "EXTENS";
const char *kMiniIconAttr			= MINI_ICON_ATTR_PREFIX "STD_ICON";
const char *kLargeIconAttr			= LARGE_ICON_ATTR_PREFIX "STD_ICON";
const char *kIconAttr				= ATTR_PREFIX "ICON";
const char *kPreferredAppAttr		= ATTR_PREFIX "PREF_APP";
const char *kSnifferRuleAttr		= ATTR_PREFIX "SNIFF_RULE";
const char *kSupportedTypesAttr		= ATTR_PREFIX "FILE_TYPES";

// attribute data types (as used in the R5 database)
const int32 kFileTypeType			= 'MIMS';	// B_MIME_STRING_TYPE
const int32 kTypeType				= B_STRING_TYPE;
const int32 kAppHintType			= 'MPTH';
const int32 kAttrInfoType			= B_MESSAGE_TYPE;
const int32 kShortDescriptionType	= 'MSDC';
const int32 kLongDescriptionType	= 'MLDC';
const int32 kFileExtensionsType		= B_MESSAGE_TYPE;
const int32 kMiniIconType			= B_MINI_ICON_TYPE;
const int32 kLargeIconType			= B_LARGE_ICON_TYPE;
const int32 kIconType				= B_VECTOR_ICON_TYPE;
const int32 kPreferredAppType		= 'MSIG';
const int32 kSnifferRuleType		= B_STRING_TYPE;
const int32 kSupportedTypesType		= B_MESSAGE_TYPE;

// Message fields
const char *kApplicationsField				= "applications";
const char *kExtensionsField				= "extensions";
const char *kSupertypesField				= "super_types";
const char *kSupportingAppsSubCountField	= "be:sub";
const char *kSupportingAppsSuperCountField	= "be:super";
const char *kTypesField						= "types";

// Mime types
const char *kGenericFileType	= "application/octet-stream";
const char *kDirectoryType		= "application/x-vnd.Be-directory";
const char *kSymlinkType		= "application/x-vnd.Be-symlink";
const char *kMetaMimeType		= "application/x-vnd.Be-meta-mime";

// Error codes
const status_t kMimeGuessFailureError	= B_ERRORS_END+1;


#if defined(__HAIKU__) && !defined(HAIKU_HOST_PLATFORM_HAIKU)


static const directory_which kBaseDirectoryConstants[] = {
	B_USER_SETTINGS_DIRECTORY,
	B_USER_NONPACKAGED_DATA_DIRECTORY,
	B_USER_DATA_DIRECTORY,
	B_SYSTEM_NONPACKAGED_DATA_DIRECTORY,
	B_SYSTEM_DATA_DIRECTORY
};

static pthread_once_t sDefaultDatabaseLocationInitOnce = PTHREAD_ONCE_INIT;
static pthread_mutex_t sDefaultDatabaseLocationLock = PTHREAD_MUTEX_INITIALIZER;
static DatabaseLocation* sDefaultDatabaseLocation = NULL;
static BString sDefaultDatabaseLocationKey;


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Root services audit R9 (9 Dec 2026): by uid, for the registrar's
// database of one account (fill_user_database_location()). uid 0 has its
// own settings folder in root's own home (Login moves root there).
static const char* kRootSettingsDirectory
	= "/boot/system/var/root/config/settings";

// In the settings folder of an account: the types with its own changes.
// distro/users/MimeDatabaseConversion.cpp has the same name.
static const char* kChangesDirectory = "mime_db_changes";
// SPDX-SnippetEnd


static bool
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
home_directory_for_uid(uid_t uid, BString& home)
// SPDX-SnippetEnd
{
	// Read the file directly. getpwnam() asks the registrar, and the
	// registrar calls this while it is still inside ReadyToRun().
	FILE* file = fopen("/etc/passwd", "r");
	if (file == NULL)
		return false;

	char line[512];
	bool found = false;
	while (fgets(line, sizeof(line), file) != NULL) {
		char* fields[7];
		char* cursor = line;
		int count = 0;
		while (count < 7) {
			fields[count++] = cursor;
			char* colon = strchr(cursor, ':');
			if (colon == NULL)
				break;
			*colon = '\0';
			cursor = colon + 1;
		}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		char* end = NULL;
		if (count < 6 || fields[2][0] == '\0'
			|| strtoul(fields[2], &end, 10) != (unsigned long)uid
			|| *end != '\0') {
			continue;
		}
// SPDX-SnippetEnd

		char* directory = fields[5];
		size_t length = strlen(directory);
		while (length > 0 && (directory[length - 1] == '\n'
			|| directory[length - 1] == '\r'
			|| directory[length - 1] == ' ')) {
			directory[--length] = '\0';
		}
		if (directory[0] == '\0')
			break;
		home = directory;
		found = true;
		break;
	}

	fclose(file);
	return found;
}


static BString
mime_user_settings_path()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Root services audit R9, owner's decision (9 Dec 2026): uid 0 uses
	// its own database, in root's own home, never the one of the person
	// whose desktop is shown, which that person can write (an app hint
	// there was then started as root). find_directory() still gives
	// /boot/home for uid 0. Every other account writes its own database
	// itself (<mime/MimeRequest.h>); the registrar reads it per account
	// (fill_user_database_location()).
	if (geteuid() == 0)
		return BString(kRootSettingsDirectory);
// SPDX-SnippetEnd

	BPath path;
	if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) == B_OK)
		return BString(path.Path());
	return BString("/boot/home/config/settings");
}


static void
fill_default_database_location(DatabaseLocation* location)
{
	BString userSettings = mime_user_settings_path();
	BString userMime;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Only what the account changed (docs/design/MIME-OWN-CHANGES.md). The
	// folder "mime_db" next to it had complete types; Login takes the changes
	// out of that once and leaves it as it is, for an older R5.
	userMime.SetToFormat("%s/%s", userSettings.String(), kChangesDirectory);
	location->AddDirectory(userMime);
	location->SetKeepsOnlyChanges(true);
// SPDX-SnippetEnd

	for (size_t i = 1;
		i < sizeof(kBaseDirectoryConstants)
			/ sizeof(kBaseDirectoryConstants[0]); i++) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		// For uid 0 these would be /boot/home: the administrator's.
		if (geteuid() == 0
			&& (kBaseDirectoryConstants[i] == B_USER_NONPACKAGED_DATA_DIRECTORY
				|| kBaseDirectoryConstants[i] == B_USER_DATA_DIRECTORY)) {
			continue;
		}
// SPDX-SnippetEnd
		BPath path;
		if (find_directory(kBaseDirectoryConstants[i], &path) != B_OK)
			continue;
		BString directoryPath(path.Path());
		directoryPath += "/mime_db";
		location->AddDirectory(directoryPath);
	}
}


static void
init_default_database_location()
{
	static DatabaseLocation databaseLocation;
	sDefaultDatabaseLocation = &databaseLocation;
}


DatabaseLocation*
default_database_location()
{
	pthread_once(&sDefaultDatabaseLocationInitOnce,
		&init_default_database_location);

	BString key = mime_user_settings_path();
	pthread_mutex_lock(&sDefaultDatabaseLocationLock);
	if (sDefaultDatabaseLocationKey != key
		|| sDefaultDatabaseLocation->Directories().IsEmpty()) {
		sDefaultDatabaseLocation->MakeEmpty();
		fill_default_database_location(sDefaultDatabaseLocation);
		sDefaultDatabaseLocationKey = key;
	}
	pthread_mutex_unlock(&sDefaultDatabaseLocationLock);
	return sDefaultDatabaseLocation;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//!	A directory inside \a home that is reached without a link anywhere
//!	on the way, and owned by \a owner unless \a owner is -1.
static bool
real_directory(const BString& home, const BString& path, uid_t owner)
{
	char resolved[PATH_MAX];
	struct stat st;
	if (realpath(path.String(), resolved) == NULL
		|| strcmp(resolved, path.String()) != 0
		|| strncmp(resolved, home.String(), home.Length()) != 0
		|| resolved[home.Length()] != '/') {
		return false;
	}
	return lstat(path.String(), &st) == 0 && S_ISDIR(st.st_mode)
		&& (owner == (uid_t)-1 || st.st_uid == owner);
}


status_t
fill_user_database_location(DatabaseLocation* location, uid_t uid)
{
	if (location == NULL)
		return B_BAD_VALUE;
	location->MakeEmpty();

	if (uid == 0) {
		BString rootMime(kRootSettingsDirectory);
		rootMime << "/" << kChangesDirectory;
		location->AddDirectory(rootMime);
		location->SetKeepsOnlyChanges(true);
	} else {
		// Only read: the registrar never writes here. A folder reached
		// through a link is left out, so a person cannot make uid 0 read
		// someone else's folder. Without the person's own database, the first directory
		// (the one Database makes when missing) is a system one.
		BString home;
		if (home_directory_for_uid(uid, home)) {
			const char* kHomeDirectories[] = {
				"/config/settings/mime_db_changes",
				"/config/non-packaged/data/mime_db",
				"/config/data/mime_db"
			};
			for (size_t i = 0; i < sizeof(kHomeDirectories)
					/ sizeof(kHomeDirectories[0]); i++) {
				BString path(home);
				path += kHomeDirectories[i];
				if (!real_directory(home, path, i == 0 ? uid : (uid_t)-1))
					continue;
				location->AddDirectory(path);
				// Without that first folder every type is complete.
				if (i == 0)
					location->SetKeepsOnlyChanges(true);
			}
		}
		// The check above is by path and can race with a link; every node
		// opened in these directories is checked again
		// (DatabaseLocation::IsAcceptedNode()).
		location->SetPersonDirectories(
			location->Directories().CountStrings(), uid);
	}

	const directory_which kSystemDirectories[] = {
		B_SYSTEM_NONPACKAGED_DATA_DIRECTORY,
		B_SYSTEM_DATA_DIRECTORY
	};
	for (size_t i = 0; i < sizeof(kSystemDirectories)
			/ sizeof(kSystemDirectories[0]); i++) {
		BPath path;
		if (find_directory(kSystemDirectories[i], &path) != B_OK)
			continue;
		BString directory(path.Path());
		directory += "/mime_db";
		location->AddDirectory(directory);
	}
	return location->Directories().IsEmpty() ? B_ENTRY_NOT_FOUND : B_OK;
}
// SPDX-SnippetEnd


#else	// building for the host platform


DatabaseLocation*
default_database_location()
{
	// Should never actually be used, but make it valid, anyway.
	static DatabaseLocation location;
	if (location.Directories().IsEmpty())
		location.AddDirectory("/tmp");
	return &location;
}


#endif


/*! \brief Returns properly formatted raw bitmap data, ready to be shipped off
	to the hacked up 4-parameter version of Database::SetIcon()

	BBitmap implemented.  This function takes the given bitmap, converts it to the
	B_CMAP8 color space if necessary and able, and returns said bitmap data in
	a newly allocated array pointed to by the pointer that's pointed to by
	\c data. The length of the array is stored in the integer pointed to by
	\c dataSize. The array is allocated with \c new[], and it's your
	responsibility to \c delete[] it when you're finished.
*/
status_t
get_icon_data(const BBitmap *icon, icon_size which, void **data,
	int32 *dataSize)
{
	if (icon == NULL || data == NULL || dataSize == 0
		|| icon->InitCheck() != B_OK)
		return B_BAD_VALUE;

	BRect bounds;
	BBitmap *icon8 = NULL;
	void *srcData = NULL;
	bool otherColorSpace = false;

	// Figure out what kind of data we *should* have
	switch (which) {
		case B_MINI_ICON:
			bounds.Set(0, 0, 15, 15);
			break;
		case B_LARGE_ICON:
			bounds.Set(0, 0, 31, 31);
			break;
		default:
			return B_BAD_VALUE;
	}

	// Check the icon
	status_t err = icon->Bounds() == bounds ? B_OK : B_BAD_VALUE;

	// Convert to B_CMAP8 if necessary
	if (!err) {
		otherColorSpace = (icon->ColorSpace() != B_CMAP8);
		if (otherColorSpace) {
			icon8 = new(std::nothrow) BBitmap(bounds, B_BITMAP_NO_SERVER_LINK,
				B_CMAP8);
			if (!icon8)
				err = B_NO_MEMORY;
			if (!err)
				err = icon8->ImportBits(icon);
			if (!err) {
				srcData = icon8->Bits();
				*dataSize = icon8->BitsLength();
			}
		} else {
			srcData = icon->Bits();
			*dataSize = icon->BitsLength();
		}
	}

	// Alloc a new data buffer
	if (!err) {
		*data = new(std::nothrow) char[*dataSize];
		if (!*data)
			err = B_NO_MEMORY;
	}

	// Copy the data into it.
	if (!err)
		memcpy(*data, srcData, *dataSize);
	if (otherColorSpace)
		delete icon8;
	return err;
}


} // namespace Mime
} // namespace Storage
} // namespace BPrivate
