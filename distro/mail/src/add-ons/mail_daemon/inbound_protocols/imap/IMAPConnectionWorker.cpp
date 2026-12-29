/*
 * Copyright 2011-2016, Axel Dörfler, axeld@pinc-software.de.
 * Distributed under the terms of the MIT License.
 */


#include "IMAPConnectionWorker.h"

#include <Autolock.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <Entry.h>
#include <string.h>
// SPDX-SnippetEnd
#include <Messenger.h>

#include <AutoDeleter.h>

#include "IMAPFolder.h"
#include "IMAPMailbox.h"
#include "IMAPProtocol.h"

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <set>

// RFC 2177: IDLE is ended and sent again within 29 minutes, before the
// server may drop a quiet connection.
static const bigtime_t kIdleTime = 25 * 60 * 1000000LL;
// SPDX-SnippetEnd


using IMAP::MessageUIDList;


static const uint32 kMaxFetchEntries = 500;
static const uint32 kMaxDirectDownloadSize = 4096;


class WorkerPrivate {
public:
	WorkerPrivate(IMAPConnectionWorker& worker)
		:
		fWorker(worker)
	{
	}

	IMAP::Protocol& Protocol()
	{
		return fWorker.fProtocol;
	}

	status_t AddFolders(BObjectList<IMAPFolder>& folders)
	{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		BAutolock locker(fWorker.fMailboxesLocker);
// SPDX-SnippetEnd
		IMAPConnectionWorker::MailboxMap::iterator iterator
			= fWorker.fMailboxes.begin();
		for (; iterator != fWorker.fMailboxes.end(); iterator++) {
			IMAPFolder* folder = iterator->first;
			if (!folders.AddItem(folder))
				return B_NO_MEMORY;
		}
		return B_OK;
	}

	status_t SelectMailbox(IMAPFolder& folder)
	{
		return fWorker._SelectMailbox(folder, NULL);
	}

	status_t SelectMailbox(IMAPFolder& folder, uint32& nextUID)
	{
		return fWorker._SelectMailbox(folder, &nextUID);
	}

	IMAPMailbox* MailboxFor(IMAPFolder& folder)
	{
		return fWorker._MailboxFor(folder);
	}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT

	status_t TrashMailbox(BString& mailboxName)
	{
		return fWorker._TrashMailbox(mailboxName);
	}

	//!	A mailbox without an IMAPFolder; SelectMailbox() ends it.
	status_t SelectOther(const BString& mailboxName, uint32& uidValidity)
	{
		return fWorker._SelectOther(mailboxName, uidValidity);
	}
// SPDX-SnippetEnd

	int32 BodyFetchLimit() const
	{
		return fWorker.fSettings.BodyFetchLimit();
	}

	uint32 MessagesExist() const
	{
		return fWorker._MessagesExist();
	}

	status_t EnqueueCommand(WorkerCommand* command)
	{
		return fWorker._EnqueueCommand(command);
	}

	void SyncCommandDone()
	{
		fWorker._SyncCommandDone();
	}

	void Quit()
	{
		fWorker.fStopped = true;
	}

private:
	IMAPConnectionWorker&	fWorker;
};


class WorkerCommand {
public:
	WorkerCommand()
		:
		fContinuation(false)
	{
	}

	virtual ~WorkerCommand()
	{
	}

	virtual	status_t Process(IMAPConnectionWorker& worker) = 0;

	virtual bool IsDone() const
	{
		return true;
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	//! The command will not run: whoever waits for it is told (C7).
	virtual void Abort(status_t error)
	{
	}
// SPDX-SnippetEnd

	bool IsContinuation() const
	{
		return fContinuation;
	}

	void SetContinuation()
	{
		fContinuation = true;
	}

private:
			bool				fContinuation;
};


/*!	All commands that inherit from this class will automatically maintain the
	worker's fSyncPending member, and will thus prevent syncing more than once
	concurrently.
*/
class SyncCommand : public WorkerCommand {
};


class QuitCommand : public WorkerCommand {
public:
	QuitCommand()
	{
	}

	virtual status_t Process(IMAPConnectionWorker& worker)
	{
		WorkerPrivate(worker).Quit();
		return B_OK;
	}
};


class CheckSubscribedFoldersCommand : public WorkerCommand {
public:
	virtual status_t Process(IMAPConnectionWorker& worker)
	{
		IMAP::Protocol& protocol = WorkerPrivate(worker).Protocol();

		// The main worker checks the subscribed folders, and creates
		// other workers as needed
		return worker.Owner().CheckSubscribedFolders(protocol,
			worker.UsesIdle());
	}
};


class FetchBodiesCommand : public SyncCommand, public IMAP::FetchListener {
public:
	FetchBodiesCommand(IMAPFolder& folder, IMAPMailbox& mailbox,
		MessageUIDList& entries, const BMessenger* replyTo = NULL)
		:
		fFolder(folder),
		fMailbox(mailbox),
		fEntries(entries)
	{
		folder.RegisterPendingBodies(entries, replyTo);
	}

	virtual status_t Process(IMAPConnectionWorker& worker)
	{
		IMAP::Protocol& protocol = WorkerPrivate(worker).Protocol();

		if (fEntries.empty())
			return B_OK;

		fUID = *fEntries.begin();
		fEntries.erase(fEntries.begin());

		status_t status = WorkerPrivate(worker).SelectMailbox(fFolder);
		if (status == B_OK) {
			printf("IMAP: fetch body for %" B_PRIu32 "\n", fUID);
			// Since RFC3501 does not specify whether the FETCH response may
			// alter the order of the message data items we request, we cannot
			// request more than a single UID at a time, or else we may not be
			// able to assign the data to the correct message beforehand.
			IMAP::FetchCommand fetch(fUID, fUID, IMAP::kFetchBody);
			fetch.SetListener(this);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// Until the text comes in: the message may be gone.
			fFetchStatus = B_ENTRY_NOT_FOUND;
			fRef = entry_ref();
// SPDX-SnippetEnd
			status = protocol.ProcessCommand(fetch);
		}
		if (status == B_OK)
			status = fFetchStatus;
		if (status != B_OK)
			fFolder.StoringBodyFailed(fRef, fUID, status);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		// Gone on the server or here: the other messages still come.
		if (status == B_ENTRY_NOT_FOUND)
			return B_OK;
// SPDX-SnippetEnd

		return status;
	}

