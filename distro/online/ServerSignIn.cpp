/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * BServerSignInRequest and the calls for an account at a server that the
 * person chose (docs/LIBR5.md, "Online accounts"). Mastodon's OAuth 2.0
 * (docs.joinmastodon.org, "Obtaining client app access"): the program is
 * registered at the server first, the token does not end and has no refresh
 * token. Everything a server answers is checked before it is used.
 */


#include "OnlineAccounts.h"
#include "OnlinePrivate.h"

#include <Autolock.h>
#include <Invoker.h>
#include <Message.h>
#include <R5Security.h>
#include <Url.h>

#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>


using namespace BOnlineKit;
using namespace BOnlineKit::Private;
using namespace BSecurityKit;


static const bigtime_t kSignInTimeout = 10 * 60 * 1000000LL;
static const bigtime_t kSignOutTimeout = 15000000LL;
static const size_t kMaxAccountAnswer = 512 * 1024;
	// An account or a server describes itself, with rules and pictures'
	// addresses, in a few ten kilobytes.
static const int32 kMaxSecretLength = 2048;
static const int32 kMaxUserNameLength = 128;
static const int32 kMaxDisplayNameChars = 128;
static const char* kScopes = "read write";
static const char* kCodePage = "urn:ietf:wg:oauth:2.0:oob";
	// Mastodon's page that shows the code instead of sending it.
static const char* kServerField = "server";


namespace {


//! What the key store keeps for an account at a server, in one key.
struct server_secret {
	BString	server;
	BString	clientID;
	BString	clientSecret;
	BString	token;

	~server_secret()
	{
		Wipe();
	}

