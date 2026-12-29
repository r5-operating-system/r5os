/*
 * Copyright 2001-2015, Haiku Inc. All Rights Reserved.
 * Copyright 2001-2002 Dr. Zoidberg Enterprises. All rights reserved.
 * Copyright 2010 Clemens Zeidler. All rights reserved.
 *
 * Distributed under the terms of the MIT License.
 */
#ifndef PROTOCOL_H
#define PROTOCOL_H


#include <map>

#include <BufferedDataIO.h>
#include <ObjectList.h>
#include <OS.h>
#include <SecureSocket.h>
#include <String.h>

#include "Commands.h"


#define xEOF    236


const bigtime_t kIMAP4ClientTimeout = 1000000 * 60;
	// 60 seconds


namespace IMAP {


class Command;
class Handler;


typedef BObjectList<Handler> HandlerList;
typedef std::map<int32, Command*> CommandIDMap;


class FolderEntry {
public:
	FolderEntry()
		:
		subscribed(false)
	{
	}

	BString	folder;
	bool	subscribed;
};
typedef std::vector<FolderEntry> FolderList;


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Reads the socket through a buffer, like BBufferedDataIO with partial
	reads, and says how much of it is still unread. IDLE needs that: what
	arrived together with "+ idling" is already in the buffer, and never
	makes the socket readable again. BBufferedDataIO does not tell.
*/
class SocketReader : public BDataIO {
public:
								SocketReader(BDataIO& stream,
									size_t bufferSize);
	virtual						~SocketReader();

			status_t			InitCheck() const;
			size_t				BytesBuffered() const { return fSize; }
			// A read from the socket waits at most this long, then fails
			// with B_TIMED_OUT (code review S5). B_INFINITE_TIMEOUT: as
			// long as it takes.
			void				SetTimeout(bigtime_t timeout)
									{ fTimeout = timeout; }

	virtual	ssize_t				Read(void* buffer, size_t size);
	virtual	ssize_t				Write(const void* buffer, size_t size);

private:
			BDataIO&			fStream;
			uint8*				fBuffer;
			size_t				fBufferSize;
			size_t				fPosition;
			size_t				fSize;
			bigtime_t			fTimeout;
};
// SPDX-SnippetEnd


class Protocol {
public:
								Protocol();
								~Protocol();

			status_t			Connect(const BNetworkAddress& address,
									const char* username, const char* password,
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
									bool useSSL = true,
									bool useStartTLS = false);
// SPDX-SnippetEnd
			status_t			Disconnect();
			bool				IsConnected();

			bool				AddHandler(Handler& handler);
			void				RemoveHandler(Handler& handler);

			// Some convenience methods
			status_t			GetFolders(FolderList& folders,
									BString& separator);
			status_t			GetSubscribedFolders(BStringList& folders,
									BString& separator);
			status_t			SubscribeFolder(const char* folder);
			status_t			UnsubscribeFolder(const char* folder);
			status_t			GetQuota(uint64& used, uint64& total);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// On the selected mailbox; \a uids is emptied. \a copied gets
			// the new UIDs, when the server says them (COPYUID).
			status_t			MoveMessages(MessageUIDList& uids,
									const char* mailboxName,
									CopiedMessages* copied = NULL);
			status_t			ExpungeMessages(MessageUIDList& uids);
			status_t			GetSpecialUseFolder(const char* attribute,
									BString& mailboxName);
			status_t			CreateFolder(const char* mailboxName);
// SPDX-SnippetEnd

			status_t			SendCommand(const char* command);
			status_t			SendCommand(int32 id, const char* command);
			ssize_t				SendData(const char* buffer, uint32 length);

			status_t			ProcessCommand(Command& command,
									bigtime_t timeout = kIMAP4ClientTimeout);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// RFC 2177: waits in IDLE until the semaphore \a wakeUp has a
			// count, the server ends it, or \a maxTime has passed. What the
			// server sends meanwhile goes to the handlers.
			status_t			Idle(sem_id wakeUp, bigtime_t maxTime);
// SPDX-SnippetEnd

			ArgumentList&		Capabilities() { return fCapabilities; }
			const ArgumentList&	Capabilities() const { return fCapabilities; }

			const BString&		CommandError() { return fCommandError; }

protected:
			status_t			HandleResponse(Command* command,
									bigtime_t timeout = kIMAP4ClientTimeout,
									bool disconnectOnTimeout = true);
			int32				NextCommandID();

private:
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			status_t			_HandleNextResponse(ResponseParser& parser,
									Response& response, bigtime_t timeout,
									bool disconnectOnTimeout,
									status_t& commandStatus);
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			status_t			_Login(LoginCommand& login);
			status_t			_WaitForContinuation(LoginCommand& login,
									int32 id);
			status_t			_WriteAll(const uint8* data, size_t size);
// SPDX-SnippetEnd
			status_t			_Disconnect();
			status_t			_GetAllFolders(BStringList& folders);
			void				_ParseCapabilities(
									const ArgumentList& arguments);

protected:
			BSocket* 			fSocket;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			SocketReader*		fBufferedSocket;
// SPDX-SnippetEnd

			HandlerList			fHandlerList;
			ArgumentList		fCapabilities;

private:
			int32				fCommandID;
			CommandIDMap		fOngoingCommands;
			BString				fCommandError;

			bool				fIsConnected;
};


}	// namespace IMAP


#endif // PROTOCOL_H
