/*
 * Copyright 2011-2016, Haiku, Inc. All rights reserved.
 * Copyright 2011, Clemens Zeidler <haiku@clemens-zeidler.de>
 * Distributed under the terms of the MIT License.
 */


#include "Commands.h"

#include <stdlib.h>

#include <AutoDeleter.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <DataIO.h>

#include <R5Security.h>

#include "Protocol.h"
// SPDX-SnippetEnd


#define DEBUG_IMAP_HANDLER
#ifdef DEBUG_IMAP_HANDLER
#	include <stdio.h>
#	define TRACE(x...) printf(x)
#else
#	define TRACE(x...) ;
#endif


using namespace BPrivate;


/*!	Maximum size of commands to the server (soft limit) */
const size_t kMaxCommandLength = 2048;


static void
PutFlag(BString& string, const char* flag)
{
	if (!string.IsEmpty())
		string += " ";
	string += flag;
}


static BString
GenerateFlagString(uint32 flags)
{
	BString string;

	if ((flags & IMAP::kSeen) != 0)
		PutFlag(string, "\\Seen");
	if ((flags & IMAP::kAnswered) != 0)
		PutFlag(string, "\\Answered");
	if ((flags & IMAP::kFlagged) != 0)
		PutFlag(string, "\\Flagged");
	if ((flags & IMAP::kDeleted) != 0)
		PutFlag(string, "\\Deleted");
	if ((flags & IMAP::kDraft) != 0)
		PutFlag(string, "\\Draft");

	return string;
}


static uint32
ParseFlags(IMAP::ArgumentList& list)
{
	uint32 flags = 0;
	for (int32 i = 0; i < list.CountItems(); i++) {
		if (list.EqualsAt(i, "\\Seen"))
			flags |= IMAP::kSeen;
		else if (list.EqualsAt(i, "\\Answered"))
			flags |= IMAP::kAnswered;
		else if (list.EqualsAt(i, "\\Flagged"))
			flags |= IMAP::kFlagged;
		else if (list.EqualsAt(i, "\\Deleted"))
			flags |= IMAP::kDeleted;
		else if (list.EqualsAt(i, "\\Draft"))
			flags |= IMAP::kDraft;
	}
	return flags;
}


// #pragma mark -


