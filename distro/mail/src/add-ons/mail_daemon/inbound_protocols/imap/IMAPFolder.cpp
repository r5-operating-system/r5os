/*
 * Copyright 2012-2016, Axel Dörfler, axeld@pinc-software.de.
 * Distributed under the terms of the MIT License.
 */


#include "IMAPFolder.h"

#include <set>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
// SPDX-SnippetEnd

#include <ByteOrder.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <DataIO.h>
#include <Entry.h>
// SPDX-SnippetEnd
#include <Debug.h>
#include <Directory.h>
#include <File.h>
#include <fs_attr.h>
#include <Messenger.h>
#include <Node.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <E-mail.h>
#include <FindDirectory.h>
#include <MailSettings.h>
#include <NodeInfo.h>
#include <Volume.h>
// SPDX-SnippetEnd
#include <Path.h>

#include <NodeMessage.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <mail_util.h>
// SPDX-SnippetEnd

#include "IMAPProtocol.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "MessageHeader.h"
// SPDX-SnippetEnd


static const char* kMailboxNameAttribute = "IMAP:mailbox";
static const char* kUIDValidityAttribute = "IMAP:uidvalidity";
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// The messages that were stored here, see StoredUIDs.h.
static const char* kStoredUIDsAttribute = "IMAP:stored";
// Not read anymore: the highest UID that was stored. The newest messages are
// fetched first, so it says nothing about the ones before it.
static const char* kLastUIDAttribute = "IMAP:lastuid";
// SPDX-SnippetEnd
static const char* kStateAttribute = "IMAP:state";
static const char* kFlagsAttribute = "IMAP:flags";
static const char* kUIDAttribute = "MAIL:unique_id";
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// UIDs whose file left the folder, with what is still to happen on the
// server. Without it, a restart takes such a UID for a message removed
// while mail_daemon did not run, and trashes it on the server.
static const char* kDetachedAttribute = "IMAP:detached";
static const uint32 kDetachedKeep = 0;
static const uint32 kDetachedTrash = 1;
// Moved to another folder of the account, the move not done on the server
// yet; the move is in kMovesAttribute (code review L6, Dec 2026).
static const uint32 kDetachedMove = 2;
static const char* kMovesAttribute = "IMAP:moves";
// The UIDs that messages of this folder got in the server's Trash, so that a
// restored one is found there again: the UIDVALIDITY of the Trash and the
// number of entries, then a UID of here and its UID there for each. Big
// endian, like IMAP:detached.
static const char* kTrashedAttribute = "IMAP:trashed";
// SPDX-SnippetEnd


class TemporaryFile : public BFile {
public:
	TemporaryFile(BFile& file)
		:
		fFile(file),
		fDeleteFile(false)
	{
	}

	~TemporaryFile()
	{
		if (fDeleteFile) {
			fFile.Unset();
			BEntry(fPath.Path()).Remove();
		}
	}

	status_t Init(const BPath& path, entry_ref& ref)
	{
		int32 tries = 53;
		while (true) {
			BString name("temp-mail-");
			name << system_time();

			fPath = path;
			fPath.Append(name.String());

			status_t status = fFile.SetTo(fPath.Path(),
				B_CREATE_FILE | B_FAIL_IF_EXISTS | B_READ_WRITE);
			if (status == B_FILE_EXISTS && tries-- > 0)
				continue;
			if (status != B_OK)
				return status;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// A message is only its owner's.
			fFile.SetPermissions(0600);
// SPDX-SnippetEnd
			fDeleteFile = true;
			return get_ref_for_path(fPath.Path(), &ref);
		}
	}

	void KeepFile()
	{
		fDeleteFile = false;
	}

private:
			BFile&				fFile;
			BPath				fPath;
			bool				fDeleteFile;
};


// #pragma mark -


IMAPFolder::IMAPFolder(IMAPProtocol& protocol, const BString& mailboxName,
	const entry_ref& ref)
	:
	BHandler(mailboxName.String()),
	fProtocol(protocol),
	fRef(ref),
	fMailboxName(mailboxName),
	fUIDValidity(UINT32_MAX),
	fListener(NULL),
	fFolderStateInitialized(false),
	fQuitFolderState(false)
{
	mutex_init(&fLock, "imap folder lock");
	mutex_init(&fFolderStateLock, "imap folder state lock");
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	fReadFolderStateThread = -1;
	fFolderStateRequested = 0;
	fStoredUIDsChanged = false;
	fStoredUIDsKnown = false;
	fFolderStateComplete = false;
	fTrashUIDValidity = 0;
// SPDX-SnippetEnd
}


IMAPFolder::~IMAPFolder()
{
	MutexLocker locker(fLock);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The thread that reads the folder may run also after the listener
	// went (SetListener(NULL)): it is waited for whenever it was started
	// (code review C1, Dec 2026).
	if (!fFolderStateInitialized && fReadFolderStateThread >= 0) {
// SPDX-SnippetEnd
		fQuitFolderState = true;
		locker.Unlock();
		wait_for_thread(fReadFolderStateThread, NULL);
	}
}


status_t
IMAPFolder::Init()
{
	// Initialize from folder attributes
	BNode node(&fRef);
	status_t status = node.InitCheck();
	if (status != B_OK)
		return status;

	node_ref nodeRef;
	status = node.GetNodeRef(&nodeRef);
	if (status != B_OK)
		return status;

	fNodeID = nodeRef.node;

	BString originalMailboxName;
	if (node.ReadAttrString(kMailboxNameAttribute, &originalMailboxName) == B_OK
		&& originalMailboxName != fMailboxName) {
		// TODO: mailbox name has changed
	}

	fUIDValidity = _ReadUInt32(node, kUIDValidityAttribute);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	_ReadStoredUIDs(node);
	_ReadDetached(node);
	_ReadTrashUIDs(node);
// SPDX-SnippetEnd

	attr_info info;
	status = node.GetAttrInfo(kStateAttribute, &info);
	if (status == B_OK) {
		struct entry {
			uint32	uid;
			uint32	flags;
		} _PACKED;
		struct entry* entries = (struct entry*)malloc(info.size);
		if (entries == NULL)
			return B_NO_MEMORY;

		ssize_t bytesRead = node.ReadAttr(kStateAttribute, B_RAW_TYPE, 0,
			entries, info.size);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		// The buffer is freed on every path (code review C7, Dec 2026).
		if (bytesRead != info.size) {
			free(entries);
			return B_BAD_DATA;
		}
// SPDX-SnippetEnd

		for (size_t i = 0; i < info.size / sizeof(entry); i++) {
			uint32 uid = B_BENDIAN_TO_HOST_INT32(entries[i].uid);
			uint32 flags = B_BENDIAN_TO_HOST_INT32(entries[i].flags);

			fFlagsMap.insert(std::make_pair(uid, flags));
		}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		free(entries);
// SPDX-SnippetEnd
	}

	return B_OK;
}


void
IMAPFolder::SetListener(FolderListener* listener)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// RemoveAllMailboxes() clears the listener, and a folder may get one
	// again: the folder is read once, by one thread (code review C1,
	// Dec 2026).
	fListener = listener;
	if (listener == NULL)
		return;
// SPDX-SnippetEnd

	// Initialize current state from actual folder
	// TODO: this should be done in another thread
	_InitializeFolderState();
}


