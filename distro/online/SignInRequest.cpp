/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * BSignInRequest: the sign-in in the browser. OAuth 2.0 authorization code
 * (RFC 6749) with PKCE (RFC 7636) and a loopback answer for native apps
 * (RFC 8252, section 7.3). No web view; the person's own browser shows the
 * provider's page, and the answer comes back to 127.0.0.1.
 */


#include "OnlineAccounts.h"
#include "OnlinePrivate.h"

#include <Catalog.h>
#include <Invoker.h>
#include <Message.h>
#include <OS.h>
#include <R5Security.h>
#include <Url.h>

#include <Json.h>

#include <openssl/sha.h>

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "libr5online: Sign in"


using namespace BOnlineKit;
using namespace BOnlineKit::Private;
using namespace BSecurityKit;


static const bigtime_t kSignInTimeout = 10 * 60 * 1000000LL;
	// The person may need a while for a password and a second factor.
static const size_t kMaxRequest = 8192;
static const char* kUnreserved
	= "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-._~";


/*!	\a length characters of RFC 7636's unreserved set, from BRandom. Bytes
	that would make the choice uneven are skipped.
*/
status_t
BOnlineKit::Private::random_text(BString& text, int32 length)
{
	const size_t alphabet = strlen(kUnreserved);
	const uint8 limit = (uint8)(256 - 256 % alphabet);
	text.Truncate(0);
	while (text.Length() < length) {
		uint8 bytes[64];
		status_t status = BRandom::Fill(bytes, sizeof(bytes));
		if (status != B_OK)
			return status;
		for (size_t i = 0; i < sizeof(bytes) && text.Length() < length; i++) {
			if (bytes[i] < limit)
				text << kUnreserved[bytes[i] % alphabet];
		}
		BSecureBuffer::WipeMemory(bytes, sizeof(bytes));
	}
	return B_OK;
}


//! Base64 with the URL alphabet and no padding (RFC 4648, section 5).
BString
BOnlineKit::Private::base64url_encode(const uint8* data, size_t size)
{
	static const char* kAlphabet
		= "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
	BString text;
	for (size_t i = 0; i < size; i += 3) {
		uint32 group = (uint32)data[i] << 16;
		if (i + 1 < size)
			group |= (uint32)data[i + 1] << 8;
		if (i + 2 < size)
			group |= data[i + 2];
		text << kAlphabet[(group >> 18) & 63] << kAlphabet[(group >> 12) & 63];
		if (i + 1 < size)
			text << kAlphabet[(group >> 6) & 63];
		if (i + 2 < size)
			text << kAlphabet[group & 63];
	}
	return text;
}


static bool
base64url_decode(const char* text, size_t length, BString& output)
{
	output.Truncate(0);
	uint32 group = 0;
	int bits = 0;
	for (size_t i = 0; i < length; i++) {
		char c = text[i];
		int value;
		if (c >= 'A' && c <= 'Z')
			value = c - 'A';
		else if (c >= 'a' && c <= 'z')
			value = c - 'a' + 26;
		else if (c >= '0' && c <= '9')
			value = c - '0' + 52;
		else if (c == '-' || c == '+')
			value = 62;
		else if (c == '_' || c == '/')
			value = 63;
		else if (c == '=')
			break;
		else
			return false;
		group = (group << 6) | value;
		bits += 6;
		if (bits >= 8) {
			bits -= 8;
			output << (char)((group >> bits) & 0xff);
		}
	}
	return true;
}


/*!	The address and the name from the ID token (OpenID Connect). It came
	straight from the provider's token address over HTTPS, so its signature
	is not checked again (OpenID Connect Core, section 3.1.3.7, item 6).
*/
static void
read_id_token(const char* idToken, BString& address, BString& name)
{
	if (idToken == NULL)
		return;
	const char* payload = strchr(idToken, '.');
	if (payload == NULL)
		return;
	payload++;
	const char* end = strchr(payload, '.');
	if (end == NULL)
		return;

	BString json;
	if (!base64url_decode(payload, end - payload, json))
		return;
	BMessage claims;
	if (BPrivate::BJson::Parse(json, claims) != B_OK)
		return;
	address = claims.GetString("email", "");
	if (address.IsEmpty())
		address = claims.GetString("preferred_username", "");
	name = claims.GetString("name", "");
}


//! The value of \a name in a query ("a=1&b=2"), URL-decoded.
static BString
query_value(const BString& query, const char* name)
{
	BString key(name);
	key << '=';
	int32 start = 0;
	while (start < query.Length()) {
		int32 end = query.FindFirst('&', start);
		if (end < 0)
			end = query.Length();
		if (strncmp(query.String() + start, key.String(), key.Length())
				== 0) {
			BString value(query.String() + start + key.Length(),
				end - start - key.Length());
			value.ReplaceAll('+', ' ');
			return BUrl::UrlDecode(value, true);
		}
		start = end + 1;
	}
	return BString();
}


