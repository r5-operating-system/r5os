/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * BOnlineAccount, BOnlineAccountRoster, r5_online_get_access_token() and
 * the private helpers of libr5online.so (docs/LIBR5.md, "Online accounts").
 */


#include "OnlineAccounts.h"
#include "OnlinePrivate.h"

#include <Autolock.h>
#include <DataIO.h>
#include <Directory.h>
#include <File.h>
#include <FindDirectory.h>
#include <Key.h>
#include <KeyStore.h>
#include <Locker.h>
#include <Looper.h>
#include <NodeMonitor.h>
#include <OS.h>
#include <Path.h>
#include <R5Admin.h>
#include <R5Security.h>
#include <Url.h>

#include <HttpHeaders.h>
#include <HttpRequest.h>
#include <HttpResult.h>
#include <Json.h>
#include <UrlProtocolRoster.h>

#include <new>
#include <stdlib.h>
#include <string.h>
#include <vector>


using namespace BOnlineKit;
using namespace BOnlineKit::Private;
using namespace BPrivate::Network;
using namespace BSecurityKit;


static const char* kKeyring = "Online accounts";
static const char* kListFolder = "r5-online";
static const char* kListName = "accounts";
static const int32 kListVersion = 1;
static const bigtime_t kTokenMargin = 60000000LL;
	// A token that ends within a minute is refreshed first.

static BLocker sListLock("online accounts");


static const provider_info kProviders[] = {
	{
		B_ONLINE_PROVIDER_MICROSOFT,
		"https://login.microsoftonline.com/common/oauth2/v2.0/authorize",
		"https://login.microsoftonline.com/common/oauth2/v2.0/token",
		"",
		"",
		"offline_access openid email profile "
			"https://graph.microsoft.com/Mail.ReadWrite "
			"https://graph.microsoft.com/Mail.Send"
	},
	{
		B_ONLINE_PROVIDER_GOOGLE,
		"https://accounts.google.com/o/oauth2/v2/auth",
		"https://oauth2.googleapis.com/token",
		"",
		"",
		"openid email profile https://mail.google.com/"
	},
};


// #pragma mark - private helpers


//! Overwrites the secret a key holds before the key is freed.
static void
wipe_key(BKey& key)
{
	if (key.DataLength() > 0) {
		BSecureBuffer::WipeMemory(const_cast<uint8*>(key.Data()),
			key.DataLength());
	}
}


const provider_info*
BOnlineKit::Private::provider_for(const char* id)
{
	if (id == NULL)
		return NULL;
	for (size_t i = 0; i < sizeof(kProviders) / sizeof(kProviders[0]); i++) {
		if (strcmp(kProviders[i].id, id) == 0)
			return &kProviders[i];
	}
	return NULL;
}


void
BOnlineKit::Private::wipe(BString& string)
{
	int32 length = string.Length();
	if (length > 0) {
		char* buffer = string.LockBuffer(length);
		if (buffer != NULL) {
			BSecureBuffer::WipeMemory(buffer, length);
			string.UnlockBuffer(0);
		}
	}
	string.Truncate(0);
}


void
BOnlineKit::Private::wipe_token_reply(BMessage& reply)
{
	BSecureBuffer::WipeMessageField(reply, "access_token");
	BSecureBuffer::WipeMessageField(reply, "refresh_token");
	BSecureBuffer::WipeMessageField(reply, "id_token");
}


status_t
BOnlineKit::Private::store_secret(const char* accountID, const char* kind,
	const char* secret)
{
	if (accountID == NULL || kind == NULL || secret == NULL)
		return B_BAD_VALUE;

	BKeyStore keyStore;
	keyStore.AddKeyring(kKeyring);
		// B_NAME_IN_USE when it is there already

	// The key store has no replace: the old key goes, the new one comes,
	// and when the new one cannot be added the old one is put back, so a
	// locked or full key store does not lose the secret (code review P3,
	// Dec 2026).
	BPasswordKey existing;
	bool hadKey = keyStore.GetKey(kKeyring, B_KEY_TYPE_PASSWORD, accountID,
		kind, existing) == B_OK;
	if (hadKey && keyStore.RemoveKey(kKeyring, existing) != B_OK) {
		wipe_key(existing);
		return B_NOT_ALLOWED;
	}

	BPasswordKey key(secret, B_KEY_PURPOSE_WEB, accountID, kind);
	status_t status = keyStore.AddKey(kKeyring, key);
	wipe_key(key);
	if (status != B_OK && hadKey)
		keyStore.AddKey(kKeyring, existing);
	wipe_key(existing);
	return status;
}


