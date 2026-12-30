/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _NETWORK_SHARE_REQUEST_H
#define _NETWORK_SHARE_REQUEST_H


#include <Key.h>
#include <Looper.h>
#include <Message.h>
#include <Messenger.h>
#include <String.h>

#include <NetworkShareRules.h>


namespace BPrivate {


/*!	Saves or removes a network share: its password in the person's own key
	store, the rest at the mount server (#5151).

	The key store may ask the person something first, and the mount server
	takes its time, so this is a looper of its own that no window waits for.
	It deletes itself when it is done.
*/
class NetworkShareRequest : public BLooper {
public:
	// "request" is a kSetNetworkShare without the password, or a
	// kRemoveNetworkShare. "previous" is the share as it was (from
	// kGetNetworkShares), NULL for a new one. "password" is NULL when none
	// was typed. The kNetworkShareReply goes to "target"; with "key store"
	// (bool) it was the password that could not be stored.
	static	status_t			Start(const BMessage& request,
									const BMessage* previous,
									const char* password,
									const BMessenger& target);

	virtual	void				MessageReceived(BMessage* message);

private:
								NetworkShareRequest(const BMessage& request,
									const BMessage* previous,
									const char* password,
									const BMessenger& target);
	virtual						~NetworkShareRequest();

			void				_Send();
			void				_Finish(BMessage& reply);
			status_t			_PreparePassword();
			void				_ForgetPrevious();

private:
			BMessage			fRequest;
			BMessenger			fTarget;
			BString				fPassword;
			bool				fPasswordTyped;

			network_share_address fPrevious;
			bool				fHadPassword;
			network_share_address fAddress;
			bool				fHasPassword;

			bool				fStored;
				// the key of fAddress is new, or another password
			BPasswordKey		fReplaced;
			bool				fHasReplaced;
				// what was there, for when the share is not saved
};


}	// namespace BPrivate


using BPrivate::NetworkShareRequest;


#endif	// _NETWORK_SHARE_REQUEST_H
