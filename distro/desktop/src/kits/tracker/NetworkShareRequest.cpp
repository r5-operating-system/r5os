/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "NetworkShareRequest.h"

#include <new>
#include <syslog.h>

#include <KeyStore.h>

#include <MountServer.h>

#include "MountServerRequest.h"


namespace BPrivate {


static const uint32 kStartRequest = 'NRst';


//	#pragma mark - the key store


static void
wipe(const void* data, size_t size)
{
	volatile uint8* bytes
		= static_cast<volatile uint8*>(const_cast<void*>(data));
	for (size_t i = 0; i < size; i++)
		bytes[i] = 0;
}


static void
wipe_key(const BPasswordKey& key)
{
	if (key.Data() != NULL)
		wipe(key.Data(), key.DataLength());
}


static network_share_address
address_of(const BMessage& share)
{
	network_share_address address;
	address.server = share.GetString("server", "");
	address.share = share.GetString("share", "");
	address.path = share.GetString("path", "");
	address.name = share.GetString("name", "");
	address.user = share.GetString("user", "");
	address.domain = share.GetString("domain", "");
	normalize_network_share(address);
	return address;
}


static status_t
get_password(const network_share_address& address, BPasswordKey& _key)
{
	BKeyStore keyStore;
	return keyStore.GetKey(kNetworkShareKeyring, B_KEY_TYPE_PASSWORD,
		network_share_key(address).c_str(), address.user.c_str(), false,
		_key);
}


/*!	Stores \a password for \a address. The key store has no replace: what was
	there is taken out first, given back in \a _replaced, and put back when
	the new one cannot be stored.
*/
static status_t
set_password(const network_share_address& address, const char* password,
	BPasswordKey& _replaced, bool& _hasReplaced)
{
	BKeyStore keyStore;
	status_t status = keyStore.AddKeyring(kNetworkShareKeyring);
	if (status != B_OK && status != B_NAME_IN_USE)
		return status;

	BPasswordKey key(password, B_KEY_PURPOSE_VOLUME,
		network_share_key(address).c_str(), address.user.c_str());
	status = keyStore.AddKey(kNetworkShareKeyring, key);
	if (status == B_NAME_IN_USE) {
		status = get_password(address, _replaced);
		if (status == B_OK)
			status = keyStore.RemoveKey(kNetworkShareKeyring, _replaced);
		if (status == B_OK) {
			status = keyStore.AddKey(kNetworkShareKeyring, key);
			if (status == B_OK)
				_hasReplaced = true;
			else
				keyStore.AddKey(kNetworkShareKeyring, _replaced);
		}
	}
	wipe_key(key);
	return status;
}


static void
remove_password(const network_share_address& address)
{
	BPasswordKey key;
	status_t status = get_password(address, key);
	if (status == B_OK) {
		BKeyStore keyStore;
		status = keyStore.RemoveKey(kNetworkShareKeyring, key);
	}
	wipe_key(key);
	if (status != B_OK && status != B_ENTRY_NOT_FOUND) {
		syslog(LOG_NOTICE, "Tracker: the password of a network share stays "
			"in the key store: %s", strerror(status));
	}
}


//!	Whether one of the person's shares has the password of \a address.
static bool
is_password_used(const network_share_address& address)
{
	BMessage request(kGetNetworkShares);
	BMessage reply;
	if (send_mount_server_request(&request, NULL, &reply) != B_OK)
		return true;

	BMessage share;
	for (int32 i = 0; reply.FindMessage("share", i, &share) == B_OK; i++) {
		if (share.GetBool("has password", false)
			&& have_same_network_share_key(address_of(share), address)) {
			return true;
		}
	}
	return false;
}


//	#pragma mark - NetworkShareRequest


/*static*/ status_t
NetworkShareRequest::Start(const BMessage& request, const BMessage* previous,
	const char* password, const BMessenger& target)
{
	NetworkShareRequest* looper = new(std::nothrow) NetworkShareRequest(
		request, previous, password, target);
	if (looper == NULL)
		return B_NO_MEMORY;

	const thread_id thread = looper->Run();
	if (thread < 0) {
		delete looper;
		return thread;
	}
	return looper->PostMessage(kStartRequest);
}


NetworkShareRequest::NetworkShareRequest(const BMessage& request,
	const BMessage* previous, const char* password, const BMessenger& target)
	:
	BLooper("network share request"),
	fRequest(request),
	fTarget(target),
	fPassword(password),
	fPasswordTyped(password != NULL),
	fHadPassword(false),
	fHasPassword(false),
	fStored(false),
	fHasReplaced(false)
{
	if (previous != NULL) {
		fPrevious = address_of(*previous);
		fHadPassword = previous->GetBool("has password", false);
	}
	if (fRequest.what == kSetNetworkShare)
		fAddress = address_of(fRequest);
}


NetworkShareRequest::~NetworkShareRequest()
{
	wipe(fPassword.String(), fPassword.Length());
	wipe_key(fReplaced);
}


void
NetworkShareRequest::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kStartRequest:
			_Send();
			break;