	virtual bool IsDone() const
	{
		return fEntries.empty();
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	virtual void Abort(status_t error)
	{
		// A message that waits for its body does not wait forever (code
		// review C7, Dec 2026).
		MessageUIDList::const_iterator iterator = fEntries.begin();
		for (; iterator != fEntries.end(); iterator++)
			fFolder.StoringBodyFailed(entry_ref(), *iterator, error);
		fEntries.clear();
	}
// SPDX-SnippetEnd

	virtual bool FetchData(uint32 fetchFlags, BDataIO& stream, size_t& length)
	{
		fFetchStatus = fFolder.StoreBody(fUID, stream, length, fRef, fFile);
		return true;
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	virtual void FetchedData(uint32 fetchFlags, uint32 uid, uint32 flags)
	{
		// Some servers leave the UID out; the text of another message is an
		// error, and is fetched again.
		if (fFetchStatus == B_OK && uid != 0 && uid != fUID) {
			fFile.Unset();
			fFetchStatus = B_BAD_DATA;
		}
		if (fFetchStatus == B_OK)
			fFolder.BodyStored(fRef, fFile, fUID);
	}
// SPDX-SnippetEnd

private:
	IMAPFolder&				fFolder;
	IMAPMailbox&			fMailbox;
	MessageUIDList			fEntries;
	uint32					fUID;
	entry_ref				fRef;
	BFile					fFile;
	status_t				fFetchStatus;
};


class FetchHeadersCommand : public SyncCommand, public IMAP::FetchListener {
public:
	FetchHeadersCommand(IMAPFolder& folder, IMAPMailbox& mailbox,
		MessageUIDList& uids, int32 bodyFetchLimit)
		:
		fFolder(folder),
		fMailbox(mailbox),
		fUIDs(uids),
		fBodyFetchLimit(bodyFetchLimit)
	{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		fUIDValidity = folder.UIDValidity();
// SPDX-SnippetEnd
	}

	virtual status_t Process(IMAPConnectionWorker& worker)
	{
		IMAP::Protocol& protocol = WorkerPrivate(worker).Protocol();

		status_t status = WorkerPrivate(worker).SelectMailbox(fFolder);
		if (status != B_OK)
			return status;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		if (fFolder.UIDValidity() != fUIDValidity) {
			// The UIDs are of other messages now: for the next check.
			fUIDs.clear();
			return B_OK;
		}
		// The next ones. Another check may have fetched some of them in the
		// meantime.
		MessageUIDList uids;
		fRequested.clear();
		size_t count = 0;
		while (count < fUIDs.size() && uids.size() < kMaxFetchEntries) {
			uint32 uid = fUIDs[count++];
			if (fFolder.NeedsMessage(uid) && fRequested.insert(uid).second)
				uids.push_back(uid);
		}
		fUIDs.erase(fUIDs.begin(), fUIDs.begin() + count);
		if (uids.empty()) {
			_FetchBodies(worker);
			return B_OK;
		}
		fFetchStatus = B_ENTRY_NOT_FOUND;
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		printf("IMAP: fetch %" B_PRIuSIZE " headers\n", uids.size());

		IMAP::FetchCommand fetch(uids, kMaxFetchEntries,
			IMAP::kFetchHeader | IMAP::kFetchFlags);
		// What did not fit in the command is for the next one.
		fUIDs.insert(fUIDs.begin(), uids.begin(), uids.end());
// SPDX-SnippetEnd
		fetch.SetListener(this);

		status = protocol.ProcessCommand(fetch);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		// Also when the connection was lost: what came in is stored.
		fFolder.WriteStoredUIDs();
// SPDX-SnippetEnd
		if (status != B_OK)
			return status;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		if (IsDone())
			_FetchBodies(worker);
// SPDX-SnippetEnd

		return B_OK;
	}

	virtual bool IsDone() const
	{
		return fUIDs.empty();
	}

	virtual bool FetchData(uint32 fetchFlags, BDataIO& stream, size_t& length)
	{
		fFetchStatus = fFolder.StoreMessage(fetchFlags, stream, length,
			fRef, fFile);
		return true;
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	virtual void FetchedData(uint32 fetchFlags, uint32 uid, uint32 flags)
	{
		// A server may also send the flags of a message nobody asked for:
		// there is no data then, and fRef is of the message before.
		status_t status = fFetchStatus;
		fFetchStatus = B_ENTRY_NOT_FOUND;
		if (status == B_OK && fRequested.erase(uid) == 0) {
			fFile.Unset();
			BEntry(&fRef).Remove();
			return;
		}
		if (status != B_OK)
			return;

		fFolder.MessageStored(fRef, fFile, fetchFlags, uid, flags);
		if (fRef.name == NULL)
			return;
		uint32 size = fMailbox.MessageSize(uid);
		if (fBodyFetchLimit < 0 || size < fBodyFetchLimit)
			fFetchBodies.push_back(uid);
	}
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
private:
	//!	Queues the command that fetches the message bodies.
	void _FetchBodies(IMAPConnectionWorker& worker)
	{
		if (!fFetchBodies.empty()) {
			WorkerPrivate(worker).EnqueueCommand(new FetchBodiesCommand(fFolder,
				fMailbox, fFetchBodies));
		}
	}
// SPDX-SnippetEnd

private:
	IMAPFolder&				fFolder;
	IMAPMailbox&			fMailbox;
	MessageUIDList			fUIDs;
	MessageUIDList			fFetchBodies;
	uint32					fBodyFetchLimit;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	uint32					fUIDValidity;
	std::set<uint32>		fRequested;
// SPDX-SnippetEnd
	entry_ref				fRef;
	BFile					fFile;
	status_t				fFetchStatus;
};


class CheckMailboxesCommand : public SyncCommand {
public:
	CheckMailboxesCommand(IMAPConnectionWorker& worker)
		:
		fWorker(worker),
		fFolders(5),
		fState(INIT),
		fFolder(NULL),
		fMailbox(NULL),
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		fTotalEntries(0),
		fTotalBytes(0)
	{
	}

	~CheckMailboxesCommand()
	{
		// The fetches that were not queued yet are this command's (C7).
		if (fState != DONE) {
			for (int32 i = 0; i < fFetchCommands.CountItems(); i++) {
				fFetchCommands.ItemAt(i)->Abort(B_CANCELED);
				delete fFetchCommands.ItemAt(i);
			}
		}
	}
// SPDX-SnippetEnd

	virtual status_t Process(IMAPConnectionWorker& worker)
	{
		IMAP::Protocol& protocol = WorkerPrivate(worker).Protocol();

		if (fState == INIT) {
			// Collect folders
			status_t status = WorkerPrivate(worker).AddFolders(fFolders);
			if (status != B_OK || fFolders.IsEmpty()) {
				fState = DONE;
				return status;
			}

			fState = SELECT;
		}

		if (fState == SELECT) {
			// Get next mailbox from list, and select it
			fFolder = fFolders.RemoveItemAt(fFolders.CountItems() - 1);
			if (fFolder == NULL) {
				for (int32 i = 0; i < fFetchCommands.CountItems(); i++) {
					WorkerPrivate(worker).EnqueueCommand(
						fFetchCommands.ItemAt(i));
				}

				fState = DONE;
				return B_OK;
			}

			fMailbox = WorkerPrivate(worker).MailboxFor(*fFolder);

			status_t status = WorkerPrivate(worker).SelectMailbox(*fFolder);
			if (status != B_OK)
				return status;

			fLastIndex = WorkerPrivate(worker).MessagesExist();
			fFirstIndex = fMailbox->CountMessages() + 1;
			if (fLastIndex > 0)
				fState = FETCH_ENTRIES;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			fUIDValidity = fFolder->UIDValidity();

			// Moves to the Trash that were still queued at the last quit.
			_SendServerChanges(worker);
// SPDX-SnippetEnd
		}

		if (fState == FETCH_ENTRIES) {
			status_t status = WorkerPrivate(worker).SelectMailbox(*fFolder);
			if (status != B_OK)
				return status;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			if (fFolder->UIDValidity() != fUIDValidity) {
				// The folder was made again in the middle: what is listed so
				// far says nothing anymore. The next check starts over.
				fUIDsToFetch.clear();
				fState = SELECT;
				return B_OK;
			}
// SPDX-SnippetEnd

			uint32 to = fLastIndex;
			uint32 from = fFirstIndex + kMaxFetchEntries < to
				? fLastIndex - kMaxFetchEntries : fFirstIndex;

			printf("IMAP: get entries from %" B_PRIu32 " to %" B_PRIu32 "\n",
				from, to);

			IMAP::MessageEntryList entries;
			IMAP::FetchMessageEntriesCommand fetch(entries, from, to, false);
			status = protocol.ProcessCommand(fetch);
			if (status != B_OK)
				return status;

			// Determine how much we need to download
			// TODO: also retrieve the header size, and only take the body
			// size into account if it's below the limit -- that does not
			// seem to be possible, though
			for (size_t i = 0; i < entries.size(); i++) {
				printf("%10" B_PRIu32 " %8" B_PRIu32 " bytes, flags: %#"
					B_PRIx32 "\n", entries[i].uid, entries[i].size,
					entries[i].flags);
				fMailbox->AddMessageEntry(from + i, entries[i].uid,
					entries[i].flags, entries[i].size);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
				// Never by the number: a message that is not stored yet may
				// have a lower UID than one that is.
				if (fFolder->NeedsMessage(entries[i].uid)) {
					fTotalBytes += entries[i].size;
					fUIDsToFetch.push_back(entries[i].uid);
				} else {
					fFolder->SyncMessageFlags(entries[i].uid, entries[i].flags);
				}
// SPDX-SnippetEnd
			}

			fTotalEntries += fUIDsToFetch.size();
			fLastIndex = from - 1;

			if (from == 1) {
				fFolder->MessageEntriesFetched();

				if (fUIDsToFetch.size() > 0) {
					// Add pending command to fetch the message headers
					WorkerCommand* command = new FetchHeadersCommand(*fFolder,
						*fMailbox, fUIDsToFetch,
						WorkerPrivate(worker).BodyFetchLimit());
					if (!fFetchCommands.AddItem(command))
						delete command;

					fUIDsToFetch.clear();
				}
				fState = SELECT;
			}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT

			_SendServerChanges(worker);
// SPDX-SnippetEnd
		}

		return B_OK;
	}

	virtual bool IsDone() const
	{
		return fState == DONE;
	}

private:
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	/*!	Queues what SyncMessageFlags() found for the server on this worker,
		the one that checks the folder. Going through IMAPProtocol would take
		its worker lock while this worker holds fLocker, the reverse of
		CheckSubscribedFolders(): a deadlock.
	*/
	void _SendServerChanges(IMAPConnectionWorker& worker)
	{
		MessageUIDList trashUIDs;
		IMAPFolder::UIDFlagsList flagUpdates;
		fFolder->TakeServerChanges(trashUIDs, flagUpdates);

		// Moves to another folder that were queued when mail_daemon quit
		// (code review L6, Dec 2026).
		IMAPFolder::PendingMoveList moves;
		fFolder->TakeMoveReplays(moves);
		for (size_t i = 0; i < moves.size(); i++) {
			if (worker.EnqueueMoveMessageTo(*fFolder, moves[i].uid,
					&moves[i].movedRef, moves[i].target) != B_OK)
				fFolder->RestoreMessage(moves[i].uid, moves[i].movedRef);
		}

		for (size_t i = 0; i < flagUpdates.size(); i++) {
			worker.EnqueueUpdateFlags(*fFolder, flagUpdates[i].first,
				flagUpdates[i].second);
		}
		for (size_t i = 0; i < trashUIDs.size(); i++) {
			if (worker.EnqueueMoveMessage(*fFolder, trashUIDs[i], NULL, NULL)
					!= B_OK)
				fFolder->MoveFailed(trashUIDs[i]);
		}

		// After the moves to the Trash: a message may have to come back
		// from there.
		if (fFolder->HasRestored())
			worker.EnqueueRestoreMessages(*fFolder);
	}
// SPDX-SnippetEnd

	enum State {
		INIT,
		SELECT,
		FETCH_ENTRIES,
		DONE
	};

	IMAPConnectionWorker&	fWorker;
	BObjectList<IMAPFolder>	fFolders;
	State					fState;
	IMAPFolder*				fFolder;
	IMAPMailbox*			fMailbox;
	uint32					fFirstIndex;
	uint32					fLastIndex;
	uint64					fTotalEntries;
	uint64					fTotalBytes;
	WorkerCommandList		fFetchCommands;
	MessageUIDList			fUIDsToFetch;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	uint32					fUIDValidity;
// SPDX-SnippetEnd
};


class UpdateFlagsCommand : public WorkerCommand {
public:
	UpdateFlagsCommand(IMAPFolder& folder, IMAPMailbox& mailbox,
		MessageUIDList& entries, uint32 flags)
		:
		fFolder(folder),
		fMailbox(mailbox),
		fEntries(entries),
		fFlags(flags)
	{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		fUIDValidity = folder.UIDValidity();
// SPDX-SnippetEnd
	}

	virtual status_t Process(IMAPConnectionWorker& worker)
	{
		if (fEntries.empty())
			return B_OK;

		fUID = *fEntries.begin();
		fEntries.erase(fEntries.begin());

		status_t status = WorkerPrivate(worker).SelectMailbox(fFolder);
		if (status == B_OK) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// The UID is of another message now, or of none.
			if (fFolder.UIDValidity() != fUIDValidity)
				return B_OK;
// SPDX-SnippetEnd
			IMAP::Protocol& protocol = WorkerPrivate(worker).Protocol();
			IMAP::SetFlagsCommand set(fUID, fFlags);
			status = protocol.ProcessCommand(set);
		}

		return status;
	}

	virtual bool IsDone() const
	{
		return fEntries.empty();
	}

private:
	IMAPFolder&				fFolder;
	IMAPMailbox&			fMailbox;
	MessageUIDList			fEntries;
	uint32					fUID;
	uint32					fFlags;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	uint32					fUIDValidity;
// SPDX-SnippetEnd
};


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Moves one message on the server: to \a target, or with no target to
	the server's Trash (out of the Trash: removed for good). The local
	file was moved already. After a move to another folder, the moved file
	gets its new UID when the server says it (COPYUID). Without it, the
	file is removed, and the check that follows fetches the message in its
	new folder. When the server refuses, a moved file goes back where it
	came from.

	"OK" does not say that the message was there: a UID that is gone is not
	an error (RFC 3501, 6.4.8). Then the file may be the last copy, and it
	stays, as a file of this computer only.
*/
class MoveMessageCommand : public WorkerCommand {
public:
	MoveMessageCommand(IMAPFolder& folder, uint32 uid,
		const entry_ref* movedRef, const BString& target)
		:
		fFolder(folder),
		fTarget(target),
		fUID(uid),
		fUIDValidity(folder.UIDValidity())
	{
		// The target by its name, not by its folder object: a move kept
		// from before a restart is sent the same way (code review L6).
		if (movedRef != NULL)
			fMovedRef = *movedRef;
	}

	virtual status_t Process(IMAPConnectionWorker& worker)
	{
		WorkerPrivate workerPrivate(worker);
		IMAP::Protocol& protocol = workerPrivate.Protocol();

		BString destination;
		IMAP::CopiedMessages copied;
		status_t status = workerPrivate.SelectMailbox(fFolder);
		if (status == B_OK && fFolder.UIDValidity() != fUIDValidity) {
			// The UID is of another message now, or of none.
			IMAPFolder::KeepAsCopy(fMovedRef, fUID);
			return B_OK;
		}
		// Restored while this was waiting: it stays.
		if (fTarget.IsEmpty() && !fFolder.WantsTrash(fUID))
			return B_OK;

		// With UIDPLUS the server says what it moved (COPYUID). Without it,
		// this is the only way to know that there is something to move.
		bool exists = false;
		if (status == B_OK && !fTarget.IsEmpty()
			&& !protocol.Capabilities().Contains("UIDPLUS")) {
			IMAP::SearchCommand search(fUID);
			status = protocol.ProcessCommand(search);
			const MessageUIDList& found = search.UIDs();
			exists = std::find(found.begin(), found.end(), fUID)
				!= found.end();
		}

		if (status == B_OK) {
			if (!fTarget.IsEmpty())
				destination = fTarget;
			else
				status = workerPrivate.TrashMailbox(destination);
		}

		if (status == B_OK) {
			IMAP::MessageUIDList uids;
			uids.push_back(fUID);
			if (fTarget.IsEmpty() && destination == fFolder.MailboxName()) {
				status = protocol.ExpungeMessages(uids);
				if (status == B_NOT_SUPPORTED) {
					// No UIDPLUS: marked deleted, as before.
					BString uidSet;
					uidSet << fUID;
					IMAP::AddFlagsCommand deleted(uidSet, IMAP::kDeleted);
					status = protocol.ProcessCommand(deleted);
				}
			} else
				status = protocol.MoveMessages(uids,
					destination.String(), &copied);
		}

		if (status == B_OK) {
			fFolder.MoveDone(fUID);
			std::map<uint32, uint32>::const_iterator found
				= copied.uids.find(fUID);
			if (fTarget.IsEmpty() && found != copied.uids.end()) {
				// Restored later, it is found there by this UID.
				fFolder.SetTrashUID(fUID, copied.uidValidity, found->second);
			}
			if (!fTarget.IsEmpty() && !_Adopt(worker, copied)) {
				if (!exists && found == copied.uids.end())
					IMAPFolder::KeepAsCopy(fMovedRef, fUID);
				else if (fFolder.IsMessage(fMovedRef, fUID)) {
					// Only this message; the file may be another one by now.
					BEntry(&fMovedRef).Remove();
				}
				// The worker that checks the target fetches the message
				// there; it may be another one (code review W11, Dec
				// 2026). Through the protocol's looper: a worker never
				// takes its worker lock.
				BMessage check(kMsgCheckMailbox);
				check.AddString("mailbox", fTarget);
				worker.Owner().PostMessage(&check);
			}
			return B_OK;
		}

		fprintf(stderr, "IMAP: moving message %" B_PRIu32 " of %s failed: "
			"%s\n", fUID, fFolder.MailboxName().String(), strerror(status));
		if (!fTarget.IsEmpty())
			fFolder.RestoreMessage(fUID, fMovedRef);
		else
			fFolder.MoveFailed(fUID);

		// A NO or BAD answer is this message's problem; only a lost
		// connection ends the worker.
		if (status == B_NOT_ALLOWED || status == B_BAD_VALUE)
			return B_OK;
		return status;
	}

private:
	/*!	Here on the worker, not through the protocol's looper: its next
		command may check the target already, and would fetch the message.
	*/
	bool _Adopt(IMAPConnectionWorker& worker,
		const IMAP::CopiedMessages& copied)
	{
		std::map<uint32, uint32>::const_iterator found
			= copied.uids.find(fUID);
		IMAPFolder* target = worker.Owner().FolderNamed(fTarget);
		if (found == copied.uids.end() || target == NULL
			|| !fFolder.IsMessage(fMovedRef, fUID)
			|| !target->AdoptMessage(fMovedRef, copied.uidValidity,
				found->second))
			return false;

		printf("IMAP: message %" B_PRIu32 " of %s is %" B_PRIu32 " in %s\n",
			fUID, fFolder.MailboxName().String(), found->second,
			fTarget.String());
		return true;
	}

private:
	IMAPFolder&				fFolder;
	BString					fTarget;
	entry_ref				fMovedRef;
	uint32					fUID;
	uint32					fUIDValidity;
};


/*!	Puts the messages back on the server whose files came back to a folder
	(#5192). A message that is still in the folder there stays. Else it is
	moved back from the server's Trash, found by the UID that it got there or
	by its Message-ID, or sent again when it is not there anymore.

	The file gets the UID that the server has for it, and is a message of
	the folder again. As long as that is not certain, it is only a file:
	nothing removes it.
*/
class RestoreMessagesCommand : public WorkerCommand {
public:
	RestoreMessagesCommand(IMAPFolder& folder)
		:
		fFolder(folder)
	{
	}

	virtual status_t Process(IMAPConnectionWorker& worker)
	{
		IMAPFolder::RestoredMessage message;
		if (!fFolder.TakeRestored(message))
			return B_OK;

		status_t status = _Restore(worker, message);
		if (status == B_OK)
			return B_OK;

		fprintf(stderr, "IMAP: restoring message %" B_PRIu32 " of %s failed: "
			"%s\n", message.uid, fFolder.MailboxName().String(),
			strerror(status));
		// A NO or BAD answer, or a file that cannot be read: again at the
		// next start. Only a lost connection ends the worker.
		if (WorkerPrivate(worker).Protocol().IsConnected())
			return B_OK;
		fFolder.ReturnRestored(message);
		return status;
	}

	virtual bool IsDone() const
	{
		return !fFolder.HasRestored();
	}

private:
	status_t _Restore(IMAPConnectionWorker& worker,
		const IMAPFolder::RestoredMessage& message)
	{
		WorkerPrivate workerPrivate(worker);
		IMAP::Protocol& protocol = workerPrivate.Protocol();

		status_t status = workerPrivate.SelectMailbox(fFolder);
		if (status != B_OK)
			return status;
		// It may have been removed or moved again, or have another UID by
		// now. And with another UIDVALIDITY, its UID says nothing.
		if (fFolder.UIDValidity() != message.uidValidity
			|| !fFolder.IsMessage(message.ref, message.uid))
			return B_OK;

		BString messageID = IMAPFolder::MessageID(message.ref);
		uint32 uid;
		bool hasOther;
		status = _FindHere(protocol, message, messageID, uid, hasOther);
		if (status != B_OK)
			return status;
		if (uid != 0)
			return _Adopt(protocol, message, uid);

		IMAP::CopiedMessages back;
		bool isBack;
		status = _MoveFromTrash(workerPrivate, message.uid, messageID, back,
			isBack);
		if (status != B_OK)
			return status;
		if (!isBack && hasOther) {
			// The message is back already, with a file of its own.
			IMAPFolder::KeepAsCopy(message.ref, message.uid);
			return B_OK;
		}
		if (!isBack) {
			status = _Send(protocol, message, back);
			// Not all of the message, and it is nowhere: nothing to send.
			if (status == B_ENTRY_NOT_FOUND)
				return B_OK;
			if (status != B_OK)
				return status;
		}

		status = workerPrivate.SelectMailbox(fFolder);
		if (status != B_OK)
			return status;
		if (!back.uids.empty() && back.uidValidity == fFolder.UIDValidity())
			return _Adopt(protocol, message, back.uids.begin()->second);

		// The server did not say the new UID.
		uid = 0;
		if (!messageID.IsEmpty()) {
			status = _FindHere(protocol, message, messageID, uid, hasOther);
			if (status != B_OK)
				return status;
		}
		if (uid != 0)
			return _Adopt(protocol, message, uid);

		// The message is on the server, and will be fetched. Without this,
		// it would be sent again at every start.
		IMAPFolder::KeepAsCopy(message.ref, message.uid);
		return B_OK;
	}

	/*!	Looks for the message in its folder: \a uid is its old UID, or the
		newest without a file. \a hasOther: there is one, but it has a file.
	*/
	status_t _FindHere(IMAP::Protocol& protocol,
		const IMAPFolder::RestoredMessage& message, const BString& messageID,
		uint32& uid, bool& hasOther)
	{
		uid = 0;
		hasOther = false;
		IMAP::SearchCommand byID(messageID);
		IMAP::SearchCommand byUID(message.uid);
		IMAP::SearchCommand& search = messageID.IsEmpty() ? byUID : byID;
		status_t status = protocol.ProcessCommand(search);
		if (status != B_OK)
			return status;

		const MessageUIDList& uids = search.UIDs();
		for (size_t i = 0; i < uids.size(); i++) {
			if (uids[i] == message.uid) {
				uid = uids[i];
				return B_OK;
			}
			if (fFolder.HasFile(uids[i]))
				hasOther = true;
			else
				uid = std::max(uid, uids[i]);
		}
		return B_OK;
	}

	status_t _MoveFromTrash(WorkerPrivate& workerPrivate, uint32 uid,
		const BString& messageID, IMAP::CopiedMessages& back, bool& isBack)
	{
		isBack = false;
		BString trash;
		uint32 trashUIDValidity;
		uint32 trashUID = fFolder.TrashUID(uid, trashUIDValidity);
		if (trashUID == 0 && messageID.IsEmpty())
			return B_OK;
		status_t status = workerPrivate.TrashMailbox(trash);
		if (status != B_OK || trash == fFolder.MailboxName())
			return status;
		uint32 uidValidity;
		status = workerPrivate.SelectOther(trash, uidValidity);
		if (status != B_OK)
			return status;

		MessageUIDList uids;
		if (trashUID != 0 && trashUIDValidity == uidValidity) {
			IMAP::SearchCommand search(trashUID);
			status = workerPrivate.Protocol().ProcessCommand(search);
			if (status != B_OK)
				return status;
			const MessageUIDList& found = search.UIDs();
			if (std::find(found.begin(), found.end(), trashUID)
					!= found.end())
				uids.push_back(trashUID);
		}
		if (uids.empty() && !messageID.IsEmpty()) {
			IMAP::SearchCommand search(messageID);
			status = workerPrivate.Protocol().ProcessCommand(search);
			if (status != B_OK)
				return status;
			// The one that came in last.
			const MessageUIDList& found = search.UIDs();
			if (!found.empty())
				uids.push_back(*std::max_element(found.begin(), found.end()));
		}
		if (uids.empty())
			return B_OK;
		status = workerPrivate.Protocol().MoveMessages(uids,
			fFolder.MailboxName().String(), &back);
		isBack = status == B_OK;
		return status;
	}

	status_t _Send(IMAP::Protocol& protocol,
		const IMAPFolder::RestoredMessage& message,
		IMAP::CopiedMessages& back)
	{
		char* data;
		size_t size;
		status_t status = IMAPFolder::ReadMessage(message.ref, data, size);
		if (status != B_OK)
			return status;

		IMAP::AppendCommand append(protocol, fFolder.MailboxName().String(),
			fFolder.StoredFlags(message.ref) & ~IMAP::kDeleted, data, size);
		status = protocol.ProcessCommand(append);
		free(data);
		if (status == B_OK && append.UID() != 0) {
			back.uidValidity = append.UIDValidity();
			back.uids[message.uid] = append.UID();
		}
		return status;
	}

	status_t _Adopt(IMAP::Protocol& protocol,
		const IMAPFolder::RestoredMessage& message, uint32 uid)
	{
		// Without MOVE and UIDPLUS, a move leaves the message behind marked
		// deleted, and the mark is copied with it.
		IMAP::RemoveFlagsCommand undelete(uid, IMAP::kDeleted);
		status_t status = protocol.ProcessCommand(undelete);
		if (status != B_OK)
			return status;

		printf("IMAP: message %" B_PRIu32 " of %s was restored, it is %"
			B_PRIu32 "\n", message.uid, fFolder.MailboxName().String(), uid);
		if (!fFolder.AdoptMessage(message.ref, fFolder.UIDValidity(), uid,
				true))
			IMAPFolder::KeepAsCopy(message.ref, message.uid);
		return B_OK;
	}

private:
	IMAPFolder&				fFolder;
};
// SPDX-SnippetEnd


struct CommandDelete
{
	inline void operator()(WorkerCommand* command)
	{
		delete command;
	}
};


/*!	An auto deleter similar to ObjectDeleter that calls SyncCommandDone()
	for all SyncCommands.
*/
struct CommandDeleter : BPrivate::AutoDeleter<WorkerCommand, CommandDelete>
{
	CommandDeleter(IMAPConnectionWorker& worker, WorkerCommand* command)
		:
		BPrivate::AutoDeleter<WorkerCommand, CommandDelete>(command),
		fWorker(worker)
	{
	}

	~CommandDeleter()
	{
		if (dynamic_cast<SyncCommand*>(Get()) != NULL)
			WorkerPrivate(fWorker).SyncCommandDone();
	}

private:
	IMAPConnectionWorker&	fWorker;
};


// #pragma mark -


IMAPConnectionWorker::IMAPConnectionWorker(IMAPProtocol& owner,
	const Settings& settings, bool main)
	:
	fOwner(owner),
	fSettings(settings),
	fPendingCommandsSemaphore(-1),
	fIdleBox(NULL),
	fMain(main),
	fStopped(false)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// These had no value before the first connection; fSyncPending is
	// read by EnqueueCheckMailboxes() right away.
	fSyncPending = 0;
	fSelectedBox = NULL;
	fMessagesExist = 0;
	fThread = -1;
	fIdle = false;
	fIdleSelect = false;
// SPDX-SnippetEnd
	fExistsHandler.SetListener(this);
	fProtocol.AddHandler(fExistsHandler);

	fExpungeHandler.SetListener(this);
	fProtocol.AddHandler(fExpungeHandler);
}


IMAPConnectionWorker::~IMAPConnectionWorker()
{
	puts("worker quit");
	delete_sem(fPendingCommandsSemaphore);
	_Disconnect();
}


bool
IMAPConnectionWorker::HasMailboxes() const
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	BAutolock locker(
		const_cast<IMAPConnectionWorker*>(this)->fMailboxesLocker);
// SPDX-SnippetEnd
	return !fMailboxes.empty();
}


uint32
IMAPConnectionWorker::CountMailboxes() const
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	BAutolock locker(
		const_cast<IMAPConnectionWorker*>(this)->fMailboxesLocker);
// SPDX-SnippetEnd
	return fMailboxes.size();
}