static void
send_page(int connection, int code, const char* text)
{
	BString page;
	page << "<!DOCTYPE html><html><head><meta charset=\"utf-8\">"
		"<title>R5</title></head><body style=\"font-family:sans-serif;"
		"margin:4em;text-align:center\"><p>" << text << "</p></body></html>";
	BString answer;
	answer << "HTTP/1.1 " << code << (code == 200 ? " OK" : " Not Found")
		<< "\r\nContent-Type: text/html; charset=utf-8\r\n"
		"Content-Length: " << page.Length() << "\r\n"
		"Cache-Control: no-store\r\nConnection: close\r\n\r\n" << page;
	send(connection, answer.String(), answer.Length(), 0);
}


status_t
BOnlineKit::Private::open_listener(int& listener, BString& redirect)
{
	// On a port the system picks (RFC 8252, 7.3).
	listener = socket(AF_INET, SOCK_STREAM, 0);
	if (listener < 0)
		return errno;
	sockaddr_in local;
	memset(&local, 0, sizeof(local));
	local.sin_family = AF_INET;
	local.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	local.sin_port = 0;
	socklen_t localLength = sizeof(local);
	if (bind(listener, (sockaddr*)&local, sizeof(local)) != 0
		|| listen(listener, 4) != 0
		|| getsockname(listener, (sockaddr*)&local, &localLength) != 0) {
		status_t error = errno;
		close(listener);
		listener = -1;
		return error;
	}
	redirect.Truncate(0);
	redirect << "http://127.0.0.1:" << ntohs(local.sin_port) << "/";
	return B_OK;
}


void
BOnlineKit::Private::make_challenge(const BString& verifier,
	BString& challenge)
{
	uint8 digest[SHA256_DIGEST_LENGTH];
	SHA256((const unsigned char*)verifier.String(), verifier.Length(),
		digest);
	challenge = base64url_encode(digest, sizeof(digest));
}


void
BOnlineKit::Private::wait_for_browser(int listener, const BString& state,
	BString& code, BString& error)
{
	pollfd poller = { listener, POLLIN, 0 };
	if (poll(&poller, 1, 500) <= 0)
		return;
	int connection = accept(listener, NULL, NULL);
	if (connection < 0)
		return;

	// Read the request line and the headers, no more.
	char buffer[kMaxRequest + 1];
	size_t size = 0;
	bigtime_t readEnd = system_time() + 5000000;
	while (size < kMaxRequest && system_time() < readEnd) {
		pollfd reader = { connection, POLLIN, 0 };
		if (poll(&reader, 1, 500) <= 0)
			continue;
		ssize_t bytes = recv(connection, buffer + size,
			kMaxRequest - size, 0);
		if (bytes <= 0)
			break;
		size += bytes;
		buffer[size] = '\0';
		if (strstr(buffer, "\r\n\r\n") != NULL)
			break;
	}
	buffer[size] = '\0';

	BString request(buffer);
	BSecureBuffer::WipeMemory(buffer, sizeof(buffer));
	int32 lineEnd = request.FindFirst("\r\n");
	BString line(request.String(), lineEnd > 0 ? lineEnd : 0);
	wipe(request);
	// "GET /?code=...&state=... HTTP/1.1"
	int32 target = line.FindFirst("GET /?");
	int32 version = line.FindLast(" HTTP/");
	if (target != 0 || version < 6) {
		send_page(connection, 404, "");
		close(connection);
		wipe(line);
		return;
	}
	BString answerQuery(line.String() + 6, version - 6);
	wipe(line);
	if (query_value(answerQuery, "state") != state) {
		// Not the answer to this request: ignore it (RFC 6749, 10.12).
		send_page(connection, 404, "");
		close(connection);
		wipe(answerQuery);
		return;
	}
	code = query_value(answerQuery, "code");
	error = query_value(answerQuery, "error");
	wipe(answerQuery);
	// The page says only this (docs/design/MAIL.md, "Secrets").
	send_page(connection, 200, B_TRANSLATE("You can close this tab."));
	close(connection);
}


// #pragma mark - BSignInRequest


BSignInRequest::BSignInRequest(const char* provider, const char* accountID)
	:
	fProvider(provider),
	fAccountID(accountID),
	fInvoker(NULL),
	fListener(-1),
	fCancelled(0),
	fInitStatus(B_OK),
	fThread(-1),
	fRunning(0)
{
	const provider_info* info = provider_for(provider);
	if (info == NULL)
		fInitStatus = B_BAD_VALUE;
	else if (info->clientID[0] == '\0') {
		// R5's app is not registered with this provider yet.
		fInitStatus = B_NOT_SUPPORTED;
	}
}