namespace IMAP {


Handler::Handler()
{
}


Handler::~Handler()
{
}


// #pragma mark -


Command::~Command()
{
}


status_t
Command::HandleTagged(Response& response)
{
	if (response.StringAt(0) == "OK")
		return B_OK;
	if (response.StringAt(0) == "BAD")
		return B_BAD_VALUE;
	if (response.StringAt(0) == "NO")
		return B_NOT_ALLOWED;

	return B_ERROR;
}


// #pragma mark -

#if 0
HandlerListener::~HandlerListener()
{
}


void
HandlerListener::ExpungeReceived(int32 number)
{
}


void
HandlerListener::ExistsReceived(int32 number)
{
}
#endif

// #pragma mark -


RawCommand::RawCommand(const BString& command)
	:
	fCommand(command)
{
}


BString
RawCommand::CommandString()
{
	return fCommand;
}


// #pragma mark -


LoginCommand::LoginCommand(const char* user, const char* password)
	:
	fUser(user),
	fPassword(password)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	fContinued = false;
// SPDX-SnippetEnd
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
bool
LoginCommand::TakeContinuation()
{
	bool continued = fContinued;
	fContinued = false;
	return continued;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	True when \a text can be an IMAP quoted string (RFC 3501, 9:
	QUOTED-CHAR is a 7-bit character other than CR and LF).
*/
bool
is_quotable(const char* text)
{
	if (text == NULL)
		return true;
	for (const uint8* c = (const uint8*)text; *c != '\0'; c++) {
		if (*c >= 0x80 || *c == '\r' || *c == '\n')
			return false;
	}
	return true;
}


/*!	Appends \a text as an IMAP quoted string (RFC 3501, 4.3): '\\' and '"'
	escaped. A line break or a NUL byte cannot be in one and would end the
	command: false, and the command is not sent (code review S7, Dec 2026).
	Nor can an 8-bit byte (lead review F2, 11 Dec 2026): a mailbox name is
	modified UTF-7 here (RFC3501Encoding), so one means a name that was not
	encoded, and the command is not sent either.
*/
bool
append_quoted(BString& command, const char* text)
{
	if (text == NULL)
		text = "";
	if (!is_quotable(text))
		return false;
	command << '"';
	for (const char* c = text; *c != '\0'; c++) {
		if (*c == '\\' || *c == '"')
			command << '\\';
		command << *c;
	}
	command << '"';
	return true;
}


/*!	Wipes \a string. Only for a string that alone holds its buffer: one
	filled by a single assignment and never copied, so LockBuffer() makes no
	private copy, and never grown, so no earlier buffer with the secret was
	freed (lead review F3, 11 Dec 2026). A secret that is put together goes
	in a BSecureBuffer instead.
*/
void
wipe_string(BString& string)
{
	int32 length = string.Length();
	if (length > 0) {
		char* buffer = string.LockBuffer(length);
		if (buffer != NULL)
			BSecurityKit::BSecureBuffer::WipeMemory(buffer, length);
		string.UnlockBuffer(0);
	}
	string.Truncate(0);
}
// SPDX-SnippetEnd


BString
LoginCommand::CommandString()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Protocol::_Login() sends the login: a user name or password with
	// 8-bit characters as a literal, the whole command in a BSecureBuffer
	// (lead review F2, F3). A BString would leave copies of the password.
	return "";
// SPDX-SnippetEnd
}


bool
LoginCommand::HandleUntagged(Response& response)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// "+": the server waits for the literal (lead review F2).
	if (response.IsContinuation()) {
		fContinued = true;
		return true;
	}
// SPDX-SnippetEnd
	if (!response.EqualsAt(0, "OK") || !response.IsListAt(1, '['))
		return false;

	// TODO: we only support capabilities at the moment
	ArgumentList& list = response.ListAt(1);
	if (!list.EqualsAt(0, "CAPABILITY"))
		return false;

	fCapabilities.MakeEmpty();
	while (list.CountItems() > 1)
		fCapabilities.AddItem(list.RemoveItemAt(1));

	TRACE("CAPABILITY: %s\n", fCapabilities.ToString().String());
	return true;
}


status_t
LoginCommand::HandleTagged(Response& response)
{
	if (!response.EqualsAt(0, "OK") || !response.IsListAt(1, '['))
		return Command::HandleTagged(response);

	// RFC 3501 (IMAP4rev1):
	// A server MAY include a CAPABILITY response code in the tagged OK
	// response to a successful LOGIN command in order to send
	// capabilities automatically.
	ArgumentList& list = response.ListAt(1);
	if (!list.EqualsAt(0, "CAPABILITY"))
		return false;

	// merge with previous capabilities extracted from command untagged response, if any
	while (list.CountItems() > 1) {
		StringArgument* argument = dynamic_cast<StringArgument*>(list.RemoveItemAt(1));
		if (argument != NULL && !fCapabilities.Contains(argument->ToString().String()))
			fCapabilities.AddItem(argument);
	}

	TRACE("CAPABILITY: %s\n", fCapabilities.ToString().String());
	return B_OK;
}

// #pragma mark -


IDCommand::IDCommand()
{
}


BString
IDCommand::CommandString()
{
	BString command = "ID";
	// Don't be shy, share some info about this IMAP client:
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The product's name (AGENTS.md, code review R6, Dec 2026).
	command << " (\"name\" \"IMAP mail_daemon add-on\" \"os\" "
		"\"R5 Operating System\")";
// SPDX-SnippetEnd
	return command;
}


