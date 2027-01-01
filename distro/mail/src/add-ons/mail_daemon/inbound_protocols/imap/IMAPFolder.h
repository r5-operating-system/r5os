/*
 * Copyright 2012-2016, Axel Dörfler, axeld@pinc-software.de.
 * Distributed under the terms of the MIT License.
 */
#ifndef IMAP_FOLDER_H
#define IMAP_FOLDER_H


#include <hash_map>
#include <hash_set>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <map>
#include <set>
#include <vector>
// SPDX-SnippetEnd

#include <sys/stat.h>

#include <Entry.h>
#include <Node.h>
#include <Handler.h>
#include <String.h>

#include <locks.h>

#include "Commands.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "StoredUIDs.h"
// SPDX-SnippetEnd


class BFile;
class IMAPProtocol;


struct MessageToken {
	BString	mailboxName;
	uint32	uidValidity;
	uint32	uid;
};

// Additional local only message flags
enum FolderMessageFlags {
	kPartialMessage = 0x00010000,
};


class FolderListener {
public:
	virtual	uint32				MessageAdded(const MessageToken& fromToken,
									const entry_ref& ref) = 0;
	virtual void				MessageDeleted(const MessageToken& token) = 0;

	virtual void				MessageFlagsChanged(const MessageToken& token,
									const entry_ref& ref, uint32 oldFlags,
									uint32 newFlags) = 0;
};


class IMAPFolder : public BHandler {
public:
								IMAPFolder(IMAPProtocol& protocol,
									const BString& mailboxName,
									const entry_ref& ref);
	virtual						~IMAPFolder();

			status_t			Init();

			const BString&		MailboxName() const { return fMailboxName; }
			ino_t				NodeID() const { return fNodeID; }

			void				SetListener(FolderListener* listener);
			void				SetUIDValidity(uint32 uidValidity);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			uint32				UIDValidity() const { return fUIDValidity; }
			// The message was never stored here, so it is to be fetched.
			bool				NeedsMessage(uint32 uid);
			// The message is not on the server (anymore): the file, if it
			// still has \a uid, is not one of the server's from now on.
	static	void				KeepAsCopy(const entry_ref& ref, uint32 uid);
			// Keeps on disk what MessageStored() added.
			void				WriteStoredUIDs();
// SPDX-SnippetEnd

			status_t			GetMessageEntryRef(uint32 uid, entry_ref& ref);
			status_t			GetMessageUID(const entry_ref& ref,
									uint32& uid) const;
			uint32				MessageFlags(uint32 uid);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			bool				SetMessageSeen(uint32 uid, bool read,
									uint32& flags);
// SPDX-SnippetEnd

			void				SyncMessageFlags(uint32 uid,
									uint32 mailboxFlags);
			void				MessageEntriesFetched();

			status_t			StoreMessage(uint32 fetchFlags, BDataIO& stream,
									size_t& length, entry_ref& ref,
									BFile& file);
			void				MessageStored(entry_ref& ref, BFile& file,
									uint32 fetchFlags, uint32 uid,
									uint32 flags);

			void				RegisterPendingBodies(
									IMAP::MessageUIDList& uids,
									const BMessenger* replyTo);
			status_t			StoreBody(uint32 uid, BDataIO& stream,
									size_t& length, entry_ref& ref,
									BFile& file);
			void				BodyStored(entry_ref& ref, BFile& file,
									uint32 uid);
			void				StoringBodyFailed(const entry_ref& ref,
									uint32 uid, status_t error);

			void				DeleteMessage(uint32 uid);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			const entry_ref&	Ref() const { return fRef; }
			// The file or folder belongs to the person mail_daemon runs as.
	static	bool				IsOwn(const entry_ref& ref);