	void Wipe()
	{
		wipe(clientSecret);
		wipe(token);
	}
};


/*!	A code, an id or a token as a server may give it: visible ASCII only, so
	it can go into a header, a form and the key store as it is.
*/
bool
is_secret(const BString& text)
{
	if (text.IsEmpty() || text.Length() > kMaxSecretLength)
		return false;
	for (int32 i = 0; i < text.Length(); i++) {
		if (text[i] < 0x21 || text[i] > 0x7e)
			return false;
	}
	return true;
}


bool
is_user_name(const BString& name)
{
	if (name.IsEmpty() || name.Length() > kMaxUserNameLength)
		return false;
	for (int32 i = 0; i < name.Length(); i++) {
		char c = name[i];
		if (!isascii(c) || (!isalnum(c) && c != '_' && c != '-' && c != '.'))
			return false;
	}
	return true;
}


//! Without control characters, and not longer than a name is.
BString
clean_name(const char* text)
{
	BString name;
	for (const char* c = text; *c != '\0'; c++) {
		if ((uint8)*c >= 0x20 && *c != 0x7f)
			name << *c;
	}
	name.Trim();
	if (name.CountChars() > kMaxDisplayNameChars)
		name.TruncateChars(kMaxDisplayNameChars);
	return name;
}


BString
host_of(const BString& server)
{
	BString host(server);
	int32 colon = host.FindFirst(':');
	if (colon >= 0)
		host.Truncate(colon);
	return host;
}


bool
is_this_computer(const BString& server)
{
	BString host = host_of(server);
	return host == "127.0.0.1" || host == "localhost";
}


/*!	Always HTTPS. Only a server on this computer, which is one that somebody
	is trying out, is reached without.
*/
BString
address_at(const BString& server, const char* path)
{
	BString address(is_this_computer(server) ? "http://" : "https://");
	address << server << path;
	return address;
}


status_t
store_server_secret(const char* accountID, const server_secret& secret)
{
	BString value;
	value << secret.server << '\n' << secret.clientID << '\n'
		<< secret.clientSecret << '\n' << secret.token;
	status_t status = store_secret(accountID, kServerField, value.String());
	wipe(value);
	return status;
}


status_t
load_server_secret(const char* accountID, server_secret& secret)
{
	BString value;
	status_t status = load_secret(accountID, kServerField, value);
	if (status != B_OK)
		return status;

	BString* parts[] = { &secret.server, &secret.clientID,
		&secret.clientSecret, &secret.token };
	int32 start = 0;
	status = B_BAD_DATA;
	for (size_t i = 0; i < 4; i++) {
		int32 end = i < 3 ? value.FindFirst('\n', start) : value.Length();
		if (end < 0)
			break;
		parts[i]->SetTo(value.String() + start, end - start);
		start = end + 1;
		if (i == 3 && !secret.server.IsEmpty() && is_secret(secret.token))
			status = B_OK;
	}
	wipe(value);
	return status;
}


void
wipe_reply(BMessage& reply)
{
	wipe_token_reply(reply);
	BSecureBuffer::WipeMessageField(reply, "client_secret");
}


/*!	Takes the server's name out of a redirect of the registration: some
	servers have their accounts at example.org and answer at
	social.example.org. Nothing secret was sent yet. Only another server's
	same address, over HTTPS.
*/
bool
moved_to(const BString& location, const char* path, BString& server)
{
	BUrl url(location.String(), false);
	if (!url.IsValid() || url.Protocol().ICompare("https") != 0
		|| url.Path() != path || url.HasUserInfo()) {
		return false;
	}
	BString text(url.Host());
	if (url.HasPort())
		text << ':' << url.Port();
	BString name;
	if (r5_online_server_name(text.String(), &name) != B_OK
		|| is_this_computer(name) || name == server) {
		return false;
	}
	server = name;
	return true;
}


/*!	Makes the program known at the server. Every sign-in does this again:
	the address the browser comes back to has another port each time, and
	not every server accepts another port than the one it was told.
*/
status_t
register_program(const BString& name, const BString& website,
	const BString& redirect, int32* cancelled, server_secret& secret)
{
	static const char* kPath = "/api/v1/apps";

	BString redirects(redirect);
	redirects << '\n' << kCodePage;
	BString form;
	add_form_field(form, "client_name", name.String());
	add_form_field(form, "redirect_uris", redirects.String());
	add_form_field(form, "scopes", kScopes);
	if (!website.IsEmpty())
		add_form_field(form, "website", website.String());

	for (int32 attempt = 0; attempt < 2; attempt++) {
		BString address = address_at(secret.server, kPath);
		online_call call(address.String());
		call.form = &form;
		call.cancelled = cancelled;
		BMessage reply;
		status_t status = run_call(call, reply);
		if (status == B_CANCELED || status == B_TIMED_OUT)
			return status;
		if (call.code == 0) {
			// No such name, no answer, or no safe connection.
			return B_SERVER_NOT_FOUND;
		}
		if (call.code >= 300 && call.code < 400 && attempt == 0
			&& !is_this_computer(secret.server)
			&& moved_to(call.location, kPath, secret.server)) {
			continue;
		}
		if (status != B_OK || call.code < 200 || call.code > 299) {
			wipe_reply(reply);
			// A server with trouble of its own is not another kind of
			// server.
			return call.code >= 500 || call.code == 429
				? B_BUSY : B_NOT_SUPPORTED;
		}
		secret.clientID = reply.GetString("client_id", "");
		secret.clientSecret = reply.GetString("client_secret", "");
		wipe_reply(reply);
		if (!is_secret(secret.clientID) || !is_secret(secret.clientSecret))
			return B_NOT_SUPPORTED;
		return B_OK;
	}
	return B_NOT_SUPPORTED;
}


bool
revoke(const server_secret& secret, bigtime_t timeout)
{
	BString form;
	add_form_field(form, "client_id", secret.clientID.String());
	add_form_field(form, "client_secret", secret.clientSecret.String());
	add_form_field(form, "token", secret.token.String());
	BString address = address_at(secret.server, "/oauth/revoke");
	online_call call(address.String());
	call.form = &form;
	call.timeout = timeout;
	BMessage reply;
	run_call(call, reply);
	wipe(form);
	return call.code == 200;
}


/*!	Who signed in: "name@server", as others write to them. A server may have
	its accounts under the shorter name it is part of; any other name it
	claims is not believed.
*/
status_t
ask_account(const server_secret& secret, int32* cancelled, BString& address,
	BString& displayName)
{
	BString url = address_at(secret.server,
		"/api/v1/accounts/verify_credentials");
	online_call call(url.String());
	call.token = secret.token.String();
	call.limit = kMaxAccountAnswer;
	call.cancelled = cancelled;
	BMessage account;
	status_t status = run_call(call, account);
	if (status != B_OK)
		return status;
	if (call.code != 200)
		return call.code == 401 || call.code == 403 ? B_NOT_ALLOWED : B_ERROR;
	BString name = account.GetString("username", "");
	if (!is_user_name(name))
		return B_BAD_DATA;
	displayName = clean_name(account.GetString("display_name", ""));

	BString domain(secret.server);
	url = address_at(secret.server, "/api/v2/instance");
	online_call about(url.String());
	about.limit = kMaxAccountAnswer;
	about.cancelled = cancelled;
	BMessage instance;
	status = run_call(about, instance);
	if (status == B_CANCELED)
		return status;
	if (status == B_OK && about.code == 200) {
		BString claimed;
		BString end(".");
		if (r5_online_server_name(instance.GetString("domain", ""), &claimed)
				== B_OK) {
			end << claimed;
			if (secret.server.EndsWith(end))
				domain = claimed;
		}
	}
	address = name;
	address << '@' << domain;
	return B_OK;
}


}	// namespace


