/*
 * Copyright 2011-2016, Axel Dörfler, axeld@pinc-software.de.
 * Distributed under the terms of the MIT License.
 */
#ifndef IMAP_CONNECTION_WORKER_H
#define IMAP_CONNECTION_WORKER_H


#include <Locker.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <Entry.h>
// SPDX-SnippetEnd
#include <String.h>

#include "Protocol.h"


class IMAPFolder;
class IMAPMailbox;
class IMAPProtocol;
class Settings;
class WorkerCommand;
class WorkerPrivate;

typedef BObjectList<WorkerCommand> WorkerCommandList;


class IMAPConnectionWorker : public IMAP::ExistsListener,
	IMAP::ExpungeListener {
public:
								IMAPConnectionWorker(IMAPProtocol& owner,
									const Settings& settings,
									bool main = false);
	virtual						~IMAPConnectionWorker();

			bool				HasMailboxes() const;
			uint32				CountMailboxes() const;
			void				AddMailbox(IMAPFolder* folder);
			void				RemoveAllMailboxes();

			IMAPProtocol&		Owner() const { return fOwner; }
			bool				IsMain() const { return fMain; }
			bool				UsesIdle() const { return fIdle; }

			status_t			Run();
			thread_id			Thread() const { return fThread; }
			void				Quit();

			status_t			EnqueueCheckSubscribedFolders();
			status_t			EnqueueCheckMailboxes();
			status_t			EnqueueFetchBody(IMAPFolder& folder,
									uint32 uid, const BMessenger& replyTo);
			status_t			EnqueueUpdateFlags(IMAPFolder& folder,
									uint32 uid, uint32 flags);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			status_t			EnqueueMoveMessage(IMAPFolder& folder,
									uint32 uid, const entry_ref* movedRef,
									IMAPFolder* target);
			// As above, the target by its mailbox name; empty: the Trash.
			status_t			EnqueueMoveMessageTo(IMAPFolder& folder,
									uint32 uid, const entry_ref* movedRef,
									const BString& target);
			// The files that came back, see IMAPFolder::AddRestored().
			status_t			EnqueueRestoreMessages(IMAPFolder& folder);
// SPDX-SnippetEnd

	// Handler listener
	virtual	void				MessageExistsReceived(uint32 index);
	virtual	void				MessageExpungeReceived(uint32 index);

private:
			status_t			_Worker();
			status_t			_EnqueueCommand(WorkerCommand* command);
			void				_WaitForCommands();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			void				_Idle();
// SPDX-SnippetEnd

			status_t			_SelectMailbox(IMAPFolder& folder,
									uint32* _nextUID);
			IMAPMailbox*		_MailboxFor(IMAPFolder& folder);
			IMAPFolder*			_Selected() const { return fSelectedBox; }
			void				_SyncCommandDone();
			uint32				_MessagesExist() const
									{ return fMessagesExist; }
			bool				_IsQuitPending();

			status_t			_Connect();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			status_t			_TrashMailbox(BString& mailboxName);
			status_t			_SelectOther(const BString& mailboxName,
									uint32& uidValidity);
// SPDX-SnippetEnd
			void				_Disconnect();

	static	status_t			_Worker(void* self);

private:
	typedef std::map<IMAPFolder*, IMAPMailbox*> MailboxMap;
	friend class WorkerPrivate;

			IMAPProtocol&		fOwner;
			const Settings&		fSettings;
			IMAP::Protocol		fProtocol;
			sem_id				fPendingCommandsSemaphore;
			WorkerCommandList	fPendingCommands;
			uint32				fSyncPending;

			IMAP::ExistsHandler	fExistsHandler;
			IMAP::ExpungeHandler fExpungeHandler;

			IMAPFolder*			fIdleBox;
			IMAPFolder*			fSelectedBox;
			MailboxMap			fMailboxes;
			uint32				fMessagesExist;

			BLocker				fLocker;
			BLocker				fQueueLocker;
			thread_id			fThread;
			bool				fMain;
			bool				fStopped;
			bool				fIdle;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			bool				fIdleSelect;
			BString				fTrashMailbox;
			// Guards fMailboxes and fIdleBox. fLocker is held while a
			// command waits on the network, so the looper thread, which
			// enqueues commands, must not take it.
			BLocker				fMailboxesLocker;
// SPDX-SnippetEnd
};


#endif	// IMAP_CONNECTION_WORKER_H