bool
IDCommand::HandleUntagged(Response& response)
{
	if (response.IsCommand("ID") && response.IsListAt(1)) {
		puts("IMAP server info:");
		ArgumentList& list = response.ListAt(1);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		// Pairs only: an odd last item has no value (code review S6).
		for (int32 i = 0; i + 1 < list.CountItems(); i += 2) {
// SPDX-SnippetEnd
			printf("  %s: %s\n",
				list.ItemAt(i)->ToString().String(),
				list.ItemAt(i + 1)->ToString().String());
		}
		return true;
	}

	return false;
}


// #pragma mark -


SelectCommand::SelectCommand()
	:
	fNextUID(0),
	fUIDValidity(0)
{
}


SelectCommand::SelectCommand(const char* name)
	:
	fNextUID(0),
	fUIDValidity(0)
{
	SetTo(name);
}


BString
SelectCommand::CommandString()
{
	if (fMailboxName == "")
		return "";

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The server named the mailbox: quoted properly (code review S7).
	BString command = "SELECT ";
	if (!append_quoted(command, fMailboxName))
		return "";
// SPDX-SnippetEnd
	return command;
}


bool
SelectCommand::HandleUntagged(Response& response)
{
	if (response.EqualsAt(0, "OK") && response.IsListAt(1, '[')) {
		const ArgumentList& arguments = response.ListAt(1);
		if (arguments.EqualsAt(0, "UIDVALIDITY")
			&& arguments.IsNumberAt(1)) {
			fUIDValidity = arguments.NumberAt(1);
			return true;
		} else if (arguments.EqualsAt(0, "UIDNEXT")
			&& arguments.IsNumberAt(1)) {
			fNextUID = arguments.NumberAt(1);
			return true;
		}
	}

	return false;
}


void
SelectCommand::SetTo(const char* mailboxName)
{
	RFC3501Encoding encoding;
	fMailboxName = encoding.Encode(mailboxName);
}


// #pragma mark -


BString
CapabilityHandler::CommandString()
{
	return "CAPABILITY";
}


bool
CapabilityHandler::HandleUntagged(Response& response)
{
	if (!response.IsCommand("CAPABILITY"))
		return false;

	fCapabilities.MakeEmpty();
	while (response.CountItems() > 1)
		fCapabilities.AddItem(response.RemoveItemAt(1));

	TRACE("CAPABILITY: %s\n", fCapabilities.ToString().String());
	return true;
}


// #pragma mark -


FetchMessageEntriesCommand::FetchMessageEntriesCommand(
	MessageEntryList& entries, uint32 from, uint32 to, bool uids)
	:
	fEntries(entries),
	fFrom(from),
	fTo(to),
	fUIDs(uids)
{
}


BString
FetchMessageEntriesCommand::CommandString()
{
	BString command = fUIDs ? "UID FETCH " : "FETCH ";
	command << fFrom;
	if (fFrom != fTo)
		command << ":" << fTo;

	command << " (FLAGS RFC822.SIZE";
	if (!fUIDs)
		command << " UID";
	command << ")";

	return command;
}


bool
FetchMessageEntriesCommand::HandleUntagged(Response& response)
{
	if (!response.EqualsAt(1, "FETCH") || !response.IsListAt(2))
		return false;

	MessageEntry entry;

	ArgumentList& list = response.ListAt(2);
	for (int32 i = 0; i < list.CountItems(); i += 2) {
		if (list.EqualsAt(i, "UID") && list.IsNumberAt(i + 1))
			entry.uid = list.NumberAt(i + 1);
		else if (list.EqualsAt(i, "RFC822.SIZE") && list.IsNumberAt(i + 1))
			entry.size = list.NumberAt(i + 1);
		else if (list.EqualsAt(i, "FLAGS") && list.IsListAt(i + 1)) {
			// Parse flags
			ArgumentList& flags = list.ListAt(i + 1);
			entry.flags = ParseFlags(flags);
		}
	}

	if (entry.uid == 0)
		return false;

	fEntries.push_back(entry);
	return true;
}


// #pragma mark -


