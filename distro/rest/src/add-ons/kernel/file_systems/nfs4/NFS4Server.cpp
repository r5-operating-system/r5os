/*
 * Copyright 2012 Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Paweł Dziepak, pdziepak@quarnos.org
 */


#include "NFS4Server.h"

#include <AutoDeleter.h>

#include "FileSystem.h"
#include "Inode.h"
#include "Request.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "RootInode.h"
// SPDX-SnippetEnd
#include "WorkQueue.h"


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Finds the delegation for \a handle. It can be given up and deleted as soon
	as the lock of its list is released, so that is still held when one is
	found: the caller calls DelegationsUnlock() of \a fileSystem.
*/
static Delegation*
FindDelegationAndLock(DoublyLinkedList<FileSystem>& fileSystems,
	const FileHandle& handle, FileSystem*& fileSystem)
{
	fileSystem = fileSystems.Head();
	while (fileSystem != NULL) {
		DoublyLinkedList<Delegation>::Iterator iterator
			= fileSystem->DelegationsLock().GetIterator();
		while (Delegation* delegation = iterator.Next()) {
			if (delegation->fListedHandle == handle)
				return delegation;
		}
		fileSystem->DelegationsUnlock();

		fileSystem = fileSystems.GetNext(fileSystem);
	}

	return NULL;
}
// SPDX-SnippetEnd


NFS4Server::NFS4Server(RPC::Server* serv)
	:
	fThreadCancel(true),
	fWaitCancel(create_sem(0, NULL)),
	fLeaseTime(0),
	fClientIdLastUse(0),
	fUseCount(0),
	fServer(serv)
{
	ASSERT(serv != NULL);

	mutex_init(&fClientIdLock, NULL);
	mutex_init(&fFSLock, NULL);
	mutex_init(&fThreadStartLock, NULL);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// there is no thread until a file is opened
	fThread = -1;
	// no client ID yet
	fClientId = 0;
	// SPDX-SnippetEnd
}


NFS4Server::~NFS4Server()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	Stop();
	// SPDX-SnippetEnd

	delete_sem(fWaitCancel);
	mutex_destroy(&fClientIdLock);
	mutex_destroy(&fFSLock);
	mutex_destroy(&fThreadStartLock);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Ends the thread that renews the lease. */
void
NFS4Server::Stop()
{
	fThreadCancel = true;
	fUseCount = 0;
	release_sem(fWaitCancel);
	if (fThread >= 0) {
		status_t result;
		wait_for_thread(fThread, &result);
		fThread = -1;
	}
}
// SPDX-SnippetEnd


uint64
NFS4Server::ServerRebooted(uint64 clientId)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// First the lock: who comes second must wait until everything is reclaimed,
	// or it sends its request again with the old state.
	MutexLocker _(fFSLock);
	if (clientId != fClientId)
		return fClientId;

	fClientId = ClientId(clientId, true);

	// reclaim all opened files and held locks from all filesystems
	FileSystem* fs = fFileSystems.Head();
	// SPDX-SnippetEnd
	while (fs != NULL) {
		DoublyLinkedList<OpenState>::Iterator iterator
			= fs->OpenFilesLock().GetIterator();
		OpenState* current = iterator.Next();
		while (current != NULL) {
			current->Reclaim(fClientId);

			current = iterator.Next();
		}
		fs->OpenFilesUnlock();

		fs = fFileSystems.GetNext(fs);
	}

	return fClientId;
}


void
NFS4Server::AddFileSystem(FileSystem* fs)
{
	ASSERT(fs != NULL);

	MutexLocker _(fFSLock);
	fFileSystems.Add(fs);

	fUseCount += fs->OpenFilesCount();
	if (fs->OpenFilesCount() > 0)
		_StartRenewing();
}


