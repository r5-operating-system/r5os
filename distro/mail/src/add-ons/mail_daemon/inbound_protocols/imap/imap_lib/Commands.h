/*
 * Copyright 2010-2015, Haiku Inc. All Rights Reserved.
 * Copyright 2010 Clemens Zeidler. All rights reserved.
 *
 * Distributed under the terms of the MIT License.
 */
#ifndef COMMANDS_H
#define COMMANDS_H


#include <StringList.h>

#include <vector>

#include "Response.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "CopyUID.h"
// SPDX-SnippetEnd


namespace IMAP {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT

class Protocol;
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// True when \a text can be a quoted string: 7-bit, no CR or LF (F2).
bool is_quotable(const char* text);
// \a text as an IMAP quoted string at the end of \a command; false when it
// cannot be one (code review S7, lead review F2).
bool append_quoted(BString& command, const char* text);
// Wipes a string that alone holds its buffer and was never grown, see
// Commands.cpp (code review P1, lead review F3).
void wipe_string(BString& string);
// SPDX-SnippetEnd


struct MessageEntry {
	MessageEntry()
		:
		uid(0),
		flags(0)
	{
	}

	uint32	uid;
	uint32	flags;
	uint32	size;
};
typedef std::vector<MessageEntry> MessageEntryList;

typedef std::vector<uint32> MessageUIDList;

enum MessageFlags {
	kSeen				= 0x01,
	kAnswered			= 0x02,
	kFlagged			= 0x04,
	kDeleted			= 0x08,
	kDraft				= 0x10,
	// \Recent doesn't really have any useful meaning, so we just ignore it

	kServerFlagsMask	= 0x0000ffff
};


class Handler {
public:
								Handler();
	virtual						~Handler();

	virtual	bool				HandleUntagged(Response& response) = 0;
};


class Command {
public:
	virtual						~Command();

	virtual	BString				CommandString() = 0;
	virtual	status_t			HandleTagged(Response& response);
};


class RawCommand : public Command {
public:
								RawCommand(const BString& command);

	virtual	BString				CommandString();

private:
			BString				fCommand;
};


class LoginCommand : public Command, public Handler {
public:
								LoginCommand(const char* user,
									const char* password);

	virtual	BString				CommandString();
	virtual	bool				HandleUntagged(Response& response);
	virtual	status_t			HandleTagged(Response& response);

			const ArgumentList&	Capabilities() const { return fCapabilities; }

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// Protocol::_Login() sends the command (lead review F2, F3).
			const char*			User() const { return fUser; }
			const char*			Password() const { return fPassword; }
			// True once after the server asked for a literal ("+").
			bool				TakeContinuation();
// SPDX-SnippetEnd

private:
			const char*			fUser;
			const char*			fPassword;
			ArgumentList		fCapabilities;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			bool				fContinued;
// SPDX-SnippetEnd
};


class IDCommand : public Command, public Handler {
public:
								IDCommand();

	virtual BString				CommandString();
	virtual	bool				HandleUntagged(Response& response);
};


class SelectCommand : public Command, public Handler {
public:
								SelectCommand();
								SelectCommand(const char* mailboxName);

	virtual	BString				CommandString();
	virtual	bool				HandleUntagged(Response& response);

			void				SetTo(const char* mailboxName);
			uint32				NextUID() { return fNextUID; }
			uint32				UIDValidity() { return fUIDValidity; }

private:
			BString				fMailboxName;
			uint32				fNextUID;
			uint32				fUIDValidity;
};


class CapabilityHandler : public Command, public Handler {
public:
	virtual	BString				CommandString();
	virtual	bool				HandleUntagged(Response& response);

			const ArgumentList&	Capabilities() const { return fCapabilities; }

private:
			ArgumentList		fCapabilities;
};


class FetchMessageEntriesCommand : public Command, public Handler {
public:
								FetchMessageEntriesCommand(
									MessageEntryList& entries, uint32 from,
									uint32 to, bool uids);