status_t
BOnlineKit::Private::load_secret(const char* accountID, const char* kind,
	BString& secret)
{
	BKeyStore keyStore;
	BPasswordKey key;
	status_t status = keyStore.GetKey(kKeyring, B_KEY_TYPE_PASSWORD,
		accountID, kind, key);
	if (status == B_OK)
		secret = key.Password();
	wipe_key(key);
	return status;
}


void
BOnlineKit::Private::remove_secrets(const char* accountID)
{
	static const char* kKinds[] = { "refresh", "access", "password",
		"server" };
	BKeyStore keyStore;
	for (size_t i = 0; i < sizeof(kKinds) / sizeof(kKinds[0]); i++) {
		BPasswordKey key;
		if (keyStore.GetKey(kKeyring, B_KEY_TYPE_PASSWORD, accountID,
				kKinds[i], key) == B_OK) {
			keyStore.RemoveKey(kKeyring, key);
		}
		wipe_key(key);
	}
}


status_t
BOnlineKit::Private::store_access_token(const char* accountID,
	const BString& token, bigtime_t validFor)
{
	BString value;
	value << (int64)(real_time_clock_usecs() + validFor) << "\n" << token;
	status_t status = store_secret(accountID, "access", value.String());
	wipe(value);
	return status;
}


void
BOnlineKit::Private::add_form_field(BString& form, const char* name,
	const char* value)
{
	if (!form.IsEmpty())
		form << '&';
	// The value is a code, a verifier or a refresh token: the copies made
	// on the way are wiped too (code review P3).
	BString plain(value);
	BString encoded = BUrl::UrlEncode(plain, true);
	form << name << '=' << encoded;
	wipe(plain);
	wipe(encoded);
}


namespace {

// A token answer is small. More than this is not one, and is not kept
// (code review S13, Dec 2026). One block, so no grown copy of a token is
// left behind.
static const size_t kMaxTokenAnswer = 65536;
static const bigtime_t kTokenTimeout = 30000000LL;
static const bigtime_t kCancelInterval = 250000LL;


class AnswerIO : public BMallocIO {
public:
	AnswerIO(size_t limit)
		:
		fLimit(limit),
		fTooLong(false)
	{
		SetBlockSize(limit);
	}

	~AnswerIO()
	{
		if (Buffer() != NULL) {
			BSecureBuffer::WipeMemory(const_cast<void*>(Buffer()),
				BufferLength());
		}
	}

	virtual ssize_t WriteAt(off_t position, const void* buffer, size_t size)
	{
		// One byte is kept for the NUL the parser needs.
		if (position < 0 || position + (off_t)size >= (off_t)fLimit) {
			fTooLong = true;
			return B_NO_MEMORY;
		}
		return BMallocIO::WriteAt(position, buffer, size);
	}

	bool TooLong() const
	{
		return fTooLong;
	}

private:
	size_t	fLimit;
	bool	fTooLong;
};

}	// namespace


online_call::online_call(const char* url)
	:
	url(url),
	form(NULL),
	token(NULL),
	limit(kMaxTokenAnswer),
	timeout(kTokenTimeout),
	cancelled(NULL),
	code(0)
{
}