void
IMAPFolder::SetUIDValidity(uint32 uidValidity)
{
	if (fUIDValidity == uidValidity)
		return;

	// TODO: delete all mails that have the same UID validity value we had
	fUIDValidity = uidValidity;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	{
		// The old UIDs mean nothing anymore.
		MutexLocker locker(fLock);
		if (!fDetachedUIDs.empty() || !fTrashUIDs.empty()
			|| !fPendingMoves.empty()) {
			fDetachedUIDs.clear();
			fTrashUIDs.clear();
			fPendingMoves.clear();
			fMoveReplays.clear();
			_WriteDetached();
			_WriteMoves();
		}
		fRestored.clear();
		// Every message is new under the new validity: it is fetched
		// again, and the files of the old validity are no
		// longer the server's messages. They stay as copies on the disk,
		// nothing deletes them on the server or here (code review L11,
		// Dec 2026).
		fStoredUIDs.Clear();
		fStoredUIDsKnown = true;
		_WriteStoredUIDs();
		if (!fTrashedUIDs.empty()) {
			fTrashedUIDs.clear();
			_WriteTrashUIDs();
		}
		fCheckTrash.clear();
		fNodes.clear();
		fRefMap.clear();
		fFlagsMap.clear();
		fPendingFlagsMap.clear();
		fSynchronizedUIDsSet.clear();
		fFlagUpdates.clear();
	}

	BNode node(&fRef);
	_WriteUInt32(node, kLastUIDAttribute, 0);
// SPDX-SnippetEnd
	_WriteUInt32(node, kUIDValidityAttribute, uidValidity);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	The person marked the message read or unread here: its flags with
	\Seen as \a read says, which go to the server. The folder keeps them
	as the last ones, so the next check does not take the server's old
	\Seen for a change on both sides (code review W1, Dec 2026).
	Returns false when nothing changes.
*/
bool
IMAPFolder::SetMessageSeen(uint32 uid, bool read, uint32& flags)
{
	entry_ref ref;
	{
		MutexLocker locker(fLock);
		if (_GetMessageEntryRef(uid, ref) != B_OK)
			return false;
		UIDToFlagsMap::iterator found = fFlagsMap.find(uid);
		uint32 previous = found != fFlagsMap.end() ? found->second : 0;
		flags = read ? previous | IMAP::kSeen : previous & ~IMAP::kSeen;
		if (flags == previous)
			return false;
		fFlagsMap[uid] = flags;
	}
	BNode node(&ref);
	if (node.InitCheck() == B_OK)
		_WriteFlags(node, flags);
	return true;
}
// SPDX-SnippetEnd


status_t
IMAPFolder::GetMessageEntryRef(uint32 uid, entry_ref& ref)
{
	MutexLocker locker(fLock);
	return _GetMessageEntryRef(uid, ref);
}


status_t
IMAPFolder::GetMessageUID(const entry_ref& ref, uint32& uid) const
{
	BNode node(&ref);
	status_t status = node.InitCheck();
	if (status != B_OK)
		return status;

	uid = _ReadUniqueID(node);
	if (uid == 0)
		return B_ENTRY_NOT_FOUND;

	return B_OK;
}


uint32
IMAPFolder::MessageFlags(uint32 uid)
{
	MutexLocker locker(fLock);
	UIDToFlagsMap::const_iterator found = fFlagsMap.find(uid);
	if (found == fFlagsMap.end())
		return 0;

	return found->second;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
bool
IMAPFolder::NeedsMessage(uint32 uid)
{
	_WaitForFolderState();

	MutexLocker locker(fLock);
	// Not all files could be read, and there is no list: the message may be
	// here. After a restart the files are read again.
	if (!fStoredUIDsKnown)
		return false;
	return !fStoredUIDs.Contains(uid) && fRefMap.find(uid) == fRefMap.end()
		&& fDetachedUIDs.find(uid) == fDetachedUIDs.end();
}


void
IMAPFolder::WriteStoredUIDs()
{
	MutexLocker locker(fLock);
	if (fStoredUIDsChanged)
		_WriteStoredUIDs();
}
// SPDX-SnippetEnd


/*!	Synchronizes the message flags/state from the server with the local
	one.
*/
void
IMAPFolder::SyncMessageFlags(uint32 uid, uint32 mailboxFlags)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	entry_ref ref;
	BNode node;

	{
		// The check and the lookup under one lock: a file that the node
		// monitor detaches in between would otherwise count as removed
		// and be trashed on the server.
		MutexLocker locker(fLock);
		if (fDetachedUIDs.find(uid) != fDetachedUIDs.end()) {
			// Moved or trashed here; the move on the server is queued or
			// done, or the server keeps it. Or it is sent now: the person
			// deleted it while mail_daemon did not run, or it failed before.
			if (fCheckTrash.erase(uid) > 0)
				fTrashUIDs.push_back(uid);
			return;
		}

		status_t status = _GetMessageEntryRef(uid, ref);
		if (status == B_ENTRY_NOT_FOUND) {
			// The message does not exist anymore locally. A file that left
			// the folder while mail_daemon ran is in fDetachedUIDs, also
			// after a restart. A message that was never stored here has no
			// file either: it stays on the server, whatever the reason. And
			// when not all files could be read, the file may be there.
			if (!fFolderStateComplete || !fStoredUIDs.Contains(uid))
				return;
			// One that the person deleted is in fDetachedUIDs too
			// (_FindMissing(); owner, 24 Dec 2026). Any other one is fetched
			// again by the next check.
			if (fStoredUIDs.Remove(uid))
				fStoredUIDsChanged = true;
			return;
		}
		if (status == B_TIMED_OUT) {
			// We don't know the message state yet
			fPendingFlagsMap.insert(std::make_pair(uid, mailboxFlags));
		}
		if (status != B_OK)
			return;

		// The server has it, also when the file cannot be opened now:
		// MessageEntriesFetched() does not remove it.
		fSynchronizedUIDsSet.insert(uid);
	}

	if (node.SetTo(&ref) != B_OK)
		return;
// SPDX-SnippetEnd

	uint32 previousFlags = MessageFlags(uid);
	uint32 currentFlags = previousFlags;
	if (_MailToIMAPFlags(node, currentFlags) != B_OK)
		return;

	// Compare flags to previous/current flags, and update either the
	// message on the server, or the message locally (or even both)

	uint32 nextFlags = mailboxFlags;
	_TestMessageFlags(previousFlags, mailboxFlags, currentFlags,
		IMAP::kSeen, nextFlags);
	_TestMessageFlags(previousFlags, mailboxFlags, currentFlags,
		IMAP::kAnswered, nextFlags);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The flag too: before, a flag set or cleared here never reached the
	// server, and the next check put the old state back.
	_TestMessageFlags(previousFlags, mailboxFlags, currentFlags,
		IMAP::kFlagged, nextFlags);
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (nextFlags != previousFlags) {
		_WriteFlags(node, nextFlags);
		// Also when only the server changes: otherwise the next check
		// takes the old flags as the last ones, sees a change on both
		// sides and sets the flag again (an unflag or "unread" came back).
		MutexLocker locker(fLock);
		fFlagsMap[uid] = nextFlags;
	}

	// A reply to a flagged message wrote "Replied" over "Starred"; the
	// flag stays (docs/design/MAIL.md), so the status shows it again.
	BString mailStatus;
	node.ReadAttrString(B_MAIL_ATTR_STATUS, &mailStatus);
	bool flagHidden = (nextFlags & IMAP::kFlagged) != 0
		&& mailStatus != "Starred";

	if (currentFlags != nextFlags || flagHidden) {
// SPDX-SnippetEnd
		// Update mail message attributes
		BMessage attributes;
		_IMAPToMailFlags(nextFlags, attributes);
		node << attributes;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		// The node monitor erases from this map on the looper thread.
		MutexLocker locker(fLock);
		fFlagsMap[uid] = nextFlags;
// SPDX-SnippetEnd
	}
	if (mailboxFlags != nextFlags) {
		// Update server flags
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		// Sent by the worker that checks this folder (TakeServerChanges()).
		MutexLocker locker(fLock);
		fFlagUpdates.push_back(std::make_pair(uid, nextFlags));
// SPDX-SnippetEnd
	}
}


void
IMAPFolder::MessageEntriesFetched()
{
	_WaitForFolderState();

	// Synchronize all pending flags first
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	UIDToFlagsMap pendingFlags;
	{
		MutexLocker locker(fLock);
		pendingFlags.swap(fPendingFlagsMap);
	}
	UIDToFlagsMap::const_iterator pendingIterator = pendingFlags.begin();
	for (; pendingIterator != pendingFlags.end(); pendingIterator++)
		SyncMessageFlags(pendingIterator->first, pendingIterator->second);
// SPDX-SnippetEnd

	// Delete all local messages that are no longer found on the server

	MutexLocker locker(fLock);
	UIDSet deleteUIDs;
	UIDToRefMap::const_iterator iterator = fRefMap.begin();
	for (; iterator != fRefMap.end(); iterator++) {
		uint32 uid = iterator->first;
		if (fSynchronizedUIDsSet.find(uid) == fSynchronizedUIDsSet.end())
			deleteUIDs.insert(uid);
	}

	fSynchronizedUIDsSet.clear();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Not all files could be read: nothing is removed on that ground.
	if (!fFolderStateComplete)
		return;

	// Removed here, but not by the person: should the server list one of them
	// again, it is fetched again. Written first, so that a stop in between
	// does not leave them in the list without a file.
	UIDSet::const_iterator removed = deleteUIDs.begin();
	for (; removed != deleteUIDs.end(); removed++) {
		if (fStoredUIDs.Remove(*removed))
			fStoredUIDsChanged = true;
	}
	if (fStoredUIDsChanged)
		_WriteStoredUIDs();
// SPDX-SnippetEnd
	locker.Unlock();

	UIDSet::const_iterator deleteIterator = deleteUIDs.begin();
	for (; deleteIterator != deleteUIDs.end(); deleteIterator++)
		_DeleteLocalMessage(*deleteIterator);
}


/*!	Stores the given \a stream into a temporary file using the provided
	BFile object. A new file will be created, and the \a ref object will
	point to it. The file will remain open when this method exits without
	an error.

	\a length will reflect how many bytes are left to read in case there
	was an error.
*/
status_t
IMAPFolder::StoreMessage(uint32 fetchFlags, BDataIO& stream,
	size_t& length, entry_ref& ref, BFile& file)
{
	BPath path;
	status_t status = path.SetTo(&fRef);
	if (status != B_OK)
		return status;

	TemporaryFile temporaryFile(file);
	status = temporaryFile.Init(path, ref);
	if (status != B_OK)
		return status;

	status = _WriteStream(file, stream, length);
	if (status == B_OK)
		temporaryFile.KeepFile();

	return status;
}


/*!	Writes UID, and flags to the message, and notifies the protocol that a
	message has been fetched. This method also closes the \a file passed in.
	When it cannot be stored, or the folder got the message in another way by
	now (AdoptMessage()), the file is removed, and \a ref is empty.
*/
void
IMAPFolder::MessageStored(entry_ref& ref, BFile& file, uint32 fetchFlags,
	uint32 uid, uint32 flags)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	status_t status = _WriteUniqueIDValidity(file);
	if (status == B_OK)
		status = _WriteUniqueID(file, uid);
	if (status == B_OK)
		status = _WriteMailboxName(file);
	if (status != B_OK) {
		// Without them, a full disk for example, the file is not this
		// message after a restart. A later check fetches it again.
		fprintf(stderr, "IMAP: Could not store message %" B_PRIu32 " of %s: "
			"%s\n", uid, fMailboxName.String(), strerror(status));
		file.Unset();
		BEntry(&ref).Remove();
		ref = entry_ref();
		return;
	}
// SPDX-SnippetEnd
	if ((fetchFlags & IMAP::kFetchFlags) != 0)
		_WriteFlags(file, flags);

	BMessage attributes;
	_IMAPToMailFlags(flags, attributes);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	entry_ref storedRef = ref;
	node_ref nodeRef;
	file.GetNodeRef(&nodeRef);
	BMailFilterAction action = fProtocol.MessageStored(*this, ref, file,
		fetchFlags, attributes);
// SPDX-SnippetEnd
	file.Unset();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The mail kit gives the file its name, and returns that name also when
	// the rename failed, with a full disk for example. And a rule that moves
	// the message gives another folder, while the file stays in this one.
	bool exists = BEntry(&ref).Exists();
	const ino_t ruleTarget = ref.directory;
	if (!exists) {
		entry_ref renamedRef(storedRef.device, storedRef.directory, ref.name);
		if (BEntry(&storedRef).Exists())
			ref = storedRef;
		else if (BEntry(&renamedRef).Exists())
			ref = renamedRef;
		else
			ref = entry_ref();
		exists = ref.name != NULL;
	}

	{
		// The node monitor walks and erases this map on the looper thread.
		MutexLocker locker(fLock);
		if (exists && !fRefMap.insert(std::make_pair(uid, ref)).second) {
			// Another worker moved the message here while this one fetched
			// it (AdoptMessage()): one file is enough.
			locker.Unlock();
			BEntry(&ref).Remove();
			ref = entry_ref();
			return;
		}
		if (exists)
			fNodes[uid] = nodeRef.node;
		else if (action == B_DELETE_MAIL_ACTION) {
			// A rule of the person deleted it.
			_SetDeleted(uid);
			_WriteDetached();
		} else {
			// Moved away before the folder had its name. The next check
			// fetches it again.
			return;
		}
		if (fStoredUIDs.Add(uid))
			fStoredUIDsChanged = true;
		// A check that is under way may have listed it before it came in.
		fSynchronizedUIDsSet.insert(uid);

		// BodyStored() moves it, when the message is complete.
		if (exists && action == B_MOVE_MAIL_ACTION
			&& ruleTarget != storedRef.directory) {
			fRuleTargets[uid] = ruleTarget;
		}
	}

	// A rule marked it as read: the server has to know.
	if (exists && (flags & IMAP::kSeen) == 0
		&& attributes.GetInt32(B_MAIL_ATTR_READ, B_UNREAD) == B_READ) {
		{
			MutexLocker locker(fLock);
			fFlagsMap[uid] = flags;
		}
		fProtocol.MarkMessageAsRead(ref, B_READ);
	}
// SPDX-SnippetEnd
}


