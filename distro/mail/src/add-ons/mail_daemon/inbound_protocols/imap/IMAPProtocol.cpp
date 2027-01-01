/*
 * Copyright 2013-2016, Axel Dörfler, axeld@pinc-software.de.
 * Distributed under the terms of the MIT License.
 */


#include "IMAPProtocol.h"

#include <Directory.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <sys/stat.h>
// SPDX-SnippetEnd
#include <Messenger.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <FindDirectory.h>
#include <NodeMonitor.h>
#include <Path.h>
#include <Query.h>
#include <Volume.h>
#include <VolumeRoster.h>
// SPDX-SnippetEnd

#include "IMAPConnectionWorker.h"
#include "IMAPFolder.h"
#include "Utilities.h"

#include <mail_util.h>

#include <system_revision.h>


IMAPProtocol::IMAPProtocol(const BMailAccountSettings& settings)
	:
	BInboundMailProtocol("IMAP", settings),
	fSettings(settings.Name(), settings.InboundSettings()),
	fWorkers(5)
{
	BPath destination = fSettings.Destination();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Mail is the person's own: folders 0700, messages 0600, also when
	// a query finds them (code review, 9 Dec 2026).
	status_t status = create_directory(destination.Path(), 0700);
	if (status == B_OK)
		chmod(destination.Path(), 0700);
// SPDX-SnippetEnd
	if (status != B_OK) {
		fprintf(stderr, "IMAP: Could not create destination directory %s: %s\n",
			destination.Path(), strerror(status));
	}

	mutex_init(&fWorkerLock, "imap worker lock");
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	mutex_init(&fFoldersLock, "imap folders lock");
// SPDX-SnippetEnd

	PostMessage(B_READY_TO_RUN);
}


IMAPProtocol::~IMAPProtocol()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	stop_watching(this);
// SPDX-SnippetEnd
	MutexLocker locker(fWorkerLock);
	std::vector<thread_id> threads;
	for (int32 i = 0; i < fWorkers.CountItems(); i++) {
		threads.push_back(fWorkers.ItemAt(i)->Thread());
		fWorkers.ItemAt(i)->Quit();
	}
	locker.Unlock();

	for (uint32 i = 0; i < threads.size(); i++)
		wait_for_thread(threads[i], NULL);

	FolderMap::iterator iterator = fFolders.begin();
	for (; iterator != fFolders.end(); iterator++) {
		IMAPFolder* folder = iterator->second;
		delete folder; // to stop thread
	}
}

status_t
IMAPProtocol::CheckSubscribedFolders(IMAP::Protocol& protocol, bool idle)
{
	// Get list of subscribed folders

	BStringList newFolders;
	BString separator;
	status_t status = protocol.GetSubscribedFolders(newFolders, separator);
	if (status != B_OK)
		return status;

	// Determine how many new mailboxes we have

	for (int32 i = 0; i < newFolders.CountStrings();) {
		if (fFolders.find(newFolders.StringAt(i)) != fFolders.end())
			newFolders.Remove(i);
		else
			i++;
	}

	int32 totalMailboxes = fFolders.size() + newFolders.CountStrings();
	int32 workersWanted = 1;
	if (idle)
		workersWanted = std::min(fSettings.MaxConnections(), totalMailboxes);

	MutexLocker locker(fWorkerLock);

	if (newFolders.IsEmpty() && fWorkers.CountItems() == workersWanted) {
		// Nothing to do - we've already distributed everything
		return _EnqueueCheckMailboxes();
	}

	// Remove mailboxes from workers
	for (int32 i = 0; i < fWorkers.CountItems(); i++) {
		fWorkers.ItemAt(i)->RemoveAllMailboxes();
	}
	fWorkerMap.clear();

	// Create/remove connection workers as allowed and needed
	while (fWorkers.CountItems() < workersWanted) {
		IMAPConnectionWorker* worker = new IMAPConnectionWorker(*this,
			fSettings);
		if (!fWorkers.AddItem(worker)) {
			delete worker;
			break;
		}

		status = worker->Run();
		if (status != B_OK) {
			fWorkers.RemoveItem(worker);
			delete worker;
		}
	}

	while (fWorkers.CountItems() > workersWanted) {
		IMAPConnectionWorker* worker
			= fWorkers.RemoveItemAt(fWorkers.CountItems() - 1);
		worker->Quit();
	}

	// Update known mailboxes
	for (int32 i = 0; i < newFolders.CountStrings(); i++) {
		const BString& mailbox = newFolders.StringAt(i);
		IMAPFolder* folder = _CreateFolder(mailbox, separator);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		if (folder != NULL) {
			MutexLocker foldersLocker(fFoldersLock);
			fFolders.insert(std::make_pair(mailbox, folder));
		}
// SPDX-SnippetEnd
	}

	// Distribute the mailboxes evenly to the workers
	FolderMap::iterator iterator = fFolders.begin();
	int32 index = 0;
	for (; iterator != fFolders.end(); iterator++) {
		IMAPConnectionWorker* worker = fWorkers.ItemAt(index);
		IMAPFolder* folder = iterator->second;
		worker->AddMailbox(folder);
		fWorkerMap.insert(std::make_pair(folder, worker));

		index = (index + 1) % fWorkers.CountItems();
	}

	// Start waiting workers
	return _EnqueueCheckMailboxes();
}