status_t
BOnlineKit::Private::run_call(online_call& call, BMessage& reply)
{
	call.code = 0;
	call.location.Truncate(0);

	BUrl address(call.url, false);
	if (!address.IsValid())
		return B_BAD_VALUE;

	AnswerIO answer(call.limit);
	BUrlRequest* request = BUrlProtocolRoster::MakeRequest(address, &answer,
		NULL, NULL);
	BHttpRequest* http = dynamic_cast<BHttpRequest*>(request);
	if (http == NULL) {
		delete request;
		return B_NOT_SUPPORTED;
	}
	// The form or the header holds a code or a token: it goes to this
	// address and nowhere else, so a redirect is not followed (code review
	// S13).
	http->SetFollowLocation(false);

	BHttpHeaders headers;
	headers.AddHeader("Accept", "application/json");
	if (call.token != NULL) {
		BString value("Bearer ");
		value << call.token;
		headers.AddHeader("Authorization", value);
		wipe(value);
	}

	// The request adopts only a BMemoryIO over this buffer; the buffer
	// stays here and is wiped once the request's thread is done with it.
	BSecureBuffer body;
	if (call.form != NULL) {
		status_t status = body.SetTo(call.form->String(),
			call.form->Length());
		BMemoryIO* input = NULL;
		if (status == B_OK) {
			input = new(std::nothrow) BMemoryIO(
				static_cast<const void*>(body.Data()), body.Size());
			if (input == NULL)
				status = B_NO_MEMORY;
		}
		if (status != B_OK) {
			delete http;
			body.Wipe();
			return status;
		}
		headers.AddHeader("Content-Type",
			"application/x-www-form-urlencoded");
		http->SetMethod(B_HTTP_POST);
		http->AdoptInputData(input, body.Size());
	}
	http->SetHeaders(headers);

	thread_id thread = http->Run();
	if (thread < 0) {
		delete http;
		body.Wipe();
		return thread;
	}
	// Not forever: the mail add-ons wait for a token while they hold the
	// refresh lock (code review S13).
	status_t stopped = B_OK;
	bigtime_t end = system_time() + call.timeout;
	while (true) {
		bigtime_t wait = end - system_time();
		if (wait <= 0)
			stopped = B_TIMED_OUT;
		else if (call.cancelled != NULL && atomic_get(call.cancelled) != 0)
			stopped = B_CANCELED;
		if (stopped != B_OK) {
			http->Stop();
			wait_for_thread(thread, NULL);
			break;
		}
		if (call.cancelled != NULL && wait > kCancelInterval)
			wait = kCancelInterval;
		status_t waited = wait_for_thread_etc(thread, B_RELATIVE_TIMEOUT,
			wait, NULL);
		if (waited != B_TIMED_OUT && waited != B_WOULD_BLOCK
			&& waited != B_INTERRUPTED) {
			break;
		}
	}

	status_t sent = http->Status();
	const BHttpResult& result
		= dynamic_cast<const BHttpResult&>(http->Result());
	call.code = result.StatusCode();
	call.location = result.Headers()["Location"];
	delete http;
	body.Wipe();

	if (stopped != B_OK)
		return stopped;
	if (answer.TooLong())
		return B_BAD_DATA;
	if (call.code == 0)
		return sent != B_OK ? sent : B_ERROR;

	// The answer may hold tokens: it is parsed, and wiped with its buffer.
	if (answer.Write("", 1) != 1)
		return B_BAD_DATA;
	return BPrivate::BJson::Parse(static_cast<const char*>(answer.Buffer()),
		reply);
}


status_t
BOnlineKit::Private::post_token_request(const char* url, const BString& form,
	BMessage& reply)
{
	online_call call(url);
	call.form = &form;
	status_t status = run_call(call, reply);
	if (status == B_TIMED_OUT || status == B_BAD_VALUE)
		return status;
	if (status != B_OK)
		status = call.code == 200 ? status : B_ERROR;
	else if (call.code == 400 || call.code == 401) {
		// RFC 6749, 5.2: "invalid_grant" means the person has to sign in
		// again.
		status = B_NOT_ALLOWED;
	} else if (call.code != 200)
		status = B_ERROR;
	if (status != B_OK)
		wipe_token_reply(reply);
	return status;
}