FetchCommand::FetchCommand(uint32 from, uint32 to, uint32 flags)
	:
	fFlags(flags)
{
	fSequence << from;
	if (from != to)
		fSequence << ":" << to;
}


/*!	Builds the sequence from the passed in UID list, and takes \a max entries
	at maximum. If the sequence gets too large, it might fetch less entries
	than specified. The fetched UIDs will be removed from the \uids list.
*/
FetchCommand::FetchCommand(MessageUIDList& uids, size_t max, uint32 flags)
	:
	fFlags(flags)
{
	// Build sequence string
	max = std::min(max, uids.size());

	size_t index = 0;
	while (index < max && (size_t)fSequence.Length() < kMaxCommandLength) {
		// Get start of range
		uint32 first = uids[index++];
		uint32 last = first;
		if (!fSequence.IsEmpty())
			fSequence += ",";
		fSequence << first;

		for (; index < max; index++) {
			uint32 uid = uids[index];
			if (uid != last + 1)
				break;

			last = uid;
		}

		if (last != first)
			fSequence << ":" << last;
	}

	uids.erase(uids.begin(), uids.begin() + index);
}


void
FetchCommand::SetListener(FetchListener* listener)
{
	fListener = listener;
}


BString
FetchCommand::CommandString()
{
	BString command = "UID FETCH ";
	command += fSequence;

	command += " (UID ";
	if ((fFlags & kFetchFlags) != 0)
		command += "FLAGS ";
	switch (fFlags & kFetchAll) {
		case kFetchHeader:
			command += "RFC822.HEADER";
			break;
		case kFetchBody:
			command += "BODY.PEEK[TEXT]";
			break;
		case kFetchAll:
			command += "BODY.PEEK[]";
			break;
	}
	command += ")";

	return command;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	A server may send a FETCH that nobody asked for, when the flags of a
	message change (RFC 3501, 7.4.2). The listener only gets a response that
	brought data; otherwise it would take the data of the one before for it.
	The items may come in any order, and short data as a string or NIL.
*/
bool
FetchCommand::HandleUntagged(Response& response)
{
	if (!response.EqualsAt(1, "FETCH") || !response.IsListAt(2))
		return false;

	ArgumentList& list = response.ListAt(2);
	uint32 uid = 0;
	uint32 flags = 0;

	// Not in pairs: HandleLiteral() leaves nothing in the list for the data,
	// and "BODY[TEXT]" is two items.
	for (int32 i = 0; i < list.CountItems(); i++) {
		int32 data = -1;
		if (list.EqualsAt(i, "UID") && list.IsNumberAt(i + 1))
			uid = list.NumberAt(++i);
		else if (list.EqualsAt(i, "FLAGS") && list.IsListAt(i + 1))
			flags = ParseFlags(list.ListAt(++i));
		else if (list.EqualsAt(i, "RFC822.HEADER"))
			data = i + 1;
		else if (list.EqualsAt(i, "BODY") && list.IsListAt(i + 1, '['))
			data = i + 2;

		if (data < 0 || fHasData || fListener == NULL
			|| !list.IsStringAt(data))
			continue;
		BString string;
		if (!list.EqualsAt(data, "NIL"))
			string = list.StringAt(data);
		BMemoryIO stream(string.String(), string.Length());
		size_t length = string.Length();
		fHasData = fListener->FetchData(fFlags, stream, length);
		i = data;
	}

	if (fListener != NULL && fHasData)
		fListener->FetchedData(fFlags, uid, flags);
	fHasData = false;
	return true;
}


bool
FetchCommand::HandleLiteral(Response& response, ArgumentList& arguments,
	BDataIO& stream, size_t& length)
{
	if (fListener == NULL || !response.EqualsAt(1, "FETCH")
		|| !response.IsListAt(2))
		return false;

	fHasData = fListener->FetchData(fFlags, stream, length);
	return fHasData;
}
// SPDX-SnippetEnd


// #pragma mark -


SetFlagsCommand::SetFlagsCommand(uint32 uid, uint32 flags)
	:
	fUID(uid),
	fFlags(flags)
{
}


BString
SetFlagsCommand::CommandString()
{
	BString command = "UID STORE ";
	command << fUID << " FLAGS (" << GenerateFlagString(fFlags) << ")";

	return command;
}


bool
SetFlagsCommand::HandleUntagged(Response& response)
{
	// We're not that interested in the outcome, apparently
	return response.EqualsAt(1, "FETCH");
}


// #pragma mark -


#if 0
AppendCommand::AppendCommand(IMAPMailbox& mailbox, BPositionIO& message,
	off_t size, int32 flags, time_t time)
	:
	IMAPMailboxCommand(mailbox),

	fMessageData(message),
	fDataSize(size),
	fFlags(flags),
	fTime(time)
{
}


BString
AppendCommand::CommandString()
{
	BString command = "APPEND ";
	command << fIMAPMailbox.Mailbox();
	command += " (";
	command += SetFlagsCommand::GenerateFlagList(fFlags);
	command += ")";
	command += " {";
	command << fDataSize;
	command += "}";
	return command;
}


bool
AppendCommand::HandleUntagged(const BString& response)
{
	if (response.FindFirst("+") != 0)
		return false;
	fMessageData.Seek(0, SEEK_SET);

	const int32 kBunchSize = 1024; // 1Kb
	char buffer[kBunchSize];

	int32 writeSize = fDataSize;
	while (writeSize > 0) {
		int32 bunchSize = writeSize < kBunchSize ? writeSize : kBunchSize;
		fMessageData.Read(buffer, bunchSize);
		int nWritten = fIMAPMailbox.SendRawData(buffer, bunchSize);
		if (nWritten < 0)
			return false;
		writeSize -= nWritten;
		TRACE("%i\n", (int)writeSize);
	}

	fIMAPMailbox.SendRawData(CRLF, strlen(CRLF));
	return true;
}
#endif


// #pragma mark -


ExistsHandler::ExistsHandler()
{
}


void
ExistsHandler::SetListener(ExistsListener* listener)
{
	fListener = listener;
}


bool
ExistsHandler::HandleUntagged(Response& response)
{
	if (!response.EqualsAt(1, "EXISTS") || !response.IsNumberAt(0))
		return false;

	uint32 count = response.NumberAt(0);

	if (fListener != NULL)
		fListener->MessageExistsReceived(count);

	return true;
}


// #pragma mark -


ExpungeCommand::ExpungeCommand()
{
}


BString
ExpungeCommand::CommandString()
{
	return "EXPUNGE";
}


// #pragma mark -


ExpungeHandler::ExpungeHandler()
{
}


void
ExpungeHandler::SetListener(ExpungeListener* listener)
{
	fListener = listener;
}


bool
ExpungeHandler::HandleUntagged(Response& response)
{
	if (!response.EqualsAt(1, "EXPUNGE") || !response.IsNumberAt(0))
		return false;

	uint32 index = response.NumberAt(0);

	if (fListener != NULL)
		fListener->MessageExpungeReceived(index);

	return true;
}


// #pragma mark -


#if 0
FlagsHandler::FlagsHandler(IMAPMailbox& mailbox)
	:
	IMAPMailboxCommand(mailbox)
{
}


bool
FlagsHandler::HandleUntagged(const BString& response)
{
	if (response.FindFirst("FETCH") < 0)
		return false;

	int32 fetch = 0;
	if (!IMAPParser::ExtractUntagedFromLeft(response, "FETCH", fetch))
		return false;

	int32 flags = FetchMinMessageCommand::ExtractFlags(response);
	int32 uid = fIMAPMailbox.MessageNumberToUID(fetch);
	fStorage.SetFlags(uid, flags);
	TRACE("FlagsHandler id %i flags %i\n", (int)fetch, (int)flags);
	fIMAPMailbox.SendRawCommand("DONE");

	return true;
}
#endif


// #pragma mark -


ListCommand::ListCommand(const char* prefix, bool subscribedOnly)
	:
	fPrefix(prefix),
	fSubscribedOnly(subscribedOnly)
{
}


BString
ListCommand::CommandString()
{
	BString command = _Command();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The prefix quoted like every mailbox name (code review S7).
	BString pattern = "*";
	if (fPrefix != NULL)
		pattern = fEncoding.Encode(fPrefix) << "%";
	command += " \"\" ";
	if (!append_quoted(command, pattern))
		return "";
// SPDX-SnippetEnd

	return command;
}


bool
ListCommand::HandleUntagged(Response& response)
{
	if (response.IsCommand(_Command()) && response.IsStringAt(2)
		&& response.IsStringAt(3)) {
		fSeparator = response.StringAt(2);

		if (response.IsListAt(1)) {
			// We're not supposed to select \Noselect mailboxes,
			// so we'll just hide them
			ArgumentList& attributes = response.ListAt(1);
			if (attributes.Contains("\\Noselect"))
				return true;
		}

		BString folder = response.StringAt(3);
		if (folder == "")
			return true;

		try {
			folder = fEncoding.Decode(folder);
			// The folder INBOX is always case insensitive
			if (folder.ICompare("INBOX") == 0)
				folder = "Inbox";
			fFolders.Add(folder);
		} catch (ParseException& exception) {
			// Decoding failed, just add the plain text
			fprintf(stderr, "Decoding \"%s\" failed: %s\n", folder.String(),
				exception.Message());
			fFolders.Add(folder);
		}
		return true;
	}

	return false;
}


const BStringList&
ListCommand::FolderList()
{
	return fFolders;
}


const char*
ListCommand::_Command() const
{
	return fSubscribedOnly ? "LSUB" : "LIST";
}


// #pragma mark -


SubscribeCommand::SubscribeCommand(const char* mailboxName)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The name as the person sees it, encoded like SELECT's (a raw UTF-8
	// name is not a quoted string, lead review F2).
	RFC3501Encoding encoding;
	fMailboxName = encoding.Encode(mailboxName);
// SPDX-SnippetEnd
}