		case kNetworkShareReply:
			_Finish(*message);
			break;

		default:
			BLooper::MessageReceived(message);
			break;
	}
}


void
NetworkShareRequest::_Send()
{
	status_t status = B_OK;
	bool isPassword = false;
	if (fRequest.what == kSetNetworkShare) {
		// before the mount server knows, it mounts the share right away
		status = _PreparePassword();
		isPassword = status != B_OK;
	}
	if (status == B_OK) {
		BMessenger self(this);
		status = send_mount_server_request(&fRequest, &self);
	}
	if (status == B_OK)
		return;

	BMessage reply(kNetworkShareReply);
	reply.AddInt32("request", fRequest.what);
	reply.AddInt32("error", status);
	reply.AddInt32("id", fRequest.GetInt32("id", -1));
	if (isPassword)
		reply.AddBool("key store", true);
	_Finish(reply);
}


void
NetworkShareRequest::_Finish(BMessage& reply)
{
	fTarget.SendMessage(&reply);

	if (reply.GetInt32("error", B_OK) == B_OK)
		_ForgetPrevious();
	else if (fStored) {
		// the share is what it was, and so is its password
		if (fHasReplaced || !is_password_used(fAddress))
			remove_password(fAddress);
		if (fHasReplaced) {
			BKeyStore keyStore;
			keyStore.AddKey(kNetworkShareKeyring, fReplaced);
		}
	}

	PostMessage(B_QUIT_REQUESTED);
}


/*!	Puts the password in the key store and tells the mount server whether
	there is one, but not what it is.
*/
status_t
NetworkShareRequest::_PreparePassword()
{
	const bool sameKey = have_same_network_share_key(fPrevious, fAddress);
	status_t status = B_OK;

	if (fPasswordTyped)
		fHasPassword = !fPassword.IsEmpty() && !fAddress.user.empty();
	else
		fHasPassword = fHadPassword && !fAddress.user.empty();

	if (fHasPassword && fPasswordTyped) {
		status = set_password(fAddress, fPassword.String(), fReplaced,
			fHasReplaced);
		fStored = status == B_OK;
	} else if (fHasPassword && !sameKey) {
		// the same password, for what the share is now
		BPasswordKey key;
		status = get_password(fPrevious, key);
		if (status == B_OK) {
			status = set_password(fAddress, key.Password(), fReplaced,
				fHasReplaced);
		}
		wipe_key(key);
		fStored = status == B_OK;
	}
	if (status != B_OK)
		return status;

	fRequest.SetBool("has password", fHasPassword);
	fRequest.SetBool("new password", fPasswordTyped);
	return B_OK;
}


//!	Takes the password out that the share had, if nothing uses it anymore.
void
NetworkShareRequest::_ForgetPrevious()
{
	if (!fHadPassword)
		return;
	if (fRequest.what == kSetNetworkShare && fHasPassword
		&& have_same_network_share_key(fPrevious, fAddress)) {
		return;
	}
	if (!is_password_used(fPrevious))
		remove_password(fPrevious);
}


}	// namespace BPrivate
