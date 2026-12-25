/*
 * Copyright 2013-2016, Axel Dörfler, axeld@pinc-software.de.
 * Distributed under the terms of the MIT License.
 */
#ifndef IMAP_PROTOCOL_H
#define IMAP_PROTOCOL_H


#include <map>

#include <MailProtocol.h>
#include <ObjectList.h>

#include <locks.h>

#include "Commands.h"
#include "Settings.h"


class IMAPConnectionWorker;
class IMAPFolder;
namespace IMAP {
	class Protocol;
}


typedef std::map<BString, IMAPFolder*> FolderMap;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Posted by a worker: a message was moved into the mailbox "mailbox".
static const uint32 kMsgCheckMailbox = 'Imck';
// SPDX-SnippetEnd


class IMAPProtocol : public BInboundMailProtocol {
public:
								IMAPProtocol(
									const BMailAccountSettings& settings);
	virtual						~IMAPProtocol();

			status_t			CheckSubscribedFolders(
									IMAP::Protocol& protocol, bool idle);
			void				WorkerQuit(IMAPConnectionWorker* worker);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// What the rules of the person did with the message.
			BMailFilterAction	MessageStored(IMAPFolder& folder,
									entry_ref& ref, BFile& stream,
									uint32 fetchFlags, BMessage& attributes);

			// The folder of a mailbox, or NULL. For a worker, which must
			// not take the worker lock under its own.
			IMAPFolder*			FolderNamed(const BString& mailbox);
// SPDX-SnippetEnd

			status_t			UpdateMessageFlags(IMAPFolder& folder,
									uint32 uid, uint32 flags);

	virtual	status_t			SyncMessages();
	virtual	status_t			MarkMessageAsRead(const entry_ref& ref,
									read_flags flags = B_READ);

	virtual void				MessageReceived(BMessage* message);
	const ::Settings*			Settings() const { return &fSettings; }

protected:
	virtual status_t			HandleFetchBody(const entry_ref& ref,
									const BMessenger& replyTo);

			void				ReadyToRun();

private:
			IMAPFolder*			_CreateFolder(const BString& mailbox,
									const BString& separator);
			IMAPFolder*			_FolderFor(ino_t directory);
			status_t			_EnqueueCheckMailboxes();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			void				_HandleNodeMonitor(BMessage* message);
			bool				_IsTrash(dev_t device, ino_t directory) const;
			bool				_MayBeOnOtherDisk(IMAPFolder& folder, uint32 uid,
									const char* name) const;
			status_t			_EnqueueMove(IMAPFolder& folder, uint32 uid,
									const entry_ref* movedRef, IMAPFolder* target);
// SPDX-SnippetEnd

protected:
	typedef std::map<IMAPFolder*, IMAPConnectionWorker*> WorkerMap;
	typedef std::map<ino_t, IMAPFolder*> FolderNodeMap;

			::Settings			fSettings;
			mutex				fWorkerLock;
			BObjectList<IMAPConnectionWorker> fWorkers;
			WorkerMap			fWorkerMap;
			FolderMap			fFolders;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// Held to add to fFolders, and by FolderNamed(). Nothing is
			// locked under it.
			mutex				fFoldersLock;
// SPDX-SnippetEnd
			FolderNodeMap		fFolderNodeMap;
};


#endif	// IMAP_PROTOCOL_H