BString
SubscribeCommand::CommandString()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	BString command = "SUBSCRIBE ";
	if (!append_quoted(command, fMailboxName))
		return "";
// SPDX-SnippetEnd
	return command;
}


// #pragma mark -


UnsubscribeCommand::UnsubscribeCommand(const char* mailboxName)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	RFC3501Encoding encoding;
	fMailboxName = encoding.Encode(mailboxName);
// SPDX-SnippetEnd
}


BString
UnsubscribeCommand::CommandString()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	BString command = "UNSUBSCRIBE ";
	if (!append_quoted(command, fMailboxName))
		return "";
// SPDX-SnippetEnd
	return command;
}


// #pragma mark -


GetQuotaCommand::GetQuotaCommand(const char* mailboxName)
	:
	fUsedStorage(0),
	fTotalStorage(0)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	RFC3501Encoding encoding;
	fMailboxName = encoding.Encode(mailboxName);
// SPDX-SnippetEnd
}


BString
GetQuotaCommand::CommandString()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	BString command = "GETQUOTAROOT ";
	if (!append_quoted(command, fMailboxName))
		return "";
// SPDX-SnippetEnd
	return command;
}


bool
GetQuotaCommand::HandleUntagged(Response& response)
{
	if (!response.IsCommand("QUOTA") || !response.IsListAt(2))
		return false;

	const ArgumentList& arguments = response.ListAt(2);
	if (!arguments.EqualsAt(0, "STORAGE"))
		return false;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Used and total are both there, as numbers (code review S6).
	if (!arguments.IsNumberAt(1) || !arguments.IsNumberAt(2))
		return false;
// SPDX-SnippetEnd

	fUsedStorage = (uint64)arguments.NumberAt(1) * 1024;
	fTotalStorage = (uint64)arguments.NumberAt(2) * 1024;

	return true;
}


