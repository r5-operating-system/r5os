/*
 * Copyright 2010-2016, Haiku Inc. All Rights Reserved.
 * Copyright 2010 Clemens Zeidler. All rights reserved.
 *
 * Distributed under the terms of the MIT License.
 */


#include "Protocol.h"

#include "Commands.h"

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <R5Security.h>
#include <StartTLSSocket.h>
#include <string.h>
#include <stdio.h>
#include <strings.h>

#include <algorithm>
// SPDX-SnippetEnd


#define DEBUG_IMAP_PROTOCOL
#ifdef DEBUG_IMAP_PROTOCOL
#	include <stdio.h>
#	define TRACE(...) printf(__VA_ARGS__)
#else
#	define TRACE(...) ;
#endif


namespace IMAP {


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//! IDLE (RFC 2177): notes the server's "+ idling".
class IdleCommand : public Command, public Handler {
public:
	IdleCommand()
		:
		fIdling(false)
	{
	}

	virtual BString CommandString()
	{
		return "IDLE";
	}

	virtual bool HandleUntagged(Response& response)
	{
		if (!response.IsContinuation())
			return false;
		fIdling = true;
		return true;
	}

	bool IsIdling() const
	{
		return fIdling;
	}

private:
	bool	fIdling;
};


// #pragma mark - SocketReader


SocketReader::SocketReader(BDataIO& stream, size_t bufferSize)
	:
	fStream(stream),
	fBuffer(new(std::nothrow) uint8[bufferSize]),
	fBufferSize(bufferSize),
	fPosition(0),
	fSize(0),
	fTimeout(B_INFINITE_TIMEOUT)
{
}


SocketReader::~SocketReader()
{
	delete[] fBuffer;
}


status_t
SocketReader::InitCheck() const
{
	return fBuffer != NULL ? B_OK : B_NO_MEMORY;
}


/*!	Returns what is buffered, or reads once from the stream: never waits
	for more than the stream has, like BBufferedDataIO with partial reads.
*/
ssize_t
SocketReader::Read(void* buffer, size_t size)
{
	if (buffer == NULL)
		return B_BAD_VALUE;
	if (size == 0)
		return 0;

	if (fSize == 0) {
		// A server that stops in the middle of a response does not hang
		// the worker (code review S5).
		BAbstractSocket* socket = dynamic_cast<BAbstractSocket*>(&fStream);
		if (socket != NULL && fTimeout != B_INFINITE_TIMEOUT) {
			status_t status = socket->WaitForReadable(fTimeout);
			if (status != B_OK)
				return status;
		}
		if (size >= fBufferSize)
			return fStream.Read(buffer, size);

		ssize_t bytesRead = fStream.Read(fBuffer, fBufferSize);
		if (bytesRead <= 0)
			return bytesRead;

		fPosition = 0;
		fSize = bytesRead;
	}

	size_t bytesCopied = std::min(size, fSize);
	memcpy(buffer, fBuffer + fPosition, bytesCopied);
	fPosition += bytesCopied;
	fSize -= bytesCopied;
	return bytesCopied;
}


ssize_t
SocketReader::Write(const void* buffer, size_t size)
{
	return fStream.Write(buffer, size);
}
// SPDX-SnippetEnd


Protocol::Protocol()
	:
	fSocket(NULL),
	fBufferedSocket(NULL),
	fHandlerList(5),
	fCommandID(0),
	fIsConnected(false)
{
}


Protocol::~Protocol()
{
	delete fSocket;
	delete fBufferedSocket;
}


status_t
Protocol::Connect(const BNetworkAddress& address, const char* username,
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	const char* password, bool useSSL, bool useStartTLS)
{
	TRACE("Connect\n");
	BStartTLSSocket* startTLS = NULL;
	if (useStartTLS) {
		startTLS = new(std::nothrow) BStartTLSSocket;
		if (startTLS != NULL && startTLS->InitCheck() == B_OK)
			startTLS->Connect(address);
		fSocket = startTLS;
	} else if (useSSL)
		fSocket = new(std::nothrow) BSecureSocket(address);
	else
		fSocket = new(std::nothrow) BSocket(address);

	if (fSocket == NULL)
		return B_NO_MEMORY;

	status_t status = fSocket->InitCheck();
	if (status == B_OK && !fSocket->IsConnected())
		status = B_ERROR;
	if (status != B_OK) {
		_Disconnect();
		return status;
	}

	fBufferedSocket = new(std::nothrow) SocketReader(*fSocket, 32768);
	if (fBufferedSocket == NULL || fBufferedSocket->InitCheck() != B_OK) {
		_Disconnect();
		return B_NO_MEMORY;
	}

	fIsConnected = true;

	if (startTLS != NULL) {
		// RFC 2595: STARTTLS before the login, and nothing in the clear
		// after it. No fallback to a plain login when the server says no.
		TRACE("StartTLS\n");
		RawCommand command("STARTTLS");
		status = ProcessCommand(command);
		if (status == B_OK && fIsConnected) {
			// Whatever the server sent with its answer was in the clear:
			// a new buffer drops it, and the handshake reads the socket.
			delete fBufferedSocket;
			fBufferedSocket = NULL;
			status = startTLS->StartTLS();
			if (status == B_OK) {
				fBufferedSocket = new(std::nothrow) SocketReader(*fSocket,
					32768);
				if (fBufferedSocket == NULL
					|| fBufferedSocket->InitCheck() != B_OK)
					status = B_NO_MEMORY;
			}
		} else if (status == B_OK)
			status = B_ERROR;
		if (status != B_OK) {
			_Disconnect();
			return status;
		}
		// What the server said it can do before TLS does not count.
		fCapabilities.MakeEmpty();
	}

	TRACE("Login\n");
// SPDX-SnippetEnd

	LoginCommand login(username, password);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	status = _Login(login);
// SPDX-SnippetEnd
	if (status != B_OK) {
		_Disconnect();
		return status;
	}

	_ParseCapabilities(login.Capabilities());

	if (fCapabilities.IsEmpty()) {
		CapabilityHandler capabilityHandler;
		status = ProcessCommand(capabilityHandler);
		if (status != B_OK)
			return status;

		_ParseCapabilities(capabilityHandler.Capabilities());
	}

	if (Capabilities().Contains("ID")) {
		// Get the server's ID info into our log, and give our own info
		IDCommand idCommand;
		ProcessCommand(idCommand);
	}
	return B_OK;
}


status_t
Protocol::Disconnect()
{
	if (IsConnected()) {
		RawCommand command("LOGOUT");
		ProcessCommand(command);
	}
	return _Disconnect();
}


bool
Protocol::IsConnected()
{
	return fIsConnected;
}


bool
Protocol::AddHandler(Handler& handler)
{
	return fHandlerList.AddItem(&handler);
}


void
Protocol::RemoveHandler(Handler& handler)
{
	fHandlerList.RemoveItem(&handler);
}


status_t
Protocol::GetFolders(FolderList& folders, BString& separator)
{
	BStringList allFolders;
	status_t status = _GetAllFolders(allFolders);
	if (status != B_OK)
		return status;

	BStringList subscribedFolders;
	status = GetSubscribedFolders(subscribedFolders, separator);
	if (status != B_OK)
		return status;

	for (int32 i = 0; i < allFolders.CountStrings(); i++) {
		FolderEntry entry;
		entry.folder = allFolders.StringAt(i);
		for (int32 j = 0; j < subscribedFolders.CountStrings(); j++) {
			if (entry.folder == subscribedFolders.StringAt(j)) {
				entry.subscribed = true;
				break;
			}
		}
		folders.push_back(entry);
	}

	// you could be subscribed to a folder which not exist currently, add them:
	for (int32 i = 0; i < subscribedFolders.CountStrings(); i++) {
		bool isInlist = false;
		for (int32 j = 0; j < allFolders.CountStrings(); j++) {
			if (subscribedFolders.StringAt(i) == allFolders.StringAt(j)) {
				isInlist = true;
				break;
			}
		}
		if (isInlist)
			continue;

		FolderEntry entry;
		entry.folder = subscribedFolders.StringAt(i);
		entry.subscribed = true;
		folders.push_back(entry);
	}

	return B_OK;
}


status_t
Protocol::GetSubscribedFolders(BStringList& folders, BString& separator)
{
	ListCommand command(NULL, true);
	status_t status = ProcessCommand(command);
	if (status != B_OK)
		return status;

	folders = command.FolderList();
	separator = command.Separator();
	return status;
}


status_t
Protocol::SubscribeFolder(const char* folder)
{
	SubscribeCommand command(folder);
	return ProcessCommand(command);
}


status_t
Protocol::UnsubscribeFolder(const char* folder)
{
	UnsubscribeCommand command(folder);
	return ProcessCommand(command);
}


status_t
Protocol::GetQuota(uint64& used, uint64& total)
{
	if (!Capabilities().Contains("QUOTA"))
		return B_ERROR;

	GetQuotaCommand quotaCommand;
	status_t status = ProcessCommand(quotaCommand);
	if (status != B_OK)
		return status;

	used = quotaCommand.UsedStorage();
	total = quotaCommand.TotalStorage();
	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Moves the messages \a uids of the selected mailbox to \a mailboxName.
	With MOVE (RFC 6851) the server does it in one step. Without it, the
	messages are copied, marked \\Deleted, and with UIDPLUS (RFC 4315)
	removed with UID EXPUNGE. A server with neither keeps them in the
	mailbox marked \\Deleted: a plain EXPUNGE would also remove every other
	message that someone marked deleted. Nothing is removed before the copy
	succeeded.
*/
status_t
Protocol::MoveMessages(MessageUIDList& uids, const char* mailboxName,
	CopiedMessages* copied)
{
	if (mailboxName == NULL || mailboxName[0] == '\0')
		return B_BAD_VALUE;

	bool canMove = Capabilities().Contains("MOVE");
	bool canExpunge = Capabilities().Contains("UIDPLUS");

	while (!uids.empty()) {
		BString uidSet = BuildUIDSet(uids, uids.size());
		if (canMove) {
			MoveCommand command(uidSet, mailboxName);
			status_t status = ProcessCommand(command);
			if (status != B_OK)
				return status;
			add_copied_messages(copied, command.Copied());
			continue;
		}

		CopyCommand copy(uidSet, mailboxName);
		status_t status = ProcessCommand(copy);
		if (status != B_OK)
			return status;
		add_copied_messages(copied, copy.Copied());

		AddFlagsCommand deleted(uidSet, kDeleted);
		status = ProcessCommand(deleted);
		if (status != B_OK)
			return status;

		if (canExpunge) {
			UIDExpungeCommand expunge(uidSet);
			status = ProcessCommand(expunge);
			if (status != B_OK)
				return status;
		}
	}
	return B_OK;
}


/*!	Removes the messages \a uids of the selected mailbox for good: marks
	them \\Deleted and removes only those with UID EXPUNGE. Without UIDPLUS
	it returns B_NOT_SUPPORTED and leaves the mailbox as it is, for the
	reason given at MoveMessages().
*/
status_t
Protocol::ExpungeMessages(MessageUIDList& uids)
{
	if (!Capabilities().Contains("UIDPLUS"))
		return B_NOT_SUPPORTED;

	while (!uids.empty()) {
		BString uidSet = BuildUIDSet(uids, uids.size());
		AddFlagsCommand deleted(uidSet, kDeleted);
		status_t status = ProcessCommand(deleted);
		if (status == B_OK) {
			UIDExpungeCommand expunge(uidSet);
			status = ProcessCommand(expunge);
		}
		if (status != B_OK)
			return status;
	}
	return B_OK;
}


/*!	Finds the mailbox with the special-use \a attribute, such as
	"\\Trash" or "\\Sent" (RFC 6154). Returns B_ENTRY_NOT_FOUND when the
	server names none; which folder to use then is not decided here.
*/
status_t
Protocol::GetSpecialUseFolder(const char* attribute, BString& mailboxName)
{
	SpecialUseCommand command(attribute,
		Capabilities().Contains("SPECIAL-USE"));
	status_t status = ProcessCommand(command);
	if (status != B_OK)
		return status;
	if (command.MailboxName().IsEmpty())
		return B_ENTRY_NOT_FOUND;

	mailboxName = command.MailboxName();
	return B_OK;
}


status_t
Protocol::CreateFolder(const char* mailboxName)
{
	CreateCommand command(mailboxName);
	return ProcessCommand(command);
}
// SPDX-SnippetEnd


status_t
Protocol::SendCommand(const char* command)
{
	return SendCommand(0, command);
}


status_t
Protocol::SendCommand(int32 id, const char* command)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// A BString, so a long UID set is sent whole: snprintf() into 2048
	// bytes returned the full length and Write() read past the buffer.
	BString line;
	if (id > 0)
		line.SetToFormat("A%.7" B_PRId32 " ", id);
	line << command << "\r\n";
	const char* buffer = line.String();
	int32 length = line.Length();

	// The password never goes to the log.
	if (strncasecmp(command, "LOGIN ", 6) == 0
		|| strncasecmp(command, "AUTHENTICATE ", 13) == 0) {
		TRACE("C: A%.7" B_PRId32 " %.*s <hidden>\n", id,
			command[0] == 'A' || command[0] == 'a' ? 12 : 5, command);
	} else
		TRACE("C: %s", buffer);
// SPDX-SnippetEnd

	ssize_t bytesWritten = fSocket->Write(buffer, length);
	if (bytesWritten < 0)
		return bytesWritten;

	return bytesWritten == length ? B_OK : B_ERROR;
}


ssize_t
Protocol::SendData(const char* buffer, uint32 length)
{
	return fSocket->Write(buffer, length);
}


status_t
Protocol::ProcessCommand(Command& command, bigtime_t timeout)
{
	BString commandString = command.CommandString();
	if (commandString.IsEmpty())
		return B_BAD_VALUE;

	Handler* handler = dynamic_cast<Handler*>(&command);
	if (handler != NULL && !AddHandler(*handler))
		return B_NO_MEMORY;

	int32 commandID = NextCommandID();
	status_t status = SendCommand(commandID, commandString.String());
	if (status == B_OK) {
		fOngoingCommands[commandID] = &command;
		status = HandleResponse(&command, timeout);
	}

	if (handler != NULL)
		RemoveHandler(*handler);

	return status;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// #pragma mark - login


/*!	The size of \a text as a LOGIN argument: a quoted string, or a
	synchronizing literal when it has 8-bit characters (RFC 3501, 4.3);
	\a header gets the literal's "{n}" and CRLF, empty for a quoted string.
*/
static size_t
login_argument_size(const char* text, char* header, size_t headerSize)
{
	size_t length = strlen(text);
	if (is_quotable(text)) {
		header[0] = '\0';
		size_t size = 2;
		for (size_t i = 0; i < length; i++)
			size += text[i] == '\\' || text[i] == '"' ? 2 : 1;
		return size;
	}
	int headerLength = snprintf(header, headerSize, "{%" B_PRIuSIZE "}\r\n",
		length);
	return (size_t)headerLength + length;
}


/*!	Writes \a text at \a offset as login_argument_size() measured it, and
	returns the new offset; \a cut gets the offset after a literal's header,
	where the server's "+" must come first, or 0.
*/
static size_t
login_argument_write(uint8* data, size_t offset, const char* text,
	const char* header, size_t& cut)
{
	size_t length = strlen(text);
	cut = 0;
	if (header[0] == '\0') {
		data[offset++] = '"';
		for (size_t i = 0; i < length; i++) {
			if (text[i] == '\\' || text[i] == '"')
				data[offset++] = '\\';
			data[offset++] = text[i];
		}
		data[offset++] = '"';
		return offset;
	}
	size_t headerLength = strlen(header);
	memcpy(data + offset, header, headerLength);
	offset += headerLength;
	cut = offset;
	memcpy(data + offset, text, length);
	return offset + length;
}


/*!	LOGIN with the user name and the password from \a login. The command is
	put together once, in a BSecureBuffer of its exact size that is wiped
	after it is sent: a BString would keep copies of the password in freed
	memory when it grows or is copied (lead review F3, 11 Dec 2026). A
	value with 8-bit characters is a literal, sent after the server's "+":
	a quoted string is 7-bit only (lead review F2).
*/
status_t
Protocol::_Login(LoginCommand& login)
{
	const char* user = login.User() != NULL ? login.User() : "";
	const char* password = login.Password() != NULL ? login.Password() : "";
	int32 id = NextCommandID();
	char tag[32];
	int tagLength = snprintf(tag, sizeof(tag), "A%.7" B_PRId32 " LOGIN ", id);
	char userHeader[32];
	char passwordHeader[32];
	size_t size = (size_t)tagLength
		+ login_argument_size(user, userHeader, sizeof(userHeader)) + 1
		+ login_argument_size(password, passwordHeader,
			sizeof(passwordHeader))
		+ 2;

	BSecurityKit::BSecureBuffer wire;
	status_t status = wire.Allocate(size);
	if (status != B_OK)
		return status;
	uint8* data = wire.Data();
	size_t cuts[2];
	int32 cutCount = 0;
	memcpy(data, tag, tagLength);
	size_t offset = tagLength;
	size_t cut;
	offset = login_argument_write(data, offset, user, userHeader, cut);
	if (cut != 0)
		cuts[cutCount++] = cut;
	data[offset++] = ' ';
	offset = login_argument_write(data, offset, password, passwordHeader, cut);
	if (cut != 0)
		cuts[cutCount++] = cut;
	data[offset++] = '\r';
	data[offset++] = '\n';

	if (!AddHandler(login))
		return B_NO_MEMORY;
	fOngoingCommands[id] = &login;
	TRACE("C: A%.7" B_PRId32 " LOGIN <hidden>\n", id);

	size_t start = 0;
	for (int32 i = 0; i <= cutCount && status == B_OK; i++) {
		size_t end = i < cutCount ? cuts[i] : offset;
		status = _WriteAll(data + start, end - start);
		start = end;
		if (status == B_OK && i < cutCount)
			status = _WaitForContinuation(login, id);
	}
	wire.Wipe();

	if (status == B_OK)
		status = HandleResponse(&login);
	else
		fOngoingCommands.erase(id);
	RemoveHandler(login);
	return status;
}


//!	Reads responses until the server sends "+" for the login's literal.
status_t
Protocol::_WaitForContinuation(LoginCommand& login, int32 id)
{
	IMAP::ResponseParser parser(*fBufferedSocket);
	IMAP::Response response;
	status_t commandStatus = B_OK;
	while (!login.TakeContinuation()) {
		// A tagged answer instead of "+": the server refused the login.
		if (fOngoingCommands.find(id) == fOngoingCommands.end())
			return commandStatus != B_OK ? commandStatus : B_NOT_ALLOWED;
		status_t status = _HandleNextResponse(parser, response,
			kIMAP4ClientTimeout, true, commandStatus);
		if (status != B_OK)
			return status;
	}
	return B_OK;
}


status_t
Protocol::_WriteAll(const uint8* data, size_t size)
{
	while (size > 0) {
		ssize_t written = fSocket->Write(data, size);
		if (written < 0)
			return written;
		if (written == 0)
			return B_IO_ERROR;
		data += written;
		size -= written;
	}
	return B_OK;
}
// SPDX-SnippetEnd


// #pragma mark - protected


status_t
Protocol::HandleResponse(Command* command, bigtime_t timeout,
	bool disconnectOnTimeout)
{
	status_t commandStatus = B_OK;
	IMAP::ResponseParser parser(*fBufferedSocket);
	if (IMAP::LiteralHandler* literalHandler
			= dynamic_cast<IMAP::LiteralHandler*>(command))
		parser.SetLiteralHandler(literalHandler);

	IMAP::Response response;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// One response at a time, as IDLE reads them too.
	bool done = false;
	while (!done) {
		status_t status = _HandleNextResponse(parser, response, timeout,
			disconnectOnTimeout, commandStatus);
		if (status != B_OK)
			return status;

		if (fOngoingCommands.size() == 0)
			done = true;
	}

	return commandStatus;
}


/*!	Reads one response: an untagged one or a continuation goes to the
	handlers, a tagged one to its command, whose error goes in
	\a commandStatus. The loop body of HandleResponse(), unchanged.
*/
status_t
Protocol::_HandleNextResponse(ResponseParser& parser, Response& response,
	bigtime_t timeout, bool disconnectOnTimeout, status_t& commandStatus)
{
// SPDX-SnippetEnd
		try {
			TRACE("S: ");
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			fBufferedSocket->SetTimeout(timeout);
// SPDX-SnippetEnd
			status_t status = parser.NextResponse(response, timeout);
			if (status != B_OK) {
				// we might have lost the connection, clear the connection state
				if (status != B_TIMED_OUT || disconnectOnTimeout)
					_Disconnect();

				return status;
			}

			if (response.IsUntagged() || response.IsContinuation()) {
				bool handled = false;
				for (int32 i = fHandlerList.CountItems(); i-- > 0;) {
					if (fHandlerList.ItemAt(i)->HandleUntagged(response)) {
						handled = true;
						break;
					}
				}
				if (!handled)
					TRACE(" => Unhandled\n");
			} else {
				CommandIDMap::iterator found
					= fOngoingCommands.find(response.Tag());
				if (found != fOngoingCommands.end()) {
					status_t status = found->second->HandleTagged(response);
					if (status != B_OK)
						commandStatus = status;

					fOngoingCommands.erase(found);
				} else
					TRACE(" => Unknown tag\n");
			}
		} catch (ParseException& exception) {
			printf("Error during parsing: %s\n", exception.Message());
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// The rest of the stream cannot be read in step anymore; a
			// server that sends nonsense forever is not read forever (code
			// review S5, Dec 2026).
			_Disconnect();
			return B_BAD_DATA;
		} catch (StreamException& exception) {
			// Also a timeout in the middle of a response: what follows
			// would be read as a new one.
			_Disconnect();
			return exception.Status();
		}
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT

	return B_OK;
}


/*!	IDLE (RFC 2177). The server first answers "+ idling", then sends EXISTS,
	EXPUNGE and the like when the mailbox changes; those go to the handlers.
	DONE ends it.
*/
status_t
Protocol::Idle(sem_id wakeUp, bigtime_t maxTime)
{
	if (!IsConnected())
		return B_ERROR;

	IdleCommand idle;
	if (!AddHandler(idle))
		return B_NO_MEMORY;

	int32 commandID = NextCommandID();
	status_t status = SendCommand(commandID, idle.CommandString().String());
	if (status != B_OK) {
		RemoveHandler(idle);
		_Disconnect();
		return status;
	}
	fOngoingCommands[commandID] = &idle;

	IMAP::ResponseParser parser(*fBufferedSocket);
	IMAP::Response response;
	status_t commandStatus = B_OK;

	// "+ idling", or a tagged NO or BAD
	while (status == B_OK && !idle.IsIdling() && fOngoingCommands.size() > 0) {
		status = _HandleNextResponse(parser, response, kIMAP4ClientTimeout,
			true, commandStatus);
	}
	if (status != B_OK || !idle.IsIdling()) {
		RemoveHandler(idle);
		fOngoingCommands.erase(commandID);
		if (status == B_OK)
			status = commandStatus != B_OK ? commandStatus : B_ERROR;
		return status;
	}

	// Wait for the server or for work, looking at the semaphore twice a
	// second; the response parser itself has no timeout.
	const bigtime_t kPoll = 500000;
	bigtime_t end = system_time() + maxTime;
	while (status == B_OK && fOngoingCommands.size() > 0) {
		int32 count = 0;
		if (get_sem_count(wakeUp, &count) != B_OK || count > 0)
			break;
		bigtime_t left = end - system_time();
		if (left <= 0)
			break;

		// What is buffered already never makes the socket readable: an
		// EXISTS that came with "+ idling" would wait for the next packet.
		if (fBufferedSocket->BytesBuffered() == 0) {
			status = fSocket->WaitForReadable(std::min(left, kPoll));
			if (status == B_TIMED_OUT || status == B_WOULD_BLOCK) {
				status = B_OK;
				continue;
			}
			if (status != B_OK) {
				_Disconnect();
				break;
			}
		}
		status = _HandleNextResponse(parser, response, kIMAP4ClientTimeout,
			true, commandStatus);
	}

	// The server ended IDLE on its own: not again on this connection, or
	// a server that keeps doing so would be asked in a loop.
	if (status == B_OK && fOngoingCommands.size() == 0)
		status = commandStatus != B_OK ? commandStatus : B_CANCELED;

	// DONE, then its tagged answer.
	if (status == B_OK && fOngoingCommands.size() > 0) {
		ssize_t written = SendData("DONE\r\n", 6);
		if (written != 6) {
			status = written < 0 ? (status_t)written : B_ERROR;
			_Disconnect();
		} else {
			TRACE("C: DONE\n");
			status = HandleResponse(&idle);
		}
	}

	RemoveHandler(idle);
	fOngoingCommands.erase(commandID);
	return status;
}
// SPDX-SnippetEnd


int32
Protocol::NextCommandID()
{
	fCommandID++;
	return fCommandID;
}


// #pragma mark - private


status_t
Protocol::_Disconnect()
{
	fOngoingCommands.clear();
	fIsConnected = false;
	delete fBufferedSocket;
	fBufferedSocket = NULL;
	delete fSocket;
	fSocket = NULL;

	return B_OK;
}


status_t
Protocol::_GetAllFolders(BStringList& folders)
{
	ListCommand command(NULL, false);
	status_t status = ProcessCommand(command);
	if (status != B_OK)
		return status;

	folders = command.FolderList();
	return status;
}


void
Protocol::_ParseCapabilities(const ArgumentList& arguments)
{
	fCapabilities.MakeEmpty();

	for (int32 i = 0; i < arguments.CountItems(); i++) {
		if (StringArgument* argument
				= dynamic_cast<StringArgument*>(arguments.ItemAt(i)))
			fCapabilities.AddItem(new StringArgument(*argument));
	}

	TRACE("capabilities: %s\n", fCapabilities.ToString().String());
}


}	// namespace IMAP
