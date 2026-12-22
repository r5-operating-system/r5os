/*
 * Copyright 2006-2008, Haiku, Inc. All Rights Reserved.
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

#ifndef AUTOCONFIG_LOOPER_H
#define AUTOCONFIG_LOOPER_H


#include <Looper.h>
#include <Messenger.h>
#include <String.h>
#include <netinet6/in6.h>

class AutoconfigClient;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
class SLAACClient;
class DHCPv6Client;
class BMessageRunner;
// SPDX-SnippetEnd

class AutoconfigLooper : public BLooper {
public:
								AutoconfigLooper(BMessenger target,
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
									const char* device,
									bool autoIPv4 = true,
									bool autoIPv6 = true);
// SPDX-SnippetEnd
	virtual						~AutoconfigLooper();

	virtual	void				MessageReceived(BMessage* message);

			BMessenger			Target() const { return fTarget; }
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// Whether a family is configured automatically. Call with the
			// looper locked.
			bool				IsAutoConfigure(int family) const;
			// Restarts (on) or stops (off) the auto configuration of one
			// family; the other family keeps running as it is. Call with the
			// looper locked: the flag changes at once, the clients restart
			// in the looper.
			void				SetAutoConfigure(int family, bool on);
// SPDX-SnippetEnd

private:
			void				_RemoveClient();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			void				_RemoveSLAAC();
			void				_RemoveDHCPv6();
// SPDX-SnippetEnd
			void				_ConfigureIPv4();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			void				_ConfigureIPv6();
// SPDX-SnippetEnd
			void				_ConfigureIPv4Failed();
			void				_ReadyToRun();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			void				_RestartFamily(int family);
			void				_InterfaceChanged(BMessage* message);
			void				_WatchLinkLocal(uint32 address);
			void				_CheckLinkLocal();
// SPDX-SnippetEnd
			void				_NetworkMonitorNotification(BMessage* message);

			BMessenger			fTarget;
			BString				fDevice;
			AutoconfigClient*	fCurrentClient;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			SLAACClient*		fSLAACClient;
			DHCPv6Client*		fDHCPv6Client;
// SPDX-SnippetEnd
			int32				fLastMediaStatus;
			bool				fJoiningNetwork;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			bool				fAutoIPv4;
			bool				fAutoIPv6;
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			bool				fInterfaceDown;
			uint32				fLinkLocal;
				// the IPv4 link-local address in use, or 0
			BMessageRunner*		fLinkLocalRunner;
// SPDX-SnippetEnd
};

#endif	// AUTOCONFIG_LOOPER_H
