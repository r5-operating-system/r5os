/*
 * Copyright 2001-2015, Haiku.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Ingo Weinhold (bonefish@users.sf.net)
 */

/*
 * R5 Operating System modifications in this file are MIT, like the original
 * work. They are wrapped in SPDX-Snippet markers. The copyright and license
 * notice above still cover the original work.
 */


//! Access class for BRoster members


#include <RosterPrivate.h>

#include <Roster.h>

#include <locks.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <mime/MimeRequest.h>

#include <unistd.h>
// TEMPORARY (#4984, lead run Y): remove before merge.
#include <OS.h>
#include <RegistrarDefs.h>
#include <string.h>
// SPDX-SnippetEnd


/*!	\class BRoster::Private
	\brief Class used to access private BRoster members.

	This way, the only friend BRoster needs is this class.
*/


/*!	\brief Initializes the roster.

	\param mainMessenger A BMessenger targeting the registrar application.
	\param mimeMessenger A BMessenger targeting the MIME manager.
*/
void
BRoster::Private::SetTo(BMessenger mainMessenger, BMessenger mimeMessenger)
{
	if (fRoster != NULL) {
		fRoster->fMessenger = mainMessenger;
		fRoster->fMimeMessenger = mimeMessenger;
		fRoster->fMimeMessengerInitOnce = INIT_ONCE_INITIALIZED;
	}
}


/*!	\brief Sends a message to the registrar.

	\a mime specifies whether to send the message to the roster or to the
	MIME data base service.
	If \a reply is not \c NULL, the function waits for a reply.

	\param message The message to be sent.
	\param reply A pointer to a pre-allocated BMessage into which the reply
		   message will be copied. May be \c NULL.
	\param mime \c true, if the message should be sent to the MIME data base
		   service, \c false for the roster.
	\return
	- \c B_OK: Everything went fine.
	- \c B_BAD_VALUE: \c NULL \a message.
	- \c B_NO_INIT: the roster is \c NULL.
	- another error code
*/
status_t
BRoster::Private::SendTo(BMessage *message, BMessage *reply, bool mime)
{
	if (message == NULL)
		return B_BAD_VALUE;
	if (fRoster == NULL)
		return B_NO_INIT;

	const BMessenger& messenger = mime
		? fRoster->_MimeMessenger() : fRoster->fMessenger;
	if (messenger.IsTargetLocal())
		return B_BAD_VALUE;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Root services audit R9, owner's decision (9 Dec 2026): a program
	// that is not uid 0 changes its own MIME database itself, and sniffs
	// its own files, with its own rights. The registrar (uid 0) only
	// refreshes what it keeps for this account and passes the notices on.
	if (mime && geteuid() != 0) {
		BMessage localReply;
		BMessage* answer = reply != NULL ? reply : &localReply;
		if (BPrivate::Storage::Mime::handle_mime_request_locally(message,
				answer, messenger)) {
			if (message->GetBool("r5:applied")) {
				BMessage ignored;
				status_t sent = messenger.SendMessage(message, &ignored);
				// TEMPORARY (#4984, lead run Y): remove before merge.
				debug_printf("r5-ext-debug: libbe applied what=0x%08" B_PRIx32
					" euid=%d sent=%s reply=0x%08" B_PRIx32 "\n",
					message->what, (int)geteuid(), strerror(sent),
					ignored.what);
			}
			return B_OK;
		}
	}
	// TEMPORARY (#4984, lead run Y): remove before merge.
	if (mime && message->what == BPrivate::B_REG_MIME_START_WATCHING) {
		status_t sent = reply != NULL
			? messenger.SendMessage(message, reply)
			: messenger.SendMessage(message);
		debug_printf("r5-ext-debug: libbe start watching euid=%d sent=%s "
			"reply=0x%08" B_PRIx32 " result=%" B_PRId32 "\n", (int)geteuid(),
			strerror(sent), reply != NULL ? reply->what : 0,
			reply != NULL ? reply->GetInt32("result", -1) : -1);
		return sent;
	}

// SPDX-SnippetEnd
	return reply != NULL
		? messenger.SendMessage(message, reply)
		: messenger.SendMessage(message);
}


/*!	\brief Returns whether the roster's messengers are valid.

	\a mime specifies whether to check the roster messenger or the one of
	the MIME data base service.

	\param mime \c true, if the MIME data base service messenger should be
		   checked, \c false for the roster messenger.
	\return \true, if the selected messenger is valid, \c false otherwise.
*/
bool
BRoster::Private::IsMessengerValid(bool mime) const
{
	return fRoster != NULL && (mime ? fRoster->_MimeMessenger().IsValid()
		: fRoster->fMessenger.IsValid());
}


/*!	\brief Initializes the global be_roster variable.

	Called before the global constructors are invoked.
*/
void
BRoster::Private::InitBeRoster()
{
	be_roster = new BRoster;
}


/*!	\brief Deletes the global be_roster.

	Called after the global destructors are invoked.
*/
void
BRoster::Private::DeleteBeRoster()
{
	delete be_roster;
}