void
IMAPConnectionWorker::AddMailbox(IMAPFolder* folder)
{
	BAutolock locker(fLocker);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	BAutolock mailboxesLocker(fMailboxesLocker);
// SPDX-SnippetEnd

	fMailboxes.insert(std::make_pair(folder, (IMAPMailbox*)NULL));

	// Prefer to have the INBOX in idle mode over other mail boxes
	if (fIdleBox == NULL || folder->MailboxName().ICompare("INBOX") == 0)
		fIdleBox = folder;
}


void
IMAPConnectionWorker::RemoveAllMailboxes()
{
	BAutolock locker(fLocker);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Taken out under fMailboxesLocker, cleaned up without it.
	MailboxMap mailboxes;
	{
		BAutolock mailboxesLocker(fMailboxesLocker);
		mailboxes.swap(fMailboxes);
		fIdleBox = NULL;
	}

	// Reset listeners, and delete the mailboxes
	MailboxMap::iterator iterator = mailboxes.begin();
	for (; iterator != mailboxes.end(); iterator++) {
		iterator->first->SetListener(NULL);
		delete iterator->second;
	}
// SPDX-SnippetEnd
}


status_t
IMAPConnectionWorker::Run()
{
	fPendingCommandsSemaphore = create_sem(0, "imap pending commands");
	if (fPendingCommandsSemaphore < 0)
		return fPendingCommandsSemaphore;

	fThread = spawn_thread(&_Worker, "imap connection worker",
		B_NORMAL_PRIORITY, this);
	if (fThread < 0)
		return fThread;

	resume_thread(fThread);
	return B_OK;
}