// #pragma mark - BServerSignInRequest


BServerSignInRequest::BServerSignInRequest(const char* provider,
	const char* server, const char* accountID)
	:
	fProvider(provider),
	fAccountID(accountID),
	fApplication("R5 Operating System"),
	fWebsite("https://www.r5os.org/"),
	fInvoker(NULL),
	fLock("server sign-in"),
	fCancelled(0),
	fShowCode(false),
	fInitStatus(B_OK),
	fThread(-1),
	fRunning(0)
{
	if (fProvider != B_ONLINE_PROVIDER_MASTODON) {
		fInitStatus = B_BAD_VALUE;
		return;
	}
	if (!fAccountID.IsEmpty()) {
		// The account says where it is; it cannot move to another server.
		BOnlineAccount account;
		fInitStatus = BOnlineAccountRoster::Default()->GetAccount(
			fAccountID.String(), &account);
		if (fInitStatus == B_OK && fProvider != account.Provider())
			fInitStatus = B_BAD_VALUE;
		if (fInitStatus == B_OK) {
			fInitStatus = r5_online_server_name(
				account.Settings().GetString(kServerField, ""), &fServer);
		}
		return;
	}
	fInitStatus = r5_online_server_name(server, &fServer);
}


BServerSignInRequest::~BServerSignInRequest()
{
	Cancel();
	_WaitForThread();
	delete fInvoker;
	wipe(fCode);
}


status_t
BServerSignInRequest::InitCheck() const
{
	return fInitStatus;
}


const char*
BServerSignInRequest::Server() const
{
	return fServer.String();
}


void
BServerSignInRequest::SetApplication(const char* name, const char* website)
{
	if (atomic_get(&fRunning) != 0)
		return;
	fApplication = name;
	fWebsite = website;
}


status_t
BServerSignInRequest::Go(BMessage* answer)
{
	BMessage reply;
	status_t status = fInitStatus;
	if (status == B_OK && atomic_get(&fRunning) != 0)
		status = B_BUSY;
	if (status == B_OK) {
		_Prepare();
		atomic_set(&fRunning, 1);
		status = _Run(reply);
		atomic_set(&fRunning, 0);
	}
	reply.RemoveName("status");
	reply.AddInt32("status", status);
	if (answer != NULL)
		*answer = reply;
	return status;
}


status_t
BServerSignInRequest::Go(BInvoker* invoker)
{
	// The request takes the invoker in every case, like BAlert::Go().
	status_t status = fInitStatus;
	if (status == B_OK && atomic_get(&fRunning) != 0)
		status = B_BUSY;
	if (status != B_OK) {
		delete invoker;
		return status;
	}

	_Prepare();
	delete fInvoker;
	fInvoker = invoker;
	atomic_set(&fRunning, 1);

	thread_id thread = spawn_thread(&_Thread, "server sign-in",
		B_NORMAL_PRIORITY, this);
	status = thread;
	if (thread >= 0) {
		fThread = thread;
		status = resume_thread(thread);
		if (status != B_OK) {
			kill_thread(thread);
			fThread = -1;
		}
	}
	if (status != B_OK) {
		atomic_set(&fRunning, 0);
		delete fInvoker;
		fInvoker = NULL;
	}
	return status;
}


//! Safe at any time: the sign-in looks at the flag a few times a second.
void
BServerSignInRequest::Cancel()
{
	atomic_set(&fCancelled, 1);
}