/*!	Pushes the refs for the pending bodies to the pending bodies list.
	This allows to prevent retrieving bodies more than once.
*/
void
IMAPFolder::RegisterPendingBodies(IMAP::MessageUIDList& uids,
	const BMessenger* replyTo)
{
	MutexLocker locker(fLock);

	MessengerList messengers;
	if (replyTo != NULL)
		messengers.push_back(*replyTo);

	IMAP::MessageUIDList::const_iterator iterator = uids.begin();
	for (; iterator != uids.end(); iterator++) {
		if (replyTo != NULL) {
			fPendingBodies[*iterator].push_back(*replyTo);
		} else {
			// Note: GCC 13 or later warns about the unused result of the statement below.
			//       This code should be reviewed as part of #18478.
			#if __GNUC__ >= 13
			#  pragma GCC diagnostic push
			#  pragma GCC diagnostic warning "-Wunused-result"
			#endif
			fPendingBodies[*iterator].begin();
			#if __GNUC__ >= 13
			#  pragma GCC diagnostic pop
			#endif
		}
	}
}


/*!	Appends the given \a stream as body to the message file for the
	specified unique ID. The file will remain open when this method exits
	without an error.

	\a length will reflect how many bytes are left to read in case there
	were an error.
*/
status_t
IMAPFolder::StoreBody(uint32 uid, BDataIO& stream, size_t& length,
	entry_ref& ref, BFile& file)
{
	status_t status = GetMessageEntryRef(uid, ref);
	if (status != B_OK)
		return status;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	status = file.SetTo(&ref, B_READ_WRITE);
	if (status == B_OK)
		status = _RemoveBody(file);
	if (status != B_OK)
		return status;
// SPDX-SnippetEnd

	BPath path(&ref);
	printf("IMAP: write body to %s\n", path.Path());

	return _WriteStream(file, stream, length);
}


/*!	Notifies the protocol that a body has been fetched.
	This method also closes the \a file passed in.
*/
void
IMAPFolder::BodyStored(entry_ref& ref, BFile& file, uint32 uid)
{
	BMessage attributes;
	fProtocol.MessageStored(*this, ref, file, IMAP::kFetchBody, attributes);
	file.Unset();

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A rule of the person names another folder. From here on it is as if the
	// person moved the message there.
	ino_t target = -1;
	{
		MutexLocker locker(fLock);
		std::map<uint32, ino_t>::iterator found = fRuleTargets.find(uid);
		if (found != fRuleTargets.end()) {
			target = found->second;
			fRuleTargets.erase(found);
		}
	}
	if (target >= 0) {
		status_t status = move_mail(ref, target);
		if (status != B_OK) {
			fprintf(stderr, "IMAP: Could not move %s: %s\n", ref.name,
				strerror(status));
		}
	}
	// SPDX-SnippetEnd

	_NotifyStoredBody(ref, uid, B_OK);
}


void
IMAPFolder::StoringBodyFailed(const entry_ref& ref, uint32 uid, status_t error)
{
	_NotifyStoredBody(ref, uid, error);
}


