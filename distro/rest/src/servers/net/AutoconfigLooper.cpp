/*
 * Copyright 2006-2012, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Axel Dörfler, axeld@pinc-software.de
 *		Alexander von Gluck, kallisti5@unixzen.com
 */

/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */



#include "AutoconfigLooper.h"

#include <errno.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
// SPDX-License-Identifier: MIT
#include <arpa/inet.h>
// SPDX-SnippetEnd

#include <net/if_dl.h>
#include <net/if_media.h>
#include <net/if_types.h>
#include <stdio.h>
#include <sys/socket.h>
#include <sys/sockio.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
// SPDX-License-Identifier: MIT
#include <syslog.h>
#include <sys/time.h>
#include <unistd.h>
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
// SPDX-License-Identifier: MIT
#include <NetworkDevice.h>
// SPDX-SnippetEnd
#include <NetworkInterface.h>
#include <NetworkNotifications.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <MessageRunner.h>
#include <NetworkRoster.h>
#include <arp_control.h>
#include <R5Admin.h>
#include <string.h>
#include <syscalls.h>
// SPDX-SnippetEnd


#include "DHCPClient.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include "SLAACClient.h"
#include "DHCPv6Client.h"
// SPDX-SnippetEnd
#include "NetServer.h"


static const uint32 kMsgReadyToRun = 'rdyr';
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static const uint32 kMsgRestartFamily = 'rsfm';
static const uint32 kMsgCheckLinkLocal = 'ckll';
static const bigtime_t kLinkLocalCheckInterval = 3000000;
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static const int kLinkLocalCandidateCount = 10;


// RFC 3927: try random addresses from the non-reserved part of
// 169.254.0.0/16. The kernel ARP module sends the probes and listens for
// answers (a program cannot bind to ARP frames while the ARP module does),
// and announces the address it found free.
static status_t
probe_ipv4_link_local(const char* deviceName, in_addr_t& result)
{
	BNetworkDevice device(deviceName);
	uint32 index = device.Index();
	if (index == 0)
		return B_DEVICE_NOT_FOUND;

	for (int attempt = 0; attempt < kLinkLocalCandidateCount; attempt++) {
		uint8 random[2];
		do {
			if (getentropy(random, sizeof(random)) != 0)
				return B_ERROR;
		} while (random[0] == 0 || random[0] == 255);
		// 169.254.0.0/16 minus its first and last /24. Rejecting those
		// two octets keeps the candidate uniform over the RFC 3927 range.
		uint32 host = (uint32)random[0] << 8 | random[1];
		in_addr_t candidate = htonl(0xa9fe0000 | host);

		arp_control control;
		memset(&control, 0, sizeof(control));
		control.address = candidate;
		control.cookie = index;
		status_t status = _kern_generic_syscall(ARP_SYSCALLS,
			ARP_PROBE_ADDRESS, &control, sizeof(control));
		if (status == B_OK) {
			result = candidate;
			return B_OK;
		}
		if (status != B_NAME_IN_USE)
			return status;

		syslog(LOG_INFO, "%s: IPv4 link-local candidate in use, retrying\n",
			deviceName);
	}

	return B_NAME_IN_USE;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
AutoconfigLooper::AutoconfigLooper(BMessenger target, const char* device,
	bool autoIPv4, bool autoIPv6)
// SPDX-SnippetEnd
	: BLooper(device),
	fTarget(target),
	fDevice(device),
	fCurrentClient(NULL),
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	fSLAACClient(NULL),
	fDHCPv6Client(NULL),
// SPDX-SnippetEnd
	fLastMediaStatus(0),
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	fJoiningNetwork(false),
	fAutoIPv4(autoIPv4),
	fAutoIPv6(autoIPv6),
	fInterfaceDown(false),
	fLinkLocal(0),
	fLinkLocalRunner(NULL)
// SPDX-SnippetEnd
{
	BMessage ready(kMsgReadyToRun);
	PostMessage(&ready);
}


AutoconfigLooper::~AutoconfigLooper()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	delete fLinkLocalRunner;
// SPDX-SnippetEnd
	_RemoveClient();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	_RemoveSLAAC();
	_RemoveDHCPv6();
// SPDX-SnippetEnd
}


void
AutoconfigLooper::_RemoveClient()
{
	if (fCurrentClient == NULL)
		return;

	delete fCurrentClient;
	fCurrentClient = NULL;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
}