void
IMAPProtocol::WorkerQuit(IMAPConnectionWorker* worker)
{
	MutexLocker locker(fWorkerLock);
	fWorkers.RemoveItem(worker);

	WorkerMap::iterator iterator = fWorkerMap.begin();
	while (iterator != fWorkerMap.end()) {
		WorkerMap::iterator removed = iterator++;
		if (removed->second == worker)
			fWorkerMap.erase(removed);
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
BMailFilterAction
IMAPProtocol::MessageStored(IMAPFolder& folder, entry_ref& ref,
	BFile& stream, uint32 fetchFlags, BMessage& attributes)
{
	if ((fetchFlags & (IMAP::kFetchHeader | IMAP::kFetchBody))
			== (IMAP::kFetchHeader | IMAP::kFetchBody))
		return ProcessMessageFetched(ref, stream, attributes);
	if ((fetchFlags & IMAP::kFetchHeader) != 0)
		return ProcessHeaderFetched(ref, stream, attributes);
	if ((fetchFlags & IMAP::kFetchBody) != 0)
		NotifyBodyFetched(ref, stream, attributes);
	return B_NO_MAIL_ACTION;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
IMAPFolder*
IMAPProtocol::FolderNamed(const BString& mailbox)
{
	MutexLocker locker(fFoldersLock);
	FolderMap::const_iterator found = fFolders.find(mailbox);
	return found != fFolders.end() ? found->second : NULL;
}
// SPDX-SnippetEnd


status_t
IMAPProtocol::UpdateMessageFlags(IMAPFolder& folder, uint32 uid, uint32 flags)
{
	MutexLocker locker(fWorkerLock);

	WorkerMap::const_iterator found = fWorkerMap.find(&folder);
	if (found == fWorkerMap.end())
		return B_ERROR;

	IMAPConnectionWorker* worker = found->second;
	return worker->EnqueueUpdateFlags(folder, uid, flags);
}


status_t
IMAPProtocol::SyncMessages()
{
	puts("IMAP: sync");

	MutexLocker locker(fWorkerLock);
	if (fWorkers.IsEmpty()) {
		// Create main (and possibly initial) connection worker
		IMAPConnectionWorker* worker = new IMAPConnectionWorker(*this,
			fSettings, true);
		if (!fWorkers.AddItem(worker)) {
			delete worker;
			return B_NO_MEMORY;
		}

		worker->EnqueueCheckSubscribedFolders();
		return worker->Run();
	}
	fWorkers.ItemAt(0)->EnqueueCheckSubscribedFolders();
	return B_OK;
}


status_t
IMAPProtocol::MarkMessageAsRead(const entry_ref& ref, read_flags flags)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Read or unread goes to the server at once, as \Seen, on the worker
	// that checks the folder; not only at the next full check (code
	// review W1, Dec 2026).
	MutexLocker locker(fWorkerLock);
	IMAPFolder* folder = _FolderFor(ref.directory);
	if (folder == NULL || folder->Ref().device != ref.device)
		return B_ENTRY_NOT_FOUND;

	uint32 uid;
	status_t status = folder->GetMessageUID(ref, uid);
	if (status != B_OK)
		return status;

	uint32 newFlags;
	if (!folder->SetMessageSeen(uid, flags != B_UNREAD, newFlags))
		return B_OK;

	WorkerMap::const_iterator found = fWorkerMap.find(folder);
	if (found == fWorkerMap.end())
		return B_ERROR;
	return found->second->EnqueueUpdateFlags(*folder, uid, newFlags);
// SPDX-SnippetEnd
}


void
IMAPProtocol::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case B_READY_TO_RUN:
			ReadyToRun();
			break;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		case B_NODE_MONITOR:
			_HandleNodeMonitor(message);
			break;

		case kMsgCheckMailbox:
		{
			// A message was moved into this mailbox: its worker fetches
			// it now (code review W11).
			const char* name;
			if (message->FindString("mailbox", &name) != B_OK)
				break;
			MutexLocker locker(fWorkerLock);
			FolderMap::const_iterator folder = fFolders.find(BString(name));
			WorkerMap::const_iterator worker = folder != fFolders.end()
				? fWorkerMap.find(folder->second) : fWorkerMap.end();
			if (worker != fWorkerMap.end())
				worker->second->EnqueueCheckMailboxes();
			else
				_EnqueueCheckMailboxes();
			break;
		}
// SPDX-SnippetEnd

		default:
			BInboundMailProtocol::MessageReceived(message);
			break;
	}
}