// #pragma mark - the account list


static status_t
list_path(BPath& path, bool create)
{
	status_t status = find_directory(B_USER_SETTINGS_DIRECTORY, &path,
		create);
	if (status == B_OK)
		status = path.Append(kListFolder);
	if (status == B_OK && create && create_directory(path.Path(), 0700)
			!= B_OK) {
		return B_ERROR;
	}
	if (status == B_OK)
		status = path.Append(kListName);
	return status;
}


BString
BOnlineKit::Private::new_account_id()
{
	uint8 bytes[8];
	BString id;
	if (BRandom::Fill(bytes, sizeof(bytes)) != B_OK)
		return id;
	static const char* kHex = "0123456789abcdef";
	for (size_t i = 0; i < sizeof(bytes); i++)
		id << kHex[bytes[i] >> 4] << kHex[bytes[i] & 0xf];
	return id;
}


// #pragma mark - BOnlineAccount


BOnlineAccount::BOnlineAccount()
	:
	fSignIn(B_ONLINE_SIGN_IN_PASSWORD),
	fSignedInSince(0)
{
}


BOnlineAccount::BOnlineAccount(const char* provider, const char* address)
	:
	fProvider(provider),
	fAddress(address),
	fSignIn(provider_for(provider) != NULL
		? B_ONLINE_SIGN_IN_BROWSER : B_ONLINE_SIGN_IN_PASSWORD),
	fSignedInSince(0)
{
}


BOnlineAccount::BOnlineAccount(BMessage* archive)
	:
	BArchivable(archive),
	fSignIn(B_ONLINE_SIGN_IN_PASSWORD),
	fSignedInSince(0)
{
	if (archive == NULL)
		return;
	fID = archive->GetString("id", "");
	fProvider = archive->GetString("provider", "");
	fAddress = archive->GetString("address", "");
	fDisplayName = archive->GetString("name", "");
	fSignIn = (online_sign_in)archive->GetInt32("sign in",
		B_ONLINE_SIGN_IN_PASSWORD);
	fSignedInSince = archive->GetInt64("signed in", 0);
	const char* service;
	for (int32 i = 0; archive->FindString("service", i, &service) == B_OK;
			i++) {
		fServices.Add(service);
	}
	archive->FindMessage("settings", &fSettings);
}


BOnlineAccount::~BOnlineAccount()
{
}


status_t
BOnlineAccount::InitCheck() const
{
	if (fProvider.IsEmpty() || fAddress.IsEmpty())
		return B_NO_INIT;
	return B_OK;
}


const char*
BOnlineAccount::ID() const
{
	return fID.String();
}


const char*
BOnlineAccount::Provider() const
{
	return fProvider.String();
}


const char*
BOnlineAccount::Address() const
{
	return fAddress.String();
}


const char*
BOnlineAccount::DisplayName() const
{
	return fDisplayName.String();
}


online_sign_in
BOnlineAccount::SignIn() const
{
	return fSignIn;
}


bigtime_t
BOnlineAccount::SignedInSince() const
{
	return fSignedInSince;
}


void
BOnlineAccount::SetAddress(const char* address)
{
	fAddress = address;
}


void
BOnlineAccount::SetDisplayName(const char* name)
{
	fDisplayName = name;
}


bool
BOnlineAccount::UsesService(const char* service) const
{
	return service != NULL && fServices.HasString(service);
}


void
BOnlineAccount::SetUsesService(const char* service, bool use)
{
	if (service == NULL || UsesService(service) == use)
		return;
	if (use)
		fServices.Add(service);
	else
		fServices.Remove(service);
}


const BStringList&
BOnlineAccount::Services() const
{
	return fServices;
}


const BMessage&
BOnlineAccount::Settings() const
{
	return fSettings;
}


void
BOnlineAccount::SetSettings(const BMessage& settings)
{
	fSettings = settings;
}