uint64
GetQuotaCommand::UsedStorage()
{
	return fUsedStorage;
}


uint64
GetQuotaCommand::TotalStorage()
{
	return fTotalStorage;
}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
BString
BuildUIDSet(MessageUIDList& uids, size_t max)
{
	BString sequence;
	max = std::min(max, uids.size());

	size_t index = 0;
	while (index < max && (size_t)sequence.Length() < kMaxCommandLength) {
		// Get start of range
		uint32 first = uids[index++];
		uint32 last = first;
		if (!sequence.IsEmpty())
			sequence += ",";
		sequence << first;

		for (; index < max; index++) {
			uint32 uid = uids[index];
			if (uid != last + 1)
				break;

			last = uid;
		}

		if (last != first)
			sequence << ":" << last;
	}

	uids.erase(uids.begin(), uids.begin() + index);
	return sequence;
}


bool
CopyUIDCommand::HandleUntagged(Response& response)
{
	return _ReadCopyUID(response);
}


status_t
CopyUIDCommand::HandleTagged(Response& response)
{
	_ReadCopyUID(response);
	return Command::HandleTagged(response);
}


bool
CopyUIDCommand::_ReadCopyUID(Response& response)
{
	if (!response.EqualsAt(0, "OK") || !response.IsListAt(1, '['))
		return false;
	const ArgumentList& arguments = response.ListAt(1);
	if (!arguments.EqualsAt(0, "COPYUID"))
		return false;

	BString validity = arguments.StringAt(1);
	const char* text = validity.String();
	uint32 uidValidity;
	if (!parse_uid(text, uidValidity) || *text != '\0'
		|| !add_copied_messages(fCopied, uidValidity, arguments.StringAt(2),
			arguments.StringAt(3))) {
		// Without it, the message is fetched in its new mailbox.
		fprintf(stderr, "IMAP: COPYUID not understood: %s\n",
			arguments.ToString().String());
	}
	return true;
}