			// A message file left this folder: the folder stops acting on
			// its UID (see IMAPProtocol::_HandleNodeMonitor()). \a trash:
			// it goes to the server's Trash. Kept on disk, so a restart
			// neither trashes a message that left the account nor loses a
			// pending move to the Trash.
			// \a ref is where it was, \a node its node: another message may
			// have the name by now.
			status_t			DetachMessage(const entry_ref& ref, ino_t node,
									uint32& uid, bool trash);
			// A message file went to another folder of the account: as
			// DetachMessage(), and the move is kept on disk, so it is sent
			// again after a restart (code review L6).
			status_t			DetachMessageForMove(const entry_ref& ref,
									ino_t node, uint32& uid,
									const BString& target,
									const entry_ref& movedRef);
	struct PendingMove {
		uint32		uid;
		BString		target;
		entry_ref	movedRef;
	};
	typedef std::vector<PendingMove> PendingMoveList;
			// The moves that were kept from before the last quit, once.
			void				TakeMoveReplays(PendingMoveList& moves);
			// The file \a node with the name \a ref was removed: B_OK, and
			// its message in \a uid, when it is one of this folder's.
			status_t			FindRemoved(const entry_ref& ref, ino_t node,
									uint32& uid);
			void				MoveDone(uint32 uid);
			// The message still has to go to the server's Trash.
			bool				WantsTrash(uint32 uid);
			// The UID that a message got in the server's Trash, 0 when it is
			// not known.
			void				SetTrashUID(uint32 uid, uint32 uidValidity,
									uint32 trashUID);
			uint32				TrashUID(uint32 uid, uint32& uidValidity);

			// The message file \a ref came to this folder, and its message
			// is \a uid here on the server: it is this folder's now, and
			// not fetched again. False when it has to be fetched.
			bool				AdoptMessage(const entry_ref& ref,
									uint32 uidValidity, uint32 uid,
									bool partial = false);
			// \a ref is the file of this folder's message \a uid, wherever
			// it is now, and it is the person's own.
			bool				IsMessage(const entry_ref& ref,
									uint32 uid) const;

			// A message file that came back to this folder, from the Trash
			// or from outside the account. Its UID is one the folder no
			// longer acts on, so nothing here removes the file, until
			// AdoptMessage() gives it a UID the server has.
	struct RestoredMessage {
		entry_ref	ref;
		uint32		uid;
		uint32		uidValidity;
	};
			// False when the file is not one of this folder's messages.
			bool				AddRestored(const entry_ref& ref);
			bool				HasRestored();
			bool				TakeRestored(RestoredMessage& message);
			void				ReturnRestored(
									const RestoredMessage& message);
			bool				HasFile(uint32 uid);
			// The message file \a ref as it is sent, with CRLF line ends;
			// \a data is freed with free(). B_ENTRY_NOT_FOUND when the file
			// does not have all of the message.
	static	status_t			ReadMessage(const entry_ref& ref, char*& data,
									size_t& size);
			// Empty when it has none.
	static	BString				MessageID(const entry_ref& ref);
			uint32				StoredFlags(const entry_ref& ref) const;
			void				MoveFailed(uint32 uid);
			void				MessageRenamed(const entry_ref& from,
									const entry_ref& to, ino_t node);
			void				RestoreMessage(uint32 uid,
									const entry_ref& movedRef);

			// Changes for the server that SyncMessageFlags() found. The
			// worker that checks this folder sends them, so the folder
			// never takes the protocol's worker lock under a worker's lock.
	typedef std::vector<std::pair<uint32, uint32> > UIDFlagsList;
			void				TakeServerChanges(
									IMAP::MessageUIDList& trashUIDs,
									UIDFlagsList& flagUpdates);
// SPDX-SnippetEnd

	virtual void				MessageReceived(BMessage* message);

private:
			void				_WaitForFolderState();
			void				_InitializeFolderState();
			void				_ReadFolderState();
	static	status_t			_ReadFolderState(void* self);

			const MessageToken	_Token(uint32 uid) const;
			void				_NotifyStoredBody(const entry_ref& ref,
									uint32 uid, status_t status);
			status_t			_GetMessageEntryRef(uint32 uid,
									entry_ref& ref) const;
			status_t			_DeleteLocalMessage(uint32 uid);

			void				_IMAPToMailFlags(uint32 flags,
									BMessage& attributes);
			status_t			_MailToIMAPFlags(BNode& node, uint32& flags);
			void				_TestMessageFlags(uint32 previousFlags,
									uint32 mailboxFlags, uint32 currentFlags,
									uint32 testFlag, uint32& nextFlags);

			uint32				_ReadUniqueID(BNode& node) const;
			status_t			_WriteUniqueID(BNode& node, uint32 uid) const;
			uint32				_ReadUniqueIDValidity(BNode& node) const;
			status_t			_WriteUniqueIDValidity(BNode& node) const;
			uint32				_ReadFlags(BNode& node) const;
			status_t			_WriteFlags(BNode& node, uint32 flags) const;

