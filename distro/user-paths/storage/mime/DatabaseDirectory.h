/*
 * Copyright 2013, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Ingo Weinhold <ingo_weinhold@gmx.de>
 */
#ifndef DATABASE_DIRECTORY_H
#define DATABASE_DIRECTORY_H


#include <MergedDirectory.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <String.h>
// SPDX-SnippetEnd


namespace BPrivate {
namespace Storage {
namespace Mime {


class DatabaseLocation;


class DatabaseDirectory : public BMergedDirectory {
public:
								DatabaseDirectory();
	virtual						~DatabaseDirectory();

			status_t			Init(DatabaseLocation* databaseLocation,
									const char* superType = NULL);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// Leaves out what a removed package left of a type in the
			// account's folder (DatabaseLocation::IsLeftover()).
	virtual int32				GetNextDirents(struct dirent* direntBuffer,
									size_t bufferSize,
									int32 maxEntries = INT_MAX);
// SPDX-SnippetEnd

protected:
	virtual	bool				ShallPreferFirstEntry(const entry_ref& entry1,
									int32 index1, const entry_ref& entry2,
									int32 index2);

private:
			bool				_IsValidMimeTypeEntry(const entry_ref& entry);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
private:
			DatabaseLocation*	fLocation;
			BString				fSuperType;
// SPDX-SnippetEnd
};


} // namespace Mime
} // namespace Storage
} // namespace BPrivate


#endif	// DATABASE_DIRECTORY_H