void
IMAPConnectionWorker::Quit()
{
	printf("IMAP: worker %p: enqueue quit\n", this);
	BAutolock qlocker(fQueueLocker);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	while (!fPendingCommands.IsEmpty()) {
		WorkerCommand* command = fPendingCommands.RemoveItemAt(0);
		command->Abort(B_CANCELED);
		delete command;
	}
// SPDX-SnippetEnd
	_EnqueueCommand(new QuitCommand());
}


status_t
IMAPConnectionWorker::EnqueueCheckSubscribedFolders()
{
	printf("IMAP: worker %p: enqueue check subscribed folders\n", this);
	return _EnqueueCommand(new CheckSubscribedFoldersCommand());
}


status_t
IMAPConnectionWorker::EnqueueCheckMailboxes()
{
	// Do not schedule checking mailboxes again if we're still working on
	// those.
	if (fSyncPending > 0)
		return B_OK;

	printf("IMAP: worker %p: enqueue check mailboxes\n", this);
	return _EnqueueCommand(new CheckMailboxesCommand(*this));
}


status_t
IMAPConnectionWorker::EnqueueFetchBody(IMAPFolder& folder, uint32 uid,
	const BMessenger& replyTo)
{
	IMAPMailbox* mailbox = _MailboxFor(folder);
	if (mailbox == NULL)
		return B_ENTRY_NOT_FOUND;

	std::vector<uint32> uids;
	uids.push_back(uid);

	return _EnqueueCommand(new FetchBodiesCommand(folder, *mailbox, uids,
		&replyTo));
}


