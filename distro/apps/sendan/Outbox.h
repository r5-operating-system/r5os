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
#include <SupportDefs.h>


class BDirectory;
class BMailAccountSettings;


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


#endif	// SENDAN_OUTBOX_H
