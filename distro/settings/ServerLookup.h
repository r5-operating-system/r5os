/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Finds the mail servers of an address for Settings > Online accounts
 * (docs/design/MAIL.md, "Settings: Online accounts"): Haiku's built-in
 * provider list, then Thunderbird's autoconfig database (ISPDB), then the
 * MX record, then a guess. Runs in a thread of its own; the answer is a
 * message to the page.
 */
#ifndef R5_SETTINGS_SERVER_LOOKUP_H
#define R5_SETTINGS_SERVER_LOOKUP_H


#include <Message.h>
#include <Messenger.h>
#include <String.h>


// The answer: "address", "source" ("list", "thunderbird", "mx", "guess"),
// and per server "imap host", "imap port", "imap security", "smtp host",
// "smtp port", "smtp security", plus "username". A security is one of
// the values below, as the IMAP and SMTP add-ons store "flavor".
const uint32 kMsgServersFound = 'olSF';

enum {
	kSecurityNone		= 0,
	kSecuritySSL		= 1,
	kSecurityStartTLS	= 2
};


// Starts the lookup for address; target gets kMsgServersFound. A lookup
// that is no longer wanted is left to end: its answer carries the
// address, and the page ignores an answer for another one.
status_t	start_server_lookup(const char* address, BMessenger target);

// The ports that go with a security, as other mail programs use them.
int32		default_imap_port(int32 security);
int32		default_smtp_port(int32 security);


#endif	// R5_SETTINGS_SERVER_LOOKUP_H