status_t
IMAPConnectionWorker::EnqueueUpdateFlags(IMAPFolder& folder, uint32 uid,
	uint32 flags)
{
	IMAPMailbox* mailbox = _MailboxFor(folder);
	if (mailbox == NULL)
		return B_ENTRY_NOT_FOUND;

	std::vector<uint32> uids;
	uids.push_back(uid);

	return _EnqueueCommand(new UpdateFlagsCommand(folder, *mailbox, uids,
		flags));
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
status_t
IMAPConnectionWorker::EnqueueMoveMessage(IMAPFolder& folder, uint32 uid,
	const entry_ref* movedRef, IMAPFolder* target)
{
	// Called on the looper thread: only looks, creates no mailbox, and
	// never takes fLocker, which a command holds while on the network.
	{
		BAutolock locker(fMailboxesLocker);
		if (fMailboxes.find(&folder) == fMailboxes.end())
			return B_ENTRY_NOT_FOUND;
	}

	return _EnqueueCommand(new MoveMessageCommand(folder, uid, movedRef,
		target != NULL ? target->MailboxName() : BString()));
}


status_t
IMAPConnectionWorker::EnqueueMoveMessageTo(IMAPFolder& folder, uint32 uid,
	const entry_ref* movedRef, const BString& target)
{
	{
		BAutolock locker(fMailboxesLocker);
		if (fMailboxes.find(&folder) == fMailboxes.end())
			return B_ENTRY_NOT_FOUND;
	}

	return _EnqueueCommand(new MoveMessageCommand(folder, uid, movedRef,
		target));
}


status_t
IMAPConnectionWorker::EnqueueRestoreMessages(IMAPFolder& folder)
{
	{
		BAutolock locker(fMailboxesLocker);
		if (fMailboxes.find(&folder) == fMailboxes.end())
			return B_ENTRY_NOT_FOUND;
	}

	return _EnqueueCommand(new RestoreMessagesCommand(folder));
}
// SPDX-SnippetEnd


// #pragma mark - Handler listener


void
IMAPConnectionWorker::MessageExistsReceived(uint32 count)
{
	printf("Message exists: %" B_PRIu32 "\n", count);
	fMessagesExist = count;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The SELECT before IDLE reports what the last check just saw; a
	// check for it would select the other mailboxes, and then this one
	// again, for ever.
	if (fIdleSelect)
		return;
// SPDX-SnippetEnd

	// TODO: We might want to trigger another check even during sync
	// (but only one), if this isn't the result of a SELECT
	EnqueueCheckMailboxes();
}


void
IMAPConnectionWorker::MessageExpungeReceived(uint32 index)
{
	printf("Message expunge: %" B_PRIu32 "\n", index);
	if (fSelectedBox == NULL)
		return;

	BAutolock locker(fLocker);

	IMAPMailbox* mailbox = _MailboxFor(*fSelectedBox);
	if (mailbox != NULL) {
		mailbox->RemoveMessageEntry(index);
		// TODO: remove message from folder
	}
}


// #pragma mark - private


status_t
IMAPConnectionWorker::_Worker()
{
	status_t status = B_OK;

	while (!fStopped) {
		BAutolock qlocker(fQueueLocker);

		if (fPendingCommands.IsEmpty()) {
			if (!fIdle)
				_Disconnect();
			qlocker.Unlock();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			if (fIdle) {
				_Idle();
				continue;
			}
// SPDX-SnippetEnd
			_WaitForCommands();
			continue;
		}

		WorkerCommand* command = fPendingCommands.RemoveItemAt(0);
		if (command == NULL)
			continue;

		qlocker.Unlock();
		BAutolock locker(fLocker);
		CommandDeleter deleter(*this, command);

		if (dynamic_cast<QuitCommand*>(command) == NULL) { // do not connect on QuitCommand
			status = _Connect();
			if (status != B_OK)
				break;
		}

		status = command->Process(*this);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		if (status != B_OK) {
			command->Abort(status);
			break;
		}
// SPDX-SnippetEnd

		if (!command->IsDone()) {
			deleter.Detach();
			command->SetContinuation();
			locker.Unlock();
			_EnqueueCommand(command);
		}
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The worker ends: what is still queued will not run, and was leaked
	// (code review C7, Dec 2026).
	{
		BAutolock qlocker(fQueueLocker);
		while (!fPendingCommands.IsEmpty()) {
			WorkerCommand* command = fPendingCommands.RemoveItemAt(0);
			command->Abort(status != B_OK ? status : B_CANCELED);
			delete command;
		}
	}
// SPDX-SnippetEnd

	fOwner.WorkerQuit(this);
	return status;
}


/*!	Enqueues the given command to the worker queue. This method will take
	over ownership of the given command even in the error case.
*/
status_t
IMAPConnectionWorker::_EnqueueCommand(WorkerCommand* command)
{
	BAutolock qlocker(fQueueLocker);

	if (!fPendingCommands.AddItem(command)) {
		delete command;
		return B_NO_MEMORY;
	}

	if (dynamic_cast<SyncCommand*>(command) != NULL
		&& !command->IsContinuation())
		fSyncPending++;

	qlocker.Unlock();
	release_sem(fPendingCommandsSemaphore);
	return B_OK;
}


void
IMAPConnectionWorker::_WaitForCommands()
{
	int32 count = 1;
	get_sem_count(fPendingCommandsSemaphore, &count);
	if (count < 1)
		count = 1;

	while (acquire_sem_etc(fPendingCommandsSemaphore, count, 0,
			B_INFINITE_TIMEOUT) == B_INTERRUPTED);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Waits in IDLE on the idle mailbox until a command is queued, the
	server ends it, or kIdleTime has passed. New mail comes in as EXISTS,
	which queues a check. When IDLE fails, this connection stops using it:
	the worker disconnects and waits as without IDLE, and tries again on
	the next connection.
*/
void
IMAPConnectionWorker::_Idle()
{
	// The commands that came in are in the queue: their counts go, and
	// anything queued from now on wakes IDLE.
	int32 count = 0;
	if (get_sem_count(fPendingCommandsSemaphore, &count) == B_OK && count > 0) {
		acquire_sem_etc(fPendingCommandsSemaphore, count, B_RELATIVE_TIMEOUT,
			0);
	}
	{
		BAutolock qlocker(fQueueLocker);
		if (!fPendingCommands.IsEmpty() || fStopped)
			return;
	}

	status_t status = B_ERROR;
	{
		BAutolock locker(fLocker);
		if (fIdleBox != NULL) {
			status = _Connect();
			if (status == B_OK && fIdle) {
				fIdleSelect = true;
				status = _SelectMailbox(*fIdleBox, NULL);
				fIdleSelect = false;
			} else if (status == B_OK)
				status = B_NOT_SUPPORTED;
		}
	}

	// Not under fLocker: the main worker locks it to hand out mailboxes,
	// and that queues a check, which ends IDLE.
	if (status == B_OK)
		status = fProtocol.Idle(fPendingCommandsSemaphore, kIdleTime);

	if (status != B_OK) {
		printf("IMAP: worker %p: IDLE ended: %s\n", this, strerror(status));
		BAutolock locker(fLocker);
		fIdle = false;
		_Disconnect();
	}
}
// SPDX-SnippetEnd


status_t
IMAPConnectionWorker::_SelectMailbox(IMAPFolder& folder, uint32* _nextUID)
{
	if (fSelectedBox == &folder && _nextUID == NULL)
		return B_OK;

	IMAP::SelectCommand select(folder.MailboxName().String());

	status_t status = fProtocol.ProcessCommand(select);
	if (status == B_OK) {
		folder.SetUIDValidity(select.UIDValidity());
		if (_nextUID != NULL)
			*_nextUID = select.NextUID();
		fSelectedBox = &folder;
	}

	return status;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
status_t
IMAPConnectionWorker::_SelectOther(const BString& mailboxName,
	uint32& uidValidity)
{
	// The EXISTS of this mailbox is not a reason to check the others.
	fSelectedBox = NULL;
	fIdleSelect = true;
	IMAP::SelectCommand select(mailboxName);
	status_t status = fProtocol.ProcessCommand(select);
	fIdleSelect = false;
	uidValidity = select.UIDValidity();
	return status;
}


/*!	The server's Trash: the folder with the special use \\Trash
	(RFC 6154), else an existing folder with a common Trash name, else a
	new folder "Trash" (owner, 9 Dec 2026). Kept for the session.
*/
status_t
IMAPConnectionWorker::_TrashMailbox(BString& mailboxName)
{
	if (!fTrashMailbox.IsEmpty()) {
		mailboxName = fTrashMailbox;
		return B_OK;
	}

	status_t status = fProtocol.GetSpecialUseFolder("\\Trash",
		fTrashMailbox);
	if (status == B_ENTRY_NOT_FOUND) {
		static const char* kTrashNames[] = {
			"Trash", "Deleted Items", "Deleted Messages", "Deleted",
			"Bin", "Prullenbak", "Verwijderde items", "Papierkorb",
			"Gel\xc3\xb6schte Elemente", "Gel\xc3\xb6schte Objekte",
			"Corbeille", "\xc3\x89l\xc3\xa9ments supprim\xc3\xa9s",
			"Papelera", "Elementos eliminados", "Cestino",
			NULL
		};

		IMAP::FolderList folders;
		BString separator;
		status = fProtocol.GetFolders(folders, separator);
		for (int32 i = 0; status == B_OK && kTrashNames[i] != NULL
				&& fTrashMailbox.IsEmpty(); i++) {
			for (size_t j = 0; j < folders.size(); j++) {
				BString leaf = folders[j].folder;
				int32 index = separator.IsEmpty()
					? -1 : leaf.FindLast(separator);
				if (index >= 0)
					leaf.Remove(0, index + separator.Length());
				if (leaf.ICompare(kTrashNames[i]) == 0) {
					fTrashMailbox = folders[j].folder;
					break;
				}
			}
		}

		if (status == B_OK && fTrashMailbox.IsEmpty()) {
			status = fProtocol.CreateFolder("Trash");
			if (status == B_OK)
				fTrashMailbox = "Trash";
			else if (status == B_NOT_ALLOWED && !separator.IsEmpty()) {
				// Servers that keep every folder under INBOX.
				BString name("INBOX");
				name << separator << "Trash";
				status = fProtocol.CreateFolder(name.String());
				if (status == B_OK)
					fTrashMailbox = name;
			}
		}
	}

	if (status != B_OK) {
		fTrashMailbox.Truncate(0);
		return status;
	}

	mailboxName = fTrashMailbox;
	return B_OK;
}
// SPDX-SnippetEnd


IMAPMailbox*
IMAPConnectionWorker::_MailboxFor(IMAPFolder& folder)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Also called on the looper thread (EnqueueFetchBody()).
	BAutolock locker(fMailboxesLocker);
// SPDX-SnippetEnd
	MailboxMap::iterator found = fMailboxes.find(&folder);
	if (found == fMailboxes.end())
		return NULL;

	IMAPMailbox* mailbox = found->second;
	if (mailbox == NULL) {
		mailbox = new IMAPMailbox(fProtocol, folder.MailboxName());
		folder.SetListener(mailbox);
		found->second = mailbox;
	}
	return mailbox;
}


void
IMAPConnectionWorker::_SyncCommandDone()
{
	fSyncPending--;
}


bool
IMAPConnectionWorker::_IsQuitPending()
{
	BAutolock locker(fQueueLocker);
	WorkerCommand* nextCommand = fPendingCommands.ItemAt(0);
	return dynamic_cast<QuitCommand*>(nextCommand) != NULL;
}


status_t
IMAPConnectionWorker::_Connect()
{
	if (fProtocol.IsConnected())
		return B_OK;

	status_t status = B_INTERRUPTED;
	int tries = 10;
	while (tries-- > 0) {
		if (_IsQuitPending())
			break;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		// The password is wiped once the login is done (code review P1).
		// The string alone holds its buffer: Settings::Password() fills it
		// with one assignment and returns it, it is not copied (lead
		// review F3).
		BString password = fSettings.Password();
		status = fProtocol.Connect(fSettings.ServerAddress(),
			fSettings.Username(), password, fSettings.UseSSL(),
			fSettings.UseStartTLS());
		IMAP::wipe_string(password);
// SPDX-SnippetEnd
		if (status == B_OK)
			break;

		// Wait for 1 second, and try again
		snooze(1000000);
	}
	// TODO: if other workers are connected, but it fails for us, we need to
	// remove this worker, and reduce the number of concurrent connections
	if (status != B_OK)
		return status;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	fIdle = fSettings.IdleMode() && fProtocol.Capabilities().Contains("IDLE");
// SPDX-SnippetEnd
	return B_OK;
}


void
IMAPConnectionWorker::_Disconnect()
{
	fProtocol.Disconnect();
	fSelectedBox = NULL;
}


/*static*/ status_t
IMAPConnectionWorker::_Worker(void* _self)
{
	IMAPConnectionWorker* self = (IMAPConnectionWorker*)_self;
	status_t status = self->_Worker();

	delete self;
	return status;
}
