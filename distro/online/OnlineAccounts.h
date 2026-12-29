/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The Online Accounts Kit (docs/LIBR5.md, "Online accounts";
 * docs/design/MAIL.md, "Online Accounts Kit"). One sign-in per online
 * account, used by Settings, mail_daemon and later the Cloud Kit. The
 * account list is in ~/config/settings/r5-online/accounts and holds no
 * secrets; tokens and passwords are in the key store, keyring
 * "Online accounts".
 */
#ifndef _R5_ONLINE_ACCOUNTS_H
#define _R5_ONLINE_ACCOUNTS_H


#include <Archivable.h>
#include <Locker.h>
#include <Message.h>
#include <Messenger.h>
#include <OS.h>
#include <String.h>
#include <StringList.h>


class BInvoker;


namespace BOnlineKit {


// Providers.
#define B_ONLINE_PROVIDER_MICROSOFT		"microsoft"
#define B_ONLINE_PROVIDER_GOOGLE		"google"
#define B_ONLINE_PROVIDER_OTHER			"other"
	// Added 29 Dec 2026: the server is the person's choice, any one that
	// answers like Mastodon (BServerSignInRequest).
#define B_ONLINE_PROVIDER_MASTODON		"mastodon"

// Services an account can be used for.
#define B_ONLINE_SERVICE_MAIL			"mail"
	// Added 29 Dec 2026
#define B_ONLINE_SERVICE_SOCIAL			"social"

// How an account signs in.
enum online_sign_in {
	B_ONLINE_SIGN_IN_BROWSER	= 1,	// OAuth 2.0 in the browser
	B_ONLINE_SIGN_IN_PASSWORD	= 2		// a password or app password
};

class BOnlineAccount : public BArchivable {
public:
								BOnlineAccount();
								BOnlineAccount(const char* provider,
									const char* address);
								BOnlineAccount(BMessage* archive);
	virtual						~BOnlineAccount();

			status_t			InitCheck() const;

			const char*			ID() const;
			const char*			Provider() const;
			const char*			Address() const;
			const char*			DisplayName() const;
			online_sign_in		SignIn() const;
			bigtime_t			SignedInSince() const;

			void				SetAddress(const char* address);
			void				SetDisplayName(const char* name);

			bool				UsesService(const char* service) const;
			void				SetUsesService(const char* service,
									bool use);
			const BStringList&	Services() const;

			// Server settings of an account that signs in with a
			// password (B_ONLINE_PROVIDER_OTHER and Gmail): "imap host",
			// "imap port", "smtp host", "smtp port" and so on.
			const BMessage&		Settings() const;
			void				SetSettings(const BMessage& settings);

	virtual	status_t			Archive(BMessage* archive,
									bool deep = true) const;
	static	BArchivable*		Instantiate(BMessage* archive);

private:
			friend class BOnlineAccountRoster;
			friend class BSignInRequest;
			friend class BServerSignInRequest;

			BString				fID;
			BString				fProvider;
			BString				fAddress;
			BString				fDisplayName;
			online_sign_in		fSignIn;
			bigtime_t			fSignedInSince;
			BStringList			fServices;
			BMessage			fSettings;

			uint32				_reserved[4];
};


class BOnlineAccountRoster {
public:
	static	BOnlineAccountRoster* Default();

			int32				CountAccounts();
			status_t			GetAccountAt(int32 index,
									BOnlineAccount* account);
			status_t			GetAccount(const char* id,
									BOnlineAccount* account);

			// Adds an account that signs in with a password; the password
			// goes in the key store, never in the account list.
			status_t			AddAccount(BOnlineAccount* account,
									const char* password);
			status_t			UpdateAccount(const BOnlineAccount& account);
			// Removes the account and its keys. The mail files stay.
			status_t			RemoveAccount(const char* id);

			// The target gets a B_NODE_MONITOR message (B_STAT_CHANGED)
			// when the list changes, in this program or in another one,
			// like watch_node() on the list. Every save replaces the list
			// as a whole; a looper of the library watches its folder.
			status_t			StartWatching(BMessenger target);
			status_t			StopWatching(BMessenger target);

			// Added 10 Dec 2026: a new password for an account that signs
			// in with one (the Settings page's "Sign in again").
			status_t			SetPassword(const char* id,
									const char* password);

private:
								BOnlineAccountRoster();
								~BOnlineAccountRoster();

			friend class BSignInRequest;
			friend class BServerSignInRequest;

			status_t			_Load(BMessage& list);
			status_t			_Save(const BMessage& list);
			status_t			_Store(BOnlineAccount& account,
									bool add);
};


/*!	The sign-in in the browser (OAuth 2.0 with PKCE and a loopback answer,
	RFC 6749, 7636 and 8252), in the shape of BAlert. The answer is a
	BMessage: "status" (int32), and on success "account id" (string).

	With \a accountID it signs that account in again. The provider lets
	the person choose an address there; when the address that comes back
	is not the account's (compared without case), the answer is
	B_NOT_ALLOWED and nothing is stored. Another address is a new account:
	a request without an account id.

	The caller owns the request, also after Go(BInvoker*): the request
	never deletes itself. Delete it once the invoker's message came, or
	earlier to stop the sign-in: the destructor cancels it and waits until
	its thread has ended, so no message comes after that. Cancel() is safe
	at any time.
*/
class BSignInRequest {
public:
								BSignInRequest(const char* provider,
									const char* accountID = NULL);
								~BSignInRequest();

			status_t			InitCheck() const;

