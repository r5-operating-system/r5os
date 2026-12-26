/*
 * Copyright 2012 Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Paweł Dziepak, pdziepak@quarnos.org
 */
#ifndef RPCSERVER_H
#define RPCSERVER_H


#include <condition_variable.h>
#include <lock.h>

#include "Connection.h"
#include "RPCCall.h"
#include "RPCCallback.h"
#include "RPCReply.h"


namespace RPC {

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// For so long after a request without an answer, a request that can be left out
// is not sent, see Request::SkipWhenSilent(). Short, as the server may be back.
static const bigtime_t kSilentTime = 1000000;
// SPDX-SnippetEnd

struct Request {
						Request();
						~Request();

	uint32				fXID;
	ConditionVariable	fEvent;
	mutex				fEventLock;

	bool				fDone;
	Reply**				fReply;
	status_t			fError;

	Request*			fNext;
};

class RequestManager {
public:
						RequestManager();
						~RequestManager();

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// Returns false after Close().
			bool		AddRequest(Request* request);
			// SPDX-SnippetEnd
			Request*	FindRequest(uint32 xid);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			bool		FinishRequest(uint32 xid, Reply* reply,
							status_t error);
			void		Close();
	inline	bool		IsClosed() const	{ return fClosed; }
			// SPDX-SnippetEnd

private:
			mutex		fLock;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			Request*	_RemoveRequest(uint32 xid);
	static	void		_Finish(Request* request, Reply* reply,
							status_t error);

	volatile bool		fClosed;
			// SPDX-SnippetEnd

			// Neither SinglyLinkedList nor DoublyLinkedList is what we want
			// here. And DoublyLinkedQueue is not even a queue.
			Request*	fQueueHead;
			Request*	fQueueTail;

};

class ProgramData {
public:
	virtual	status_t	ProcessCallback(CallbackRequest* request,
							Connection* connection) = 0;

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// Ends the threads. Called before the server is deleted.
	virtual	void		Stop() { }
			// SPDX-SnippetEnd

	virtual				~ProgramData() { }
};

class Server {
public:
									Server(Connection* connection,
										PeerAddress* address);
	virtual							~Server();

			status_t				SendCallAsync(Call* call, Reply** reply,
										Request** request);
			status_t				ResendCallAsync(Call* call,
										Request* request);

	inline	status_t				WaitCall(Request* request,
										bigtime_t time);
	inline	status_t				CancelCall(Request* request);
			status_t				WakeCall(Request* request);

			status_t				Repair();
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// Nobody has the server any more, requests are not repeated.
	inline	bool					IsClosing() const;
			// SPDX-SnippetEnd

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// Whether a request got no answer a moment ago, and nothing came from
			// the server since.
	inline	bool					IsSilent();
	inline	void					SetSilent(bool silent);
			// SPDX-SnippetEnd

	inline	const PeerAddress&		ID() const;
	inline	PeerAddress				LocalID() const;

	inline	ProgramData*			PrivateData();
	inline	void					SetPrivateData(ProgramData* privateData);

			Callback*				GetCallback();

private:
	inline	uint32					_GetXID();

			status_t				_StartListening();

			status_t				_Listener();
	static	status_t				_ListenerThreadStart(void* object);

			thread_id				fThread;
			bool					fThreadCancel;
			status_t				fThreadError;

			RequestManager			fRequests;
			Connection*				fConnection;
			const PeerAddress*		fAddress;

			ProgramData*			fPrivateData;

			mutex					fCallbackLock;
			Callback*				fCallback;

			uint32					fRepairCount;
			mutex					fRepairLock;

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			int32					fXID;

			// when the last request without an answer ended, or 0
			int64					fSilentSince;
			// SPDX-SnippetEnd
};


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
inline status_t
Server::WaitCall(Request* request, bigtime_t time)
{
	// First the entry, or an answer that comes in between wakes nobody.
	ConditionVariableEntry entry;
	request->fEvent.Add(&entry);
	if (request->fDone)
		return B_OK;
	return entry.Wait(B_RELATIVE_TIMEOUT, time);
}


inline bool
Server::IsClosing() const
{
	return fRequests.IsClosed();
}


inline bool
Server::IsSilent()
{
	const bigtime_t since = atomic_get64(&fSilentSince);
	return since != 0 && system_time() - since < kSilentTime;
}


inline void
Server::SetSilent(bool silent)
{
	atomic_set64(&fSilentSince, silent ? system_time() : 0);
}
// SPDX-SnippetEnd


inline status_t
Server::CancelCall(Request* request)
{
	fRequests.FindRequest(request->fXID);
	return B_OK;
}


inline const PeerAddress&
Server::ID() const
{
	return *fAddress;
}


inline PeerAddress
Server::LocalID() const
{
	PeerAddress addr;
	memset((void*)&addr, 0, sizeof(addr));
	fConnection->GetLocalAddress(&addr);
	return addr;
}


inline ProgramData*
Server::PrivateData()
{
	return fPrivateData;
}


inline void
Server::SetPrivateData(ProgramData* privateData)
{
	delete fPrivateData;
	fPrivateData = privateData;
}


struct ServerNode {
	PeerAddress	fID;
	Server*			fServer;
	int				fRefCount;

	ServerNode*		fLeft;
	ServerNode* 	fRight;
};

class ServerManager {
public:
						ServerManager();
						~ServerManager();

			status_t	Acquire(Server** _server, AddressResolver* resolver,
								ProgramData* (*createPrivateData)(Server*));
			void		Release(Server* server);

private:
			status_t	_Acquire(Server** _server, const PeerAddress& address,
								ProgramData* (*createPrivateData)(Server*));

			ServerNode*	_Find(const PeerAddress& address);
			void		_Delete(ServerNode* node);
			ServerNode*	_Insert(ServerNode* node);

			ServerNode*	fRoot;
			mutex		fLock;
};

}		// namespace RPC


#endif	// RPCSERVER_H