void
AutoconfigLooper::_RemoveSLAAC()
{
	if (fSLAACClient == NULL)
		return;

	delete fSLAACClient;
	fSLAACClient = NULL;
}


void
AutoconfigLooper::_RemoveDHCPv6()
{
	if (fDHCPv6Client == NULL)
		return;

	if (fSLAACClient != NULL)
		fSLAACClient->SetDHCPv6Client(NULL);
	delete fDHCPv6Client;
	fDHCPv6Client = NULL;
}


void
AutoconfigLooper::_ConfigureIPv6()
{
	if (fSLAACClient == NULL) {
		fSLAACClient = new SLAACClient(fTarget, fDevice.String());
		AddHandler(fSLAACClient);
	}

	if (fDHCPv6Client == NULL) {
		fDHCPv6Client = new DHCPv6Client(fTarget, fDevice.String());
		AddHandler(fDHCPv6Client);
	}
	fSLAACClient->SetDHCPv6Client(fDHCPv6Client);
	fSLAACClient->Start();
	fDHCPv6Client->Start();
// SPDX-SnippetEnd
}


void
AutoconfigLooper::_ConfigureIPv4()
{
	// start with DHCP

	if (fCurrentClient == NULL) {
		fCurrentClient = new DHCPClient(fTarget, fDevice.String());
		AddHandler(fCurrentClient);
	}

	// set IFF_CONFIGURING flag on interface

	BNetworkInterface interface(fDevice.String());
	int32 flags = interface.Flags() & ~IFF_AUTO_CONFIGURED;
	interface.SetFlags(flags | IFF_CONFIGURING);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// EINPROGRESS: a negotiation is already running (the link came back
	// during it). It reports its own result.
	status_t status = fCurrentClient->Start();
	if (status == B_OK || status == EINPROGRESS)
		return;
	// SPDX-SnippetEnd

	_ConfigureIPv4Failed();
}


void
AutoconfigLooper::_ConfigureIPv4Failed()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The DHCP client is kept: it tries again later (RFC 3927 section 1.9),
	// and a lease it gets replaces the link-local address. It is removed
	// when the link goes down.
	// SPDX-SnippetEnd

	puts("DHCP failed miserably!");

	// DHCP obviously didn't work out, take some default values for now
	// TODO: have a look at zeroconf
	// TODO: this could also be done add-on based

	BNetworkInterface interface(fDevice.String());
	if ((interface.Flags() & IFF_CONFIGURING) == 0) {
		// Someone else configured the interface in the mean time
		return;
	}

	BMessage message(kMsgConfigureInterface);
	message.AddString("device", fDevice.String());
	message.AddBool("auto_configured", true);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
	// SPDX-License-Identifier: MIT
	in_addr_t linkLocal;
	status_t probe = probe_ipv4_link_local(fDevice.String(), linkLocal);
	if (probe != B_OK) {
		syslog(LOG_ERR, "%s: IPv4 link-local probing failed: %s\n",
			fDevice.String(), strerror(probe));
		return;
	}

	char string[INET_ADDRSTRLEN];
	if (inet_ntop(AF_INET, &linkLocal, string, sizeof(string)) == NULL) {
		syslog(LOG_ERR, "%s: IPv4 link-local address could not be printed\n",
			fDevice.String());
		return;
	}
	// SPDX-SnippetEnd

	BMessage address;
	address.AddInt32("family", AF_INET);
	address.AddString("address", string);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
	// SPDX-License-Identifier: MIT
	address.AddString("mask", "255.255.0.0");
	address.AddString("broadcast", "169.254.255.255");
	// SPDX-SnippetEnd
	message.AddMessage("address", &address);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// net_server takes network changes only from its own team (audit P9).
	r5_admin_mark_local(&message);
	// SPDX-SnippetEnd
	fTarget.SendMessage(&message);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	_WatchLinkLocal(linkLocal);
	// SPDX-SnippetEnd
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	RFC 3927 section 2.5: a link-local address stays under watch as long as
	it is used. The kernel sees every ARP packet and defends the address; when
	another host does not give in, this looper picks a new one. \a address 0
	ends the watch.
*/
void
AutoconfigLooper::_WatchLinkLocal(uint32 address)
{
	fLinkLocal = address;
	delete fLinkLocalRunner;
	fLinkLocalRunner = NULL;
	if (address == 0)
		return;

	BMessage check(kMsgCheckLinkLocal);
	fLinkLocalRunner = new BMessageRunner(BMessenger(this), &check,
		kLinkLocalCheckInterval);
}