status_t
BOnlineAccount::Archive(BMessage* archive, bool deep) const
{
	status_t status = BArchivable::Archive(archive, deep);
	if (status == B_OK)
		status = archive->AddString("id", fID);
	if (status == B_OK)
		status = archive->AddString("provider", fProvider);
	if (status == B_OK)
		status = archive->AddString("address", fAddress);
	if (status == B_OK)
		status = archive->AddString("name", fDisplayName);
	if (status == B_OK)
		status = archive->AddInt32("sign in", fSignIn);
	if (status == B_OK)
		status = archive->AddInt64("signed in", fSignedInSince);
	for (int32 i = 0; status == B_OK && i < fServices.CountStrings(); i++)
		status = archive->AddString("service", fServices.StringAt(i));
	if (status == B_OK && !fSettings.IsEmpty())
		status = archive->AddMessage("settings", &fSettings);
	return status;
}


/*static*/ BArchivable*
BOnlineAccount::Instantiate(BMessage* archive)
{
	if (!validate_instantiation(archive, "BOnlineKit::BOnlineAccount"))
		return NULL;
	return new(std::nothrow) BOnlineAccount(archive);
}


// #pragma mark - BOnlineAccountRoster


BOnlineAccountRoster::BOnlineAccountRoster()
{
}


BOnlineAccountRoster::~BOnlineAccountRoster()
{
}


/*static*/ BOnlineAccountRoster*
BOnlineAccountRoster::Default()
{
	static BOnlineAccountRoster sRoster;
	return &sRoster;
}


int32
BOnlineAccountRoster::CountAccounts()
{
	BAutolock locker(sListLock);
	BMessage list;
	if (_Load(list) != B_OK)
		return 0;
	type_code type;
	int32 count = 0;
	if (list.GetInfo("account", &type, &count) != B_OK)
		return 0;
	return count;
}


status_t
BOnlineAccountRoster::GetAccountAt(int32 index, BOnlineAccount* account)
{
	if (account == NULL)
		return B_BAD_VALUE;
	BAutolock locker(sListLock);
	BMessage list;
	status_t status = _Load(list);
	BMessage archive;
	if (status == B_OK)
		status = list.FindMessage("account", index, &archive);
	if (status != B_OK)
		return status;
	*account = BOnlineAccount(&archive);
	return account->InitCheck();
}


status_t
BOnlineAccountRoster::GetAccount(const char* id, BOnlineAccount* account)
{
	if (id == NULL || account == NULL)
		return B_BAD_VALUE;
	BAutolock locker(sListLock);
	BMessage list;
	status_t status = _Load(list);
	if (status != B_OK)
		return status;
	BMessage archive;
	for (int32 i = 0; list.FindMessage("account", i, &archive) == B_OK;
			i++) {
		if (strcmp(archive.GetString("id", ""), id) == 0) {
			*account = BOnlineAccount(&archive);
			return account->InitCheck();
		}
	}
	return B_ENTRY_NOT_FOUND;
}


status_t
BOnlineAccountRoster::AddAccount(BOnlineAccount* account,
	const char* password)
{
	if (account == NULL || account->InitCheck() != B_OK || password == NULL
		|| password[0] == '\0')
		return B_BAD_VALUE;

	account->fSignIn = B_ONLINE_SIGN_IN_PASSWORD;
	account->fSignedInSince = real_time_clock_usecs();

	// The password first: a program sees the account as soon as it is in the
	// list, and asks for its password right away (#6429).
	account->fID = new_account_id();
	if (account->fID.IsEmpty())
		return B_ERROR;
	status_t status = store_secret(account->ID(), "password", password);
	if (status == B_OK)
		status = _Store(*account, true);
	if (status != B_OK)
		remove_secrets(account->ID());
	return status;
}


status_t
BOnlineAccountRoster::SetPassword(const char* id, const char* password)
{
	if (id == NULL || password == NULL || password[0] == '\0')
		return B_BAD_VALUE;

	BOnlineAccount account;
	status_t status = GetAccount(id, &account);
	if (status != B_OK)
		return status;
	if (account.SignIn() != B_ONLINE_SIGN_IN_PASSWORD)
		return B_NOT_SUPPORTED;

	status = store_secret(id, "password", password);
	if (status != B_OK)
		return status;
	account.fSignedInSince = real_time_clock_usecs();
	return _Store(account, false);
}


