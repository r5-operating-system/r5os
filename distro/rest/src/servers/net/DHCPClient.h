/*
 * Copyright 2006-2010, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Axel Dörfler, axeld@pinc-software.de
 */

/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */

#ifndef DHCP_CLIENT_H
#define DHCP_CLIENT_H


#include "AutoconfigClient.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "DHCPTiming.h"
// SPDX-SnippetEnd

#include <netinet/in.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
// SPDX-License-Identifier: MIT
#include <stddef.h>
// SPDX-SnippetEnd

#include <NetworkAddress.h>


class BMessageRunner;
struct dhcp_message;
struct socket_timeout;


class DHCPClient : public AutoconfigClient {
public:
								DHCPClient(BMessenger target,
									const char* device);
	virtual						~DHCPClient();

	virtual	status_t			Start();

	virtual	void				MessageReceived(BMessage* message);

private:
	static	status_t			_NegotiatorThread(void* data);
			status_t			_Negotiate();
			status_t			_GotMessage(dhcp_state& state,
									// SPDX-SnippetBegin
									// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
									// SPDX-License-Identifier: MIT
									dhcp_message* message, size_t receivedSize);
									// SPDX-SnippetEnd
			status_t			_StateTransition(int socket, dhcp_state& state);
			void				_ParseOptions(dhcp_message& message,
									BMessage& address,
									// SPDX-SnippetBegin
									// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
									// SPDX-License-Identifier: MIT
									BMessage& resolverConfiguration,
									size_t receivedSize);
									// SPDX-SnippetEnd
			void				_PrepareMessage(dhcp_message& message,
									dhcp_state state);
			status_t			_SendMessage(int socket, dhcp_message& message,
									const BNetworkAddress& address) const;
			dhcp_state			_CurrentState() const;
			bool				_TimeoutShift(int socket, dhcp_state& state,
									socket_timeout& timeout);
			void				_RestartLease(bigtime_t lease);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
			// SPDX-License-Identifier: MIT
			void				_RemoveLease();
			void				_FailNegotiation();
			status_t			_SendNetServerMessage(BMessage& message,
									BMessage& reply);
			// SPDX-SnippetEnd

	static	BString				_AddressToString(const uint8* data);
	static 	BString				_AddressToString(in_addr_t address);

private:
			BMessage			fConfiguration;
			BMessage			fResolverConfiguration;
			BMessageRunner*		fRunner;
			thread_id			fNegotiateThread;
			uint8				fMAC[6];
			BString				fHostName;
			uint32				fTransactionID;
			in_addr_t			fAssignedAddress;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
			// SPDX-License-Identifier: MIT
			bool				fLeaseInstalled;
			// SPDX-SnippetEnd
			BNetworkAddress		fServer;
			bigtime_t			fStartTime;
			bigtime_t			fRequestTime;
			bigtime_t			fRenewalTime;
			bigtime_t			fRebindingTime;
			bigtime_t			fLeaseTime;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
			// SPDX-License-Identifier: MIT
			bigtime_t			fRenewalDuration;
			bigtime_t			fRebindingDuration;
			bigtime_t			fLeaseDuration;
			// SPDX-SnippetEnd
			status_t			fStatus;
};

#endif	// DHCP_CLIENT_H
