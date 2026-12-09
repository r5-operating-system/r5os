/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Inside libr5online.so only: the providers, the key store and the
 * HTTPS calls to a provider's token address.
 */
#ifndef _R5_ONLINE_PRIVATE_H
#define _R5_ONLINE_PRIVATE_H


#include <Message.h>
#include <String.h>


namespace BOnlineKit {
namespace Private {


struct provider_info {
	const char*	id;
	const char*	authorizeURL;
	const char*	tokenURL;
	// Written in when R5's app is registered with the provider (the
	// owner's step, docs/design/MAIL.md, "Providers"). Empty: the
	// sign-in in the browser answers B_NOT_SUPPORTED.
	const char*	clientID;
	// Google asks a desktop app for its "secret" too, which is not secret
	// in an app anyone can download (RFC 8252, section 8.5). Empty for
	// Microsoft.
	const char*	clientSecret;
	// The scopes for mail, plus OpenID Connect for the address.
	const char*	mailScopes;
};


const provider_info*	provider_for(const char* id);

// The key store: keyring "Online accounts", one key per account and kind
// ("refresh", "access", "password"), the account id as the identifier.
status_t	store_secret(const char* accountID, const char* kind,
				const char* secret);
status_t	load_secret(const char* accountID, const char* kind,
				BString& secret);
void		remove_secrets(const char* accountID);

// Stores an access token with the time it ends ("<end>\n<token>").
status_t	store_access_token(const char* accountID, const BString& token,
				bigtime_t validFor);

// A POST of form fields (already URL-encoded) to a token address; the JSON
// answer as a BMessage. B_OK only for HTTP 200; on an error the token
// fields of the reply are wiped already. The form is copied into a buffer
// that is wiped once the request is done; the caller still wipes the form.
status_t	post_token_request(const char* url, const BString& form,
				BMessage& reply);

// Wipes and removes "access_token", "refresh_token" and "id_token".
void		wipe_token_reply(BMessage& reply);

// "name=value&" with the value URL-encoded.
void		add_form_field(BString& form, const char* name,
				const char* value);

// Overwrites a string that held a secret before it is freed.
void		wipe(BString& string);


}	// namespace Private
}	// namespace BOnlineKit


#endif	// _R5_ONLINE_PRIVATE_H
