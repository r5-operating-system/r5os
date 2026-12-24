/*
 * Copyright 2013, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Ingo Weinhold <ingo_weinhold@gmx.de>
 */


#include <mime/DatabaseDirectory.h>

#include <fs_attr.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <Directory.h>
#include <dirent.h>
#include <new>
// SPDX-SnippetEnd
#include <Node.h>
#include <StringList.h>

#include <mime/database_support.h>
#include <mime/DatabaseLocation.h>


namespace BPrivate {
namespace Storage {
namespace Mime {


DatabaseDirectory::DatabaseDirectory()
	:
	BMergedDirectory(B_COMPARE)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	fLocation = NULL;
// SPDX-SnippetEnd
}


DatabaseDirectory::~DatabaseDirectory()
{
}


status_t
DatabaseDirectory::Init(DatabaseLocation* databaseLocation,
	const char* superType)
{
	status_t error = BMergedDirectory::Init();
	if (error != B_OK)
		return error;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	fLocation = databaseLocation;
	fSuperType = superType;
// SPDX-SnippetEnd

	const BStringList& directories = databaseLocation->Directories();
	int32 count = directories.CountStrings();
	for (int32 i = 0; i < count; i++) {
		BString directory = directories.StringAt(i);
		if (superType != NULL)
			directory << '/' << superType;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#if defined(__HAIKU__) && !defined(HAIKU_HOST_PLATFORM_HAIKU)
		// Root services audit R9: a person's directory is used only when
		// the opened directory is accepted (DatabaseLocation).
		BDirectory* opened = new(std::nothrow) BDirectory(directory);
		if (opened == NULL)
			return B_NO_MEMORY;
		if (opened->InitCheck() != B_OK
			|| !databaseLocation->IsAcceptedNode(i, *opened)
			|| AddDirectory(opened) != B_OK) {
			delete opened;
		}
#else
		AddDirectory(directory);
#endif
// SPDX-SnippetEnd
	}

	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
int32
DatabaseDirectory::GetNextDirents(struct dirent* direntBuffer,
	size_t bufferSize, int32 maxEntries)
{
	// The base class returns one entry at a time.
	int32 count;
	do {
		count = BMergedDirectory::GetNextDirents(direntBuffer, bufferSize,
			maxEntries);
	} while (count > 0 && !fSuperType.IsEmpty()
		&& fLocation->IsLeftover(BString(fSuperType) << '/'
			<< direntBuffer->d_name));
	return count;
}
// SPDX-SnippetEnd


bool
DatabaseDirectory::ShallPreferFirstEntry(const entry_ref& entry1, int32 index1,
	const entry_ref& entry2, int32 index2)
{
	return _IsValidMimeTypeEntry(entry1) || !_IsValidMimeTypeEntry(entry2);
}


bool
DatabaseDirectory::_IsValidMimeTypeEntry(const entry_ref& entry)
{
	// check whether the MIME:TYPE attribute exists
	BNode node;
	attr_info info;
	return node.SetTo(&entry) == B_OK
		&& node.GetAttrInfo(BPrivate::Storage::Mime::kTypeAttr, &info) == B_OK;
}


} // namespace Mime
} // namespace Storage
} // namespace BPrivate