status_t
BOnlineAccountRoster::UpdateAccount(const BOnlineAccount& account)
{
	if (account.InitCheck() != B_OK || account.fID.IsEmpty())
		return B_BAD_VALUE;
	BOnlineAccount copy(account);
	return _Store(copy, false);
}


status_t
BOnlineAccountRoster::RemoveAccount(const char* id)
{
	if (id == NULL || id[0] == '\0')
		return B_BAD_VALUE;

	BAutolock locker(sListLock);
	BMessage list;
	status_t status = _Load(list);
	if (status != B_OK)
		return status;

	BMessage archive;
	for (int32 i = 0; list.FindMessage("account", i, &archive) == B_OK;
			i++) {
		if (strcmp(archive.GetString("id", ""), id) != 0)
			continue;
		list.RemoveData("account", i);
		status = _Save(list);
		if (status == B_OK)
			remove_secrets(id);
		return status;
	}
	return B_ENTRY_NOT_FOUND;
}


namespace {


/*!	Every save replaces the list with a new file (r5_admin_replace_file()),
	which a watch on the file would not follow. One looper per team watches
	the list's folder and sends each target the message StartWatching()
	promised when it shipped: B_NODE_MONITOR with B_STAT_CHANGED for the
	list (lead review F1, 11 Dec 2026).
*/
class ListWatcher : public BLooper {
public:
	ListWatcher(const BPath& list)
		:
		BLooper("online accounts watcher"),
		fList(list)
	{
	}

	status_t Watch()
	{
		BPath folder;
		status_t status = fList.GetParent(&folder);
		if (status == B_OK)
			status = BNode(folder.Path()).GetNodeRef(&fFolder);
		if (status == B_OK)
			status = watch_node(&fFolder, B_WATCH_DIRECTORY, this);
		return status;
	}

	void Unwatch()
	{
		stop_watching(this);
	}

	// Called with the looper locked.
	void AddTarget(const BMessenger& target)
	{
		fTargets.push_back(target);
	}

	// Called with the looper locked; returns how many targets are left.
	size_t RemoveTarget(const BMessenger& target)
	{
		for (size_t i = 0; i < fTargets.size(); i++) {
			if (fTargets[i] == target) {
				fTargets.erase(fTargets.begin() + i);
				break;
			}
		}
		return fTargets.size();
	}

	virtual void MessageReceived(BMessage* message)
	{
		if (message->what != B_NODE_MONITOR) {
			BLooper::MessageReceived(message);
			return;
		}

		// Only the list itself: the temporary file of a save is created
		// and renamed in the same folder.
		int32 opcode = message->GetInt32("opcode", 0);
		if (opcode != B_ENTRY_CREATED && opcode != B_ENTRY_REMOVED
			&& opcode != B_ENTRY_MOVED)
			return;
		const char* name = message->GetString("name", "");
		const char* fromName = message->GetString("from name", "");
		if (strcmp(name, fList.Leaf()) != 0
			&& strcmp(fromName, fList.Leaf()) != 0)
			return;

		BMessage notice(B_NODE_MONITOR);
		notice.AddInt32("opcode", B_STAT_CHANGED);
		node_ref node;
		if (BNode(fList.Path()).GetNodeRef(&node) == B_OK) {
			notice.AddInt32("device", node.device);
			notice.AddInt64("node", node.node);
		}
		notice.AddInt32("fields", B_STAT_SIZE | B_STAT_MODIFICATION_TIME);

		for (size_t i = 0; i < fTargets.size();) {
			if (fTargets[i].SendMessage(&notice, (BHandler*)NULL, 0)
					== B_BAD_PORT_ID)
				fTargets.erase(fTargets.begin() + i);
			else
				i++;
		}
	}

private:
	BPath						fList;
	node_ref					fFolder;
	std::vector<BMessenger>		fTargets;
};


// Guarded by sListLock.
ListWatcher* sWatcher = NULL;


//!	Quits the watcher; call with sListLock held.
void
quit_watcher()
{
	if (sWatcher == NULL)
		return;
	sWatcher->Unwatch();
	if (sWatcher->Lock())
		sWatcher->Quit();
	sWatcher = NULL;
}


/*!	A looper whose code is unloaded crashes the application when it quits
	(docs/LIBR5.md, the game controller watcher): the watcher goes when the
	library is unloaded or the team exits.
*/
struct WatcherCleanup {
	~WatcherCleanup()
	{
		BAutolock locker(sListLock);
		quit_watcher();
	}
} sWatcherCleanup;


}	// namespace