			uint32				_ReadUInt32(BNode& node,
									const char* attribute) const;
			status_t			_WriteUInt32(BNode& node,
									const char* attribute, uint32 value) const;

			status_t			_WriteStream(BFile& file, BDataIO& stream,
									size_t& length) const;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT

	enum Origin {
		kNotFromHere,
		kMaybeFromHere,
		kFromHere
	};
			Origin				_Origin(BNode& node, status_t& status) const;
			void				_AddFile(const RestoredMessage& message,
									ino_t node, uint32 flags);
			void				_FindMissing();
			void				_ReadTrash(uint32 uidValidity,
									std::set<uint32>& uids) const;
			void				_ReadTrashUIDs(BNode& node);
			void				_WriteTrashUIDs();
			void				_AddRestored(const RestoredMessage& message);
			status_t			_RemoveBody(BFile& file) const;
			status_t			_WriteMailboxName(BNode& node) const;

			void				_ReadStoredUIDs(BNode& node);
			void				_WriteStoredUIDs();
			void				_ReadDetached(BNode& node);
			void				_WriteDetached();
			void				_Detach(uint32 uid, bool trash);
			void				_SetDeleted(uint32 uid);
// SPDX-SnippetEnd

private:
	typedef std::vector<BMessenger> MessengerList;
#if __GNUC__ >= 4
	typedef __gnu_cxx::hash_map<uint32, uint32> UIDToFlagsMap;
	typedef __gnu_cxx::hash_map<uint32, entry_ref> UIDToRefMap;
	typedef __gnu_cxx::hash_map<uint32, MessengerList> MessengerMap;
	typedef __gnu_cxx::hash_set<uint32> UIDSet;
#else
	typedef std::hash_map<uint32, uint32> UIDToFlagsMap;
	typedef std::hash_map<uint32, entry_ref> UIDToRefMap;
	typedef std::hash_map<uint32, MessengerList> MessengerMap;
	typedef std::hash_set<uint32> UIDSet;
#endif

			IMAPProtocol&		fProtocol;
			const entry_ref		fRef;
			BString				fMailboxName;
			ino_t				fNodeID;
			uint32				fUIDValidity;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// What was ever stored here, also when its file is gone by now.
			StoredUIDs			fStoredUIDs;
			bool				fStoredUIDsChanged;
			// There was a list on disk, or it was made from all files.
			bool				fStoredUIDsKnown;
			// All files were read. If not, a file that is missing in
			// fRefMap says nothing.
			bool				fFolderStateComplete;
// SPDX-SnippetEnd
			FolderListener*		fListener;
			mutex				fLock;
			mutex				fFolderStateLock;
			thread_id			fReadFolderStateThread;
			bool				fFolderStateInitialized;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			int32				fFolderStateRequested;
// SPDX-SnippetEnd
			bool				fQuitFolderState;
			UIDToRefMap			fRefMap;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// The node of each file in fRefMap.
			std::map<uint32, ino_t> fNodes;
// SPDX-SnippetEnd
			UIDToFlagsMap		fFlagsMap;
			UIDSet				fSynchronizedUIDsSet;
			UIDToFlagsMap		fPendingFlagsMap;
			MessengerMap		fPendingBodies;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// UID to the folder that a mail rule named, for a message that is
			// not complete yet
			std::map<uint32, ino_t> fRuleTargets;
			// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// UID -> kDetachedKeep, kDetachedTrash or kDetachedMove, see
			// DetachMessage().
			UIDToFlagsMap		fDetachedUIDs;
			IMAP::MessageUIDList fTrashUIDs;
			// Those of fDetachedUIDs that go to the server's Trash when a
			// check finds that the server still has them.
			std::set<uint32>	fCheckTrash;
			// See TrashUID().
			std::map<uint32, uint32> fTrashedUIDs;
			uint32				fTrashUIDValidity;
			UIDFlagsList		fFlagUpdates;
			// The moves to another folder not done on the server yet, and
			// those read at the start that still have to be sent.
			std::map<uint32, PendingMove> fPendingMoves;
			PendingMoveList		fMoveReplays;
			std::vector<RestoredMessage> fRestored;

			void				_ReadMoves(BNode& node);
			void				_WriteMoves();
			UIDToRefMap::iterator _FindFile(const entry_ref& ref,
									ino_t node);
// SPDX-SnippetEnd
};


#endif	// IMAP_FOLDER_H
