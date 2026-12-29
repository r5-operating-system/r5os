/*
 * Copyright 2004-2020, Axel Dörfler, axeld@pinc-software.de.
 * This file may be used under the terms of the MIT License.
 */


//!	Connection between pure inode and kernel_interface attributes.


#include "Attribute.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "Index.h"
// SPDX-SnippetEnd


// TODO: clean this up, find a better separation between Inode and this class
// TODO: even after Create(), the attribute cannot be stat() for until the
// first write


extern void fill_stat_buffer(Inode* inode, struct stat& stat);


Attribute::Attribute(Inode* inode)
	:
	fNodeGetter(inode->GetVolume()),
	fInode(inode),
	fSmall(NULL),
	fAttribute(NULL),
	fName(NULL)
{
}


Attribute::Attribute(Inode* inode, attr_cookie* cookie)
	:
	fNodeGetter(inode->GetVolume()),
	fInode(inode),
	fSmall(NULL),
	fAttribute(NULL),
	fName(NULL)
{
	Get(cookie->name);
}


Attribute::~Attribute()
{
	Put();
}


status_t
Attribute::InitCheck()
{
	return (fSmall != NULL || fAttribute != NULL) ? B_OK : B_NO_INIT;
}


status_t
Attribute::CheckAccess(const char* name, int openMode)
{
	// Opening the name attribute using this function is not allowed,
	// also using the reserved indices name, last_modified, and size
	// shouldn't be allowed.
	// TODO: we might think about allowing to update those values, but
	//	really change their corresponding values in the bfs_inode structure
	if (name[0] == FILE_NAME_NAME && name[1] == '\0'
// TODO: reenable this check -- some WonderBrush locale files used them
/*		|| !strcmp(name, "name")
		|| !strcmp(name, "last_modified")
		|| !strcmp(name, "size")*/)
		RETURN_ERROR(B_NOT_ALLOWED);

	return fInode->CheckPermissions(open_mode_to_access(openMode));
}


status_t
Attribute::Get(const char* name)
{
	Put();

	fName = name;

	// try to find it in the small data region
	if (recursive_lock_lock(&fInode->SmallDataLock()) == B_OK) {
		status_t status = fNodeGetter.SetTo(fInode);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (status != B_OK) {
			recursive_lock_unlock(&fInode->SmallDataLock());
			return status;
		}
		// SPDX-SnippetEnd

		fSmall = fInode->FindSmallData(fNodeGetter.Node(), (const char*)name);
		if (fSmall != NULL)
			return B_OK;

		recursive_lock_unlock(&fInode->SmallDataLock());
		fNodeGetter.Unset();
	}

	// then, search in the attribute directory
	return fInode->GetAttribute(name, &fAttribute);
}


void
Attribute::Put()
{
	if (fSmall != NULL) {
		recursive_lock_unlock(&fInode->SmallDataLock());
		fNodeGetter.Unset();
		fSmall = NULL;
	}

	if (fAttribute != NULL) {
		fInode->ReleaseAttribute(fAttribute);
		fAttribute = NULL;
	}
}


status_t
Attribute::Create(const char* name, type_code type, int openMode,
	attr_cookie** _cookie)
{
	status_t status = CheckAccess(name, openMode);
	if (status != B_OK)
		return status;

	bool exists = Get(name) == B_OK;
	if (exists && (openMode & O_EXCL) != 0)
		return B_FILE_EXISTS;

	attr_cookie* cookie = new(std::nothrow) attr_cookie;
	if (cookie == NULL)
		RETURN_ERROR(B_NO_MEMORY);

	fName = name;

	// initialize the cookie
	strlcpy(cookie->name, fName, B_ATTR_NAME_LENGTH);
	cookie->type = type;
	cookie->open_mode = openMode;
	cookie->create = true;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (exists && (openMode & O_TRUNC) != 0) {
		// The old value is still there: a shorter one would end with it.
		status = _Truncate();
		if (status != B_OK) {
			delete cookie;
			return status;
		}
	}
	// SPDX-SnippetEnd

	*_cookie = cookie;
	return B_OK;
}