MoveCommand::MoveCommand(const BString& uidSet, const char* mailboxName)
	:
	fUIDSet(uidSet)
{
	RFC3501Encoding encoding;
	fMailboxName = encoding.Encode(mailboxName);
}


BString
MoveCommand::CommandString()
{
	BString command = "UID MOVE ";
	command << fUIDSet << ' ';
	if (!append_quoted(command, fMailboxName))
		return "";
	return command;
}


CopyCommand::CopyCommand(const BString& uidSet, const char* mailboxName)
	:
	fUIDSet(uidSet)
{
	RFC3501Encoding encoding;
	fMailboxName = encoding.Encode(mailboxName);
}


BString
CopyCommand::CommandString()
{
	BString command = "UID COPY ";
	command << fUIDSet << ' ';
	if (!append_quoted(command, fMailboxName))
		return "";
	return command;
}


AddFlagsCommand::AddFlagsCommand(const BString& uidSet, uint32 flags)
	:
	fUIDSet(uidSet),
	fFlags(flags)
{
}


BString
AddFlagsCommand::CommandString()
{
	BString command = "UID STORE ";
	command << fUIDSet << " +FLAGS.SILENT (" << GenerateFlagString(fFlags)
		<< ")";
	return command;
}


RemoveFlagsCommand::RemoveFlagsCommand(uint32 uid, uint32 flags)
	:
	fUID(uid),
	fFlags(flags)
{
}


BString
RemoveFlagsCommand::CommandString()
{
	BString command = "UID STORE ";
	command << fUID << " -FLAGS.SILENT (" << GenerateFlagString(fFlags)
		<< ")";
	return command;
}


SearchCommand::SearchCommand(const char* messageID)
	:
	fMessageID(messageID),
	fUID(0)
{
}


SearchCommand::SearchCommand(uint32 uid)
	:
	fUID(uid)
{
}