/*!	Cancels a sign-in that is still going and waits for its thread, so the
	invoker is never used after this returns.
*/
BSignInRequest::~BSignInRequest()
{
	Cancel();
	_WaitForThread();
	delete fInvoker;
}


status_t
BSignInRequest::InitCheck() const
{
	return fInitStatus;
}


status_t
BSignInRequest::Go(BMessage* answer)
{
	BMessage reply;
	status_t status = fInitStatus;
	if (status == B_OK && atomic_get(&fRunning) != 0)
		status = B_BUSY;
	if (status == B_OK) {
		_WaitForThread();
		atomic_set(&fCancelled, 0);
		status = _Run(reply);
	}
	reply.RemoveName("status");
	reply.AddInt32("status", status);
	if (answer != NULL)
		*answer = reply;
	return status;
}


status_t
BSignInRequest::Go(BInvoker* invoker)
{
	// The request takes the invoker in every case, like BAlert::Go().
	status_t status = fInitStatus;
	if (status == B_OK && atomic_get(&fRunning) != 0)
		status = B_BUSY;
	if (status != B_OK) {
		delete invoker;
		return status;
	}

	// A sign-in that ran before has ended; collect its thread.
	_WaitForThread();
	delete fInvoker;
	fInvoker = invoker;
	atomic_set(&fCancelled, 0);
	atomic_set(&fRunning, 1);

	thread_id thread = spawn_thread(&_Thread, "sign in",
		B_NORMAL_PRIORITY, this);
	if (thread < 0) {
		atomic_set(&fRunning, 0);
		delete fInvoker;
		fInvoker = NULL;
		return thread;
	}
	fThread = thread;
	status = resume_thread(thread);
	if (status != B_OK) {
		kill_thread(thread);
		fThread = -1;
		atomic_set(&fRunning, 0);
		delete fInvoker;
		fInvoker = NULL;
	}
	return status;
}


//! Safe at any time: it only sets a flag the sign-in checks twice a second.
void
BSignInRequest::Cancel()
{
	atomic_set(&fCancelled, 1);
}


void
BSignInRequest::_WaitForThread()
{
	if (fThread < 0)
		return;
	status_t result;
	wait_for_thread(fThread, &result);
	fThread = -1;
}


/*static*/ status_t
BSignInRequest::_Thread(void* _self)
{
	// The request belongs to the caller; its destructor waits for this
	// thread, so the thread never deletes it.
	BSignInRequest* self = static_cast<BSignInRequest*>(_self);
	BMessage reply;
	status_t status = self->_Run(reply);
	if (self->fInvoker != NULL) {
		BMessage message;
		if (self->fInvoker->Message() != NULL)
			message = *self->fInvoker->Message();
		message.RemoveName("status");
		message.AddInt32("status", status);
		const char* id;
		if (reply.FindString("account id", &id) == B_OK)
			message.AddString("account id", id);
		self->fInvoker->Invoke(&message);
	}
	atomic_set(&self->fRunning, 0);
	return status;
}


