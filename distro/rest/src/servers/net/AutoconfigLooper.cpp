/*
 * Copyright 2006-2012, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Axel Dörfler, axeld@pinc-software.de
 *		Alexander von Gluck, kallisti5@unixzen.com
 */

/*
 * Janos Szenfner's modifications in this file are MIT, like the original work. They are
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
// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
// SPDX-License-Identifier: MIT
#include <ethernet.h>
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
// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
// SPDX-License-Identifier: MIT
struct ethernet_arp_packet {
	uint16		hardware_type;
	uint16		protocol_type;
	uint8		hardware_length;
	uint8		protocol_length;
	uint16		opcode;
	uint8		hardware_sender[6];
	in_addr_t	protocol_sender;
	uint8		hardware_target[6];
	in_addr_t	protocol_target;
} __attribute__((packed));

static const uint16 kArpHardwareEthernet = 1;
static const uint16 kArpRequest = 1;
static const uint16 kArpReply = 2;
// RFC 3927 PROBE_MIN. A shorter window misses a reply on a real link.
static const bigtime_t kArpProbeWindow = 1000000LL;
static const int kArpProbeCount = 3;
static const int kLinkLocalCandidateCount = 10;


static bool
arp_conflict_in_packet(const ethernet_arp_packet& packet, ssize_t bytes,
	in_addr_t candidate, const uint8 mac[6])
{
	if (bytes < (ssize_t)sizeof(packet)
		|| packet.hardware_type != htons(kArpHardwareEthernet)
		|| packet.protocol_type != htons(ETHER_TYPE_IP)
		|| packet.hardware_length != 6 || packet.protocol_length != 4)
		return false;
	if (packet.opcode != htons(kArpRequest)
		&& packet.opcode != htons(kArpReply))
		return false;
	if (memcmp(packet.hardware_sender, mac, 6) == 0)
		return false;
	return packet.protocol_sender == candidate
		|| packet.protocol_target == candidate;
}


static status_t
arp_conflict_window(int socket, in_addr_t candidate, const uint8 mac[6],
	bigtime_t microseconds, bool* conflict)
{
	*conflict = false;
	if (microseconds == 0) {
		while (true) {
			fd_set set;
			FD_ZERO(&set);
			FD_SET(socket, &set);
			struct timeval timeout = { 0, 0 };
			if (select(socket + 1, &set, NULL, NULL, &timeout) <= 0)
				break;
			ethernet_arp_packet packet;
			if (recv(socket, &packet, sizeof(packet), 0) < 0)
				break;
		}
		return B_OK;
	}

	bigtime_t end = system_time() + microseconds;
	while (system_time() < end) {
		bigtime_t remaining = end - system_time();
		struct timeval timeout;
		timeout.tv_sec = remaining / 1000000;
		timeout.tv_usec = remaining % 1000000;

		fd_set set;
		FD_ZERO(&set);
		FD_SET(socket, &set);
		int ready = select(socket + 1, &set, NULL, NULL, &timeout);
		if (ready < 0)
			return errno;
		if (ready == 0)
			break;

		ethernet_arp_packet packet;
		ssize_t bytes = recv(socket, &packet, sizeof(packet), 0);
		if (bytes < 0)
			return errno;
		if (arp_conflict_in_packet(packet, bytes, candidate, mac)) {
			*conflict = true;
			return B_OK;
		}
	}
	return B_OK;
}

static status_t
send_arp(int socket, uint32 index, const uint8 mac[6], in_addr_t senderAddress,
	in_addr_t targetAddress, uint16 opcode)
{
	ethernet_arp_packet packet;
	memset(&packet, 0, sizeof(packet));
	packet.hardware_type = htons(kArpHardwareEthernet);
	packet.protocol_type = htons(ETHER_TYPE_IP);
	packet.hardware_length = 6;
	packet.protocol_length = 4;
	packet.opcode = htons(opcode);
	memcpy(packet.hardware_sender, mac, 6);
	packet.protocol_sender = senderAddress;
	packet.protocol_target = targetAddress;

	sockaddr_dl destination;
	memset(&destination, 0, sizeof(destination));
	destination.sdl_len = sizeof(destination);
	destination.sdl_family = AF_LINK;
	destination.sdl_index = index;
	destination.sdl_type = IFT_ETHER;
	destination.sdl_e_type = htons(ETHER_TYPE_ARP);
	destination.sdl_alen = 6;
	memset(LLADDR(&destination), 0xff, 6);

	ssize_t bytes = sendto(socket, &packet, sizeof(packet), 0,
		(struct sockaddr*)&destination, sizeof(destination));
	if (bytes < 0)
		return errno;
	return bytes == (ssize_t)sizeof(packet) ? B_OK : B_ERROR;
}


// RFC 3927-style probing: try a small number of random addresses from the
// non-reserved part of 169.254.0.0/16. A reply, or another host probing or
// using the candidate, makes us choose a different address.
static status_t
probe_ipv4_link_local(const char* deviceName, in_addr_t& result)
{
	BNetworkInterface interface(deviceName);
	BNetworkDevice device(deviceName);
	BNetworkAddress link;
	if (interface.GetHardwareAddress(link) != B_OK
		|| link.LinkLevelAddressLength() != 6)
		return B_BAD_VALUE;

	uint8 mac[6];
	memcpy(mac, link.LinkLevelAddress(), sizeof(mac));
	uint32 index = device.Index();

	int socket = ::socket(AF_LINK, SOCK_DGRAM, 0);
	if (socket < 0)
		return errno;

	sockaddr_dl local;
	memset(&local, 0, sizeof(local));
	local.sdl_len = sizeof(local);
	local.sdl_family = AF_LINK;
	local.sdl_index = index;
	local.sdl_type = IFT_ETHER;
	local.sdl_e_type = htons(ETHER_TYPE_ARP);
	local.sdl_alen = 6;
	memcpy(LLADDR(&local), mac, 6);

	if (bind(socket, (struct sockaddr*)&local, sizeof(local)) != 0) {
		status_t status = errno;
		close(socket);
		return status;
	}

	for (int attempt = 0; attempt < kLinkLocalCandidateCount; attempt++) {
		uint8 random[2];
		do {
			if (getentropy(random, sizeof(random)) != 0) {
				close(socket);
				return B_ERROR;
			}
		} while (random[0] == 0 || random[0] == 255);
		// 169.254.0.0/16 minus its first and last /24. Rejecting those
		// two octets keeps the candidate uniform over the RFC 3927 range.
		uint32 host = (uint32)random[0] << 8 | random[1];
		in_addr_t candidate = htonl(0xa9fe0000 | host);

		// Drop packets that arrived before this candidate's probe window.
		bool ignored;
		status_t drain = arp_conflict_window(socket, 0, mac, 0,
			&ignored);
		if (drain != B_OK) {
			close(socket);
			return drain;
		}

		bool conflict = false;
		status_t status = B_OK;
		for (int probe = 0; probe < kArpProbeCount && !conflict; probe++) {
			status = send_arp(socket, index, mac, 0, candidate, kArpRequest);
			if (status != B_OK)
				break;
			status = arp_conflict_window(socket, candidate, mac,
				kArpProbeWindow, &conflict);
			if (status != B_OK)
				break;
		}
		if (status != B_OK) {
			close(socket);
			return status;
		}
		if (!conflict) {
			// Announce the new address twice, as RFC 3927 section 2.3
			// specifies, before configuring it on the interface.
			for (int announcement = 0; announcement < 2; announcement++) {
				status = send_arp(socket, index, mac, candidate, candidate,
					kArpRequest);
				if (status != B_OK) {
					close(socket);
					return status;
				}
				if (announcement == 0)
					snooze(2000000);
			}
			result = candidate;
			close(socket);
			return B_OK;
		}
		syslog(LOG_INFO, "%s: IPv4 link-local candidate in use, retrying\n",
			deviceName);
	}

	close(socket);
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
	fAutoIPv6(autoIPv6)
// SPDX-SnippetEnd
{
	BMessage ready(kMsgReadyToRun);
	PostMessage(&ready);
}


AutoconfigLooper::~AutoconfigLooper()
{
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

	fSLAACClient->Start();

	if (fDHCPv6Client == NULL) {
		fDHCPv6Client = new DHCPv6Client(fTarget, fDevice.String());
		AddHandler(fDHCPv6Client);
	}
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

	if (fCurrentClient->Start() == B_OK)
		return;

	_ConfigureIPv4Failed();
}


void
AutoconfigLooper::_ConfigureIPv4Failed()
{
	_RemoveClient();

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

	fTarget.SendMessage(&message);
}


void
AutoconfigLooper::_ReadyToRun()
{
	start_watching_network(
		B_WATCH_NETWORK_LINK_CHANGES | B_WATCH_NETWORK_WLAN_CHANGES, this);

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
		device.Prepend("/dev/");
	}

	if (device != fDevice || message->FindInt32("opcode", &opcode) != B_OK)
		return;

	switch (opcode) {
		case B_NETWORK_DEVICE_LINK_CHANGED:
		{
			int32 media;
			if (message->FindInt32("media", &media) != B_OK)
				break;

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

		case B_NETWORK_MONITOR:
			_NetworkMonitorNotification(message);
			break;

		default:
			BLooper::MessageReceived(message);
			break;
	}
}