BString
SearchCommand::CommandString()
{
	BString command = "UID SEARCH ";
	if (fUID != 0)
		command << "UID " << fUID;
	else {
		command << "HEADER \"Message-ID\" ";
		if (fMessageID.IsEmpty() || !append_quoted(command, fMessageID))
			return "";
	}
	return command;
}


bool
SearchCommand::HandleUntagged(Response& response)
{
	if (!response.IsCommand("SEARCH"))
		return false;

	for (int32 i = 1; i < response.CountItems(); i++) {
		if (response.IsNumberAt(i) && response.NumberAt(i) != 0)
			fUIDs.push_back(response.NumberAt(i));
	}
	return true;
}


AppendCommand::AppendCommand(Protocol& protocol, const char* mailboxName,
	uint32 flags, const char* data, size_t size)
	:
	fProtocol(protocol),
	fFlags(flags),
	fData(data),
	fSize(size),
	fSent(false),
	fUIDValidity(0),
	fUID(0)
{
	RFC3501Encoding encoding;
	fMailboxName = encoding.Encode(mailboxName);
}


BString
AppendCommand::CommandString()
{
	BString command = "APPEND ";
	if (!append_quoted(command, fMailboxName))
		return "";
	command << " (" << GenerateFlagString(fFlags) << ") {" << (uint64)fSize
		<< "}";
	return command;
}


bool
AppendCommand::HandleUntagged(Response& response)
{
	if (!response.IsContinuation() || fSent)
		return false;

	fSent = true;
	static const size_t kChunkSize = 65536;
	size_t offset = 0;
	while (offset < fSize) {
		ssize_t written = fProtocol.SendData(fData + offset,
			std::min(kChunkSize, fSize - offset));
		// The connection is gone then: waiting for the answer ends the
		// command.
		if (written <= 0)
			return true;
		offset += written;
	}
	fProtocol.SendData("\r\n", 2);
	return true;
}


status_t
AppendCommand::HandleTagged(Response& response)
{
	if (response.EqualsAt(0, "OK") && response.IsListAt(1, '[')) {
		const ArgumentList& arguments = response.ListAt(1);
		if (arguments.EqualsAt(0, "APPENDUID") && arguments.IsNumberAt(1)
			&& arguments.IsNumberAt(2)) {
			fUIDValidity = arguments.NumberAt(1);
			fUID = arguments.NumberAt(2);
		}
	}
	return Command::HandleTagged(response);
}


UIDExpungeCommand::UIDExpungeCommand(const BString& uidSet)
	:
	fUIDSet(uidSet)
{
}


BString
UIDExpungeCommand::CommandString()
{
	BString command = "UID EXPUNGE ";
	command << fUIDSet;
	return command;
}


SpecialUseCommand::SpecialUseCommand(const char* attribute, bool extended)
	:
	fAttribute(attribute),
	fExtended(extended)
{
}


BString
SpecialUseCommand::CommandString()
{
	if (fExtended)
		return "LIST \"\" \"*\" RETURN (SPECIAL-USE)";
	return "LIST \"\" \"*\"";
}


bool
SpecialUseCommand::HandleUntagged(Response& response)
{
	if (!response.IsCommand("LIST") || !response.IsListAt(1)
		|| !response.IsStringAt(3)) {
		return false;
	}

	ArgumentList& attributes = response.ListAt(1);
	if (!fMailboxName.IsEmpty() || !attributes.Contains(fAttribute)
		|| attributes.Contains("\\Noselect")) {
		return true;
	}

	BString name = response.StringAt(3);
	try {
		fMailboxName = fEncoding.Decode(name);
	} catch (ParseException&) {
		fMailboxName = name;
	}
	return true;
}


CreateCommand::CreateCommand(const char* mailboxName)
{
	RFC3501Encoding encoding;
	fMailboxName = encoding.Encode(mailboxName);
}


BString
CreateCommand::CommandString()
{
	BString command = "CREATE ";
	if (!append_quoted(command, fMailboxName))
		return "";
	return command;
}
// SPDX-SnippetEnd


}	// namespace
