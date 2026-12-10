/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * MIME database requests carried out in a person's own program (root
 * services audit R9, owner's decision of 9 Dec 2026). Private to libbe and
 * the registrar.
 */
#ifndef _MIME_MIME_REQUEST_H
#define _MIME_MIME_REQUEST_H


#include <Message.h>
#include <Messenger.h>


namespace BPrivate {
namespace Storage {
namespace Mime {


class Database;


// The "which" of a B_REG_MIME_SET_PARAM or B_REG_MIME_DELETE_PARAM
// request, applied to "database". The registrar (for uid 0) and libbe (for
// everyone else) decode a request the same way.
status_t	apply_set_param(Database& database, const BMessage& request);
status_t	apply_delete_param(Database& database, const BMessage& request);

// True for the requests that change the database or files:
// B_REG_MIME_INSTALL, _DELETE, _SET_PARAM, _DELETE_PARAM,
// _UPDATE_MIME_INFO and _CREATE_APP_META_MIME.
bool		is_mime_change_request(uint32 what);

// In a program that is not uid 0: carries out "request" in this program,
// in the person's own database (default_database_location()), with the
// person's own rights. Handles the change requests above and B_REG_MIME_SNIFF
// of a file ("file ref"). Returns false for any other request, which then
// goes to the registrar as before. When it returns true, "reply" holds
// B_REG_RESULT with "result". A change request then also has bool
// "r5:applied", int32 "r5:result" and the MIME monitor notices it caused
// ("r5:notice"): the caller sends it to the registrar ("registrar"), which
// only refreshes what it keeps for this account and passes the notices to
// this account's watchers. An update without "synchronous" runs in a thread
// of this program and tells the registrar when it is done.
bool		handle_mime_request_locally(BMessage* request, BMessage* reply,
				const BMessenger& registrar);


}	// namespace Mime
}	// namespace Storage
}	// namespace BPrivate


#endif	// _MIME_MIME_REQUEST_H
