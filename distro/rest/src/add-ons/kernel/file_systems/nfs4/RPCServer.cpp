/*
 * Copyright 2012 Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Paweł Dziepak, pdziepak@quarnos.org
 */


#include "RPCServer.h"

#include <stdlib.h>

#include <util/AutoLock.h>
#include <util/Random.h>

#include "RPCCallbackServer.h"
#include "RPCReply.h"


using namespace RPC;


Request::Request()
{
	mutex_init(&fEventLock, "nfs4 Request");
}


Request::~Request()
{
	mutex_lock(&fEventLock);
	mutex_destroy(&fEventLock);
}


RequestManager::RequestManager()
	:
	fQueueHead(NULL),
	fQueueTail(NULL)
{
	mutex_init(&fLock, NULL);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fClosed = false;
	// SPDX-SnippetEnd
}


RequestManager::~RequestManager()
{
	mutex_destroy(&fLock);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
bool
RequestManager::AddRequest(Request* request)
{
	ASSERT(request != NULL);

	MutexLocker _(fLock);
	if (fClosed)
		return false;
	if (fQueueTail != NULL)
		fQueueTail->fNext = request;
	else
		fQueueHead = request;
	fQueueTail = request;
	request->fNext = NULL;
	return true;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
Request*
RequestManager::_RemoveRequest(uint32 xid)
// SPDX-SnippetEnd
{
	Request* req = fQueueHead;
	Request* prev = NULL;
	while (req != NULL) {
		if (req->fXID == xid) {
			if (prev != NULL)
				prev->fNext = req->fNext;
			if (fQueueTail == req)
				fQueueTail = prev;
			if (fQueueHead == req)
				fQueueHead = req->fNext;

			return req;
		}

		prev = req;
		req = req->fNext;
	}

	return NULL;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
Request*
RequestManager::FindRequest(uint32 xid)
{
	MutexLocker _(fLock);
	return _RemoveRequest(xid);
}


/*!	Wakes the thread that waits for the request. This keeps the lock, because
	that thread can stop waiting and delete the request: it calls
	Server::CancelCall() first.
*/
bool
RequestManager::FinishRequest(uint32 xid, Reply* reply, status_t error)
{
	MutexLocker _(fLock);
	Request* request = _RemoveRequest(xid);
	if (request == NULL)
		return false;

	_Finish(request, reply, error);
	return true;
}


/*!	Ends all requests with an error, and accepts no new ones. */
void
RequestManager::Close()
{
	MutexLocker _(fLock);
	fClosed = true;
	while (Request* request = fQueueHead) {
		_RemoveRequest(request->fXID);
		_Finish(request, NULL, B_CANCELED);
	}
}


/*static*/ void
RequestManager::_Finish(Request* request, Reply* reply, status_t error)
{
	// The waiting thread deletes the request as soon as it is done. It needs
	// this lock for that.
	mutex_lock(&request->fEventLock);
	*request->fReply = reply;
	request->fError = error;
	request->fDone = true;
	request->fEvent.NotifyAll();
	mutex_unlock(&request->fEventLock);
}
// SPDX-SnippetEnd


Server::Server(Connection* connection, PeerAddress* address)
	:
	fConnection(connection),
	fAddress(address),
	fPrivateData(NULL),
	fCallback(NULL),
	fRepairCount(0),
	fXID(get_random<uint32>())
{
	ASSERT(connection != NULL);
	ASSERT(address != NULL);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fSilentSince = 0;
	// SPDX-SnippetEnd

	mutex_init(&fCallbackLock, NULL);
	mutex_init(&fRepairLock, NULL);

	_StartListening();
}


Server::~Server()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The thread that renews the lease can be waiting for a server that is
	// gone, and a callback can be waiting for that thread. It uses the callback
	// and the locks, so it ends first.
	fRequests.Close();
	if (fPrivateData != NULL)
		fPrivateData->Stop();
	// SPDX-SnippetEnd

	if (fCallback != NULL)
		fCallback->CBServer()->UnregisterCallback(fCallback);
	delete fCallback;

	delete fPrivateData;

	fThreadCancel = true;
	fConnection->Disconnect();

	status_t result;
	wait_for_thread(fThread, &result);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	mutex_destroy(&fCallbackLock);
	mutex_destroy(&fRepairLock);
	// SPDX-SnippetEnd

	delete fConnection;
}


status_t
Server::_StartListening()
{
	fThreadCancel = false;
	fThreadError = B_OK;
	fThread = spawn_kernel_thread(&Server::_ListenerThreadStart,
		"NFSv4 Listener", B_NORMAL_PRIORITY, this);
	if (fThread < B_OK)
		return fThread;

	status_t result = resume_thread(fThread);
	if (result != B_OK) {
		kill_thread(fThread);
		return result;
	}

	return B_OK;
}


status_t
Server::SendCallAsync(Call* call, Reply** reply, Request** request)
{
	ASSERT(call != NULL);
	ASSERT(reply != NULL);
	ASSERT(request != NULL);

	if (fThreadError != B_OK && Repair() != B_OK)
		return fThreadError;

	Request* req = new(std::nothrow) Request;
	if (req == NULL)
		return B_NO_MEMORY;

	uint32 xid = _GetXID();
	call->SetXID(xid);
	req->fXID = xid;
	req->fReply = reply;
	req->fEvent.Init(&req->fEvent, NULL);
	req->fDone = false;
	req->fError = B_OK;
	req->fNext = NULL;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (!fRequests.AddRequest(req)) {
		delete req;
		return B_CANCELED;
	}

	// SPDX-SnippetEnd
	*request = req;
	status_t error = ResendCallAsync(call, req);
	if (error != B_OK)
		delete req;
	return error;
}


status_t
Server::ResendCallAsync(Call* call, Request* request)
{
	ASSERT(call != NULL);
	ASSERT(request != NULL);

	if (fThreadError != B_OK && Repair() != B_OK) {
		fRequests.FindRequest(request->fXID);
		return fThreadError;
	}

	XDR::WriteStream& stream = call->Stream();
	status_t result = fConnection->Send(stream.Buffer(), stream.Size());
	if (result != B_OK) {
		fRequests.FindRequest(request->fXID);
		return result;
	}

	return B_OK;
}


status_t
Server::WakeCall(Request* request)
{
	ASSERT(request != NULL);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fRequests.FinishRequest(request->fXID, NULL, B_IO_ERROR);
	// SPDX-SnippetEnd

	return B_OK;
}


status_t
Server::Repair()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (IsClosing())
		return B_CANCELED;

	// SPDX-SnippetEnd
	uint32 thisRepair = fRepairCount;

	MutexLocker _(fRepairLock);
	if (fRepairCount != thisRepair)
		return B_OK;

	fThreadCancel = true;

	status_t result = fConnection->Reconnect();
	if (result != B_OK)
		return result;

	wait_for_thread(fThread, &result);
	result = _StartListening();

	if (result == B_OK)
		fRepairCount++;

	return result;
}


Callback*
Server::GetCallback()
{
	MutexLocker _(fCallbackLock);

	if (fCallback == NULL) {
		fCallback = new(std::nothrow) Callback(this);
		if (fCallback == NULL)
			return NULL;

		CallbackServer* server = CallbackServer::Get(this);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (server == NULL || server->RegisterCallback(fCallback) != B_OK) {
			delete fCallback;
			fCallback = NULL;
			return NULL;
		}
		// SPDX-SnippetEnd
	}

	return fCallback;
}


uint32
Server::_GetXID()
{
	return static_cast<uint32>(atomic_add(&fXID, 1));
}


status_t
Server::_Listener()
{
	status_t result;
	uint32 size;
	void* buffer = NULL;

	while (!fThreadCancel) {
		result = fConnection->Receive(&buffer, &size);
		if (result == B_NO_MEMORY)
			continue;
		else if (result != B_OK) {
			fThreadError = result;
			return result;
		}

		ASSERT(buffer != NULL && size > 0);
		Reply* reply = new(std::nothrow) Reply(buffer, size);
		if (reply == NULL) {
			free(buffer);
			continue;
		}

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		SetSilent(false);
		if (!fRequests.FinishRequest(reply->GetXID(), reply, B_OK))
			delete reply;
		// SPDX-SnippetEnd
	}

	return B_OK;
}


status_t
Server::_ListenerThreadStart(void* object)
{
	ASSERT(object != NULL);

	Server* server = reinterpret_cast<Server*>(object);
	return server->_Listener();
}


ServerManager::ServerManager()
	:
	fRoot(NULL)
{
	mutex_init(&fLock, NULL);
}


ServerManager::~ServerManager()
{
	mutex_destroy(&fLock);
}


status_t
ServerManager::Acquire(Server** _server, AddressResolver* resolver,
	ProgramData* (*createPrivateData)(Server*))
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	PeerAddress address;
	status_t result;
	status_t connectError = B_OK;

	while ((result = resolver->GetNextAddress(&address)) == B_OK) {
		result = _Acquire(_server, address, createPrivateData);
		if (result == B_OK)
			return B_OK;
		connectError = result;
	}

	// that there is no other address left is not why it failed
	return connectError != B_OK ? connectError : result;
	// SPDX-SnippetEnd
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
status_t
ServerManager::_Acquire(Server** _server, const PeerAddress& address,
	ProgramData* (*createPrivateData)(Server*))
{
	ASSERT(_server != NULL);
	ASSERT(createPrivateData != NULL);

	MutexLocker locker(fLock);
	ServerNode* node = _Find(address);
	if (node != NULL) {
		node->fRefCount++;
		*_server = node->fServer;
		return B_OK;
	}
	locker.Unlock();

	// Connecting can take long, and the other servers do not wait for it.
	node = new(std::nothrow) ServerNode;
	if (node == NULL)
		return B_NO_MEMORY;

	node->fID = address;
	node->fRefCount = 1;
	node->fLeft = node->fRight = NULL;

	Connection* connection;
	status_t result = Connection::Connect(&connection, address);
	if (result != B_OK) {
		delete node;
		return result;
	}

	node->fServer = new(std::nothrow) Server(connection, &node->fID);
	if (node->fServer == NULL) {
		delete node;
		delete connection;
		return B_NO_MEMORY;
	}
	node->fServer->SetPrivateData(createPrivateData(node->fServer));

	locker.Lock();
	ServerNode* inserted = _Insert(node);
	if (inserted != node)
		inserted->fRefCount++;
	*_server = inserted->fServer;
	locker.Unlock();

	if (inserted != node) {
		// somebody else connected to it meanwhile
		delete node->fServer;
		delete node;
	}
	return B_OK;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
ServerManager::Release(Server* server)
{
	ASSERT(server != NULL);

	MutexLocker locker(fLock);
	ServerNode* node = _Find(server->ID());
	if (node == NULL || --node->fRefCount > 0)
		return;
	_Delete(node);
	locker.Unlock();

	// This waits for the threads of the server. The others do not wait for it.
	delete node->fServer;
	delete node;
}
// SPDX-SnippetEnd


ServerNode*
ServerManager::_Find(const PeerAddress& address)
{
	ServerNode* node = fRoot;
	while (node != NULL) {
		if (node->fID == address)
			return node;
		if (node->fID < address)
			node = node->fRight;
		else
			node = node->fLeft;
	}

	return node;
}


void
ServerManager::_Delete(ServerNode* node)
{
	ASSERT(node != NULL);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	ServerNode** link = &fRoot;
	while (*link != NULL && *link != node)
		link = (*link)->fID < node->fID ? &(*link)->fRight : &(*link)->fLeft;
	if (*link == NULL)
		return;

	if (node->fLeft == NULL)
		*link = node->fRight;
	else {
		// everything on the right comes after the last one on the left
		ServerNode* last = node->fLeft;
		while (last->fRight != NULL)
			last = last->fRight;
		last->fRight = node->fRight;
		*link = node->fLeft;
	}
	// SPDX-SnippetEnd
}


ServerNode*
ServerManager::_Insert(ServerNode* node)
{
	ASSERT(node != NULL);

	ServerNode* previous = NULL;
	ServerNode* current = fRoot;
	while (current != NULL) {
		if (current->fID == node->fID)
			return current;
		if (current->fID < node->fID) {
			previous = current;
			current = current->fRight;
		} else {
			previous = current;
			current = current->fLeft;
		}
	}

	if (previous == NULL)
		fRoot = node;
	else if (previous->fID < node->fID)
		previous->fRight = node;
	else
		previous->fLeft = node;

	return node;
}