status_t
Attribute::Open(const char* name, int openMode, attr_cookie** _cookie)
{
	status_t status = CheckAccess(name, openMode);
	if (status < B_OK)
		return status;

	status = Get(name);
	if (status < B_OK)
		return status;

	attr_cookie* cookie = new(std::nothrow) attr_cookie;
	if (cookie == NULL)
		RETURN_ERROR(B_NO_MEMORY);

	// initialize the cookie
	strlcpy(cookie->name, fName, B_ATTR_NAME_LENGTH);
	cookie->open_mode = openMode;
	cookie->create = false;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A write gives the attribute the type of the cookie: it keeps its own.
	cookie->type = fSmall != NULL ? fSmall->Type() : fAttribute->Type();
	// SPDX-SnippetEnd

	// Should we truncate the attribute?
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if ((openMode & O_TRUNC) != 0) {
		// The old value is still there: a shorter one would end with it.
		status = _Truncate();
		if (status != B_OK) {
			delete cookie;
			return status;
		}
	}
	// SPDX-SnippetEnd

	*_cookie = cookie;
	return B_OK;
}


status_t
Attribute::Stat(struct stat& stat)
{
	if (fSmall == NULL && fAttribute == NULL)
		return B_NO_INIT;

	if (fSmall != NULL) {
		fill_stat_buffer(fInode, stat);

		// overwrite some data to suit our needs
		stat.st_type = fSmall->Type();
		stat.st_size = fSmall->DataSize();
		stat.st_mtim = stat.st_ctim;
			// attribute changes cause status_change updates
	}

	if (fAttribute != NULL)
		fill_stat_buffer(fAttribute, stat);

	return B_OK;
}


status_t
Attribute::Read(attr_cookie* cookie, off_t pos, uint8* buffer, size_t* _length)
{
	if (fSmall == NULL && fAttribute == NULL)
		return B_NO_INIT;

	// TODO: move small_data logic from Inode::ReadAttribute() over to here!
	return fInode->ReadAttribute(cookie->name, 0, pos, buffer, _length);
}


status_t
Attribute::Write(Transaction& transaction, attr_cookie* cookie, off_t pos,
	const uint8* buffer, size_t* _length, bool* _created)
{
	if (!cookie->create && fSmall == NULL && fAttribute == NULL)
		return B_NO_INIT;

	return fInode->WriteAttribute(transaction, cookie->name, cookie->type,
		pos, buffer, _length, _created);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	The next write only finds an empty value: the old one has to leave the index
	here.
*/
static status_t
truncate_file(Transaction& transaction, Inode* inode, Inode* attribute,
	const char* name)
{
	Volume* volume = attribute->GetVolume();
	Index index(volume);
	status_t status = index.SetTo(name);
	if (status != B_OK && status != B_ENTRY_NOT_FOUND && status != B_BAD_INDEX)
		return status;

	// (nobody else writes it without a transaction)
	uint8 key[MAX_INDEX_KEY_LENGTH];
	size_t length = 0;
	if (attribute->Size() > 0
		&& (status == B_OK || volume->CheckForLiveQuery(name)))
		length = sizeof(key);
	if (length > 0) {
		status = attribute->ReadAt(0, key, &length);
		if (status != B_OK)
			return status;
	}

	attribute->WriteLockInTransaction(transaction);
	// The next write waits for the pages that this removes
	// (Inode::StartAttributeWrite()).
	status = attribute->SetFileSize(transaction, 0);
	if (status == B_OK)
		status = attribute->WriteBack(transaction);
	// (when it was removed meanwhile, what is in the index is of another one)
	if (status != B_OK || length == 0 || attribute->IsDeleted())
		return status;

	// (also without an index: a live query can ask for it)
	status = index.Update(transaction, name, attribute->Type(), key, length, NULL,
		0, inode);
	// B_BAD_VALUE: a value of this length was never in it
	return status == B_ENTRY_NOT_FOUND || status == B_BAD_INDEX
		|| status == B_BAD_VALUE ? B_OK : status;
}
// SPDX-SnippetEnd


status_t
Attribute::_Truncate()
{
	if (fSmall != NULL) {
		// TODO: as long as Inode::_AddSmallData() works like it does,
		// we've got nothing to do here
		return B_OK;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A damaged index is left alone from the second try on.
	while (fAttribute != NULL) {
		Volume* volume = fAttribute->GetVolume();
		const int32 foundBefore = volume->DamagedIndicesFound();
		Transaction transaction(volume, fAttribute->BlockNumber());
		if (!transaction.IsStarted())
			return B_NO_MEMORY;

		status_t status = truncate_file(transaction, fInode, fAttribute, fName);
		if (status == B_OK)
			status = transaction.Done();
		if (status == B_OK || foundBefore == volume->DamagedIndicesFound())
			return status;
	}
	// SPDX-SnippetEnd

	return B_OK;
}

