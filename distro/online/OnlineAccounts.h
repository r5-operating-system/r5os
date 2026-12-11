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

// Services an account can be used for.
#define B_ONLINE_SERVICE_MAIL			"mail"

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


#endif	// _R5_ONLINE_ACCOUNTS_H