void
NFS4Server::RemoveFileSystem(FileSystem* fs)
{
	ASSERT(fs != NULL);

	MutexLocker _(fFSLock);
	fFileSystems.Remove(fs);
	fUseCount -= fs->OpenFilesCount();
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	A volume with open files moves here from \a old. The new server knows them by
	the client ID they were opened with (RFC 7530, 9.14.1). If it does not, it
	says so, and ServerRebooted() reclaims them. When R5 has a client ID of this
	server already, that one stays.
*/
void
NFS4Server::AdoptClientId(NFS4Server* old)
{
	mutex_lock(&old->fClientIdLock);
	const uint64 clientId = old->fClientId;
	mutex_unlock(&old->fClientIdLock);

	MutexLocker _(fClientIdLock);
	if (fClientId == 0) {
		fClientId = clientId;
		fClientIdLastUse = time(NULL);
	}
}
// SPDX-SnippetEnd


uint64
NFS4Server::ClientId(uint64 prevId, bool forceNew)
{
	MutexLocker _(fClientIdLock);
	if ((fUseCount == 0 && fClientIdLastUse + (time_t)LeaseTime() < time(NULL))
		|| (forceNew && fClientId == prevId)) {

		Request request(fServer, NULL, geteuid(), getegid());
		request.Builder().SetClientID(fServer);

		status_t result = request.Send();
		if (result != B_OK)
			return fClientId;

		uint64 ver;
		result = request.Reply().SetClientID(&fClientId, &ver);
		if (result != B_OK)
			return fClientId;

		request.Reset(geteuid(), getegid());
		request.Builder().SetClientIDConfirm(fClientId, ver);

		result = request.Send();
		if (result != B_OK)
			return fClientId;

		result = request.Reply().SetClientIDConfirm();
		if (result != B_OK)
			return fClientId;
	}

	fClientIdLastUse = time(NULL);
	return fClientId;
}


status_t
NFS4Server::FileSystemMigrated()
{
	// reclaim all opened files and held locks from all filesystems
	MutexLocker _(fFSLock);
	FileSystem* fs = fFileSystems.Head();
	while (fs != NULL) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// not from here: see WorkQueue::JobMigrate()
		fs->RecallQueue()->EnqueueNodeJob(FileSystemMigration, fs->DevId(),
			fs->Root()->ID());
		// SPDX-SnippetEnd
		fs = fFileSystems.GetNext(fs);
	}

	return B_OK;
}


status_t
NFS4Server::_GetLeaseTime()
{
	Request request(fServer, NULL, geteuid(), getegid());
	request.Builder().PutRootFH();
	Attribute attr[] = { FATTR4_LEASE_TIME };
	request.Builder().GetAttr(attr, sizeof(attr) / sizeof(Attribute));

	status_t result = request.Send();
	if (result != B_OK)
		return result;

	ReplyInterpreter& reply = request.Reply();

	reply.PutRootFH();

	AttrValue* values;
	uint32 count;
	result = reply.GetAttr(&values, &count);
	if (result != B_OK)
		return result;
	ArrayDeleter<AttrValue> valuesDeleter(values);

	// FATTR4_LEASE_TIME is mandatory
	if (count < 1 || values[0].fAttribute != FATTR4_LEASE_TIME)
		return B_BAD_VALUE;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// It is renewed two seconds before the end, so it has to be longer than that.
	fLeaseTime = max_c(values[0].fData.fValue32, 4);
	// SPDX-SnippetEnd

	return B_OK;
}


status_t
NFS4Server::_StartRenewing()
{
	if (!fThreadCancel)
		return B_OK;

	MutexLocker _(fThreadStartLock);

	if (!fThreadCancel)
		return B_OK;

	if (fLeaseTime == 0) {
		status_t result = _GetLeaseTime();
		if (result != B_OK)
			return result;
	}

	fThreadCancel = false;
	fThread = spawn_kernel_thread(&NFS4Server::_RenewalThreadStart,
		"NFSv4 Renewal", B_NORMAL_PRIORITY, this);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// without a thread, the next file that is opened has to try again
	if (fThread < B_OK) {
		fThreadCancel = true;
		return fThread;
	}

	status_t result = resume_thread(fThread);
	if (result != B_OK) {
		kill_thread(fThread);
		fThread = -1;
		fThreadCancel = true;
		return result;
	}
	// SPDX-SnippetEnd

	return B_OK;
}


status_t
NFS4Server::_Renewal()
{
	while (!fThreadCancel) {
		// TODO: operations like OPEN, READ, CLOSE, etc also renew leases
		status_t result = acquire_sem_etc(fWaitCancel, 1,
			B_RELATIVE_TIMEOUT, sSecToBigTime(fLeaseTime - 2));
		if (result != B_TIMED_OUT) {
			if (result == B_OK)
				release_sem(fWaitCancel);
			return result;
		}

		uint64 clientId = fClientId;

		if (fUseCount == 0) {
			MutexLocker _(fFSLock);
			if (fUseCount == 0) {
				fThreadCancel = true;
				return B_OK;
			}
		}

		Request request(fServer, NULL, geteuid(), getegid());
		request.Builder().Renew(clientId);
		result = request.Send();
		if (result != B_OK)
			continue;

		switch (request.Reply().NFS4Error()) {
			case NFS4ERR_CB_PATH_DOWN:
				RecallAll();
				break;
			case NFS4ERR_STALE_CLIENTID:
				ServerRebooted(clientId);
				break;
			case NFS4ERR_LEASE_MOVED:
				FileSystemMigrated();
				break;
		}
	}

	return B_OK;
}