status_t
BServerSignInRequest::ShowCode()
{
	if (atomic_get(&fRunning) == 0)
		return B_NOT_ALLOWED;
	BAutolock locker(fLock);
	fShowCode = true;
	return B_OK;
}


status_t
BServerSignInRequest::SetCode(const char* code)
{
	if (atomic_get(&fRunning) == 0)
		return B_NOT_ALLOWED;
	BString text(code);
	text.Trim();
	if (!is_secret(text)) {
		wipe(text);
		return B_BAD_VALUE;
	}
	BAutolock locker(fLock);
	wipe(fCode);
	fCode = text;
	wipe(text);
	return B_OK;
}


//! Collects the thread of a sign-in before, and forgets what it was told.
void
BServerSignInRequest::_Prepare()
{
	_WaitForThread();
	atomic_set(&fCancelled, 0);
	BAutolock locker(fLock);
	fShowCode = false;
	wipe(fCode);
}


void
BServerSignInRequest::_WaitForThread()
{
	if (fThread < 0)
		return;
	status_t result;
	wait_for_thread(fThread, &result);
	fThread = -1;
}


/*static*/ status_t
BServerSignInRequest::_Thread(void* _self)
{
	// The request belongs to the caller; its destructor waits for this
	// thread, so the thread never deletes it.
	BServerSignInRequest* self = static_cast<BServerSignInRequest*>(_self);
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


/*!	Opens the server's page. \a redirect is where the code goes: to this
	computer, or to a page that shows it.
*/
status_t
BServerSignInRequest::_OpenPage(const BString& server, const char* clientID,
	const char* redirect, const BString& state, const BString& challenge,
	bool chooseAccount)
{
	BString query;
	add_form_field(query, "client_id", clientID);
	add_form_field(query, "response_type", "code");
	add_form_field(query, "redirect_uri", redirect);
	add_form_field(query, "scope", kScopes);
	add_form_field(query, "state", state.String());
	add_form_field(query, "code_challenge", challenge.String());
	add_form_field(query, "code_challenge_method", "S256");
	if (chooseAccount)
		add_form_field(query, "force_login", "true");
	BString address = address_at(server, "/oauth/authorize?");
	address << query;
	return BUrl(address.String(), false).OpenWithPreferredApplication(false);
}


status_t
BServerSignInRequest::_Run(BMessage& answer)
{
	BOnlineAccountRoster* roster = BOnlineAccountRoster::Default();
	server_secret secret;
	secret.server = fServer;

	int listener;
	BString redirect;
	status_t status = open_listener(listener, redirect);
	if (status != B_OK)
		return status;

	BString verifier;
	BString state;
	BString challenge;
	status = random_text(verifier, 64);
	if (status == B_OK)
		status = random_text(state, 32);
	if (status == B_OK) {
		make_challenge(verifier, challenge);
		status = register_program(fApplication, fWebsite, redirect,
			&fCancelled, secret);
	}
	if (status == B_OK && !fAccountID.IsEmpty() && secret.server != fServer) {
		// An account does not move to another server by itself.
		status = B_NOT_SUPPORTED;
	}

	// With another account at this server the browser is probably signed in
	// to that one, so the server is told to ask.
	bool chooseAccount = false;
	for (int32 i = 0; status == B_OK && i < roster->CountAccounts(); i++) {
		BOnlineAccount other;
		if (roster->GetAccountAt(i, &other) == B_OK
			&& fProvider == other.Provider() && fAccountID != other.ID()
			&& secret.server == other.Settings().GetString(kServerField,
				"")) {
			chooseAccount = true;
			break;
		}
	}
	if (status == B_OK) {
		status = _OpenPage(secret.server, secret.clientID.String(),
			redirect.String(), state, challenge, chooseAccount);
	}

	// Until the browser comes back, or the person enters the code.
	BString code;
	BString error;
	bigtime_t end = system_time() + kSignInTimeout;
	while (status == B_OK && code.IsEmpty() && error.IsEmpty()) {
		if (atomic_get(&fCancelled) != 0) {
			status = B_CANCELED;
			break;
		}
		if (system_time() > end) {
			status = B_TIMED_OUT;
			break;
		}
		bool showCode = false;
		{
			BAutolock locker(fLock);
			showCode = fShowCode;
			fShowCode = false;
			if (!fCode.IsEmpty()) {
				code = fCode;
				wipe(fCode);
				redirect = kCodePage;
				break;
			}
		}
		if (showCode) {
			status = _OpenPage(secret.server, secret.clientID.String(),
				kCodePage, state, challenge, chooseAccount);
			if (status != B_OK)
				break;
		}
		wait_for_browser(listener, state, code, error);
	}
	close(listener);
	wipe(state);
	if (status == B_OK && !is_secret(code))
		status = error == "access_denied" ? B_CANCELED : B_NOT_ALLOWED;
	if (status != B_OK) {
		wipe(code);
		wipe(verifier);
		return status;
	}

	// Trade the code for a token (RFC 6749, 4.1.3; RFC 7636, 4.5).
	BString form;
	add_form_field(form, "grant_type", "authorization_code");
	add_form_field(form, "code", code.String());
	add_form_field(form, "redirect_uri", redirect.String());
	add_form_field(form, "client_id", secret.clientID.String());
	add_form_field(form, "client_secret", secret.clientSecret.String());
	add_form_field(form, "code_verifier", verifier.String());
	add_form_field(form, "scope", kScopes);
	wipe(code);
	wipe(verifier);

	BMessage reply;
	BString address = address_at(secret.server, "/oauth/token");
	status = post_token_request(address.String(), form, reply);
	wipe(form);
	if (status == B_OK) {
		secret.token = reply.GetString("access_token", "");
		if (!is_secret(secret.token)) {
			wipe(secret.token);
			status = B_BAD_DATA;
		}
	}
	wipe_reply(reply);
	if (status != B_OK)
		return status;

	// From here on there is a token at the server: it is taken back when
	// the account cannot be kept.
	BString accountAddress;
	BString displayName;
	status = ask_account(secret, &fCancelled, accountAddress, displayName);
	if (status == B_OK && atomic_get(&fCancelled) != 0)
		status = B_CANCELED;
	if (status == B_OK) {
		status = _Keep(secret.server, accountAddress, displayName, &secret,
			answer);
	}
	if (status != B_OK)
		revoke(secret, kSignOutTimeout);
	return status;
}


/*!	The account: the one that signed in again, one with the same address that
	is there already, or a new one.
*/
status_t
BServerSignInRequest::_Keep(const BString& server, const BString& address,
	const BString& displayName, const void* _secret, BMessage& answer)
{
	const server_secret& secret
		= *static_cast<const server_secret*>(_secret);
	BOnlineAccountRoster* roster = BOnlineAccountRoster::Default();
	BOnlineAccount account(fProvider.String(), address.String());
	bool add = true;
	if (!fAccountID.IsEmpty()) {
		if (roster->GetAccount(fAccountID.String(), &account) != B_OK)
			return B_ENTRY_NOT_FOUND;
		// The person may have signed in as somebody else; that token must
		// never be stored under this account.
		if (address.ICompare(account.Address()) != 0)
			return B_NOT_ALLOWED;
		add = false;
	} else {
		for (int32 i = 0; i < roster->CountAccounts(); i++) {
			BOnlineAccount other;
			if (roster->GetAccountAt(i, &other) == B_OK
				&& fProvider == other.Provider()
				&& address.ICompare(other.Address()) == 0
				&& server == other.Settings().GetString(kServerField, "")) {
				account = other;
				add = false;
				break;
			}
		}
	}

	if (add) {
		BMessage settings;
		settings.AddString(kServerField, server);
		account.SetSettings(settings);
	}
	account.SetUsesService(B_ONLINE_SERVICE_SOCIAL, true);
	account.SetDisplayName(displayName.String());
	account.fSignIn = B_ONLINE_SIGN_IN_BROWSER;
	account.fSignedInSince = real_time_clock_usecs();

	server_secret old;
	bool hadOld = !add && load_server_secret(account.ID(), old) == B_OK;
	// The token of a new account first: a program sees the account as soon as
	// it is in the list, and asks for its token right away (#6429).
	status_t status;
	if (add) {
		account.fID = new_account_id();
		status = account.fID.IsEmpty() ? B_ERROR : B_OK;
	} else
		status = roster->_Store(account, false);
	if (status == B_OK)
		status = store_server_secret(account.ID(), secret);
	if (status == B_OK && add)
		status = roster->_Store(account, true);
	if (status != B_OK) {
		if (add)
			remove_secrets(account.ID());
		return status;
	}
	// The token from before is of no use to anybody now.
	if (hadOld && old.token != secret.token)
		revoke(old, kSignOutTimeout);

	answer.AddString("account id", account.ID());
	return B_OK;
}


// #pragma mark - C functions


status_t
r5_online_server_name(const char* text, BString* server)
{
	if (text == NULL || server == NULL)
		return B_BAD_VALUE;
	// Longer than any address a person enters.
	if (strnlen(text, 2049) > 2048)
		return B_BAD_VALUE;

	BString name(text);
	name.Trim();
	int32 scheme = name.FindFirst("://");
	if (scheme >= 0) {
		if (name.ICompare("https", scheme) != 0 || scheme != 5) {
			if (name.ICompare("http", scheme) != 0 || scheme != 4)
				return B_BAD_VALUE;
		}
		name.Remove(0, scheme + 3);
	}
	int32 end = strcspn(name.String(), "/?#\\");
	name.Truncate(end);
	int32 at = name.FindLast('@');
	if (at >= 0)
		name.Remove(0, at + 1);

	int32 port = 0;
	int32 colon = name.FindFirst(':');
	if (colon >= 0) {
		for (int32 i = colon + 1; i < name.Length(); i++) {
			if (name[i] < '0' || name[i] > '9' || port > 65535)
				return B_BAD_VALUE;
			port = port * 10 + (name[i] - '0');
		}
		if (port < 1 || port > 65535)
			return B_BAD_VALUE;
		name.Truncate(colon);
	}

	for (int32 i = 0; i < name.Length(); i++) {
		if (!isascii((uint8)name[i])) {
			BString address("https://");
			address << name << '/';
			BUrl url(address.String(), false);
			if (url.IDNAToAscii() != B_OK)
				return B_BAD_VALUE;
			name = url.Host();
			break;
		}
	}
	name.ToLower();
	if (name.EndsWith("."))
		name.Truncate(name.Length() - 1);
	if (name.IsEmpty() || name.Length() > 253
		|| (name.FindFirst('.') < 0 && name != "localhost")) {
		return B_BAD_VALUE;
	}
	int32 label = 0;
	for (int32 i = 0; i <= name.Length(); i++) {
		char c = i < name.Length() ? name[i] : '.';
		if (c == '.') {
			if (label == 0 || label > 63 || name[i - 1] == '-')
				return B_BAD_VALUE;
			label = 0;
			continue;
		}
		if (!isascii((uint8)c) || (!isalnum(c) && (c != '-' || label == 0)))
			return B_BAD_VALUE;
		label++;
	}

	if (port != 0 && port != 443)
		name << ':' << port;
	*server = name;
	return B_OK;
}


status_t
r5_online_get_server_token(const char* accountID, const char* service,
	BString* address, BString* token)
{
	if (accountID == NULL || service == NULL || address == NULL
		|| token == NULL) {
		return B_BAD_VALUE;
	}
	BOnlineAccount account;
	status_t status = BOnlineAccountRoster::Default()->GetAccount(accountID,
		&account);
	if (status != B_OK)
		return status;
	if (!account.UsesService(service))
		return B_NOT_ALLOWED;
	if (strcmp(account.Provider(), B_ONLINE_PROVIDER_MASTODON) != 0)
		return B_NOT_SUPPORTED;

	// The server comes with the token out of the key store, not from the
	// account list, which any program of this person can write.
	server_secret secret;
	status = load_server_secret(accountID, secret);
	if (status != B_OK)
		return status == B_ENTRY_NOT_FOUND ? B_NOT_ALLOWED : status;
	*address = address_at(secret.server, "");
	*token = secret.token;
	return B_OK;
}


status_t
r5_online_sign_out(const char* accountID, bool* _revoked)
{
	if (_revoked != NULL)
		*_revoked = false;
	if (accountID == NULL || accountID[0] == '\0')
		return B_BAD_VALUE;

	server_secret secret;
	bool haveSecret = load_server_secret(accountID, secret) == B_OK;
	status_t status = BOnlineAccountRoster::Default()->RemoveAccount(
		accountID);
	if (status == B_OK && haveSecret) {
		bool revoked = revoke(secret, kSignOutTimeout);
		if (_revoked != NULL)
			*_revoked = revoked;
	}
	return status;
}