void
IMAPFolder::DeleteMessage(uint32 uid)
{
	// TODO: move message to trash (server side)

	_DeleteLocalMessage(uid);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	The message file \a ref left this folder (moved or removed). Its
	UID is taken out of the folder state, so a check neither fetches it
	again nor acts on it, and returned in \a uid.
*/
status_t
IMAPFolder::DetachMessage(const entry_ref& ref, ino_t node, uint32& uid,
	bool trash)
{
	MutexLocker locker(fLock);
	UIDToRefMap::iterator found = _FindFile(ref, node);
	if (found == fRefMap.end())
		return B_ENTRY_NOT_FOUND;

	uid = found->first;
	fRefMap.erase(found);
	fNodes.erase(uid);
	fFlagsMap.erase(uid);
	_Detach(uid, trash);
	return B_OK;
}


status_t
IMAPFolder::DetachMessageForMove(const entry_ref& ref, ino_t node,
	uint32& uid, const BString& target, const entry_ref& movedRef)
{
	MutexLocker locker(fLock);
	UIDToRefMap::iterator found = _FindFile(ref, node);
	if (found == fRefMap.end())
		return B_ENTRY_NOT_FOUND;

	uid = found->first;
	fRefMap.erase(found);
	fNodes.erase(uid);
	fFlagsMap.erase(uid);
	PendingMove move;
	move.uid = uid;
	move.target = target;
	move.movedRef = movedRef;
	fPendingMoves[uid] = move;
	_WriteMoves();
	fDetachedUIDs[uid] = kDetachedMove;
	_WriteDetached();
	return B_OK;
}


void
IMAPFolder::TakeMoveReplays(PendingMoveList& moves)
{
	MutexLocker locker(fLock);
	moves.swap(fMoveReplays);
	fMoveReplays.clear();
}


/*!	Only the file that the node monitor named is looked at. Another file that
	is not where the folder knows it may have been renamed or moved, and the
	message about that is still to come. mail_daemon's own removals take the
	UID out first, so they are not found here.
*/
status_t
IMAPFolder::FindRemoved(const entry_ref& ref, ino_t node, uint32& uid)
{
	MutexLocker locker(fLock);
	UIDToRefMap::iterator found = _FindFile(ref, node);
	if (found == fRefMap.end())
		return B_ENTRY_NOT_FOUND;
	uid = found->first;

	BNode other(&ref);
	node_ref nodeRef;
	if (other.InitCheck() != B_OK || other.GetNodeRef(&nodeRef) != B_OK)
		return B_OK;
	if (nodeRef.node == node)
		return B_ENTRY_NOT_FOUND;

	// There is another file with this name.
	if (IsMessage(ref, uid)) {
		// A program wrote the message anew, with its attributes.
		fNodes[uid] = nodeRef.node;
		return B_ENTRY_NOT_FOUND;
	}
	if (_ReadUniqueID(other) != 0)
		return B_OK;

	// Written anew without them. The person deleted nothing: the server keeps
	// the message, and the next check fetches it.
	fRefMap.erase(found);
	fNodes.erase(uid);
	fFlagsMap.erase(uid);
	if (fStoredUIDs.Remove(uid))
		_WriteStoredUIDs();
	return B_ENTRY_NOT_FOUND;
}


//!	Call with fLock held.
IMAPFolder::UIDToRefMap::iterator
IMAPFolder::_FindFile(const entry_ref& ref, ino_t node)
{
	UIDToRefMap::iterator iterator = fRefMap.begin();
	for (; iterator != fRefMap.end(); iterator++) {
		if (iterator->second != ref)
			continue;
		std::map<uint32, ino_t>::const_iterator found
			= fNodes.find(iterator->first);
		if (found != fNodes.end() && found->second == node)
			break;
	}
	return iterator;
}


/*!	mail_daemon runs as one person. A file or folder of someone else is
	never followed or changed, even when it shows up in a watched folder.
*/
/*static*/ bool
IMAPFolder::IsOwn(const entry_ref& ref)
{
	BNode node(&ref);
	struct stat stat;
	return node.InitCheck() == B_OK && node.GetStat(&stat) == B_OK
		&& stat.st_uid == geteuid();
}


void
IMAPFolder::MessageRenamed(const entry_ref& from, const entry_ref& to,
	ino_t node)
{
	MutexLocker locker(fLock);
	for (size_t r = 0; r < fRestored.size(); r++) {
		if (fRestored[r].ref == from)
			fRestored[r].ref = to;
	}
	UIDToRefMap::iterator found = _FindFile(from, node);
	if (found != fRefMap.end())
		found->second = to;
}


/*!	The move on the server is done. The UID stays detached, also after a
	restart: without MOVE and UIDPLUS the server may still list it, marked
	deleted, and it must not go to the Trash a second time.
*/
void
IMAPFolder::MoveDone(uint32 uid)
{
	MutexLocker locker(fLock);
	if (fPendingMoves.erase(uid) > 0)
		_WriteMoves();
	UIDToFlagsMap::iterator found = fDetachedUIDs.find(uid);
	if (found == fDetachedUIDs.end() || found->second == kDetachedKeep)
		return;

	found->second = kDetachedKeep;
	_WriteDetached();
}


/*!	Asked right before the message is moved. A message that was restored in
	the meantime does not go to the Trash anymore, also not one that was
	restored before mail_daemon started: the folder is read first.
*/
bool
IMAPFolder::WantsTrash(uint32 uid)
{
	_WaitForFolderState();

	MutexLocker locker(fLock);
	UIDToFlagsMap::const_iterator found = fDetachedUIDs.find(uid);
	return found != fDetachedUIDs.end() && found->second == kDetachedTrash;
}


void
IMAPFolder::SetTrashUID(uint32 uid, uint32 uidValidity, uint32 trashUID)
{
	MutexLocker locker(fLock);
	if (fTrashUIDValidity != uidValidity) {
		// The server's Trash was made again: the UIDs before are gone.
		fTrashedUIDs.clear();
		fTrashUIDValidity = uidValidity;
	}
	fTrashedUIDs[uid] = trashUID;
	_WriteTrashUIDs();
}


uint32
IMAPFolder::TrashUID(uint32 uid, uint32& uidValidity)
{
	MutexLocker locker(fLock);
	uidValidity = fTrashUIDValidity;
	std::map<uint32, uint32>::const_iterator found = fTrashedUIDs.find(uid);
	return found != fTrashedUIDs.end() ? found->second : 0;
}


// A larger message is not sent to the server: many take 25 to 50 MB.
static const off_t kMaxSendSize = 64 * 1024 * 1024;


/*!	Whether all of the message in \a node was downloaded. While its text is
	not here, or only a part of it, it has the type of a partial message.
*/
static bool
is_complete(BNode& node)
{
	char type[B_MIME_TYPE_LENGTH];
	return BNodeInfo(&node).GetType(type) == B_OK
		&& strcasecmp(type, B_MAIL_TYPE) == 0;
}


bool
IMAPFolder::IsMessage(const entry_ref& ref, uint32 uid) const
{
	BNode node(&ref);
	if (!IsOwn(ref) || uid == 0 || _ReadUniqueID(node) != uid
		|| _ReadUniqueIDValidity(node) != fUIDValidity)
		return false;

	status_t status;
	return _Origin(node, status) != kNotFromHere && status == B_OK;
}


/*static*/ void
IMAPFolder::KeepAsCopy(const entry_ref& ref, uint32 uid)
{
	BNode node(&ref);
	BString string;
	if (!IsOwn(ref) || node.ReadAttrString(kUIDAttribute, &string) != B_OK
		|| strtoul(string.String(), NULL, 0) != uid)
		return;

	node.RemoveAttr(kUIDValidityAttribute);
	node.RemoveAttr(kUIDAttribute);
	node.RemoveAttr(kMailboxNameAttribute);
}


/*!	Gives the message file \a ref, moved into this folder, the UID that the
	message got here (COPYUID, RFC 4315). A file without all of the text is
	left alone, unless \a partial: fetching it was up to the folder it came
	from.
*/
bool
IMAPFolder::AdoptMessage(const entry_ref& ref, uint32 uidValidity,
	uint32 uid, bool partial)
{
	BFile file(&ref, B_READ_WRITE);
	if (ref.device != fRef.device || ref.directory != fNodeID
		|| file.InitCheck() != B_OK || (!partial && !is_complete(file)))
		return false;
	uint32 flags = _ReadFlags(file);

	MutexLocker locker(fLock);
	if (uidValidity != fUIDValidity)
		return false;
	UIDToRefMap::const_iterator found = fRefMap.find(uid);
	if (found != fRefMap.end()) {
		// The same file: this was done before.
		return found->second == ref && _ReadUniqueID(file) == uid;
	}

	// The name goes last: until then the UID is not taken for one of here,
	// also when the computer stops in between.
	if (_WriteUniqueID(file, uid) < B_OK
		|| _WriteUniqueIDValidity(file) != B_OK
		|| _WriteMailboxName(file) < B_OK)
		return false;

	// The file is this message now, and no longer another one that the
	// folder had it for: with that one gone, the file would go too.
	UIDToRefMap::iterator iterator = fRefMap.begin();
	while (iterator != fRefMap.end()) {
		UIDToRefMap::iterator current = iterator++;
		if (current->second != ref)
			continue;
		uint32 other = current->first;
		fRefMap.erase(current);
		fNodes.erase(other);
		fFlagsMap.erase(other);
		_Detach(other, false);
	}

	node_ref nodeRef;
	file.GetNodeRef(&nodeRef);
	fRefMap[uid] = ref;
	fNodes[uid] = nodeRef.node;
	fFlagsMap[uid] = flags;
	fCheckTrash.erase(uid);
	if (fStoredUIDs.Add(uid))
		_WriteStoredUIDs();
	// A check that is under way may have asked the server before the move.
	fSynchronizedUIDsSet.insert(uid);
	if (fDetachedUIDs.erase(uid) > 0)
		_WriteDetached();
	return true;
}


/*!	Remembers that the message file \a ref came back to this folder. Its UID
	stays detached, or is from now on: the server moved the message to its
	Trash. When that did not happen yet, it is called off.
*/
bool
IMAPFolder::AddRestored(const entry_ref& ref)
{
	BNode node(&ref);
	if (node.InitCheck() != B_OK)
		return false;

	RestoredMessage message;
	message.ref = ref;
	message.uid = _ReadUniqueID(node);
	message.uidValidity = _ReadUniqueIDValidity(node);
	status_t status;
	Origin origin = _Origin(node, status);

	MutexLocker locker(fLock);
	if (message.uid == 0 || message.uidValidity != fUIDValidity
		|| status != B_OK || origin == kNotFromHere
		|| fRefMap.find(message.uid) != fRefMap.end())
		return false;
	UIDToFlagsMap::const_iterator detached = fDetachedUIDs.find(message.uid);
	if (detached == fDetachedUIDs.end() && origin != kFromHere)
		return false;
	if (detached == fDetachedUIDs.end() || detached->second == kDetachedTrash)
		_Detach(message.uid, false);
	_AddRestored(message);
	return true;
}


/*!	A file is in the list once: the folder is read while files come in, and
	a message can be thrown away and restored again before the server is
	asked. Call with fLock held.
*/
void
IMAPFolder::_AddRestored(const RestoredMessage& message)
{
	for (size_t i = 0; i < fRestored.size(); i++) {
		if (fRestored[i].uid != message.uid)
			continue;
		// The same message under another name, or a copy that the person
		// made: one of them is enough.
		if (!BEntry(&fRestored[i].ref).Exists())
			fRestored[i].ref = message.ref;
		return;
	}
	fRestored.push_back(message);
}


bool
IMAPFolder::HasRestored()
{
	MutexLocker locker(fLock);
	return !fRestored.empty();
}


bool
IMAPFolder::TakeRestored(RestoredMessage& message)
{
	MutexLocker locker(fLock);
	if (fRestored.empty())
		return false;
	message = fRestored.front();
	fRestored.erase(fRestored.begin());
	return true;
}


//!	The connection was lost: \a message is for the next check.
void
IMAPFolder::ReturnRestored(const RestoredMessage& message)
{
	MutexLocker locker(fLock);
	if (message.uidValidity == fUIDValidity)
		_AddRestored(message);
}


bool
IMAPFolder::HasFile(uint32 uid)
{
	_WaitForFolderState();

	entry_ref ref;
	return GetMessageEntryRef(uid, ref) == B_OK;
}


/*static*/ status_t
IMAPFolder::ReadMessage(const entry_ref& ref, char*& data, size_t& size)
{
	BFile file(&ref, B_READ_ONLY);
	off_t fileSize;
	status_t status = file.InitCheck();
	if (status == B_OK)
		status = file.GetSize(&fileSize);
	if (status != B_OK)
		return status;
	if (!is_complete(file))
		return B_ENTRY_NOT_FOUND;
	if (fileSize > kMaxSendSize)
		return B_NOT_ALLOWED;

	char* raw = (char*)malloc(fileSize);
	if (raw == NULL)
		return B_NO_MEMORY;
	status = file.ReadAtExactly(0, raw, fileSize);
	if (status == B_OK) {
		size = IMAP::with_crlf(raw, fileSize, NULL);
		data = (char*)malloc(size);
		if (data != NULL)
			IMAP::with_crlf(raw, fileSize, data);
		else
			status = B_NO_MEMORY;
	}
	free(raw);
	return status;
}


/*static*/ BString
IMAPFolder::MessageID(const entry_ref& ref)
{
	BString messageID;
	BFile file(&ref, B_READ_ONLY);
	// 256 KiB holds any real header, as in HaikuMailFormatFilter.
	static const size_t kMaxHeaderSize = 256 * 1024;
	char* buffer = (char*)malloc(kMaxHeaderSize);
	if (buffer == NULL)
		return messageID;
	ssize_t bytesRead = file.ReadAt(0, buffer, kMaxHeaderSize);
	size_t length = bytesRead > 0
		? IMAP::header_length(buffer, bytesRead) : 0;
	// RFC 5322: a line has at most 998 characters.
	char id[1000];
	if (IMAP::find_message_id(buffer, length, id, sizeof(id)))
		messageID = id;
	free(buffer);
	return messageID;
}


uint32
IMAPFolder::StoredFlags(const entry_ref& ref) const
{
	BNode node(&ref);
	return _ReadFlags(node);
}


/*!	The move to the server's Trash failed: the next check that finds the
	message on the server tries again, also after a restart. That the person
	deleted it stays known.
*/
void
IMAPFolder::MoveFailed(uint32 uid)
{
	MutexLocker locker(fLock);
	UIDToFlagsMap::const_iterator found = fDetachedUIDs.find(uid);
	if (found != fDetachedUIDs.end() && found->second == kDetachedTrash)
		fCheckTrash.insert(uid);
}


/*!	The move to another folder failed on the server: the file goes back
	to this folder, so the computer shows what the server has.
*/
void
IMAPFolder::RestoreMessage(uint32 uid, const entry_ref& movedRef)
{
	BEntry entry(&movedRef);
	BDirectory directory(&fRef);
	entry_ref ref;
	if (!IsMessage(movedRef, uid) || entry.MoveTo(&directory) != B_OK
		|| entry.GetRef(&ref) != B_OK) {
		// The file stays where the person put it, and the server keeps
		// the message. The UID stays detached: as a missing file it would
		// go to the server's Trash.
		MutexLocker locker(fLock);
		if (fPendingMoves.erase(uid) > 0)
			_WriteMoves();
		_Detach(uid, false);
		return;
	}

	BNode node(&ref);
	uint32 flags = _ReadFlags(node);
	node_ref nodeRef;
	node.GetNodeRef(&nodeRef);

	MutexLocker locker(fLock);
	fRefMap[uid] = ref;
	fNodes[uid] = nodeRef.node;
	fFlagsMap[uid] = flags;
	// A check that is under way may have listed it while it was away, and
	// would remove the file at its end.
	fSynchronizedUIDsSet.insert(uid);
	if (fPendingMoves.erase(uid) > 0)
		_WriteMoves();
	if (fDetachedUIDs.erase(uid) > 0)
		_WriteDetached();
}


void
IMAPFolder::TakeServerChanges(IMAP::MessageUIDList& trashUIDs,
	UIDFlagsList& flagUpdates)
{
	MutexLocker locker(fLock);
	trashUIDs.swap(fTrashUIDs);
	flagUpdates.swap(fFlagUpdates);
	fTrashUIDs.clear();
	fFlagUpdates.clear();
}
// SPDX-SnippetEnd


void
IMAPFolder::MessageReceived(BMessage* message)
{
	switch (message->what) {
		default:
			BHandler::MessageReceived(message);
			break;
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	A folder can be asked before a check gets to it, which sets the
	listener: then the folder is read now. Without this, it was waited for
	forever.
*/
void
IMAPFolder::_WaitForFolderState()
{
	_InitializeFolderState();
	while (true) {
		{
			MutexLocker locker(fFolderStateLock);
			if (fFolderStateInitialized)
				return;
		}
		snooze(1000);
	}
}


//!	Reads the folder in a thread of its own, once.
void
IMAPFolder::_InitializeFolderState()
{
	if (atomic_test_and_set(&fFolderStateRequested, 1, 0) != 0)
		return;

	mutex_lock(&fFolderStateLock);

	fReadFolderStateThread = spawn_thread(&IMAPFolder::_ReadFolderState,
		"IMAP folder state", B_NORMAL_PRIORITY, this);
	if (fReadFolderStateThread >= 0)
		resume_thread(fReadFolderStateThread);
	else
		_ReadFolderState();
}
// SPDX-SnippetEnd


void
IMAPFolder::_ReadFolderState()
{
	BDirectory directory(&fRef);
	BEntry entry;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Every error is remembered: a file that was not read is not a file that
	// was deleted.
	status_t error = B_OK;
	// Files that do not say for certain that they are from here, with their
	// node and flags. One that does goes first.
	struct UncertainFile {
		RestoredMessage	message;
		ino_t			node;
		uint32			flags;
	};
	std::vector<UncertainFile> uncertain;
	bool storedUIDsKnown;
	{
		MutexLocker locker(fLock);
		storedUIDsKnown = fStoredUIDsKnown;
	}
	while (true) {
		status_t status = directory.GetNextEntry(&entry);
		if (status == B_ENTRY_NOT_FOUND)
			break;
		if (status != B_OK) {
			error = status;
			break;
		}

		entry_ref ref;
		BNode node;
		struct stat stat;
		status = entry.GetStat(&stat);
		if (status == B_OK && !S_ISREG(stat.st_mode))
			continue;
		if (status == B_OK)
			status = entry.GetRef(&ref);
		if (status == B_OK) {
			status = node.SetTo(&entry);
			// A file of someone else is never one of these messages.
			if (status != B_OK && stat.st_uid != geteuid())
				continue;
		}

		uint32 uidValidity = 0;
		if (status == B_OK) {
			ssize_t bytesRead = node.ReadAttr(kUIDValidityAttribute,
				B_UINT32_TYPE, 0, &uidValidity, sizeof(uint32));
			if (bytesRead == B_ENTRY_NOT_FOUND)
				continue;
			if (bytesRead != (ssize_t)sizeof(uint32))
				status = bytesRead < 0 ? bytesRead : B_IO_ERROR;
		}
		if (status == B_OK && uidValidity != fUIDValidity) {
			// TODO: add file to mailbox
			continue;
		}
		Origin origin = kNotFromHere;
		if (status == B_OK) {
			origin = _Origin(node, status);
			if (status == B_OK && origin == kNotFromHere)
				continue;
		}
		BString uidString;
		if (status == B_OK) {
			status = node.ReadAttrString(kUIDAttribute, &uidString);
			if (status == B_ENTRY_NOT_FOUND)
				continue;
		}
		if (status != B_OK) {
			error = status;
			continue;
		}
		uint32 uid = strtoul(uidString.String(), NULL, 0);
		uint32 flags = _ReadFlags(node);
		// Messages fetched before were 0644; only the owner reads
		// them now.
		mode_t permissions;
		if (node.GetPermissions(&permissions) == B_OK
			&& (permissions & 077) != 0)
			node.SetPermissions(permissions & 0700);

		MutexLocker locker(fLock);
		// The state lock is given back on this way out too (code review
		// C2, Dec 2026).
		if (fQuitFolderState) {
			mutex_unlock(&fFolderStateLock);
			return;
		}
		// The server gave the folder new UIDs in the meantime.
		if (uidValidity != fUIDValidity)
			continue;
		RestoredMessage message;
		message.ref = ref;
		message.uid = uid;
		message.uidValidity = uidValidity;
		if (origin != kFromHere) {
			UncertainFile file;
			file.message = message;
			file.node = stat.st_ino;
			file.flags = flags;
			uncertain.push_back(file);
			continue;
		}
		_AddFile(message, stat.st_ino, flags);

//		// TODO: make sure a listener exists at this point!
//		std::set<uint32>::iterator found = lastUIDs.find(uid);
//		if (found != lastUIDs.end()) {
//			// The message is still around
//			lastUIDs.erase(found);
//
//			uint32 flagsFound = MessageFlags(uid);
//			if (flagsFound != flags) {
//				// Its flags have changed locally, and need to be updated
//				fListener->MessageFlagsChanged(_Token(uid), ref,
//					flagsFound, flags);
//			}
//		} else {
//			// This is a new message
//			// TODO: the token must be the originating token!
//			uid = fListener->MessageAdded(_Token(uid), ref);
//			_WriteUniqueID(node, uid);
//		}
//
	}

	for (size_t i = 0; i < uncertain.size(); i++) {
		const RestoredMessage& message = uncertain[i].message;
		MutexLocker locker(fLock);
		// Every file of here gets the name of the folder and the account,
		// below or when it is stored. One without them that is not in the
		// list came from another folder or account.
		if (message.uidValidity != fUIDValidity
			|| (storedUIDsKnown && !fStoredUIDs.Contains(message.uid))
			|| fRefMap.find(message.uid) != fRefMap.end())
			continue;
		BNode node(&message.ref);
		int32 account = fProtocol.AccountSettings().AccountID();
		_WriteMailboxName(node);
		node.WriteAttr(B_MAIL_ATTR_ACCOUNT_ID, B_INT32_TYPE, 0, &account,
			sizeof(int32));
		_AddFile(message, uncertain[i].node, uncertain[i].flags);
	}

	if (error == B_OK)
		_FindMissing();

	{
		// Before kStoredUIDsAttribute there were only these two: the files,
		// and the messages whose file left the folder.
		MutexLocker locker(fLock);
		if (error == B_OK) {
			fFolderStateComplete = true;
			fStoredUIDsKnown = true;
		} else {
			fprintf(stderr, "IMAP: Not all files of %s could be read: %s. "
				"Nothing is taken for deleted, here or on the server.\n",
				fMailboxName.String(), strerror(error));
		}
		UIDToFlagsMap::const_iterator iterator = fDetachedUIDs.begin();
		for (; iterator != fDetachedUIDs.end(); iterator++) {
			if (fStoredUIDs.Add(iterator->first))
				fStoredUIDsChanged = true;
		}
		if (fStoredUIDsChanged)
			_WriteStoredUIDs();
	}
// SPDX-SnippetEnd

	fFolderStateInitialized = true;
	mutex_unlock(&fFolderStateLock);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	One file of the folder, found when the folder is read. Call with fLock
	held.
*/
void
IMAPFolder::_AddFile(const RestoredMessage& message, ino_t node, uint32 flags)
{
	if (fStoredUIDs.Add(message.uid))
		fStoredUIDsChanged = true;

	UIDToFlagsMap::const_iterator detached = fDetachedUIDs.find(message.uid);
	if (detached != fDetachedUIDs.end()) {
		// The file left this folder, and came back while mail_daemon did not
		// run. As one of the folder's messages it would be removed: the
		// server no longer has it here (#5192). A move to the Trash that was
		// not sent yet is called off.
		if (detached->second == kDetachedTrash)
			_Detach(message.uid, false);
		_AddRestored(message);
		return;
	}

	if (fRefMap.insert(std::make_pair(message.uid, message.ref)).second) {
		fNodes[message.uid] = node;
		fFlagsMap.insert(std::make_pair(message.uid, flags));
	}
}


/*!	Looks for the stored messages whose file went away while mail_daemon did
	not run. The file may have been moved, to any place, so this says nothing
	about the message. Only a file in R5's own Trash does: its message was
	deleted. Every other message is fetched again (owner, 24 Dec 2026).
*/
void
IMAPFolder::_FindMissing()
{
	std::vector<uint32> missing;
	uint32 uidValidity;
	{
		MutexLocker locker(fLock);
		uidValidity = fUIDValidity;
		std::vector<uint32> stored;
		fStoredUIDs.Get(stored);
		for (size_t i = 0; i < stored.size(); i++) {
			if (fRefMap.find(stored[i]) == fRefMap.end()
				&& fDetachedUIDs.find(stored[i]) == fDetachedUIDs.end())
				missing.push_back(stored[i]);
		}
	}
	if (missing.empty())
		return;

	std::set<uint32> trashed;
	_ReadTrash(uidValidity, trashed);

	MutexLocker locker(fLock);
	// The server gave the folder new UIDs in the meantime.
	if (uidValidity != fUIDValidity)
		return;
	bool detached = false;
	for (size_t i = 0; i < missing.size(); i++) {
		uint32 uid = missing[i];
		if (fRefMap.find(uid) != fRefMap.end()
			|| fDetachedUIDs.find(uid) != fDetachedUIDs.end())
			continue;
		if (trashed.find(uid) != trashed.end()) {
			_SetDeleted(uid);
			detached = true;
		} else if (fStoredUIDs.Remove(uid))
			fStoredUIDsChanged = true;
	}
	// Known from now on, also when the Trash is emptied before the server is
	// reached.
	if (detached)
		_WriteDetached();
}


/*!	The messages of this folder that are in R5's Trash. Only files that name
	the folder, the account and the UID count, and only those in the Trash
	itself, as in IMAPProtocol::_IsTrash(). A file that cannot be read does
	not count either: its message is fetched again.
*/
void
IMAPFolder::_ReadTrash(uint32 uidValidity, std::set<uint32>& uids) const
{
	BVolume volume(fRef.device);
	BPath path;
	if (volume.InitCheck() != B_OK
		|| find_directory(B_TRASH_DIRECTORY, &path, false, &volume) != B_OK)
		return;

	BDirectory directory(path.Path());
	BEntry entry;
	while (directory.GetNextEntry(&entry) == B_OK) {
		entry_ref ref;
		BNode node;
		status_t status;
		if (entry.GetRef(&ref) != B_OK || node.SetTo(&ref) != B_OK
			|| !node.IsFile() || !IsOwn(ref)
			|| _ReadUniqueIDValidity(node) != uidValidity
			|| _Origin(node, status) != kFromHere)
			continue;
		uint32 uid = _ReadUniqueID(node);
		if (uid != 0)
			uids.insert(uid);
	}
}
// SPDX-SnippetEnd


/*static*/ status_t
IMAPFolder::_ReadFolderState(void* self)
{
	((IMAPFolder*)self)->_ReadFolderState();
	return B_OK;
}


const MessageToken
IMAPFolder::_Token(uint32 uid) const
{
	MessageToken token;
	token.mailboxName = fMailboxName;
	token.uidValidity = fUIDValidity;
	token.uid = uid;

	return token;
}


void
IMAPFolder::_NotifyStoredBody(const entry_ref& ref, uint32 uid, status_t status)
{
	MutexLocker locker(fLock);
	MessengerMap::iterator found = fPendingBodies.find(uid);
	if (found != fPendingBodies.end()) {
		MessengerList messengers = found->second;
		fPendingBodies.erase(found);
		locker.Unlock();

		MessengerList::iterator iterator = messengers.begin();
		for (; iterator != messengers.end(); iterator++)
			BInboundMailProtocol::ReplyBodyFetched(*iterator, ref, status);
	}
}


status_t
IMAPFolder::_GetMessageEntryRef(uint32 uid, entry_ref& ref) const
{
	UIDToRefMap::const_iterator found = fRefMap.find(uid);
	if (found == fRefMap.end())
		return !fFolderStateInitialized ? B_TIMED_OUT : B_ENTRY_NOT_FOUND;

	ref = found->second;
	return B_OK;
}


status_t
IMAPFolder::_DeleteLocalMessage(uint32 uid)
{
	entry_ref ref;
	status_t status = GetMessageEntryRef(uid, ref);
	if (status != B_OK)
		return status;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	{
		// The maps are used from the node monitor too.
		MutexLocker locker(fLock);
		fRefMap.erase(uid);
		fNodes.erase(uid);
		fFlagsMap.erase(uid);
	}
// SPDX-SnippetEnd

	BEntry entry(&ref);
	return entry.Remove();
}


void
IMAPFolder::_IMAPToMailFlags(uint32 flags, BMessage& attributes)
{
	// TODO: add some utility function for this in libmail.so
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// MAIL:status holds one value. A flagged message stays flagged after
	// a reply (docs/design/MAIL.md, the feature table); the server keeps
	// \Answered.
	if ((flags & IMAP::kFlagged) != 0)
		attributes.AddString(B_MAIL_ATTR_STATUS, "Starred");
	else if ((flags & IMAP::kAnswered) != 0)
		attributes.AddString(B_MAIL_ATTR_STATUS, "Answered");
// SPDX-SnippetEnd
	else if ((flags & IMAP::kSeen) != 0)
		attributes.AddString(B_MAIL_ATTR_STATUS, "Read");
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Read or unread on another device reaches the lists and the unread
	// counts here, which read MAIL:read (code review W1, Dec 2026).
	else
		attributes.AddString(B_MAIL_ATTR_STATUS, "New");
	attributes.AddInt32(B_MAIL_ATTR_READ,
		(flags & IMAP::kSeen) != 0 ? B_READ : B_UNREAD);
// SPDX-SnippetEnd
}


status_t
IMAPFolder::_MailToIMAPFlags(BNode& node, uint32& flags)
{
	BString mailStatus;
	status_t status = node.ReadAttrString(B_MAIL_ATTR_STATUS, &mailStatus);
	if (status != B_OK)
		return status;

	// TODO: add some utility function for this in libmail.so
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// \a flags comes in as the flags the server had; a status only
	// changes what it says something about. Haiku Mail and Sendan write
	// "Replied" and "Forwarded", which were not known here: the \Seen
	// of a message was taken away on the server after a reply.
	if (mailStatus == "Answered" || mailStatus == "Replied") {
		// A reply to a flagged message keeps the flag.
		flags |= IMAP::kAnswered | IMAP::kSeen;
	} else if (mailStatus == "Forwarded")
		flags |= IMAP::kSeen;
	else if (mailStatus == "Read") {
		flags |= IMAP::kSeen;
		flags &= ~IMAP::kFlagged;
	} else if (mailStatus == "New")
		flags &= ~(IMAP::kSeen | IMAP::kFlagged);
	else if (mailStatus == "Starred")
		flags |= IMAP::kFlagged | IMAP::kSeen;

	// MAIL:read says read or unread, also of a flagged or answered message
	// that was marked unread (code review W1).
	int32 read;
	if (node.ReadAttr(B_MAIL_ATTR_READ, B_INT32_TYPE, 0, &read, sizeof(read))
			== (ssize_t)sizeof(read)) {
		if (read == B_UNREAD)
			flags &= ~IMAP::kSeen;
		else
			flags |= IMAP::kSeen;
	}
// SPDX-SnippetEnd

	return B_OK;
}


void
IMAPFolder::_TestMessageFlags(uint32 previousFlags, uint32 mailboxFlags,
	uint32 currentFlags, uint32 testFlag, uint32& nextFlags)
{
	if ((previousFlags & testFlag) != (mailboxFlags & testFlag)) {
		if ((previousFlags & testFlag) == (currentFlags & testFlag)) {
			// The flags on the mailbox changed, update local flags
			nextFlags &= ~testFlag;
			nextFlags |= mailboxFlags & testFlag;
		} else {
			// Both flags changed. Since we don't have the means to do
			// conflict resolution, we use a best effort mechanism
			nextFlags |= testFlag;
		}
		return;
	}

	// Previous message flags, and mailbox flags are identical, see
	// if the user changed the flag locally
	if ((currentFlags & testFlag) != (previousFlags & testFlag)) {
		// Flag changed, update mailbox
		nextFlags &= ~testFlag;
		nextFlags |= currentFlags & testFlag;
	}
}


uint32
IMAPFolder::_ReadUniqueID(BNode& node) const
{
	// For compatibility we must assume that the UID is stored as a string
	BString string;
	if (node.ReadAttrString(kUIDAttribute, &string) != B_OK)
		return 0;

	return strtoul(string.String(), NULL, 0);
}


status_t
IMAPFolder::_WriteUniqueID(BNode& node, uint32 uid) const
{
	// For compatibility we must assume that the UID is stored as a string
	BString string;
	string << uid;

	return node.WriteAttrString(kUIDAttribute, &string);
}


uint32
IMAPFolder::_ReadUniqueIDValidity(BNode& node) const
{

	return _ReadUInt32(node, kUIDValidityAttribute);
}


status_t
IMAPFolder::_WriteUniqueIDValidity(BNode& node) const
{
	return _WriteUInt32(node, kUIDValidityAttribute, fUIDValidity);
}


uint32
IMAPFolder::_ReadFlags(BNode& node) const
{
	return _ReadUInt32(node, kFlagsAttribute);
}


status_t
IMAPFolder::_WriteFlags(BNode& node, uint32 flags) const
{
	return _WriteUInt32(node, kFlagsAttribute, flags);
}


uint32
IMAPFolder::_ReadUInt32(BNode& node, const char* attribute) const
{
	uint32 value;
	ssize_t bytesRead = node.ReadAttr(attribute, B_UINT32_TYPE, 0,
		&value, sizeof(uint32));
	if (bytesRead == (ssize_t)sizeof(uint32))
		return value;

	return 0;
}


status_t
IMAPFolder::_WriteUInt32(BNode& node, const char* attribute, uint32 value) const
{
	ssize_t bytesWritten = node.WriteAttr(attribute, B_UINT32_TYPE, 0,
		&value, sizeof(uint32));
	if (bytesWritten == (ssize_t)sizeof(uint32))
		return B_OK;

	return bytesWritten < 0 ? bytesWritten : B_IO_ERROR;
}


status_t
IMAPFolder::_WriteStream(BFile& file, BDataIO& stream, size_t& length) const
{
	char buffer[65535];
	while (length > 0) {
		ssize_t bytesRead = stream.Read(buffer,
			std::min(sizeof(buffer), length));
		if (bytesRead < 0)
			return bytesRead;
		if (bytesRead <= 0)
			break;

		length -= bytesRead;

		ssize_t bytesWritten = file.Write(buffer, bytesRead);
		if (bytesWritten < 0)
			return bytesWritten;
		if (bytesWritten != bytesRead)
			return B_IO_ERROR;
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The connection was lost in the middle.
	if (length > 0)
		return B_IO_ERROR;
// SPDX-SnippetEnd
	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Leaves only the header in \a file, and the position at its end. A
	download of the text that broke off left a part of it, and the next one
	came after that part.
*/
status_t
IMAPFolder::_RemoveBody(BFile& file) const
{
	// 256 KiB holds any real header, as in HaikuMailFormatFilter.
	static const size_t kMaxHeaderSize = 256 * 1024;
	char* buffer = (char*)malloc(kMaxHeaderSize);
	if (buffer == NULL)
		return B_NO_MEMORY;
	ssize_t bytesRead = file.ReadAt(0, buffer, kMaxHeaderSize);
	size_t length = bytesRead > 0
		? IMAP::header_length(buffer, bytesRead) : 0;
	free(buffer);
	if (bytesRead < 0)
		return bytesRead;

	status_t status = length > 0 ? file.SetSize(length) : B_OK;
	if (status == B_OK && file.Seek(0, SEEK_END) < 0)
		status = B_IO_ERROR;
	return status;
}


/*!	Whether the UID of the message file \a node is one of this mailbox.
	Many servers give every mailbox the same UIDVALIDITY, so a file from
	another folder may have the UID of a different message here, and would
	be removed with it. So may a file from the same folder of another
	account.

	kMaybeFromHere: the file does not name a folder or an account, or the
	account is gone. It was stored before the name was, or by an account that
	was removed and added again. With an error in \a status, the file could
	not be read.
*/
IMAPFolder::Origin
IMAPFolder::_Origin(BNode& node, status_t& status) const
{
	Origin origin = kFromHere;
	BString mailboxName;
	status = node.ReadAttrString(kMailboxNameAttribute, &mailboxName);
	if (status == B_ENTRY_NOT_FOUND)
		origin = kMaybeFromHere;
	else if (status != B_OK || mailboxName != fMailboxName)
		return kNotFromHere;

	int32 account;
	ssize_t bytesRead = node.ReadAttr(B_MAIL_ATTR_ACCOUNT_ID, B_INT32_TYPE, 0,
		&account, sizeof(int32));
	status = B_OK;
	if (bytesRead == B_ENTRY_NOT_FOUND)
		return kMaybeFromHere;
	if (bytesRead != (ssize_t)sizeof(int32)) {
		status = bytesRead < 0 ? bytesRead : B_IO_ERROR;
		return kNotFromHere;
	}
	if (account == fProtocol.AccountSettings().AccountID())
		return origin;
	BMailAccounts accounts;
	return accounts.AccountByID(account) != NULL
		? kNotFromHere : kMaybeFromHere;
}


status_t
IMAPFolder::_WriteMailboxName(BNode& node) const
{
	return node.WriteAttrString(kMailboxNameAttribute, &fMailboxName);
}


void
IMAPFolder::_ReadStoredUIDs(BNode& node)
{
	BString text;
	bool valid = node.ReadAttrString(kStoredUIDsAttribute, &text) == B_OK
		&& fStoredUIDs.SetTo(text.String(), fUIDValidity);
	fStoredUIDsKnown = valid;
	printf("IMAP: %s, stored messages %s\n", fMailboxName.String(),
		valid ? "known" : "not known yet");
}


/*!	Call with fLock held. When it cannot be written, the messages whose file
	is gone count as never stored after a restart: they are fetched again, and
	nothing happens to them on the server. A list that misses files that could
	not be read is not written: the next start makes it.
*/
void
IMAPFolder::_WriteStoredUIDs()
{
	if (!fStoredUIDsKnown)
		return;

	BNode node(&fRef);
	BString text(fStoredUIDs.ToString(fUIDValidity).c_str());
	status_t status = node.WriteAttrString(kStoredUIDsAttribute, &text);
	if (status != B_OK) {
		fprintf(stderr, "IMAP: Could not write the stored messages of %s: "
			"%s\n", fMailboxName.String(), strerror(status));
		return;
	}
	fStoredUIDsChanged = false;
}


/*!	Reads the detached UIDs of this folder. A move to the server's Trash
	that was still queued when mail_daemon quit is sent again; with
	"delete remote when local" turned off since, the server keeps it.
	Without a record that the message was stored here, the move is dropped:
	until December 2026 a first download that broke off queued moves for
	messages that were never here.
*/
void
IMAPFolder::_ReadDetached(BNode& node)
{
	attr_info info;
	if (node.GetAttrInfo(kDetachedAttribute, &info) != B_OK
		|| info.size <= 0)
		return;

	struct entry {
		uint32	uid;
		uint32	state;
	} _PACKED;
	size_t count = info.size / sizeof(entry);
	if (count == 0)
		return;

	entry* entries = (entry*)malloc(count * sizeof(entry));
	if (entries == NULL)
		return;

	ssize_t bytesRead = node.ReadAttr(kDetachedAttribute, B_RAW_TYPE, 0,
		entries, count * sizeof(entry));
	if (bytesRead == (ssize_t)(count * sizeof(entry))) {
		bool trash = fProtocol.Settings()->DeleteRemoteWhenLocal();
		_ReadMoves(node);

		MutexLocker locker(fLock);
		bool changed = false;
		for (size_t i = 0; i < count; i++) {
			uint32 uid = B_BENDIAN_TO_HOST_INT32(entries[i].uid);
			uint32 state = B_BENDIAN_TO_HOST_INT32(entries[i].state);
			if (state == kDetachedTrash && !fStoredUIDs.Contains(uid)) {
				changed = true;
				continue;
			}
			if (state == kDetachedTrash && !trash) {
				state = kDetachedKeep;
				changed = true;
			}
			if (state == kDetachedMove) {
				// A move that was queued when mail_daemon quit is sent
				// again; without its record the server keeps the message.
				std::map<uint32, PendingMove>::iterator move
					= fPendingMoves.find(uid);
				if (move == fPendingMoves.end())
					state = kDetachedKeep;
				else
					fMoveReplays.push_back(move->second);
			}
			fDetachedUIDs[uid] = state;
			if (state == kDetachedTrash)
				fTrashUIDs.push_back(uid);
		}
		if (changed)
			_WriteDetached();
	}
	free(entries);
}


//!	Reads the moves of kMovesAttribute into fPendingMoves.
void
IMAPFolder::_ReadMoves(BNode& node)
{
	attr_info info;
	if (node.GetAttrInfo(kMovesAttribute, &info) != B_OK || info.size <= 0
		|| info.size > 4 * 1024 * 1024)
		return;
	char* buffer = (char*)malloc(info.size);
	if (buffer == NULL)
		return;
	BMessage moves;
	if (node.ReadAttr(kMovesAttribute, B_MESSAGE_TYPE, 0, buffer, info.size)
			== info.size
		&& moves.Unflatten(buffer, info.size) == B_OK) {
		MutexLocker locker(fLock);
		int32 uid;
		for (int32 i = 0; moves.FindInt32("uid", i, &uid) == B_OK; i++) {
			PendingMove move;
			move.uid = (uint32)uid;
			const char* path;
			if (moves.FindString("target", i, &move.target) != B_OK
				|| moves.FindString("path", i, &path) != B_OK
				|| get_ref_for_path(path, &move.movedRef) != B_OK)
				continue;
			fPendingMoves[move.uid] = move;
		}
	}
	free(buffer);
}


//!	Call with fLock held.
void
IMAPFolder::_WriteMoves()
{
	BNode node(&fRef);
	if (node.InitCheck() != B_OK)
		return;
	if (fPendingMoves.empty()) {
		node.RemoveAttr(kMovesAttribute);
		return;
	}
	BMessage moves;
	std::map<uint32, PendingMove>::const_iterator iterator
		= fPendingMoves.begin();
	for (; iterator != fPendingMoves.end(); iterator++) {
		BPath path(&iterator->second.movedRef);
		moves.AddInt32("uid", (int32)iterator->first);
		moves.AddString("target", iterator->second.target);
		moves.AddString("path", path.InitCheck() == B_OK ? path.Path() : "");
	}
	BMallocIO flat;
	if (moves.Flatten(&flat) != B_OK)
		return;
	ssize_t written = node.WriteAttr(kMovesAttribute, B_MESSAGE_TYPE, 0,
		flat.Buffer(), flat.BufferLength());
	if (written != (ssize_t)flat.BufferLength()) {
		fprintf(stderr, "IMAP: Could not write the moves of %s: %s\n",
			fMailboxName.String(),
			strerror(written < 0 ? written : B_IO_ERROR));
	}
}


//!	Call with fLock held.
void
IMAPFolder::_WriteDetached()
{
	BNode node(&fRef);
	if (node.InitCheck() != B_OK)
		return;

	if (fDetachedUIDs.empty()) {
		node.RemoveAttr(kDetachedAttribute);
		return;
	}

	struct entry {
		uint32	uid;
		uint32	state;
	} _PACKED;
	size_t size = fDetachedUIDs.size() * sizeof(entry);
	entry* entries = (entry*)malloc(size);
	if (entries == NULL)
		return;

	size_t index = 0;
	UIDToFlagsMap::const_iterator iterator = fDetachedUIDs.begin();
	for (; iterator != fDetachedUIDs.end(); iterator++, index++) {
		entries[index].uid = B_HOST_TO_BENDIAN_INT32(iterator->first);
		entries[index].state = B_HOST_TO_BENDIAN_INT32(iterator->second);
	}

	ssize_t bytesWritten = node.WriteAttr(kDetachedAttribute, B_RAW_TYPE, 0,
		entries, size);
	if (bytesWritten != (ssize_t)size) {
		fprintf(stderr, "IMAP: Could not write the detached messages of "
			"%s: %s\n", fMailboxName.String(),
			strerror(bytesWritten < 0 ? bytesWritten : B_IO_ERROR));
	}
	free(entries);
}


void
IMAPFolder::_ReadTrashUIDs(BNode& node)
{
	attr_info info;
	if (node.GetAttrInfo(kTrashedAttribute, &info) != B_OK
		|| info.size < (off_t)(2 * sizeof(uint32))
		|| info.size % (2 * sizeof(uint32)) != 0)
		return;

	size_t count = info.size / sizeof(uint32);
	uint32* values = (uint32*)malloc(info.size);
	if (values == NULL)
		return;
	if (node.ReadAttr(kTrashedAttribute, B_RAW_TYPE, 0, values, info.size)
			== info.size
		&& B_BENDIAN_TO_HOST_INT32(values[1]) == count / 2 - 1) {
		MutexLocker locker(fLock);
		fTrashUIDValidity = B_BENDIAN_TO_HOST_INT32(values[0]);
		for (size_t i = 2; i < count; i += 2) {
			fTrashedUIDs[B_BENDIAN_TO_HOST_INT32(values[i])]
				= B_BENDIAN_TO_HOST_INT32(values[i + 1]);
		}
	}
	free(values);
}


/*!	Call with fLock held. When it cannot be written, a restored message is
	looked for by its Message-ID.
*/
void
IMAPFolder::_WriteTrashUIDs()
{
	BNode node(&fRef);
	if (node.InitCheck() != B_OK)
		return;
	if (fTrashedUIDs.empty()) {
		node.RemoveAttr(kTrashedAttribute);
		return;
	}

	std::vector<uint32> values;
	values.push_back(B_HOST_TO_BENDIAN_INT32(fTrashUIDValidity));
	values.push_back(B_HOST_TO_BENDIAN_INT32((uint32)fTrashedUIDs.size()));
	std::map<uint32, uint32>::const_iterator iterator = fTrashedUIDs.begin();
	for (; iterator != fTrashedUIDs.end(); iterator++) {
		values.push_back(B_HOST_TO_BENDIAN_INT32(iterator->first));
		values.push_back(B_HOST_TO_BENDIAN_INT32(iterator->second));
	}
	size_t size = values.size() * sizeof(uint32);
	ssize_t bytesWritten = node.WriteAttr(kTrashedAttribute, B_RAW_TYPE, 0,
		&values[0], size);
	if (bytesWritten != (ssize_t)size) {
		fprintf(stderr, "IMAP: Could not write the messages of %s in the "
			"server's Trash: %s\n", fMailboxName.String(),
			strerror(bytesWritten < 0 ? bytesWritten : B_IO_ERROR));
	}
}


/*!	The person deleted the message, but not while it was watched. Also without
	"delete remote when local": turned on later, it is not for what was deleted
	before. Call with fLock held, and _WriteDetached() after it.
*/
void
IMAPFolder::_SetDeleted(uint32 uid)
{
	bool trash = fProtocol.Settings()->DeleteRemoteWhenLocal();
	fDetachedUIDs[uid] = trash ? kDetachedTrash : kDetachedKeep;
	if (trash)
		fCheckTrash.insert(uid);
}


/*!	Call with fLock held. Without \a trash, a move to the server's Trash
	that was not sent yet is called off.
*/
void
IMAPFolder::_Detach(uint32 uid, bool trash)
{
	fCheckTrash.erase(uid);
	if (!trash) {
		fTrashUIDs.erase(std::remove(fTrashUIDs.begin(), fTrashUIDs.end(),
			uid), fTrashUIDs.end());
	}
	fDetachedUIDs[uid] = trash ? kDetachedTrash : kDetachedKeep;
	_WriteDetached();
}
// SPDX-SnippetEnd