status_t
BOnlineAccountRoster::StartWatching(BMessenger target)
{
	BAutolock locker(sListLock);
	BPath path;
	status_t status = list_path(path, true);
	if (status != B_OK)
		return status;

	// The list must exist to be watched.
	BEntry entry(path.Path());
	if (!entry.Exists()) {
		BMessage list;
		status = _Save(list);
		if (status != B_OK)
			return status;
	}

	if (sWatcher == NULL) {
		ListWatcher* watcher = new(std::nothrow) ListWatcher(path);
		if (watcher == NULL)
			return B_NO_MEMORY;
		watcher->Run();
		status = watcher->Watch();
		if (status != B_OK) {
			watcher->Unwatch();
			if (watcher->Lock())
				watcher->Quit();
			return status;
		}
		sWatcher = watcher;
	}

	if (!sWatcher->Lock())
		return B_ERROR;
	sWatcher->AddTarget(target);
	sWatcher->Unlock();
	return B_OK;
}


status_t
BOnlineAccountRoster::StopWatching(BMessenger target)
{
	BAutolock locker(sListLock);
	if (sWatcher == NULL || !sWatcher->Lock())
		return B_BAD_VALUE;
	size_t left = sWatcher->RemoveTarget(target);
	sWatcher->Unlock();
	if (left == 0)
		quit_watcher();
	return B_OK;
}


//! Call with sListLock held.
status_t
BOnlineAccountRoster::_Load(BMessage& list)
{
	BPath path;
	status_t status = list_path(path, false);
	if (status != B_OK)
		return status;
	BFile file(path.Path(), B_READ_ONLY);
	if (file.InitCheck() == B_ENTRY_NOT_FOUND) {
		list.MakeEmpty();
		return B_OK;
	}
	status = list.Unflatten(&file);
	if (status == B_OK && list.GetInt32("version", 0) > kListVersion)
		return B_NOT_SUPPORTED;
	return status;
}


//! Call with sListLock held. Only its owner reads the list.
status_t
BOnlineAccountRoster::_Save(const BMessage& list)
{
	BPath path;
	status_t status = list_path(path, true);
	if (status != B_OK)
		return status;

	BMessage copy(list);
	copy.RemoveName("version");
	copy.AddInt32("version", kListVersion);

	// Written beside it, synced and renamed over it, 0600: a crash or a
	// full disk keeps the old list. Watchers watch the folder, so they
	// see the new file (code review L12, R2, Dec 2026).
	BMallocIO flat;
	status = copy.Flatten(&flat);
	if (status != B_OK)
		return status;
	return r5_admin_replace_file(path.Path(), flat.Buffer(),
		flat.BufferLength(), 0600);
}


status_t
BOnlineAccountRoster::_Store(BOnlineAccount& account, bool add)
{
	BAutolock locker(sListLock);
	BMessage list;
	status_t status = _Load(list);
	if (status != B_OK)
		return status;

	// A new account has its ID already, as its secrets are stored first.
	if (account.fID.IsEmpty())
		return B_BAD_VALUE;

	BMessage archive;
	status = account.Archive(&archive);
	if (status != B_OK)
		return status;

	BMessage existing;
	for (int32 i = 0; list.FindMessage("account", i, &existing) == B_OK;
			i++) {
		if (strcmp(existing.GetString("id", ""), account.ID()) == 0) {
			if (add)
				return B_NAME_IN_USE;
			status = list.ReplaceMessage("account", i, &archive);
			return status == B_OK ? _Save(list) : status;
		}
	}
	if (!add)
		return B_ENTRY_NOT_FOUND;

	status = list.AddMessage("account", &archive);
	return status == B_OK ? _Save(list) : status;
}