void
AutoconfigLooper::_CheckLinkLocal()
{
	if (fLinkLocal == 0)
		return;

	BNetworkInterface interface(fDevice.String());
	BNetworkInterfaceAddress current;
	int32 index = interface.FindFirstAddress(AF_INET);
	if (index < 0 || interface.GetAddressAt(index, current) != B_OK)
		return;
	const sockaddr_in& inet = (const sockaddr_in&)current.Address().SockAddr();
	if (inet.sin_addr.s_addr != fLinkLocal) {
		// Still the empty entry: net_server has not set it yet. Anything
		// else replaced it, a lease for example.
		if (inet.sin_addr.s_addr != INADDR_ANY)
			_WatchLinkLocal(0);
		return;
	}

	arp_control control;
	memset(&control, 0, sizeof(control));
	control.address = fLinkLocal;
	control.cookie = BNetworkDevice(fDevice.String()).Index();
	if (_kern_generic_syscall(ARP_SYSCALLS, ARP_CHECK_CONFLICT, &control,
			sizeof(control)) != B_NAME_IN_USE)
		return;

	syslog(LOG_INFO, "%s: another device uses our link-local address, "
		"choosing a new one\n", fDevice.String());
	_WatchLinkLocal(0);
	interface.RemoveAddress(current.Address());
	// an interface without an IPv4 entry cannot receive a DHCP offer
	// (DHCPClient::_RemoveLease())
	if (interface.FindFirstAddress(AF_INET) < 0)
		BNetworkRoster::Default().AddInterface(interface);

	int32 flags = interface.Flags() & ~IFF_AUTO_CONFIGURED;
	interface.SetFlags(flags | IFF_CONFIGURING);
	_ConfigureIPv4Failed();
}


bool
AutoconfigLooper::IsAutoConfigure(int family) const
{
	return family == AF_INET6 ? fAutoIPv6 : fAutoIPv4;
}


void
AutoconfigLooper::SetAutoConfigure(int family, bool on)
{
	if (family == AF_INET6)
		fAutoIPv6 = on;
	else
		fAutoIPv4 = on;

	BMessage restart(kMsgRestartFamily);
	restart.AddInt32("family", family);
	PostMessage(&restart);
}


// A request for one family (BNetworkInterface::AutoConfigure(), as
// `ifconfig <card> auto-config`) restarts only that family's clients: DHCP
// for IPv4, SLAAC and DHCPv6 for IPv6. With the link down, the link-up
// notification starts them later.
void
AutoconfigLooper::_RestartFamily(int family)
{
	BNetworkInterface interface(fDevice.String());
	if (family == AF_INET6) {
		_RemoveDHCPv6();
		_RemoveSLAAC();
		if (fAutoIPv6 && interface.HasLink())
			_ConfigureIPv6();
	} else {
		_WatchLinkLocal(0);
		_RemoveClient();
		if (fAutoIPv4 && interface.HasLink())
			_ConfigureIPv4();
	}
}
// SPDX-SnippetEnd


void
AutoconfigLooper::_ReadyToRun()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	start_watching_network(B_WATCH_NETWORK_LINK_CHANGES
		| B_WATCH_NETWORK_WLAN_CHANGES | B_WATCH_NETWORK_INTERFACE_CHANGES,
		this);
	// SPDX-SnippetEnd

	BNetworkInterface interface(fDevice.String());
	if (interface.HasLink()) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		if (fAutoIPv4)
			_ConfigureIPv4();
		if (fAutoIPv6)
			_ConfigureIPv6();
// SPDX-SnippetEnd

		// Also make sure we don't spuriously try to configure again from
		// a link changed notification that might race us.
		fLastMediaStatus |= IFM_ACTIVE;
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	The interface was switched off or on (IFF_UP), by `ifconfig` for example;
	Settings stops and starts this looper instead (NetServer::
	_DisableInterface()). While it is off nothing asks for an address, and
	when it is on again everything is asked for anew: the default route went
	away with it, and the lease could be another one by now (Haiku tickets
	17300 and 19139).