			BString				CommandString();
	virtual	bool				HandleUntagged(Response& response);

private:
			MessageEntryList&	fEntries;
			uint32				fFrom;
			uint32				fTo;
			bool				fUIDs;
};


enum FetchFlags {
	kFetchHeader	= 0x01,
	kFetchBody		= 0x02,
	kFetchAll		= kFetchHeader | kFetchBody,
	kFetchFlags		= 0x04,
};


class FetchListener {
public:
	virtual	bool				FetchData(uint32 fetchFlags, BDataIO& stream,
									size_t& length) = 0;
	virtual void				FetchedData(uint32 fetchFlags, uint32 uid,
									uint32 flags) = 0;
};


class FetchCommand : public Command, public Handler,
	public LiteralHandler {
public:
								FetchCommand(uint32 from, uint32 to,
									uint32 fetchFlags);
								FetchCommand(MessageUIDList& uids,
									size_t max, uint32 fetchFlags);

			void				SetListener(FetchListener* listener);
			FetchListener*		Listener() const { return fListener; }

	virtual	BString				CommandString();
	virtual	bool				HandleUntagged(Response& response);
	virtual bool				HandleLiteral(Response& response,
									ArgumentList& arguments, BDataIO& stream,
									size_t& length);

private:
			BString				fSequence;
			uint32				fFlags;
			FetchListener*		fListener;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// The response being read brought the data of a message.
			bool				fHasData = false;
// SPDX-SnippetEnd
};


class SetFlagsCommand : public Command, public Handler {
public:
								SetFlagsCommand(uint32 uid, uint32 flags);

	virtual	BString				CommandString();
	virtual	bool				HandleUntagged(Response& response);

private:
			uint32				fUID;
			uint32				fFlags;
};


#if 0
class AppendCommand : public IMAPMailboxCommand {
public:
								AppendCommand(IMAPMailbox& mailbox,
									BPositionIO& message, off_t size,
									int32 flags, time_t time);

			BString				CommandString();
			bool				HandleUntagged(const BString& response);

private:
			BPositionIO&		fMessageData;
			off_t				fDataSize;
			int32				fFlags;
			time_t				fTime;
};
#endif


class ExistsListener {
public:
	virtual	void				MessageExistsReceived(uint32 count) = 0;
};


class ExistsHandler : public Handler {
public:
								ExistsHandler();

			void				SetListener(ExistsListener* listener);
			ExistsListener*		Listener() const { return fListener; }

	virtual	bool				HandleUntagged(Response& response);

private:
			ExistsListener*		fListener;
};


/*! Just send a expunge command to delete kDeleted flagged messages. The
	response is handled by the unsolicited ExpungeHandler which is installed
	all the time.
*/
class ExpungeCommand : public Command {
public:
								ExpungeCommand();

			BString				CommandString();
};


class ExpungeListener {
public:
	virtual	void				MessageExpungeReceived(uint32 index) = 0;
};


class ExpungeHandler : public Handler {
public:
								ExpungeHandler();

			void				SetListener(ExpungeListener* listener);
			ExpungeListener*	Listener() const { return fListener; }

	virtual	bool				HandleUntagged(Response& response);

private:
			ExpungeListener*	fListener;
};


#if 0
class FlagsHandler : public Handler {
public:
								FlagsHandler(IMAPMailbox& mailbox);

			bool				HandleUntagged(const BString& response);
};
#endif


class ListCommand : public Command, public Handler {
public:
								ListCommand(const char* prefix,
									bool subscribedOnly);

	virtual	BString				CommandString();
	virtual	bool				HandleUntagged(Response& response);

			const BStringList&	FolderList();
			const BString&		Separator() { return fSeparator; }

private:
			const char*			_Command() const;

private:
			RFC3501Encoding		fEncoding;
			const char*			fPrefix;
			BStringList			fFolders;
			BString				fSeparator;
			bool				fSubscribedOnly;
};


class SubscribeCommand : public Command {
public:
								SubscribeCommand(const char* mailboxName);

			BString				CommandString();

private:
			BString				fMailboxName;
};


class UnsubscribeCommand : public Command {
public:
								UnsubscribeCommand(const char* mailboxName);

			BString				CommandString();

private:
			BString				fMailboxName;
};


class GetQuotaCommand : public Command, public Handler {
public:
								GetQuotaCommand(
									const char* mailboxName = "INBOX");

			BString				CommandString();
			bool				HandleUntagged(Response& response);

			uint64				UsedStorage();
			uint64				TotalStorage();
private:
			BString				fMailboxName;

			uint64				fUsedStorage;
			uint64				fTotalStorage;
};

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	The UID set of up to \a max UIDs from \a uids, as ranges ("4:7,9"),
	no longer than kMaxCommandLength; the UIDs used are taken out of
	\a uids. FetchCommand's way of building its sequence.
*/
BString BuildUIDSet(MessageUIDList& uids, size_t max);


/*!	What UID MOVE and UID COPY have in common: a server with UIDPLUS
	(RFC 4315) says where the messages are now, with COPYUID. For COPY it is
	in the tagged OK, for MOVE in an untagged one before the EXPUNGEs
	(RFC 6851, 4.3); both are read for both.
*/
class CopyUIDCommand : public Command, public Handler {
public:
	virtual	bool				HandleUntagged(Response& response);
	virtual	status_t			HandleTagged(Response& response);