status_t
IMAPProtocol::HandleFetchBody(const entry_ref& ref, const BMessenger& replyTo)
{
	printf("IMAP: fetch body %s\n", ref.name);
	MutexLocker locker(fWorkerLock);

	IMAPFolder* folder = _FolderFor(ref.directory);
	if (folder == NULL)
		return B_ENTRY_NOT_FOUND;

	uint32 uid;
	status_t status = folder->GetMessageUID(ref, uid);
	if (status != B_OK)
		return status;

	WorkerMap::const_iterator found = fWorkerMap.find(folder);
	if (found == fWorkerMap.end())
		return B_ERROR;

	IMAPConnectionWorker* worker = found->second;
	return worker->EnqueueFetchBody(*folder, uid, replyTo);
}


void
IMAPProtocol::ReadyToRun()
{
	const char* haikuRevision = __get_haiku_revision();
	if (haikuRevision[0] != '\0')
		printf("IMAP: version %s\n", haikuRevision);

	puts("IMAP: ready to run!");
	if (fSettings.IdleMode())
		SyncMessages();
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	A folder name from the server is safe when it is relative and none of
	its parts is empty, "." or "..": then the path stays in the account's
	folder (code review S1, Dec 2026).
*/
static bool
is_safe_folder_name(const BString& name)
{
	if (name.IsEmpty() || name.ByteAt(0) == '/')
		return false;

	int32 start = 0;
	while (start <= name.Length()) {
		int32 end = name.FindFirst('/', start);
		if (end < 0)
			end = name.Length();
		BString part;
		name.CopyInto(part, start, end - start);
		if (part.IsEmpty() || part == "." || part == "..")
			return false;
		for (int32 i = 0; i < part.Length(); i++) {
			if ((uint8)part.ByteAt(i) < 0x20)
				return false;
		}
		start = end + 1;
	}
	return true;
}
// SPDX-SnippetEnd


IMAPFolder*
IMAPProtocol::_CreateFolder(const BString& mailbox, const BString& separator)
{
	BString name = MailboxToFolderName(mailbox, separator);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The server chooses the mailbox name: it must stay a path inside the
	// account's folder (code review S1, Dec 2026).
	if (!is_safe_folder_name(name)) {
		fprintf(stderr, "IMAP: refusing mailbox name \"%s\"\n",
			mailbox.String());
		return NULL;
	}
// SPDX-SnippetEnd

	BPath path(fSettings.Destination());
	if (path.Append(name.String()) != B_OK) {
		fprintf(stderr, "Could not append path: %s\n", name.String());
		return NULL;
	}

	status_t status;
	BNode node(path.Path());

	if (node.InitCheck() == B_OK) {
		if (!node.IsDirectory()) {
			fprintf(stderr, "%s already exists and is not a directory\n",
				path.Path());
			return NULL;
		}
	} else {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		status = create_directory(path.Path(), 0700);
// SPDX-SnippetEnd
		if (status != B_OK) {
			fprintf(stderr, "Could not create path %s: %s\n", path.Path(),
				strerror(status));
			return NULL;
		}
		CopyMailFolderAttributes(path.Path());
	}

	entry_ref ref;
	status = get_ref_for_path(path.Path(), &ref);
	if (status != B_OK) {
		fprintf(stderr, "Could not get ref for %s: %s\n", path.Path(),
			strerror(status));
		return NULL;
	}

	IMAPFolder* folder = new IMAPFolder(*this, mailbox, ref);
	status = folder->Init();
	if (status != B_OK) {
		fprintf(stderr, "Initializing folder %s failed: %s\n", path.Path(),
			strerror(status));
		delete folder;
		return NULL;
	}

	fFolderNodeMap.insert(std::make_pair(folder->NodeID(), folder));
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// A message moved to another folder of the account, or to the Trash,
	// is moved on the server too (owner, 9 Dec 2026).
	// Only the account's own folders, owned by the person this
	// mail_daemon runs as.
	node_ref nodeRef;
	nodeRef.device = ref.device;
	nodeRef.node = folder->NodeID();
	if (!IMAPFolder::IsOwn(ref)) {
		fprintf(stderr, "IMAP: %s is not this person's, not watched\n",
			path.Path());
		status = B_NOT_ALLOWED;
	} else
		status = watch_node(&nodeRef, B_WATCH_DIRECTORY, this);
	if (status != B_OK) {
		fprintf(stderr, "IMAP: cannot watch %s: %s\n", path.Path(),
			strerror(status));
	}
// SPDX-SnippetEnd
	return folder;
}


IMAPFolder*
IMAPProtocol::_FolderFor(ino_t directory)
{
	FolderNodeMap::const_iterator found = fFolderNodeMap.find(directory);
	if (found != fFolderNodeMap.end())
		return found->second;

	return NULL;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	A mail file left one of the account's folders. Moved to another
	folder of the account: the message moves there on the server. Moved
	to the Trash or removed: it goes to the server's Trash, when the
	account deletes on the server ("delete remote when local"). Moved
	out of the account anywhere else, also to another disk: the server
	keeps it.

	The files on the disk may be further than these messages, which come in
	one after the other. So a file is only the one that is meant when its
	name and its node are.
*/
void
IMAPProtocol::_HandleNodeMonitor(BMessage* message)
{
	int32 opcode;
	dev_t device;
	ino_t node;
	const char* name;
	if (message->FindInt32("opcode", &opcode) != B_OK
		|| message->FindInt32("device", &device) != B_OK
		|| message->FindInt64("node", &node) != B_OK
		|| message->FindString("name", &name) != B_OK)
		return;

	MutexLocker locker(fWorkerLock);

	if (opcode == B_ENTRY_REMOVED) {
		ino_t directory;
		if (message->FindInt64("directory", &directory) != B_OK)
			return;
		IMAPFolder* folder = _FolderFor(directory);
		if (folder == NULL || folder->Ref().device != device)
			return;

		entry_ref ref(device, directory, name);
		uint32 uid;
		if (folder->FindRemoved(ref, node, uid) != B_OK)
			return;

		// The folder remembers whether each UID still goes to the server's
		// Trash, so a move that is lost at quit is sent at the next start.
		bool trash = fSettings.DeleteRemoteWhenLocal()
			&& !_MayBeOnOtherDisk(*folder, uid, name);
		if (folder->DetachMessage(ref, node, uid, trash) == B_OK && trash
			&& _EnqueueMove(*folder, uid, NULL, NULL) != B_OK)
			folder->MoveFailed(uid);
		return;
	}

	if (opcode != B_ENTRY_MOVED)
		return;

	ino_t from;
	ino_t to;
	if (message->FindInt64("from directory", &from) != B_OK
		|| message->FindInt64("to directory", &to) != B_OK)
		return;

	IMAPFolder* source = _FolderFor(from);
	if (source == NULL || source->Ref().device != device) {
		// Into a folder from outside the account: a message that was here
		// before, restored from the Trash, goes back on the server too
		// (#5192). The next check does it when there is no worker now.
		entry_ref ref(device, to, name);
		IMAPFolder* folder = _FolderFor(to);
		if (folder == NULL || folder->Ref().device != device
			|| !IMAPFolder::IsOwn(ref) || !folder->AddRestored(ref))
			return;
		WorkerMap::const_iterator worker = fWorkerMap.find(folder);
		if (worker != fWorkerMap.end())
			worker->second->EnqueueRestoreMessages(*folder);
		return;
	}

	// Tracker may give the file a new name in the Trash.
	const char* fromName;
	if (message->FindString("from name", &fromName) != B_OK)
		fromName = name;
	entry_ref oldRef(device, from, fromName);

	if (from == to) {
		// Renamed in its folder: the folder follows the new name, or a
		// later removal would take the old name for a removed message.
		source->MessageRenamed(oldRef, entry_ref(device, to, name), node);
		return;
	}

	uint32 uid;
	IMAPFolder* target = _FolderFor(to);
	bool toTrash = target == NULL && _IsTrash(device, to);

	// Never act on a file of another person, wherever it went. One that is
	// gone from the Trash by now was one of this folder's messages.
	entry_ref newRef(device, to, name);
	if (!IMAPFolder::IsOwn(newRef)
		&& (!toTrash || BEntry(&newRef).Exists()))
		return;

	if (target == NULL && !toTrash) {
		// Out of the account: a copy to keep. The server keeps the
		// message, and this folder no longer acts on it, also after a
		// restart.
		source->DetachMessage(oldRef, node, uid, false);
		return;
	}

	if (target != NULL) {
		// The move is kept on disk until the server did it (code review
		// L6, Dec 2026).
		entry_ref movedRef(device, to, name);
		if (source->DetachMessageForMove(oldRef, node, uid,
				target->MailboxName(), movedRef) != B_OK)
			return;
		if (_EnqueueMove(*source, uid, &movedRef, target) != B_OK)
			source->RestoreMessage(uid, movedRef);
		return;
	}

	bool trash = toTrash && fSettings.DeleteRemoteWhenLocal();
	if (source->DetachMessage(oldRef, node, uid, trash) != B_OK)
		return;

	if (!trash)
		return;
	if (_EnqueueMove(*source, uid, NULL, NULL) != B_OK)
		source->MoveFailed(uid);
}


bool
IMAPProtocol::_IsTrash(dev_t device, ino_t directory) const
{
	BVolume volume(device);
	BPath path;
	if (volume.InitCheck() != B_OK
		|| find_directory(B_TRASH_DIRECTORY, &path, false, &volume) != B_OK)
		return false;

	node_ref trash;
	BNode node(path.Path());
	if (node.GetNodeRef(&trash) != B_OK)
		return false;

	return trash.device == device && trash.node == directory;
}


/*!	A move to another disk is a copy, and then the removal of the file here.
	The copy has the name and the attributes of the file. A disk without
	attributes, FAT for example, keeps none: such a copy is not found.
	Where it cannot be looked for, the server keeps the message.
*/
bool
IMAPProtocol::_MayBeOnOtherDisk(IMAPFolder& folder, uint32 uid,
	const char* name) const
{
	// '?' is any character: the ones that mean something in a query cannot
	// be escaped in a pattern.
	BString pattern(name);
	pattern.ReplaceSet("*?[]\\\"'%", '?');
	BString predicate;
	predicate << "name==\"" << pattern << "\"";

	BVolumeRoster roster;
	BVolume volume;
	while (roster.GetNextVolume(&volume) == B_OK) {
		if (volume.Device() == folder.Ref().device || !volume.KnowsQuery())
			continue;
		BQuery query;
		entry_ref ref;
		if (query.SetVolume(&volume) != B_OK
			|| query.SetPredicate(predicate.String()) != B_OK
			|| query.Fetch() != B_OK) {
			// It could not be looked for there.
			return true;
		}
		while (query.GetNextRef(&ref) == B_OK) {
			if (strcmp(ref.name, name) == 0 && folder.IsMessage(ref, uid))
				return true;
		}
	}
	return false;
}


//! Call with fWorkerLock held.
status_t
IMAPProtocol::_EnqueueMove(IMAPFolder& folder, uint32 uid,
	const entry_ref* movedRef, IMAPFolder* target)
{
	WorkerMap::const_iterator found = fWorkerMap.find(&folder);
	if (found == fWorkerMap.end())
		return B_ERROR;

	return found->second->EnqueueMoveMessage(folder, uid, movedRef, target);
}
// SPDX-SnippetEnd


status_t
IMAPProtocol::_EnqueueCheckMailboxes()
{
	for (int32 i = 0; i < fWorkers.CountItems(); i++) {
		fWorkers.ItemAt(i)->EnqueueCheckMailboxes();
	}

	return B_OK;
}


// #pragma mark -


extern "C" BInboundMailProtocol*
instantiate_inbound_protocol(const BMailAccountSettings& settings)
{
	return new IMAPProtocol(settings);
}
