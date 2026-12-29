/*
 * Copyright 2013, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Ingo Weinhold <ingo_weinhold@gmx.de>
 */
#ifndef _MIME_DATABASE_LOCATION_H
#define _MIME_DATABASE_LOCATION_H


#include <Mime.h>
#include <StringList.h>


namespace BPrivate {
namespace Storage {
namespace Mime {


class DatabaseLocation {
public:
								DatabaseLocation();
								~DatabaseLocation();

			bool				AddDirectory(const BString& directory);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			void				MakeEmpty();

			// An account keeps only its own changes (23 Dec 2026,
			// docs/design/MIME-OWN-CHANGES.md): the first directory has,
			// for a type that another directory has too, only META:TYPE,
			// the values that were changed, and for a value that was
			// removed a "GONE:" attribute in place of the "META:" one.
			// Every other value is the one of the first other directory
			// that has the type. A file with changes to a type of another
			// directory has the attribute "R5:changes" as well. Off by
			// default: a directory given with AddDirectory() (mimeset
			// --mimedb) gets complete types.
			void				SetKeepsOnlyChanges(bool keepsOnlyChanges)
									{ fKeepsOnlyChanges = keepsOnlyChanges; }
			bool				KeepsOnlyChanges() const
									{ return fKeepsOnlyChanges; }
			// Whether another directory than the first has the type.
			bool				IsShipped(const char* type) const;
			// Whether all that is left of a type is what a program or a
			// removed value left in the account's file, after the package
			// with the type went away. Such a type is not installed.
			bool				IsLeftover(const char* type) const;
			// Whether the account changed or removed one of the "count"
			// attributes of a type that IsShipped().
			bool				HasOwnChanges(const char* type,
									const char* const* attributes,
									int32 count) const;
			// Both files of a type, to ask for several attributes; "_below"
			// stays unset when only one counts.
			status_t			OpenTypeNodes(const char* type, BNode& _own,
									BNode& _below) const;
			static bool			HaveAttribute(const BNode& own,
									const BNode& below, const char* attribute);

			// Root services audit R9 (9 Dec 2026): the first "count"
			// directories belong to account "owner", and are read by uid 0
			// (the registrar). A node opened there is used only when that
			// account owns it, or when it is on a packagefs volume: a link
			// anywhere on the way cannot make uid 0 read someone else's file.
			void				SetPersonDirectories(int32 count, uid_t owner)
									{ fPersonCount = count;
									  fPersonOwner = owner; }
			bool				IsAcceptedNode(int32 index,
									const BNode& node) const;
// SPDX-SnippetEnd

			// paths

			const BStringList&	Directories() const
									{ return fDirectories; }
			BString				WritableDirectory() const
									{ return fDirectories.StringAt(0); }

			BString				WritablePathForType(const char* type) const;

			// opening type nodes

			status_t			OpenType(const char* type, BNode& _node) const;
			status_t			OpenWritableType(const char* type,
									BNode& _node, bool create,
									bool* _didCreate = NULL) const;

			// generic type attributes access

			ssize_t				ReadAttribute(const char* type,
									const char* attribute, void* data,
									size_t length, type_code datatype) const;
			status_t			ReadMessageAttribute(const char* type,
									const char* attribute, BMessage& _message)
									const;
			status_t			ReadStringAttribute(const char* type,
									const char* attribute, BString& _string)
									const;

			status_t			WriteAttribute(const char* type,
									const char* attribute, const void* data,
									size_t length, type_code datatype,
									bool* _didCreate) const;
			status_t			WriteMessageAttribute(const char* type,
									const char* attribute,
									const BMessage& message, bool* _didCreate)
									const;

			status_t			DeleteAttribute(const char* type,
									const char* attribute) const;

			// type attribute convenience getters

			status_t			GetAppHint(const char* type, entry_ref& _ref);
			status_t			GetAttributesInfo(const char* type,
									BMessage& _info);
			status_t			GetShortDescription(const char* type,
									char* description);
			status_t			GetLongDescription(const char* type,
									char* description);
			status_t			GetFileExtensions(const char* type,
									BMessage& _extensions);
			status_t			GetIcon(const char* type, BBitmap& _icon,
									icon_size size);
			status_t			GetIcon(const char* type, uint8*& _data,
									size_t& _size);
			status_t			GetIconForType(const char* type,
									const char* fileType, BBitmap& _icon,
									icon_size which);
			status_t			GetIconForType(const char* type,
									const char* fileType, uint8*& _data,
									size_t& _size);
			status_t			GetPreferredApp(const char* type,
									char* signature, app_verb verb);
			status_t			GetSnifferRule(const char* type,
									BString& _result);
			status_t			GetSupportedTypes(const char* type,
									BMessage& _types);

			bool				IsInstalled(const char* type);

private:
	static	BString				_NormalizeType(const BString& type);
			BString				_TypeToFilename(const BString* normalizedType, int32 index)
									const;
			status_t			_OpenType(const char* type, BNode& _node,
									int32& _index) const;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			status_t			_OpenTypeAt(const char* type, int32 index,
									BNode& _node) const;
			status_t			_OpenTypeBelow(const char* type,
									BNode& _node) const;
			status_t			_OpenTypeForAttribute(const char* type,
									const char* attribute, BNode& _node,
									bool* _isOwn = NULL) const;
			bool				_HasOwnValue(const char* type,
									const char* attribute) const;
			bool				_IsLeftover(const char* type, BNode& own) const;
			status_t			_ReadMessageAttribute(const char* type,
									const char* attribute, BMessage& _message,
									bool& _isOwn) const;
			status_t			_GetVectorIconForType(const char* type,
									const char* fileType, uint8*& _data,
									size_t& _size, bool& _isOwn) const;
			status_t			_CreateChangesNode(BNode& below,
									const char* type, BNode& _node) const;
			status_t			_WriteChange(const char* type,
									const char* attribute, const void* data,
									size_t length, type_code datatype,
									bool* _didCreate) const;
			status_t			_DeleteWithMarker(const char* type,
									const char* attribute) const;
// SPDX-SnippetEnd
			status_t			_CreateTypeNode(const char* type, BNode& _node)
									const;
			status_t			_CopyTypeNode(BNode& source, const char* type,
									BNode& _target) const;

private:
			BStringList			fDirectories;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			int32				fPersonCount;
			uid_t				fPersonOwner;
			bool				fKeepsOnlyChanges;
// SPDX-SnippetEnd
};


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Root services audit R9 (9 Dec 2026): the MIME database of account
// "uid", for the registrar, which only reads it: that account's own
// directories (not followed through a link) and the system's. In
// database_support.cpp.
status_t	fill_user_database_location(DatabaseLocation* location,
				uid_t uid);
// SPDX-SnippetEnd


} // namespace Mime
} // namespace Storage
} // namespace BPrivate


#endif	// _MIME_DATABASE_LOCATION_H