status_t
NFS4Server::_RenewalThreadStart(void* ptr)
{
	ASSERT(ptr != NULL);
	NFS4Server* server = reinterpret_cast<NFS4Server*>(ptr);
	return server->_Renewal();
}


status_t
NFS4Server::ProcessCallback(RPC::CallbackRequest* request,
	Connection* connection)
{
	ASSERT(request != NULL);
	ASSERT(connection != NULL);

	RequestInterpreter req(request);
	ReplyBuilder reply(request->XID());

	status_t result;
	uint32 count = req.OperationCount();

	for (uint32 i = 0; i < count; i++) {
		switch (req.Operation()) {
			case OpCallbackGetAttr:
				result = CallbackGetAttr(&req, &reply);
				break;
			case OpCallbackRecall:
				result = CallbackRecall(&req, &reply);
				break;
			default:
				result = B_NOT_SUPPORTED;
		}

		if (result != B_OK)
			break;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	RPC::CallbackReply* callbackReply = reply.Reply();
	if (callbackReply == NULL)
		return B_NO_MEMORY;

	XDR::WriteStream& stream = callbackReply->Stream();
	connection->Send(stream.Buffer(), stream.Size());
	// SPDX-SnippetEnd

	return B_OK;
}


status_t
NFS4Server::CallbackRecall(RequestInterpreter* request, ReplyBuilder* reply)
{
	ASSERT(request != NULL);
	ASSERT(reply != NULL);

	uint32 stateID[3];
	uint32 stateSeq;
	bool truncate;
	FileHandle handle;

	status_t result = request->Recall(&handle, truncate, &stateSeq, stateID);
	if (result != B_OK)
		return result;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	MutexLocker locker(fFSLock);
	FileSystem* fileSystem;
	Delegation* delegation = FindDelegationAndLock(fFileSystems, handle,
		fileSystem);
	if (delegation == NULL) {
		reply->Recall(B_ENTRY_NOT_FOUND);
		return B_ENTRY_NOT_FOUND;
	}

	result = delegation->QueueRecall(truncate);
	fileSystem->DelegationsUnlock();
	locker.Unlock();

	if (result != B_OK) {
		reply->Recall(result);
		return result;
	}
	// SPDX-SnippetEnd

	reply->Recall(B_OK);

	return B_OK;
}


status_t
NFS4Server::CallbackGetAttr(RequestInterpreter* request, ReplyBuilder* reply)
{
	ASSERT(request != NULL);
	ASSERT(reply != NULL);

	FileHandle handle;
	int mask;

	status_t result = request->GetAttr(&handle, &mask);
	if (result != B_OK)
		return result;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	MutexLocker locker(fFSLock);
	FileSystem* fileSystem;
	Delegation* delegation = FindDelegationAndLock(fFileSystems, handle,
		fileSystem);
	if (delegation == NULL) {
		reply->GetAttr(B_ENTRY_NOT_FOUND, 0, 0, 0);
		return B_ENTRY_NOT_FOUND;
	}

	const dev_t device = fileSystem->DevId();
	const ino_t node = delegation->GetInode()->ID();
	fileSystem->DelegationsUnlock();
	locker.Unlock();

	NodeReference reference(device, node);
	Inode* inode = reference.Get();
	if (inode == NULL) {
		reply->GetAttr(B_ENTRY_NOT_FOUND, 0, 0, 0);
		return B_ENTRY_NOT_FOUND;
	}

	struct stat st;
	inode->Stat(&st);

	uint64 change = inode->Change();
	if (inode->Dirty())
		change++;
	// SPDX-SnippetEnd
	reply->GetAttr(B_OK, mask, st.st_size, change);

	return B_OK;
}


status_t
NFS4Server::RecallAll()
{
	MutexLocker _(fFSLock);
	FileSystem* fs = fFileSystems.Head();
	while (fs != NULL) {
		DoublyLinkedList<Delegation>& list = fs->DelegationsLock();
		DoublyLinkedList<Delegation>::Iterator iterator = list.GetIterator();

		Delegation* current = iterator.Next();
		while (current != NULL) {
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			current->QueueRecall();
			// SPDX-SnippetEnd

			current = iterator.Next();
		}	
		fs->DelegationsUnlock();

		fs = fFileSystems.GetNext(fs);
	}

	return B_OK;
}