// #pragma mark - r5_online_get_access_token()


status_t
r5_online_get_access_token(const char* accountID, const char* service,
	BString* token)
{
	if (accountID == NULL || service == NULL || token == NULL)
		return B_BAD_VALUE;

	BOnlineAccount account;
	status_t status = BOnlineAccountRoster::Default()->GetAccount(accountID,
		&account);
	if (status != B_OK)
		return status;
	if (!account.UsesService(service))
		return B_NOT_ALLOWED;
	if (account.SignIn() != B_ONLINE_SIGN_IN_BROWSER)
		return B_NOT_SUPPORTED;
	const provider_info* provider = provider_for(account.Provider());
	if (provider == NULL || provider->clientID[0] == '\0')
		return B_NOT_SUPPORTED;

	// One refresh at a time in this program.
	static BLocker sRefreshLock("online token");
	BAutolock refreshLocker(sRefreshLock);

	BString stored;
	if (load_secret(accountID, "access", stored) == B_OK) {
		int32 newline = stored.FindFirst('\n');
		if (newline > 0) {
			bigtime_t end = strtoll(stored.String(), NULL, 10);
			if (end > real_time_clock_usecs() + kTokenMargin) {
				token->SetTo(stored.String() + newline + 1);
				wipe(stored);
				return B_OK;
			}
		}
		wipe(stored);
	}

	BString refreshToken;
	status = load_secret(accountID, "refresh", refreshToken);
	if (status != B_OK)
		return B_NOT_ALLOWED;

	BString form;
	add_form_field(form, "grant_type", "refresh_token");
	add_form_field(form, "refresh_token", refreshToken.String());
	add_form_field(form, "client_id", provider->clientID);
	if (provider->clientSecret[0] != '\0')
		add_form_field(form, "client_secret", provider->clientSecret);
	add_form_field(form, "scope", provider->mailScopes);
	wipe(refreshToken);

	BMessage reply;
	status = post_token_request(provider->tokenURL, form, reply);
	wipe(form);
	if (status != B_OK) {
		wipe_token_reply(reply);
		return status;
	}

	BString accessToken = reply.GetString("access_token", "");
	double expiresIn = reply.GetDouble("expires_in", 0);
	// A provider may hand out a new refresh token (Microsoft does).
	BString newRefresh = reply.GetString("refresh_token", "");
	wipe_token_reply(reply);
	if (accessToken.IsEmpty() || expiresIn <= 0) {
		wipe(accessToken);
		wipe(newRefresh);
		return B_BAD_DATA;
	}

	if (!newRefresh.IsEmpty())
		store_secret(accountID, "refresh", newRefresh.String());
	wipe(newRefresh);

	store_access_token(accountID, accessToken,
		(bigtime_t)(expiresIn * 1000000));
	*token = accessToken;
	wipe(accessToken);
	return B_OK;
}


// #pragma mark - r5_online_get_password()


status_t
r5_online_get_password(const char* accountID, const char* service,
	BString* password)
{
	if (accountID == NULL || service == NULL || password == NULL)
		return B_BAD_VALUE;

	BOnlineAccount account;
	status_t status = BOnlineAccountRoster::Default()->GetAccount(accountID,
		&account);
	if (status != B_OK)
		return status;
	if (!account.UsesService(service))
		return B_NOT_ALLOWED;
	if (account.SignIn() != B_ONLINE_SIGN_IN_PASSWORD)
		return B_NOT_SUPPORTED;
	return load_secret(accountID, "password", *password);
}
