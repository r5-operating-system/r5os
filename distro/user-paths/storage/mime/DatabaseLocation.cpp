/*
 * Copyright 2002-2014 Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Tyler Dauwalder
 *		Rene Gollent, rene@gollent.com
 *		Ingo Weinhold, ingo_weinhold@gmx.de
 */


#include <mime/DatabaseLocation.h>

#include <stdlib.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
// SPDX-SnippetEnd
#include <syslog.h>

#include <new>

#include <Bitmap.h>
#include <DataIO.h>
#include <Directory.h>
#include <File.h>
#include <fs_attr.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#if defined(__HAIKU__) && !defined(HAIKU_HOST_PLATFORM_HAIKU)
#include <fs_info.h>
#endif
// SPDX-SnippetEnd
#include <IconUtils.h>
#include <Message.h>
#include <Node.h>

#include <AutoDeleter.h>
#include <mime/database_support.h>


namespace BPrivate {
namespace Storage {
namespace Mime {


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static const char* const kAttributePrefix = "META:";
static const char* const kRemovedPrefix = "GONE:";

// On an account's file that has changes to a type of another directory.
// distro/users/MimeDatabaseConversion.cpp has the same name.
static const char* const kChangesAttribute = "R5:changes";

// With the name of a value: Login wrote it and does not know yet that it is on
// the disk. After a power cut it is written again, so the mark goes when a
// program changes the value. MimeDatabaseConversion.cpp has the same name.
static const char* const kUnsavedPrefix = "R5:new:";

// A program writes a value in two steps: the attribute is empty first. And it
// can take its own value away between a look and the reading. Then a reader
// looks again.
static const int32 kMaxLooks = 3;
static const useconds_t kLookPause = 1000;


//!	The attribute that says the account removed \a attribute.
static BString
removed_marker(const char* attribute)
{
	// As long as the name it stands for, so it always fits.
	size_t length = strlen(kAttributePrefix);
	if (strncmp(attribute, kAttributePrefix, length) == 0)
		attribute += length;
	return BString(kRemovedPrefix) << attribute;
}


/*!	An empty attribute is one that is being written, or what a full disk or a
	power cut left: no value.
*/
static bool
has_value(const BNode& node, const char* attribute)
{
	attr_info info;
	return node.GetAttrInfo(attribute, &info) == B_OK && info.size > 0;
}


static bool
has_marker(const BNode& node, const char* attribute)
{
	attr_info info;
	return node.GetAttrInfo(removed_marker(attribute), &info) == B_OK;
}


static status_t
remove_attribute(BNode& node, const char* attribute)
{
	status_t status = node.RemoveAttr(attribute);
	return status == B_ENTRY_NOT_FOUND ? (status_t)B_OK : status;
}


static void
remove_unsaved_mark(BNode& node, const char* attribute)
{
	size_t length = strlen(kAttributePrefix);
	if (strncmp(attribute, kAttributePrefix, length) == 0)
		attribute += length;
	// Nearly always there is none.
	node.RemoveAttr(BString(kUnsavedPrefix) << attribute);
}


/*!	Whether \a node has this value. Two messages are compared by their
	fields: "what", their order and the "type" that GetFileExtensions() and
	the like add do not count.
*/
static bool
has_same_value(BNode& node, const char* attribute, const void* data,
	size_t length, type_code datatype)
{
	attr_info info;
	if (node.GetAttrInfo(attribute, &info) != B_OK || info.type != datatype
		|| (datatype != B_MESSAGE_TYPE && info.size != (off_t)length)) {
		return false;
	}
	if (info.size == 0)
		return length == 0;

	void* buffer = malloc(info.size);
	if (buffer == NULL)
		return false;
	MemoryDeleter bufferDeleter(buffer);
	if (node.ReadAttr(attribute, datatype, 0, buffer, info.size) != info.size)
		return false;
	if (info.size == (off_t)length && memcmp(buffer, data, length) == 0)
		return true;
	if (datatype != B_MESSAGE_TYPE)
		return false;

	BMessage stored;
	BMessage wanted;
	if (stored.Unflatten((const char*)buffer, info.size) != B_OK
		|| wanted.Unflatten((const char*)data, length) != B_OK) {
		return false;
	}
	stored.RemoveName("type");
	wanted.RemoveName("type");
	return stored.HasSameData(wanted);
}


/*!	Takes away what IsLeftover() is about: the mark of a file with changes,
	the app hint, and the marks of removed values.
*/
static status_t
remove_leftovers(BNode& node)
{
	BStringList names;
	char name[B_ATTR_NAME_LENGTH];
	node.RewindAttrs();
	while (node.GetNextAttrName(name) == B_OK) {
		if (strcmp(name, kChangesAttribute) == 0
			|| strcmp(name, kAppHintAttr) == 0
			|| strncmp(name, kRemovedPrefix, strlen(kRemovedPrefix)) == 0) {
			if (!names.Add(name))
				return B_NO_MEMORY;
		}
	}
	for (int32 i = 0; i < names.CountStrings(); i++) {
		status_t status = remove_attribute(node, names.StringAt(i));
		if (status != B_OK)
			return status;
	}
	return B_OK;
}
// SPDX-SnippetEnd


DatabaseLocation::DatabaseLocation()
	:
	fDirectories()
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#if defined(__HAIKU__) && !defined(HAIKU_HOST_PLATFORM_HAIKU)
	,
	fPersonCount(0),
	fPersonOwner(0)
#endif
	, fKeepsOnlyChanges(false)
// SPDX-SnippetEnd
{
}


DatabaseLocation::~DatabaseLocation()
{
}


bool
DatabaseLocation::AddDirectory(const BString& directory)
{
	return !directory.IsEmpty() && fDirectories.Add(directory);
}


BString
DatabaseLocation::WritablePathForType(const char* type) const
{
	BString normalizedType = _NormalizeType(type);
	if (normalizedType.IsEmpty())
		return BString();
	return _TypeToFilename(&normalizedType, 0);
}


/*!	Opens a BNode on the given type, failing if the type has no
	corresponding file in the database.

	\param type The MIME type to open.
	\param _node Node opened on the given MIME type.
*/
status_t
DatabaseLocation::OpenType(const char* type, BNode& _node) const
{
	if (type == NULL)
		return B_BAD_VALUE;

	int32 index;
	return _OpenType(type, _node, index);
}


/*!	Opens a BNode on the given type, creating a node of the
	appropriate flavor if requested (and necessary).

	All MIME types are converted to lowercase for use in the filesystem.

	\param type The MIME type to open.
	\param _node Node opened on the given MIME type.
	\param _didCreate If not \c NULL, the variable the pointer refers to is
	       set to \c true, if the node has been newly created, to \c false
	       otherwise.

	\return A status code.
*/
status_t
DatabaseLocation::OpenWritableType(const char* type, BNode& _node, bool create,
	bool* _didCreate) const
{
	if (_didCreate)
		*_didCreate = false;

	// See, if the type already exists.
	int32 index;
	status_t result = _OpenType(type, _node, index);
	if (result == B_OK) {
		if (index == 0)
			return B_OK;
		else if (!create)
			return B_ENTRY_NOT_FOUND;

		// The caller wants a editable node, but the node found is not in the
		// user's settings directory. Copy the node.
		BNode nodeToClone(_node);
		if (nodeToClone.InitCheck() != B_OK)
			return nodeToClone.InitCheck();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		if (fKeepsOnlyChanges) {
			// No copy, and the type itself is not new.
			return _CreateChangesNode(nodeToClone, type, _node);
		}
// SPDX-SnippetEnd

		result = _CopyTypeNode(nodeToClone, type, _node);
		if (result != B_OK) {
			_node.Unset();
			return result;
		}

		if (_didCreate != NULL)
			*_didCreate = true;

		return result;
	} else if (!create)
		return B_ENTRY_NOT_FOUND;

	// type doesn't exist yet -- create the respective node
	result = _CreateTypeNode(type, _node);
	if (result != B_OK)
		return result;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (fKeepsOnlyChanges) {
		// The file can be there still, see IsLeftover().
		result = remove_leftovers(_node);
		if (result != B_OK) {
			_node.Unset();
			return result;
		}
	}
// SPDX-SnippetEnd

	// write the type attribute
	size_t toWrite = strlen(type) + 1;
	ssize_t bytesWritten = _node.WriteAttr(kTypeAttr, B_STRING_TYPE, 0, type,
		toWrite);
	if (bytesWritten < 0)
		result = bytesWritten;
	else if ((size_t)bytesWritten != toWrite)
		result = B_FILE_ERROR;

	if (result != B_OK) {
		_node.Unset();
		return result;
	}

	if (_didCreate != NULL)
		*_didCreate = true;
	return B_OK;
}


/*! Reads up to \c length bytes of the given data from the given attribute
	for the given MIME type.

	If no entry for the given type exists in the database, the function fails,
	and the contents of \c data are undefined.

	\param type The MIME type.
	\param attribute The attribute name.
	\param data Pointer to a memory buffer into which the data should be copied.
	\param length The maximum number of bytes to read.
	\param datatype The expected data type.

	\return If successful, the number of bytes read is returned, otherwise, an
	        error code is returned.
*/
ssize_t
DatabaseLocation::ReadAttribute(const char* type, const char* attribute,
	void* data, size_t length, type_code datatype) const
{
	if (type == NULL || attribute == NULL || data == NULL)
		return B_BAD_VALUE;

	BNode node;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	ssize_t bytesRead;
	bool isOwn;
	int32 looks = 0;
	do {
		status_t result = _OpenTypeForAttribute(type, attribute, node, &isOwn);
		if (result != B_OK)
			return result;
		bytesRead = node.ReadAttr(attribute, datatype, 0, data, length);
	} while (bytesRead <= 0 && isOwn && ++looks < kMaxLooks);
	return bytesRead;
// SPDX-SnippetEnd
}


/*!	Reads a flattened BMessage from the given attribute of the given
	MIME type.

	If no entry for the given type exists in the database, or if the data
	stored in the attribute is not a flattened BMessage, the function fails
	and the contents of \c msg are undefined.

	\param type The MIME type.
	\param attribute The attribute name.
	\param data Reference to a pre-allocated BMessage into which the attribute
	       data is unflattened.

	\return A status code.
*/
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
status_t
DatabaseLocation::ReadMessageAttribute(const char* type, const char* attribute,
	BMessage& _message) const
{
	status_t result;
	bool isOwn = false;
	int32 looks = 0;
	do {
		result = _ReadMessageAttribute(type, attribute, _message, isOwn);
	} while (result != B_OK && isOwn && ++looks < kMaxLooks);
	return result;
}


//!	One look. \a _isOwn: the value was the account's when it was looked up.
status_t
DatabaseLocation::_ReadMessageAttribute(const char* type, const char* attribute,
	BMessage& _message, bool& _isOwn) const
// SPDX-SnippetEnd
{
	if (type == NULL || attribute == NULL)
		return B_BAD_VALUE;

	BNode node;
	attr_info info;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	status_t result = _OpenTypeForAttribute(type, attribute, node, &_isOwn);
// SPDX-SnippetEnd
	if (result != B_OK)
		return result;

	result = node.GetAttrInfo(attribute, &info);
	if (result != B_OK)
		return result;

	if (info.type != B_MESSAGE_TYPE)
		return B_BAD_VALUE;

	void* buffer = malloc(info.size);
	if (buffer == NULL)
		return B_NO_MEMORY;
	MemoryDeleter bufferDeleter(buffer);

	ssize_t bytesRead = node.ReadAttr(attribute, B_MESSAGE_TYPE, 0, buffer,
		info.size);
	if (bytesRead != info.size)
		return bytesRead < 0 ? (status_t)bytesRead : (status_t)B_FILE_ERROR;

	return _message.Unflatten(buffer, info.size);
}


/*!	Reads a BString from the given attribute of the given MIME type.

	If no entry for the given type exists in the database, the function fails
	and the contents of \c str are undefined.

	\param type The MIME type.
	\param attribute The attribute name.
	\param _string Reference to a pre-allocated BString into which the attribute
	       data stored.

	\return A status code.
*/
status_t
DatabaseLocation::ReadStringAttribute(const char* type, const char* attribute,
	BString& _string) const
{
	if (type == NULL || attribute == NULL)
		return B_BAD_VALUE;

	BNode node;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	status_t result;
	bool isOwn;
	int32 looks = 0;
	do {
		result = _OpenTypeForAttribute(type, attribute, node, &isOwn);
		if (result != B_OK)
			return result;
		result = node.ReadAttrString(attribute, &_string);
	} while ((result != B_OK || _string.IsEmpty()) && isOwn
		&& ++looks < kMaxLooks);
	return result;
// SPDX-SnippetEnd
}


/*!	Writes \c len bytes of the given data to the given attribute
	for the given MIME type.

	If no entry for the given type exists in the database, it is created.

	\param type The MIME type.
	\param attribute The attribute name.
	\param data Pointer to the data to write.
	\param length The number of bytes to write.
	\param datatype The data type of the given data.

	\return A status code.
*/
status_t
DatabaseLocation::WriteAttribute(const char* type, const char* attribute,
	const void* data, size_t length, type_code datatype, bool* _didCreate) const
{
	if (type == NULL || attribute == NULL || data == NULL)
		return B_BAD_VALUE;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (fKeepsOnlyChanges) {
		return _WriteChange(type, attribute, data, length, datatype,
			_didCreate);
	}
// SPDX-SnippetEnd

	BNode node;
	status_t result = OpenWritableType(type, node, true, _didCreate);
	if (result != B_OK)
		return result;

	ssize_t bytesWritten = node.WriteAttr(attribute, datatype, 0, data, length);
	if (bytesWritten < 0)
		return bytesWritten;
	return bytesWritten == (ssize_t)length
		? (status_t)B_OK : (status_t)B_FILE_ERROR;
}


/*! Flattens the given \c BMessage and writes it to the given attribute
	of the given MIME type.

	If no entry for the given type exists in the database, it is created.

	\param type The MIME type.
	\param attribute The attribute name.
	\param message The BMessage to flatten and write.

	\return A status code.
*/
status_t
DatabaseLocation::WriteMessageAttribute(const char* type, const char* attribute,
	const BMessage& message, bool* _didCreate) const
{
	BMallocIO data;
	status_t result = data.SetSize(message.FlattenedSize());
	if (result != B_OK)
		return result;

	ssize_t bytes;
	result = message.Flatten(&data, &bytes);
	if (result != B_OK)
		return result;

	return WriteAttribute(type, attribute, data.Buffer(), data.BufferLength(),
		B_MESSAGE_TYPE, _didCreate);
}


/*!	Deletes the given attribute for the given type

	\param type The mime type
	\param attribute The attribute name

	\return A status code, \c B_OK on success or an error code on failure.
	\retval B_OK Success.
	\retval B_ENTRY_NOT_FOUND No such type or attribute.
*/
status_t
DatabaseLocation::DeleteAttribute(const char* type, const char* attribute) const
{
	if (type == NULL || attribute == NULL)
		return B_BAD_VALUE;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (fKeepsOnlyChanges)
		return _DeleteWithMarker(type, attribute);
// SPDX-SnippetEnd

	BNode node;
	status_t result = OpenWritableType(type, node, false);
	if (result != B_OK)
		return result;

	return node.RemoveAttr(attribute);
}


/*! Fetches the application hint for the given MIME type.

	The entry_ref pointed to by \c ref must be pre-allocated.

	\param type The MIME type of interest
	\param _ref Reference to a pre-allocated \c entry_ref struct into
	       which the location of the hint application is copied.

	\return A status code, \c B_OK on success or an error code on failure.
	\retval B_OK Success.
	\retval B_ENTRY_NOT_FOUND No app hint exists for the given type
*/
status_t
DatabaseLocation::GetAppHint(const char* type, entry_ref& _ref)
{
	if (type == NULL)
		return B_BAD_VALUE;

	char path[B_PATH_NAME_LENGTH + 1];
	BEntry entry;
	ssize_t bytesRead = ReadAttribute(type, kAppHintAttr, path, B_PATH_NAME_LENGTH,
		kAppHintType);

	status_t status = B_OK;
	if (bytesRead < 0)
		status = bytesRead;

	if (status == B_OK) {
		path[bytesRead] = '\0';
		status = entry.SetTo(path);
	}
	if (status == B_OK)
		status = entry.GetRef(&_ref);

	return status;
}


/*!	Fetches from the MIME database a BMessage describing the attributes
	typically associated with files of the given MIME type

	The attribute information is returned in a pre-allocated BMessage pointed to
	by the \c info parameter (note that the any prior contents of the message
	will be destroyed). Please see BMimeType::SetAttrInfo() for a description
	of the expected format of such a message.

	\param _info Reference to a pre-allocated BMessage into which information
	       about the MIME type's associated file attributes is stored.

	\return A status code, \c B_OK on success or an error code on failure.
*/
status_t
DatabaseLocation::GetAttributesInfo(const char* type, BMessage& _info)
{
	status_t result = ReadMessageAttribute(type, kAttrInfoAttr, _info);

	if (result == B_ENTRY_NOT_FOUND) {
		// return an empty message
		_info.MakeEmpty();
		result = B_OK;
	}

	if (result == B_OK) {
		_info.what = 233;
			// Don't know why, but that's what R5 does.
		result = _info.AddString("type", type);
	}

	return result;
}


/*!	Fetches the short description for the given MIME type.

	The string pointed to by \c description must be long enough to
	hold the short description; a length of \c B_MIME_TYPE_LENGTH is
	recommended.

	\param type The MIME type of interest
	\param description Pointer to a pre-allocated string into which the short
	       description is copied. If the function fails, the contents of the
	       string are undefined.

	\return A status code, \c B_OK on success or an error code on failure.
	\retval B_OK Success.
	\retval B_ENTRY_NOT_FOUND No short description exists for the given type.
*/
status_t
DatabaseLocation::GetShortDescription(const char* type, char* description)
{
	ssize_t bytesRead = ReadAttribute(type, kShortDescriptionAttr, description,
		B_MIME_TYPE_LENGTH - 1, kShortDescriptionType);

	if (bytesRead >= 0) {
		description[bytesRead] = '\0';
		return B_OK;
	}
	return bytesRead;
}


/*!	Fetches the long description for the given MIME type.

	The string pointed to by \c description must be long enough to
	hold the long description; a length of \c B_MIME_TYPE_LENGTH is
	recommended.

	\param type The MIME type of interest
	\param description Pointer to a pre-allocated string into which the long
	       description is copied. If the function fails, the contents of the
	       string are undefined.

	\return A status code, \c B_OK on success or an error code on failure.
	\retval B_OK Success.
	\retval B_ENTRY_NOT_FOUND No long description exists for the given type
*/
status_t
DatabaseLocation::GetLongDescription(const char* type, char* description)
{
	ssize_t bytesRead = ReadAttribute(type, kLongDescriptionAttr, description,
		B_MIME_TYPE_LENGTH - 1, kLongDescriptionType);

	if (bytesRead >= 0) {
		description[bytesRead] = '\0';
		return B_OK;
	}
	return bytesRead;
}


/*!	Fetches a BMessage describing the MIME type's associated filename
	extensions.

	The list of extensions is returned in a pre-allocated BMessage pointed to
	by the \c extensions parameter (note that the any prior contents of the
	message will be destroyed). Please see BMimeType::GetFileExtensions() for
	a description of the message format.

	\param extensions Reference to a pre-allocated BMessage into which the MIME
	       type's associated file extensions will be stored.

	\return A status code, \c B_OK on success or an error code on failure.
*/
status_t
DatabaseLocation::GetFileExtensions(const char* type, BMessage& _extensions)
{
	status_t result = ReadMessageAttribute(type, kFileExtensionsAttr, _extensions);
	if (result == B_ENTRY_NOT_FOUND) {
		// return an empty message
		_extensions.MakeEmpty();
		result = B_OK;
	}

	if (result == B_OK) {
		_extensions.what = 234;	// Don't know why, but that's what R5 does.
		result = _extensions.AddString("type", type);
	}

	return result;
}


/*!	Fetches the icon of given size associated with the given MIME type.

	The bitmap pointed to by \c icon must be of the proper size (\c 32x32
	for \c B_LARGE_ICON, \c 16x16 for \c B_MINI_ICON) and color depth
	(\c B_CMAP8).

	\param type The mime type
	\param icon Reference to a pre-allocated bitmap of proper dimensions and
	       color depth
	\param size The size icon you're interested in (\c B_LARGE_ICON or
	       \c B_MINI_ICON)

	\return A status code.
*/
status_t
DatabaseLocation::GetIcon(const char* type, BBitmap& _icon, icon_size size)
{
	return GetIconForType(type, NULL, _icon, size);
}


/*!	Fetches the vector icon associated with the given MIME type.

	\param type The mime type
	\param _data Reference via which the allocated icon data is returned. You
	       need to free the buffer once you're done with it.
	\param _size Reference via which the size of the icon data is returned.

	\return A status code.
*/
status_t
DatabaseLocation::GetIcon(const char* type, uint8*& _data, size_t& _size)
{
	return GetIconForType(type, NULL, _data, _size);
}


/*!	Fetches the large or mini icon used by an application of this type
	for files of the given type.

	The type of the \c BMimeType object is not required to actually be a subtype
	of \c "application/"; that is the intended use however, and calling
	\c GetIconForType() on a non-application type will likely return
	\c B_ENTRY_NOT_FOUND.

	The icon is copied into the \c BBitmap pointed to by \c icon. The bitmap
	must be the proper size: \c 32x32 for the large icon, \c 16x16 for the mini
	icon.

	\param type The MIME type
	\param fileType Pointer to a pre-allocated string containing the MIME type
	       whose custom icon you wish to fetch. If NULL, works just like
	       GetIcon().
	\param icon Reference to a pre-allocated \c BBitmap of proper size and
	       colorspace into which the icon is copied.
	\param icon_size Value that specifies which icon to return. Currently
	       \c B_LARGE_ICON and \c B_MINI_ICON are supported.

	\return A status code, \c B_OK on success or an error code on failure.
	\retval B_OK Success.
	\retval B_ENTRY_NOT_FOUND No icon of the given size exists for the given type
*/
status_t
DatabaseLocation::GetIconForType(const char* type, const char* fileType,
	BBitmap& _icon, icon_size which)
{
	if (type == NULL)
		return B_BAD_VALUE;

	// open the node for the given type
	BNode node;
	status_t result = OpenType(type, node);
	if (result != B_OK)
		return result;

	// construct our attribute name
	BString vectorIconAttrName;
	BString smallIconAttrName;
	BString largeIconAttrName;

	if (fileType != NULL) {
		BString lowerCaseFileType(fileType);
		lowerCaseFileType.ToLower();

		vectorIconAttrName << kIconAttrPrefix << lowerCaseFileType;
		smallIconAttrName << kMiniIconAttrPrefix << lowerCaseFileType;
		largeIconAttrName << kLargeIconAttrPrefix << lowerCaseFileType;
	} else {
		vectorIconAttrName = kIconAttr;
		smallIconAttrName = kMiniIconAttr;
		largeIconAttrName = kLargeIconAttr;
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (fKeepsOnlyChanges) {
		// The vector icon and the old bitmaps can be in different files. As in
		// BIconUtils::GetIcon(): a B_CMAP8 icon prefers the bitmap, any other
		// the vector icon, and takes the bitmap by its own size.
		bool preferBitmap = _icon.ColorSpace() == B_CMAP8;
		if (!preferBitmap) {
			which = _icon.Bounds().IntegerWidth() + 1 >= B_LARGE_ICON
				? B_LARGE_ICON : B_MINI_ICON;
		}
		const BString& bitmapAttrName = which < B_LARGE_ICON
			? smallIconAttrName : largeIconAttrName;

		int32 looks = 0;
		for (int32 i = 0; i < 2; i++) {
			bool bitmap = (i == 0) == preferBitmap;
			bool isOwn;
			result = _OpenTypeForAttribute(type,
				bitmap ? bitmapAttrName : vectorIconAttrName, node, &isOwn);
			if (result != B_OK)
				continue;
			if (bitmap && !isOwn && _HasOwnValue(type, vectorIconAttrName)) {
				// The system's bitmap is of the icon that the account's vector
				// icon came in place of.
				result = B_ENTRY_NOT_FOUND;
				continue;
			}
			if (bitmap) {
				result = BIconUtils::GetCMAP8Icon(&node, smallIconAttrName,
					largeIconAttrName, which, &_icon);
			} else {
				// without a name for the bitmaps: only the vector icon
				result = BIconUtils::GetIcon(&node, vectorIconAttrName, "", "",
					which, &_icon);
			}
			if (result == B_OK)
				break;
			if (isOwn && ++looks < kMaxLooks)
				i--;
		}
		return result;
	}
// SPDX-SnippetEnd

	return BIconUtils::GetIcon(&node, vectorIconAttrName, smallIconAttrName,
		largeIconAttrName, which, &_icon);
}


/*!	Fetches the vector icon used by an application of this type for files
	of the given type.

	The type of the \c BMimeType object is not required to actually be a subtype
	of \c "application/"; that is the intended use however, and calling
	\c GetIconForType() on a non-application type will likely return
	\c B_ENTRY_NOT_FOUND.

	The icon data is allocated and returned in \a _data.

	\param type The MIME type
	\param fileType Reference to a pre-allocated string containing the MIME type
	       whose custom icon you wish to fetch. If NULL, works just like
	       GetIcon().
	\param _data Reference via which the icon data is returned on success.
	\param _size Reference via which the size of the icon data is returned.

	\return A status code, \c B_OK on success or another code on failure.
	\retval B_OK Success.
	\retval B_ENTRY_NOT_FOUND No vector icon existed for the given type.
*/
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
status_t
DatabaseLocation::GetIconForType(const char* type, const char* fileType,
	uint8*& _data, size_t& _size)
{
	status_t result;
	bool isOwn = false;
	int32 looks = 0;
	do {
		result = _GetVectorIconForType(type, fileType, _data, _size, isOwn);
	} while (result != B_OK && isOwn && ++looks < kMaxLooks);
	return result;
}


//!	One look, as _ReadMessageAttribute().
status_t
DatabaseLocation::_GetVectorIconForType(const char* type, const char* fileType,
	uint8*& _data, size_t& _size, bool& _isOwn) const
// SPDX-SnippetEnd
{
	if (type == NULL)
		return B_BAD_VALUE;

	// open the node for the given type
	BNode node;
	status_t result = OpenType(type, node);
	if (result != B_OK)
		return result;

	// construct our attribute name
	BString iconAttrName;

	if (fileType != NULL)
		iconAttrName << kIconAttrPrefix << BString(fileType).ToLower();
	else
		iconAttrName = kIconAttr;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (fKeepsOnlyChanges)
		result = _OpenTypeForAttribute(type, iconAttrName, node, &_isOwn);
// SPDX-SnippetEnd

	// get info about attribute for that name
	attr_info info;
	if (result == B_OK)
		result = node.GetAttrInfo(iconAttrName, &info);

	// validate attribute type
	if (result == B_OK)
		result = (info.type == B_VECTOR_ICON_TYPE) ? B_OK : B_BAD_VALUE;

	// allocate a buffer and read the attribute data into it
	if (result == B_OK) {
		uint8* buffer = new(std::nothrow) uint8[info.size];
		if (buffer == NULL)
			result = B_NO_MEMORY;

		ssize_t bytesRead = -1;
		if (result == B_OK) {
			bytesRead = node.ReadAttr(iconAttrName, B_VECTOR_ICON_TYPE, 0, buffer,
				info.size);
		}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		if (result == B_OK && bytesRead < 0)
			result = bytesRead;
// SPDX-SnippetEnd
		if (bytesRead >= 0)
			result = bytesRead == info.size ? B_OK : B_FILE_ERROR;

		if (result == B_OK) {
			// success, set data pointer and size
			_data = buffer;
			_size = info.size;
		} else
			delete[] buffer;
	}

	return result;
}


/*!	Fetches signature of the MIME type's preferred application for the
	given action.

	The string pointed to by \c signature must be long enough to
	hold the short description; a length of \c B_MIME_TYPE_LENGTH is
	recommended.

	Currently, the only supported app verb is \c B_OPEN.

	\param type The MIME type of interest
	\param description Pointer to a pre-allocated string into which the
	       preferred application's signature is copied. If the function fails,
	       the contents of the string are undefined.
	\param verb \c The action of interest

	\return A status code, \c B_OK on success or another code on failure.
	\retval B_OK Success.
	\retval B_ENTRY_NOT_FOUND No such preferred application exists
*/
status_t
DatabaseLocation::GetPreferredApp(const char* type, char* signature,
	app_verb verb)
{
	// Since B_OPEN is the currently the only app_verb, it is essentially ignored
	ssize_t bytesRead = ReadAttribute(type, kPreferredAppAttr, signature,
		B_MIME_TYPE_LENGTH - 1, kPreferredAppType);

	if (bytesRead >= 0) {
		signature[bytesRead] = '\0';
		return B_OK;
	}
	return bytesRead;
}


/*!	Fetches the sniffer rule for the given MIME type.
	\param type The MIME type of interest
	\param _result Pointer to a pre-allocated BString into which the type's
	       sniffer rule is copied.

	\return A status code, \c B_OK on success or another code on failure.
	\retval B_OK Success.
	\retval B_ENTRY_NOT_FOUND No such preferred application exists.
*/
status_t
DatabaseLocation::GetSnifferRule(const char* type, BString& _result)
{
	return ReadStringAttribute(type, kSnifferRuleAttr, _result);
}


status_t
DatabaseLocation::GetSupportedTypes(const char* type, BMessage& _types)
{
	status_t result = ReadMessageAttribute(type, kSupportedTypesAttr, _types);
	if (result == B_ENTRY_NOT_FOUND) {
		// return an empty message
		_types.MakeEmpty();
		result = B_OK;
	}
	if (result == B_OK) {
		_types.what = 0;
		result = _types.AddString("type", type);
	}

	return result;
}


//! Checks if the given MIME type is present in the database
bool
DatabaseLocation::IsInstalled(const char* type)
{
	BNode node;
	return OpenType(type, node) == B_OK;
}


BString
DatabaseLocation::_NormalizeType(const BString& type)
{
	BString normalizedType(type);
	normalizedType.ToLower();

	if (normalizedType.ByteAt(0) == '.'
			|| normalizedType.FindFirst('/') != normalizedType.FindLast('/')
			|| normalizedType.FindFirst("/.") >= 0) {
		return BString();
	}

	return normalizedType;
}


BString
DatabaseLocation::_TypeToFilename(const BString* normalizedType, int32 index) const
{
	BString path = fDirectories.StringAt(index);
	return path << '/' << *normalizedType;
}


status_t
DatabaseLocation::_OpenType(const char* type, BNode& _node, int32& _index) const
{
	BString normalizedType = _NormalizeType(type);
	if (normalizedType.IsEmpty())
		return B_BAD_VALUE;

	int32 count = fDirectories.CountStrings();
	for (int32 i = 0; i < count; i++) {
		status_t result = _node.SetTo(_TypeToFilename(&normalizedType, i));
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#if defined(__HAIKU__) && !defined(HAIKU_HOST_PLATFORM_HAIKU)
		if (result == B_OK && !IsAcceptedNode(i, _node)) {
			_node.Unset();
			continue;
		}
#endif
// SPDX-SnippetEnd
		attr_info attrInfo;
		if (result == B_OK && _node.GetAttrInfo(kTypeAttr, &attrInfo) == B_OK) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			if (i == 0 && _IsLeftover(type, _node)) {
				_node.Unset();
				return B_ENTRY_NOT_FOUND;
			}
// SPDX-SnippetEnd
			_index = i;
			return B_OK;
		}
	}

	return B_ENTRY_NOT_FOUND;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#if defined(__HAIKU__) && !defined(HAIKU_HOST_PLATFORM_HAIKU)
bool
DatabaseLocation::IsAcceptedNode(int32 index, const BNode& node) const
{
	if (index >= fPersonCount)
		return true;
	// The opened node itself, not its path: no race with a link.
	struct stat st;
	if (node.GetStat(&st) != B_OK
		|| !(S_ISREG(st.st_mode) || S_ISDIR(st.st_mode))) {
		return false;
	}
	if (st.st_uid == fPersonOwner)
		return true;
	// A package's file (the system's, or this account's home packages)
	// is public.
	fs_info info;
	return fs_stat_dev(st.st_dev, &info) == 0
		&& strcmp(info.fsh_name, "packagefs") == 0;
}
#endif
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
DatabaseLocation::MakeEmpty()
{
	fDirectories.MakeEmpty();
	fPersonCount = 0;
	fKeepsOnlyChanges = false;
}


//!	Opens the file of a type in one directory, by the rules of _OpenType().
status_t
DatabaseLocation::_OpenTypeAt(const char* type, int32 index, BNode& _node) const
{
	BString normalizedType = _NormalizeType(type);
	if (normalizedType.IsEmpty())
		return B_BAD_VALUE;
	status_t result = _node.SetTo(_TypeToFilename(&normalizedType, index));
	if (result != B_OK)
		return B_ENTRY_NOT_FOUND;
#if defined(__HAIKU__) && !defined(HAIKU_HOST_PLATFORM_HAIKU)
	if (!IsAcceptedNode(index, _node)) {
		_node.Unset();
		return B_ENTRY_NOT_FOUND;
	}
#endif
	attr_info info;
	if (_node.GetAttrInfo(kTypeAttr, &info) != B_OK) {
		_node.Unset();
		return B_ENTRY_NOT_FOUND;
	}
	return B_OK;
}


//!	The type without the account's changes: not from the first directory.
status_t
DatabaseLocation::_OpenTypeBelow(const char* type, BNode& _node) const
{
	int32 count = fDirectories.CountStrings();
	for (int32 i = 1; i < count; i++) {
		if (_OpenTypeAt(type, i, _node) == B_OK)
			return B_OK;
	}
	return B_ENTRY_NOT_FOUND;
}


/*!	Opens the file that \a attribute of \a type is read from.
	B_ENTRY_NOT_FOUND when there is no such type, or when the account removed
	the attribute. The file does not have to have the attribute. \a _isOwn is
	set when the account's file has it: only that one can change between this
	call and the reading.
*/
status_t
DatabaseLocation::_OpenTypeForAttribute(const char* type,
	const char* attribute, BNode& _node, bool* _isOwn) const
{
	if (_isOwn != NULL)
		*_isOwn = false;
	if (!fKeepsOnlyChanges)
		return OpenType(type, _node);

	bool hasOwn = _OpenTypeAt(type, 0, _node) == B_OK;
	for (int32 looks = 0; hasOwn && looks < kMaxLooks; looks++) {
		bool hasMarker = !has_value(_node, attribute)
			&& has_marker(_node, attribute);
		// A program may have set the value again and removed the marker since
		// the first look.
		if (!hasMarker && has_value(_node, attribute)) {
			if (_isOwn != NULL)
				*_isOwn = true;
			return B_OK;
		}
		if (hasMarker) {
			_node.Unset();
			return B_ENTRY_NOT_FOUND;
		}
		attr_info info;
		if (_node.GetAttrInfo(attribute, &info) != B_OK)
			break;
		// It is there and empty.
		usleep(kLookPause);
	}

	if (_OpenTypeBelow(type, _node) == B_OK)
		return B_OK;
	return hasOwn ? _OpenTypeAt(type, 0, _node) : B_ENTRY_NOT_FOUND;
}


bool
DatabaseLocation::_HasOwnValue(const char* type, const char* attribute) const
{
	BNode own;
	return _OpenTypeAt(type, 0, own) == B_OK && has_value(own, attribute);
}


bool
DatabaseLocation::IsLeftover(const char* type) const
{
	BNode own;
	return type != NULL && fKeepsOnlyChanges
		&& _OpenTypeAt(type, 0, own) == B_OK && _IsLeftover(type, own);
}


/*!	The first start of a program with its type in a package writes the app hint
	into the account's file. That and a removed value do not make a type.
*/
bool
DatabaseLocation::_IsLeftover(const char* type, BNode& own) const
{
	attr_info info;
	if (!fKeepsOnlyChanges
		|| own.GetAttrInfo(kChangesAttribute, &info) != B_OK) {
		return false;
	}
	char name[B_ATTR_NAME_LENGTH];
	own.RewindAttrs();
	while (own.GetNextAttrName(name) == B_OK) {
		if (strncmp(name, kAttributePrefix, strlen(kAttributePrefix)) == 0
			&& strcmp(name, kTypeAttr) != 0 && strcmp(name, kAppHintAttr) != 0
			&& has_value(own, name)) {
			return false;
		}
	}
	return !IsShipped(type);
}


bool
DatabaseLocation::IsShipped(const char* type) const
{
	BNode node;
	return type != NULL && _OpenTypeBelow(type, node) == B_OK;
}


bool
DatabaseLocation::HasOwnChanges(const char* type,
	const char* const* attributes, int32 count) const
{
	BNode own;
	if (type == NULL || !fKeepsOnlyChanges
		|| _OpenTypeAt(type, 0, own) != B_OK || !IsShipped(type)) {
		return false;
	}
	for (int32 i = 0; i < count; i++) {
		if (has_value(own, attributes[i]) || has_marker(own, attributes[i]))
			return true;
	}
	return false;
}


status_t
DatabaseLocation::OpenTypeNodes(const char* type, BNode& _own,
	BNode& _below) const
{
	_below.Unset();
	if (!fKeepsOnlyChanges)
		return OpenType(type, _own);
	if (type == NULL)
		return B_BAD_VALUE;

	bool hasOwn = _OpenTypeAt(type, 0, _own) == B_OK;
	if (_OpenTypeBelow(type, _below) == B_OK)
		return B_OK;
	if (hasOwn && _IsLeftover(type, _own)) {
		_own.Unset();
		hasOwn = false;
	}
	return hasOwn ? B_OK : B_ENTRY_NOT_FOUND;
}


/*static*/ bool
DatabaseLocation::HaveAttribute(const BNode& own, const BNode& below,
	const char* attribute)
{
	attr_info info;
	if (below.InitCheck() != B_OK)
		return own.GetAttrInfo(attribute, &info) == B_OK;
	if (own.InitCheck() == B_OK) {
		if (has_value(own, attribute))
			return true;
		if (has_marker(own, attribute))
			return false;
	}
	return below.GetAttrInfo(attribute, &info) == B_OK;
}


/*!	Makes the account's file for a type that \a below is the file of. It has
	only the name of the type, which says nothing about its values, and before
	that the mark that it is a file with changes.
*/
status_t
DatabaseLocation::_CreateChangesNode(BNode& below, const char* type,
	BNode& _node) const
{
	// The name as the system writes it: file names are in lower case.
	BString name;
	if (below.ReadAttrString(kTypeAttr, &name) != B_OK || name.IsEmpty())
		name = type;

	status_t result = _CreateTypeNode(type, _node);
	if (result == B_OK) {
		bool changes = true;
		ssize_t written = _node.WriteAttr(kChangesAttribute, B_BOOL_TYPE, 0,
			&changes, sizeof(changes));
		if (written != (ssize_t)sizeof(changes))
			result = written < 0 ? (status_t)written : (status_t)B_FILE_ERROR;
	}
	if (result == B_OK) {
		ssize_t size = name.Length() + 1;
		ssize_t written = _node.WriteAttr(kTypeAttr, B_STRING_TYPE, 0,
			name.String(), size);
		if (written != size)
			result = written < 0 ? (status_t)written : (status_t)B_FILE_ERROR;
	}
	if (result != B_OK)
		_node.Unset();
	return result;
}


/*!	WriteAttribute() for an account. A value that the system has too is not
	kept: the type then follows the system again.
*/
status_t
DatabaseLocation::_WriteChange(const char* type, const char* attribute,
	const void* data, size_t length, type_code datatype, bool* _didCreate) const
{
	if (_didCreate != NULL)
		*_didCreate = false;

	BNode node;
	BString marker = removed_marker(attribute);
	if (_OpenTypeBelow(type, node) == B_OK
		&& has_same_value(node, attribute, data, length, datatype)) {
		if (_OpenTypeAt(type, 0, node) != B_OK)
			return B_OK;
		status_t result = remove_attribute(node, marker);
		if (result == B_OK)
			result = remove_attribute(node, attribute);
		if (result == B_OK)
			remove_unsaved_mark(node, attribute);
		return result;
	}

	status_t result = OpenWritableType(type, node, true, _didCreate);
	if (result != B_OK)
		return result;

	ssize_t written = node.WriteAttr(attribute, datatype, 0, data, length);
	if (written != (ssize_t)length) {
		// Half a value is worse than the system's.
		node.RemoveAttr(attribute);
		return written < 0 ? (status_t)written : (status_t)B_FILE_ERROR;
	}
	remove_unsaved_mark(node, attribute);
	// The value counts from here on; the marker goes last, so that nobody
	// sees the system's value in between.
	return remove_attribute(node, marker);
}


/*!	DeleteAttribute() for an account: a value that the system has is hidden
	with a marker.
*/
status_t
DatabaseLocation::_DeleteWithMarker(const char* type,
	const char* attribute) const
{
	BNode node;
	attr_info info;
	if (_OpenTypeBelow(type, node) != B_OK
		|| node.GetAttrInfo(attribute, &info) != B_OK) {
		status_t result = _OpenTypeAt(type, 0, node);
		if (result == B_OK)
			result = node.RemoveAttr(attribute);
		if (result == B_OK)
			remove_unsaved_mark(node, attribute);
		return result;
	}

	status_t result = OpenWritableType(type, node, true);
	if (result != B_OK)
		return result;
	if (has_marker(node, attribute) && !has_value(node, attribute))
		return B_ENTRY_NOT_FOUND;

	bool removed = true;
	ssize_t written = node.WriteAttr(removed_marker(attribute), B_BOOL_TYPE, 0,
		&removed, sizeof(removed));
	if (written != (ssize_t)sizeof(removed))
		return written < 0 ? (status_t)written : (status_t)B_FILE_ERROR;
	remove_unsaved_mark(node, attribute);
	return remove_attribute(node, attribute);
}
// SPDX-SnippetEnd


status_t
DatabaseLocation::_CreateTypeNode(const char* type, BNode& _node) const
{
	BString normalizedType = _NormalizeType(type);
	if (normalizedType.IsEmpty())
		return B_BAD_VALUE;

	BStringList components;
	normalizedType.Split("/", true, components);

	BString superTypeName = components.StringAt(0);
	BString subTypeName;
	if (components.CountStrings() > 1)
		subTypeName = components.StringAt(1);

	// open/create the directory for the supertype
	BDirectory parent(WritableDirectory());
	status_t result = parent.InitCheck();
	if (result != B_OK)
		return result;

	BDirectory superTypeDirectory;
	if (BEntry(&parent, superTypeName).Exists())
		result = superTypeDirectory.SetTo(&parent, superTypeName);
	else
		result = parent.CreateDirectory(superTypeName, &superTypeDirectory);

	if (result != B_OK)
		return result;

	// create the subtype
	BFile subTypeFile;
	if (!subTypeName.IsEmpty()) {
		result = superTypeDirectory.CreateFile(subTypeName,
			&subTypeFile);
		if (result != B_OK)
			return result;
	}

	// assign the result
	if (!subTypeName.IsEmpty())
		_node = subTypeFile;
	else
		_node = superTypeDirectory;
	return _node.InitCheck();
}


status_t
DatabaseLocation::_CopyTypeNode(BNode& source, const char* type, BNode& _target)
	const
{
	status_t result = _CreateTypeNode(type, _target);
	if (result != B_OK)
		return result;

	// copy the attributes
	MemoryDeleter bufferDeleter;
	size_t bufferSize = 0;

	source.RewindAttrs();
	char attribute[B_ATTR_NAME_LENGTH];
	while (source.GetNextAttrName(attribute) == B_OK) {
		attr_info info;
		result = source.GetAttrInfo(attribute, &info);
		if (result != B_OK) {
			syslog(LOG_ERR, "Failed to get info for attribute \"%s\" of MIME "
				"type \"%s\": %s", attribute, type, strerror(result));
			continue;
		}

		// resize our buffer, if necessary
		if (info.size > (off_t)bufferSize) {
			bufferDeleter.SetTo(malloc(info.size));
			if (!bufferDeleter.IsSet())
				return B_NO_MEMORY;
			bufferSize = info.size;
		}

		ssize_t bytesRead = source.ReadAttr(attribute, info.type, 0,
			bufferDeleter.Get(), info.size);
		if (bytesRead != info.size) {
			syslog(LOG_ERR, "Failed to read attribute \"%s\" of MIME "
				"type \"%s\": %s", attribute, type,
		  		bytesRead < 0 ? strerror(bytesRead) : "short read");
			continue;
		}

		ssize_t bytesWritten = _target.WriteAttr(attribute, info.type, 0,
			bufferDeleter.Get(), info.size);
		if (bytesWritten < 0) {
			syslog(LOG_ERR, "Failed to write attribute \"%s\" of MIME "
				"type \"%s\": %s", attribute, type,
		  		bytesWritten < 0 ? strerror(bytesWritten) : "short write");
			continue;
		}
	}

	return B_OK;
}


} // namespace Mime
} // namespace Storage
} // namespace BPrivate