			// Waits until the person answered in the browser, or the
			// request was cancelled or timed out.
			status_t			Go(BMessage* answer = NULL);
			// Returns at once; the invoker's message gets "status" and
			// "account id" when the sign-in ends. The request takes the
			// invoker in every case. When this Go() fails (InitCheck(),
			// B_BUSY while a sign-in is still going, or no thread), the
			// invoker is deleted at once, no message comes, and the
			// request is still the caller's to delete.
			status_t			Go(BInvoker* invoker);
			// Stops a sign-in that still waits for the browser; its
			// answer is B_CANCELED.
			void				Cancel();

private:
			status_t			_Run(BMessage& answer);
			void				_WaitForThread();
	static	status_t			_Thread(void* self);

			BString				fProvider;
			BString				fAccountID;
			BInvoker*			fInvoker;
			int					fListener;
			int32				fCancelled;
			status_t			fInitStatus;
			thread_id			fThread;
			int32				fRunning;

			uint32				_reserved[2];
};


/*!	Added 29 Dec 2026. The sign-in at a server that the person chose, in the
	browser, in the shape of BSignInRequest: the same Go(), the same answer
	("status" and "account id"), the same rules for who owns what. The
	provider is B_ONLINE_PROVIDER_MASTODON. The program is made known at the
	server first, so nobody has to register it by hand.

	With an account id the account signs in again at its own server, and
	\a server is not looked at. Signing in to an account that is there
	already keeps that account.

	The answer's "status": B_SERVER_NOT_FOUND when no server answered at that
	name over a safe connection, B_NOT_SUPPORTED when it is no server of this
	kind, B_BUSY when the server has trouble or wants fewer requests,
	B_NOT_ALLOWED when it did not accept the code, or somebody else signed in
	than the account is of, B_CANCELED, B_TIMED_OUT.

	The destructor may wait for an answer of the network to end. A window
	cancels, and deletes the request when the answer came.
*/
class BServerSignInRequest {
public:
								BServerSignInRequest(const char* provider,
									const char* server,
									const char* accountID = NULL);
								~BServerSignInRequest();

			// B_BAD_VALUE when the server's name cannot be one.
			status_t			InitCheck() const;
			// The name it was given, as r5_online_server_name() writes it.
			const char*			Server() const;

			// What the server shows the person as the program that signs
			// in, and under a post as the program it was written with.
			// Before Go().
			void				SetApplication(const char* name,
									const char* website);

			status_t			Go(BMessage* answer = NULL);
			status_t			Go(BInvoker* invoker);
			void				Cancel();

			// For a browser that cannot come back to this computer, during
			// a sign-in: opens the server's page again, which then shows a
			// code. The person enters it, and SetCode() goes on with it.
			// B_BAD_VALUE when the text cannot be a code.
			status_t			ShowCode();
			status_t			SetCode(const char* code);

private:
								BServerSignInRequest(
									const BServerSignInRequest& other);
			BServerSignInRequest& operator=(
									const BServerSignInRequest& other);

			void				_Prepare();
			status_t			_Run(BMessage& answer);
			status_t			_OpenPage(const BString& server,
									const char* clientID,
									const char* redirect,
									const BString& state,
									const BString& challenge,
									bool chooseAccount);
			status_t			_Keep(const BString& server,
									const BString& address,
									const BString& displayName,
									const void* secret, BMessage& answer);
			void				_WaitForThread();
	static	status_t			_Thread(void* self);

			BString				fProvider;
			BString				fServer;
			BString				fAccountID;
			BString				fApplication;
			BString				fWebsite;
			BInvoker*			fInvoker;
			BLocker				fLock;
			BString				fCode;
			int32				fCancelled;
			bool				fShowCode;
			status_t			fInitStatus;
			thread_id			fThread;
			int32				fRunning;

			uint32				_reserved[4];
};


}	// namespace BOnlineKit


/*!	A token for \a service of the account \a accountID that is still valid
	for at least a minute; it is refreshed first when it is not. For the
	IMAP and SMTP add-ons, right before they sign in.
*/
status_t	r5_online_get_access_token(const char* accountID,
				const char* service, BString* token);


/*!	Added 10 Dec 2026. The password of the account \a accountID, which
	signs in with one, for \a service. For the IMAP, POP3 and SMTP add-ons,
	right before they sign in, instead of a password in the mail account's
	settings. B_NOT_ALLOWED when the account is not used for the service,
	B_NOT_SUPPORTED when it signs in through the browser. The caller wipes
	the password after use (BSecureBuffer::WipeMemory()).
*/
status_t	r5_online_get_password(const char* accountID,
				const char* service, BString* password);


/*!	Added 29 Dec 2026. The name of a server out of what a person entered:
	"mastodon.example", "https://mastodon.example/@name" or
	"@name@mastodon.example". Lower case, with a port only when it is not 443,
	and an international name in its ASCII form. B_BAD_VALUE when it cannot be
	a name of a server; no server is asked.
*/
status_t	r5_online_server_name(const char* text, BString* server);


/*!	Added 29 Dec 2026. For an account at a server the person chose
	(B_ONLINE_PROVIDER_MASTODON): the start of the server's address
	("https://mastodon.example") and the token. The token may go to that
	address only, never along with a redirect. B_NOT_ALLOWED when the person
	has to sign in again or the account is not used for \a service,
	B_NOT_SUPPORTED for another kind of account. The caller wipes the token
	after use (BSecureBuffer::WipeMemory()).
*/
status_t	r5_online_get_server_token(const char* accountID,
				const char* service, BString* address, BString* token);


/*!	Added 29 Dec 2026. Removes an account of any kind from this computer, as
	BOnlineAccountRoster::RemoveAccount(), and tells a server the person chose
	that its token ends. It waits for the network, 15 seconds at most: not
	for a window's thread. B_OK when the account is gone here; \a _revoked
	says whether the server ended the token too.
*/
status_t	r5_online_sign_out(const char* accountID, bool* _revoked = NULL);


#endif	// _R5_ONLINE_ACCOUNTS_H