*/
void
AutoconfigLooper::_InterfaceChanged(BMessage* message)
{
	int32 oldFlags;
	int32 newFlags;
	if (message->FindInt32("old flags", &oldFlags) != B_OK
		|| message->FindInt32("new flags", &newFlags) != B_OK
		|| ((oldFlags ^ newFlags) & IFF_UP) == 0)
		return;

	if ((newFlags & IFF_UP) == 0) {
		if (fInterfaceDown)
			return;
		fInterfaceDown = true;
		syslog(LOG_INFO, "%s: switched off, automatic configuration stops\n",
			fDevice.String());
		_WatchLinkLocal(0);
		_RemoveClient();
		_RemoveDHCPv6();
		_RemoveSLAAC();
		return;
	}

	if (!fInterfaceDown)
		return;
	fInterfaceDown = false;
	syslog(LOG_INFO, "%s: switched on, automatic configuration starts\n",
		fDevice.String());
	if (!BNetworkInterface(fDevice.String()).HasLink()) {
		// the link comes later, and starts it then
		fLastMediaStatus &= ~IFM_ACTIVE;
		return;
	}
	fLastMediaStatus |= IFM_ACTIVE;
	if (fAutoIPv4)
		_ConfigureIPv4();
	if (fAutoIPv6)
		_ConfigureIPv6();
}
// SPDX-SnippetEnd


void
AutoconfigLooper::_NetworkMonitorNotification(BMessage* message)
{
	int32 opcode;
	BString device;
	if (message->FindString("device", &device) != B_OK) {
		if (message->FindString("interface", &device) != B_OK)
			return;

		// TODO: Clean this mess up. Wireless devices currently use their
		// "device_name" in the interface field. First of all the
		// joins/leaves/scans should be device, not interface specific, so
		// the field should be changed. Then the device_name as seen by the
		// driver is missing the "/dev" part, as it is a relative path within
		// "/dev". On the other hand the net stack uses names that include
		// "/dev" as it uses them to open the fds, hence a full absolute path.
		// Note that the wpa_supplicant does the same workaround as we do here
		// to build an interface name, so that has to be changed as well when
		// this is fixed.
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// The network stack's own news, a changed interface, has the full
		// path.
		if (!device.StartsWith("/dev/"))
			device.Prepend("/dev/");
		// SPDX-SnippetEnd
	}

	if (device != fDevice || message->FindInt32("opcode", &opcode) != B_OK)
		return;

	switch (opcode) {
		case B_NETWORK_DEVICE_LINK_CHANGED:
		{
			int32 media;
			if (message->FindInt32("media", &media) != B_OK)
				break;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			if (fInterfaceDown)
				break;
			// SPDX-SnippetEnd

			if ((fLastMediaStatus & IFM_ACTIVE) == 0 && (media & IFM_ACTIVE) != 0) {
				// Reconfigure the interface when we have a link again
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
				if (fAutoIPv4)
					_ConfigureIPv4();
				if (fAutoIPv6)
					_ConfigureIPv6();
// SPDX-SnippetEnd
			} else if ((media & IFM_ACTIVE) == 0) {
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
				// SPDX-License-Identifier: MIT
				_WatchLinkLocal(0);
				// SPDX-SnippetEnd
				_RemoveClient();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
				_RemoveSLAAC();
				_RemoveDHCPv6();
				fJoiningNetwork = false;
// SPDX-SnippetEnd
			}

			fLastMediaStatus = media;
			break;
		}

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		case B_NETWORK_INTERFACE_CHANGED:
			_InterfaceChanged(message);
			break;
		// SPDX-SnippetEnd

		case B_NETWORK_WLAN_SCANNED:
		{
			if (fJoiningNetwork || (fLastMediaStatus & IFM_ACTIVE) != 0) {
				// We already have a link or are already joining.
				break;
			}

			fJoiningNetwork = true;
				// TODO: For now we never reset this flag. We can only do that
				// after infrastructure has been added to discern a scan reason.
				// If we would always auto join we would possibly interfere
				// with active scans in the process of connecting to an AP
				// either for the initial connection, or after connection loss
				// to re-establish the link.

			BMessage message(kMsgAutoJoinNetwork);
			message.AddString("device", fDevice);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			r5_admin_mark_local(&message);
			// SPDX-SnippetEnd
			fTarget.SendMessage(&message);
			break;
		}
	}
}


void
AutoconfigLooper::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgReadyToRun:
			_ReadyToRun();
			break;

		case kMsgAutoConfigureFailed:
			_ConfigureIPv4Failed();
			break;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		case kMsgRestartFamily:
			_RestartFamily(message->GetInt32("family", AF_INET));
			break;

		case kMsgCheckLinkLocal:
			_CheckLinkLocal();
			break;
// SPDX-SnippetEnd

		case B_NETWORK_MONITOR:
			_NetworkMonitorNotification(message);
			break;

		default:
			BLooper::MessageReceived(message);
			break;
	}
}