status_t
BSignInRequest::_Run(BMessage& answer)
{
	const provider_info* provider = provider_for(fProvider.String());
	if (provider == NULL)
		return B_BAD_VALUE;

	// The loopback listener.
	int listener;
	BString redirect;
	status_t status = open_listener(listener, redirect);
	if (status != B_OK)
		return status;
	fListener = listener;

	BString verifier;
	BString state;
	status = random_text(verifier, 64);
	if (status == B_OK)
		status = random_text(state, 32);
	if (status != B_OK) {
		close(listener);
		return status;
	}
	BString challenge;
	make_challenge(verifier, challenge);

	// Signing in again: the provider can preselect the address.
	BString hint;
	if (!fAccountID.IsEmpty()) {
		BOnlineAccount existing;
		if (BOnlineAccountRoster::Default()->GetAccount(fAccountID.String(),
				&existing) == B_OK) {
			if (strcmp(existing.Provider(), provider->id) != 0) {
				close(listener);
				fListener = -1;
				wipe(verifier);
				wipe(state);
				return B_BAD_VALUE;
			}
			hint = existing.Address();
		}
	}

	BString query;
	add_form_field(query, "client_id", provider->clientID);
	add_form_field(query, "response_type", "code");
	add_form_field(query, "redirect_uri", redirect.String());
	add_form_field(query, "scope", provider->mailScopes);
	add_form_field(query, "state", state.String());
	add_form_field(query, "code_challenge", challenge.String());
	add_form_field(query, "code_challenge_method", "S256");
	if (strcmp(provider->id, B_ONLINE_PROVIDER_GOOGLE) == 0) {
		// Google gives a refresh token only with these.
		add_form_field(query, "access_type", "offline");
		add_form_field(query, "prompt", "consent");
	} else
		add_form_field(query, "prompt", "select_account");
	if (!hint.IsEmpty())
		add_form_field(query, "login_hint", hint.String());

	BString address(provider->authorizeURL);
	address << '?' << query;
	status = BUrl(address.String(), false).OpenWithPreferredApplication(false);
	if (status != B_OK) {
		close(listener);
		wipe(verifier);
		return status;
	}

	// Wait for the browser to come back with the code.
	BString code;
	BString error;
	bigtime_t end = system_time() + kSignInTimeout;
	while (code.IsEmpty() && error.IsEmpty()) {
		if (atomic_get(&fCancelled) != 0) {
			status = B_CANCELED;
			break;
		}
		if (system_time() > end) {
			status = B_TIMED_OUT;
			break;
		}
		wait_for_browser(listener, state, code, error);
	}
	close(listener);
	fListener = -1;
	wipe(state);

	if (code.IsEmpty()) {
		wipe(verifier);
		if (status == B_OK)
			status = error == "access_denied" ? B_CANCELED : B_NOT_ALLOWED;
		return status;
	}

	// Trade the code for tokens (RFC 6749, 4.1.3; RFC 7636, 4.5).
	BString form;
	add_form_field(form, "grant_type", "authorization_code");
	add_form_field(form, "code", code.String());
	add_form_field(form, "redirect_uri", redirect.String());
	add_form_field(form, "client_id", provider->clientID);
	add_form_field(form, "code_verifier", verifier.String());
	if (provider->clientSecret[0] != '\0')
		add_form_field(form, "client_secret", provider->clientSecret);
	wipe(code);
	wipe(verifier);

	BMessage reply;
	status = post_token_request(provider->tokenURL, form, reply);
	wipe(form);
	if (status != B_OK) {
		wipe_token_reply(reply);
		return status;
	}

	BString accessToken = reply.GetString("access_token", "");
	BString refreshToken = reply.GetString("refresh_token", "");
	double expiresIn = reply.GetDouble("expires_in", 0);
	BString mailAddress;
	BString name;
	read_id_token(reply.GetString("id_token", NULL), mailAddress, name);
	wipe_token_reply(reply);

	if (accessToken.IsEmpty() || refreshToken.IsEmpty() || expiresIn <= 0
		|| mailAddress.IsEmpty()) {
		wipe(accessToken);
		wipe(refreshToken);
		return B_BAD_DATA;
	}

	// The account: a new one, or the one that signed in again.
	BOnlineAccountRoster* roster = BOnlineAccountRoster::Default();
	BOnlineAccount account(provider->id, mailAddress.String());
	bool add = true;
	// Signing in again for an account that was removed meanwhile adds no
	// new account (code review W15, Dec 2026).
	if (!fAccountID.IsEmpty()
		&& roster->GetAccount(fAccountID.String(), &account) != B_OK) {
		wipe(accessToken);
		wipe(refreshToken);
		return B_ENTRY_NOT_FOUND;
	}
	if (!fAccountID.IsEmpty()) {
		// The provider let the person choose an address; tokens of
		// another address must never be stored under this account.
		if (mailAddress.ICompare(account.Address()) != 0) {
			wipe(accessToken);
			wipe(refreshToken);
			return B_NOT_ALLOWED;
		}
		add = false;
	} else
		account.SetUsesService(B_ONLINE_SERVICE_MAIL, true);
	if (!name.IsEmpty())
		account.SetDisplayName(name.String());
	account.fSignIn = B_ONLINE_SIGN_IN_BROWSER;
	account.fSignedInSince = real_time_clock_usecs();

	// The tokens of a new account first: a program sees the account as soon as
	// it is in the list, and asks for its token right away (#6429).
	if (add) {
		account.fID = new_account_id();
		status = account.fID.IsEmpty() ? B_ERROR : B_OK;
	} else
		status = roster->_Store(account, false);
	if (status == B_OK)
		status = store_secret(account.ID(), "refresh", refreshToken.String());
	if (status == B_OK) {
		status = store_access_token(account.ID(), accessToken,
			(bigtime_t)(expiresIn * 1000000));
	}
	if (status == B_OK && add)
		status = roster->_Store(account, true);
	wipe(accessToken);
	wipe(refreshToken);
	if (status != B_OK) {
		if (add)
			remove_secrets(account.ID());
		return status;
	}

	answer.AddString("account id", account.ID());
	return B_OK;
}