			// Empty when the server did not say.
			const CopiedMessages& Copied() const { return fCopied; }

private:
			bool				_ReadCopyUID(Response& response);

private:
			CopiedMessages		fCopied;
};


//! UID MOVE (RFC 6851): the messages go to \a mailboxName.
class MoveCommand : public CopyUIDCommand {
public:
								MoveCommand(const BString& uidSet,
									const char* mailboxName);

	virtual	BString				CommandString();

private:
			BString				fUIDSet;
			BString				fMailboxName;
};


//! UID COPY (RFC 3501), for a server without MOVE.
class CopyCommand : public CopyUIDCommand {
public:
								CopyCommand(const BString& uidSet,
									const char* mailboxName);

	virtual	BString				CommandString();

private:
			BString				fUIDSet;
			BString				fMailboxName;
};


/*!	UID STORE +FLAGS: adds \a flags and leaves the others, unlike
	SetFlagsCommand, which replaces them.
*/
class AddFlagsCommand : public Command {
public:
								AddFlagsCommand(const BString& uidSet,
									uint32 flags);

	virtual	BString				CommandString();

private:
			BString				fUIDSet;
			uint32				fFlags;
};


//! UID STORE -FLAGS: takes \a flags away and leaves the others.
class RemoveFlagsCommand : public Command {
public:
								RemoveFlagsCommand(uint32 uid, uint32 flags);

	virtual	BString				CommandString();

private:
			uint32				fUID;
			uint32				fFlags;
};


//! UID SEARCH: the messages with this Message-ID, or the one with this UID.
class SearchCommand : public Command, public Handler {
public:
								SearchCommand(const char* messageID);
								SearchCommand(uint32 uid);

	virtual	BString				CommandString();
	virtual	bool				HandleUntagged(Response& response);

			const MessageUIDList& UIDs() const { return fUIDs; }

private:
			BString				fMessageID;
			uint32				fUID;
			MessageUIDList		fUIDs;
};


/*!	APPEND: puts the message \a data, with CRLF line ends, in a mailbox. It
	is sent when the server asks for it.
*/
class AppendCommand : public Command, public Handler {
public:
								AppendCommand(Protocol& protocol,
									const char* mailboxName, uint32 flags,
									const char* data, size_t size);

	virtual	BString				CommandString();
	virtual	bool				HandleUntagged(Response& response);
	virtual	status_t			HandleTagged(Response& response);

			// 0 when the server did not say (APPENDUID, RFC 4315).
			uint32				UIDValidity() const { return fUIDValidity; }
			uint32				UID() const { return fUID; }

private:
			Protocol&			fProtocol;
			BString				fMailboxName;
			uint32				fFlags;
			const char*			fData;
			size_t				fSize;
			bool				fSent;
			uint32				fUIDValidity;
			uint32				fUID;
};


/*!	UID EXPUNGE (RFC 4315, UIDPLUS): removes only these messages, not
	every message that has \Deleted.
*/
class UIDExpungeCommand : public Command {
public:
								UIDExpungeCommand(const BString& uidSet);

	virtual	BString				CommandString();

private:
			BString				fUIDSet;
};


/*!	LIST that finds the mailbox with a special-use attribute such as
	"\\Trash" (RFC 6154), with RETURN (SPECIAL-USE) when the server
	lists SPECIAL-USE; servers without it often send the attributes in
	a plain LIST too.
*/
class SpecialUseCommand : public Command, public Handler {
public:
								SpecialUseCommand(const char* attribute,
									bool extended);

	virtual	BString				CommandString();
	virtual	bool				HandleUntagged(Response& response);

			// The mailbox name, decoded; empty when none has it.
			const BString&		MailboxName() const { return fMailboxName; }

private:
			RFC3501Encoding		fEncoding;
			BString				fAttribute;
			BString				fMailboxName;
			bool				fExtended;
};


class CreateCommand : public Command {
public:
								CreateCommand(const char* mailboxName);

	virtual	BString				CommandString();

private:
			BString				fMailboxName;
};
// SPDX-SnippetEnd


}	// namespace IMAP


#endif // COMMANDS_H
