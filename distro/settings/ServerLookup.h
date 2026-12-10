/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Finds the mail servers of an address for Settings > Online accounts
 * (docs/design/MAIL.md, "Settings: Online accounts"): Haiku's built-in
 * provider list, then Thunderbird's autoconfig database (ISPDB), then the
 * MX record, then a guess, in that order by the owner's choice. Runs in a
 * thread of its own; the answer is a message to the page.
 */
#ifndef R5_SETTINGS_SERVER_LOOKUP_H
#define R5_SETTINGS_SERVER_LOOKUP_H


#include <Locker.h>
#include <Message.h>
#include <Messenger.h>
#include <OS.h>
#include <String.h>


namespace BPrivate {
namespace Network {
	class BUrlRequest;
}
}


// The answer: "address", "status", "source" ("list", "thunderbird", "mx",
// "guess"), and per server "imap host", "imap port", "imap security",
// "smtp host", "smtp port", "smtp security", plus "username". A security
// is one of the values below, as the IMAP and SMTP add-ons store
// "flavor". Servers from "mx" and "guess" were not named by anyone the
// person trusts: the page shows them to be checked before a password is
// sent (code review, 10 Dec 2026).
const uint32 kMsgServersFound = 'olSF';

enum {
	kSecurityNone		= 0,
	kSecuritySSL		= 1,
	kSecurityStartTLS	= 2
};


// The ports that go with a security, as other mail programs use them.
int32		default_imap_port(int32 security);
int32		default_smtp_port(int32 security);


/*!	One lookup. Its thread runs code of the settings_online add-on, so the
	page deletes the lookup before it goes: the destructor stops the
	lookup and waits until the thread has ended, at most a few seconds
	(the HTTPS request is stopped, the MX query ends after its timeout).
*/
class ServerLookup {
public:
								ServerLookup(const char* address,
									BMessenger target);
								~ServerLookup();

			status_t			Start();
			// No answer comes after this.
			void				Cancel();

private:
	static	status_t			_Thread(void* self);
			void				_Run();
			status_t			_Thunderbird(BMessage& servers);
			bool				_Cancelled();

			BString				fAddress;
			BMessenger			fTarget;
			BLocker				fLock;
			BPrivate::Network::BUrlRequest* fRequest;
			bool				fCancelled;
			thread_id			fThread;
};


#endif	// R5_SETTINGS_SERVER_LOOKUP_H
