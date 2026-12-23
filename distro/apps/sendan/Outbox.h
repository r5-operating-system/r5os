/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */
#ifndef SENDAN_OUTBOX_H
#define SENDAN_OUTBOX_H


#include <Entry.h>
#include <ObjectList.h>
#include <String.h>
#include <SupportDefs.h>


class BDirectory;
class BEmailMessage;
class BFile;
class BMailAttachment;
class BMailAccounts;
class BTextMailComponent;
class BMailAccountSettings;


// Whether mail can go out through `account`: it has a server to send with,
// and it is not turned off in Online accounts.
bool		sendan_can_send(BMailAccountSettings* account);

// The account of `accounts` that a message with the account `id` goes out
// through: that one, or the default (BMailSettings::DefaultOutboundAccount())
// when `id` is -1, is gone or cannot send. NULL when no account can send.
BMailAccountSettings* sendan_outbound_account(BMailAccounts& accounts,
				int32 id);

// The outbox of an account, as BEmailMessage::Send() finds it: the
// outbound "path", or mail/out in the home folder; made 0700 when it is
// not there yet.
status_t	sendan_outbox_directory(const BMailAccountSettings* account,
				BDirectory* directory);

// Sends a read receipt (RFC 8098) for the message at `original` to the
// address of its Disposition-Notification-To, from the account the
// message came to. `automatic` says it was sent by the setting "Always
// send", not by a click (the Disposition's sending mode). The receipt
// waits in the outbox when the mail daemon is not running.
status_t	sendan_send_read_receipt(const entry_ref& original,
				bool automatic);

// Makes the new file `name` in `directory`, mode 0600 from the start,
// never through a link (O_CREAT | O_EXCL | O_NOFOLLOW), and opens it
// read-write in `file`. B_FILE_EXISTS when the name is taken.
status_t	sendan_create_private_file(const BDirectory& directory,
				const char* name, BFile* file);

// `text` with each of the `count` codes replaced by its value, in one pass
// from left to right: a value is not searched for codes again.
BString		sendan_fill_codes(const char* text, int32 count,
				const char* const codes[], const char* const values[]);


// The attachments of `mail`: every part that is not its text, also inside
// multipart parts, not decoded yet (BMailAttachment::GetDecodedData()
// decodes one). At most 8 levels deep and 256 parts. The parts belong to
// `mail`. With `html`, also the first text part that is HTML, or NULL.
void		sendan_get_attachments(BEmailMessage& mail,
				BObjectList<BMailAttachment>& list,
				BTextMailComponent** html = NULL);


#endif	// SENDAN_OUTBOX_H
