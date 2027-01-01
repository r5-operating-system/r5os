/*
 * Copyright 2006-2018, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Axel Dörfler, axeld@pinc-software.de
 *		Vegard Wærp, vegarwa@online.no
 *		Philippe Houdoin, <phoudoin at haiku-os dot org>
 */

/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */



#include "DHCPClient.h"

#include <Message.h>
#include <MessageRunner.h>
#include <NetworkDevice.h>
#include <NetworkInterface.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <NetworkRoster.h>
// SPDX-SnippetEnd

#include <algorithm>
#include <arpa/inet.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <syslog.h>
#include <sys/sockio.h>
#include <sys/time.h>
#include <unistd.h>

#include <Debug.h>
#include <Message.h>
#include <MessageRunner.h>
#include <Looper.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <R5Admin.h>
// SPDX-SnippetEnd

#include "NetServer.h"


// See RFC 2131 for DHCP, see RFC 1533 for BOOTP/DHCP options

#define DHCP_CLIENT_PORT	68
#define DHCP_SERVER_PORT	67

#define AS_USECS(t) (1000000 * t)

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// NetServer normally answers at once. A bounded reply wait keeps interface
// teardown from deadlocking when NetServer is itself waiting for this
// autoconfiguration looper to stop.
#define NET_SERVER_REPLY_TIMEOUT 2	// secs
// SPDX-SnippetEnd

enum message_opcode {
	BOOT_REQUEST = 1,
	BOOT_REPLY
};

enum message_option {
	OPTION_MAGIC = 0x63825363,

	// generic options
	OPTION_PAD = 0,
	OPTION_END = 255,
	OPTION_SUBNET_MASK = 1,
	OPTION_TIME_OFFSET = 2,
	OPTION_ROUTER_ADDRESS = 3,
	OPTION_DOMAIN_NAME_SERVER = 6,
	OPTION_HOST_NAME = 12,
	OPTION_DOMAIN_NAME = 15,
	OPTION_MAX_DATAGRAM_SIZE = 22,
	OPTION_INTERFACE_MTU = 26,
	OPTION_BROADCAST_ADDRESS = 28,
	OPTION_NETWORK_TIME_PROTOCOL_SERVERS = 42,
	OPTION_NETBIOS_NAME_SERVER = 44,
	OPTION_NETBIOS_SCOPE = 47,

	// DHCP specific options
	OPTION_REQUEST_IP_ADDRESS = 50,
	OPTION_ADDRESS_LEASE_TIME = 51,
	OPTION_OVERLOAD = 52,
	OPTION_MESSAGE_TYPE = 53,
	OPTION_SERVER_ADDRESS = 54,
	OPTION_REQUEST_PARAMETERS = 55,
	OPTION_ERROR_MESSAGE = 56,
	OPTION_MAX_MESSAGE_SIZE = 57,
	OPTION_RENEWAL_TIME = 58,
	OPTION_REBINDING_TIME = 59,
	OPTION_CLASS_IDENTIFIER = 60,
	OPTION_CLIENT_IDENTIFIER = 61,
};

enum message_type {
	DHCP_NONE = 0,
	DHCP_DISCOVER = 1,
	DHCP_OFFER = 2,
	DHCP_REQUEST = 3,
	DHCP_DECLINE = 4,
	DHCP_ACK = 5,
	DHCP_NACK = 6,
	DHCP_RELEASE = 7,
	DHCP_INFORM = 8
};

struct dhcp_option_cookie {
	dhcp_option_cookie()
		:
		state(0),
		file_has_options(false),
		server_name_has_options(false)
	{
	}

	const uint8* next;
	uint8	state;
	bool	file_has_options;
	bool	server_name_has_options;
};

struct dhcp_message {
	dhcp_message(message_type type);

	uint8		opcode;
	uint8		hardware_type;
	uint8		hardware_address_length;
	uint8		hop_count;
	uint32		transaction_id;
	uint16		seconds_since_start;
	uint16		flags;
	in_addr_t	client_address;
	in_addr_t	your_address;
	in_addr_t	server_address;
	in_addr_t	gateway_address;
	uint8		mac_address[16];
	uint8		server_name[64];
	uint8		file[128];
	uint32		options_magic;
	uint8		options[1260];

	size_t MinSize() const { return 576; }
	size_t Size() const;

	bool HasOptions() const;
	bool NextOption(dhcp_option_cookie& cookie, message_option& option,
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
		// SPDX-License-Identifier: MIT
		const uint8*& data, size_t& size, size_t receivedSize) const;
		// SPDX-SnippetEnd
	const uint8* FindOption(message_option which) const;
	const uint8* LastOption() const;
	message_type Type() const;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
	// SPDX-License-Identifier: MIT
	message_type Type(size_t receivedSize) const;
	// SPDX-SnippetEnd

	uint8* PrepareMessage(uint8 type);
	uint8* PutOption(uint8* options, message_option option);
	uint8* PutOption(uint8* options, message_option option, uint8 data);
	uint8* PutOption(uint8* options, message_option option, uint16 data);
	uint8* PutOption(uint8* options, message_option option, uint32 data);
	uint8* PutOption(uint8* options, message_option option, const uint8* data,
		uint32 size);
	uint8* FinishOptions(uint8* options);

	static const char* TypeToString(message_type type);
} _PACKED;

struct socket_timeout {
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	socket_timeout(int socket)
		:
		timeout(kDHCPFirstTimeout),
		tries(0)
	{
		UpdateSocket(socket);
	}
	// SPDX-SnippetEnd

	bigtime_t timeout; // in micro secs
	uint8 tries;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	bool Shift(int socket, bigtime_t stateMaxTime, dhcp_state state,
		const char* device);
	// SPDX-SnippetEnd
	void UpdateSocket(int socket) const;
};

#define DHCP_FLAG_BROADCAST		0x8000

#define ARP_HARDWARE_TYPE_ETHER	1

const uint32 kMsgLeaseTime = 'lstm';

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-License-Identifier: MIT
// T1 and T2 (options 58 and 59) are asked for too: without them the
// client falls back to 1/2 and 7/8 of the lease.
static const uint8 kRequestParameters[] = {
	OPTION_SUBNET_MASK, OPTION_ROUTER_ADDRESS,
	OPTION_DOMAIN_NAME_SERVER, OPTION_BROADCAST_ADDRESS,
	OPTION_DOMAIN_NAME, OPTION_RENEWAL_TIME, OPTION_REBINDING_TIME
};
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
// SPDX-License-Identifier: MIT
static bool
is_valid_unicast_ipv4_address(const uint8* data)
{
	in_addr_t address;
	memcpy(&address, data, sizeof(address));
	uint32 host = ntohl(address);
// SPDX-SnippetEnd

	// Reject this-net, loopback, multicast, reserved class-E, and the
	// limited broadcast address. Subnet-directed broadcasts cannot be known
	// before the offered mask is validated, but these ranges are never valid
	// hosts, gateways, or resolvers on a LAN interface.
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
	// SPDX-License-Identifier: MIT
	if ((host & 0xff000000) == 0
		|| (host & 0xff000000) == 0x7f000000
		|| (host & 0xf0000000) == 0xe0000000
		|| (host & 0xf0000000) == 0xf0000000)
		return false;
	return true;
}


static bool
is_valid_ipv4_netmask(const uint8* data)
{
	in_addr_t maskAddress;
	memcpy(&maskAddress, data, sizeof(maskAddress));
	uint32 mask = ntohl(maskAddress);
	uint32 inverse = ~mask;
	return (inverse & (inverse + 1)) == 0;
}
	// SPDX-SnippetEnd


dhcp_message::dhcp_message(message_type type)
{
	// ASSERT(this == offsetof(this, opcode));
	memset(this, 0, sizeof(*this));
	options_magic = htonl(OPTION_MAGIC);

	uint8* next = PrepareMessage(type);
	FinishOptions(next);
}


bool
dhcp_message::HasOptions() const
{
	return options_magic == htonl(OPTION_MAGIC);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
// SPDX-License-Identifier: MIT
static size_t
field_bytes_left(size_t fieldOffset, size_t fieldSize, const uint8* field,
	const uint8* next, size_t receivedSize)
{
	if (receivedSize > sizeof(dhcp_message))
		receivedSize = sizeof(dhcp_message);
	if (receivedSize <= fieldOffset)
		return 0;

	size_t available = std::min(fieldSize, receivedSize - fieldOffset);
	if (next < field || next > field + available)
		return 0;
	return available - (size_t)(next - field);
}
// SPDX-SnippetEnd


bool
dhcp_message::NextOption(dhcp_option_cookie& cookie,
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
	// SPDX-License-Identifier: MIT
	message_option& option, const uint8*& data, size_t& size,
	size_t receivedSize) const
	// SPDX-SnippetEnd
{
	if (!HasOptions())
		return false;

	if (cookie.state == 0) {
		cookie.state++;
		cookie.next = options;
	}

	uint32 bytesLeft = 0;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Whether this walk stopped at OPTION_END. Then cookie.next stays on
	// it, so LastOption() and Size() send the header plus the options up
	// to and including END, as in Haiku. A local flag instead of the
	// caller's option, which is not set when the options are empty.
	bool foundEnd = false;
	// SPDX-SnippetEnd

	switch (cookie.state) {
		case 1:
			// options from "options"
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
			// SPDX-License-Identifier: MIT
			bytesLeft = field_bytes_left(offsetof(dhcp_message, options),
				sizeof(options), options, cookie.next, receivedSize);
			// SPDX-SnippetEnd
			break;

		case 2:
			// options from "file"
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
			// SPDX-License-Identifier: MIT
			bytesLeft = field_bytes_left(offsetof(dhcp_message, file),
				sizeof(file), file, cookie.next, receivedSize);
			// SPDX-SnippetEnd
			break;

		case 3:
			// options from "server_name"
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
			// SPDX-License-Identifier: MIT
			bytesLeft = field_bytes_left(offsetof(dhcp_message, server_name),
				sizeof(server_name), server_name, cookie.next, receivedSize);
			// SPDX-SnippetEnd
			break;
	}

	while (true) {
		if (bytesLeft == 0) {
			cookie.state++;

			// handle option overload in file and/or server_name fields.
			switch (cookie.state) {
				case 2:
					// options from "file" field
					if (cookie.file_has_options) {
						// SPDX-SnippetBegin
						// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
						// SPDX-License-Identifier: MIT
						bytesLeft = field_bytes_left(offsetof(dhcp_message, file),
							sizeof(file), file, file, receivedSize);
						// SPDX-SnippetEnd
						cookie.next = file;
					}
					break;

				case 3:
					// options from "server_name" field
					if (cookie.server_name_has_options) {
						// SPDX-SnippetBegin
						// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
						// SPDX-License-Identifier: MIT
						bytesLeft = field_bytes_left(offsetof(dhcp_message, server_name),
							sizeof(server_name), server_name, server_name, receivedSize);
						// SPDX-SnippetEnd
						cookie.next = server_name;
					}
					break;

				default:
					// no more place to look for options
					// if last option is not OPTION_END,
					// there is no space left for other option!
					// SPDX-SnippetBegin
					// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
					// SPDX-License-Identifier: MIT
					if (!foundEnd)
						cookie.next = NULL;
					// SPDX-SnippetEnd
					return false;
			}

			if (bytesLeft == 0) {
				// no options in this state, try next one
				continue;
			}
		}

		option = (message_option)cookie.next[0];
		if (option == OPTION_END) {
			bytesLeft = 0;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			foundEnd = true;
			// SPDX-SnippetEnd
			continue;
		} else if (option == OPTION_PAD) {
			bytesLeft--;
			cookie.next++;
			continue;
		}

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
		// SPDX-License-Identifier: MIT
		if (bytesLeft < 2)
			return false;
		// SPDX-SnippetEnd

		size = cookie.next[1];
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
		// SPDX-License-Identifier: MIT
		if (size > bytesLeft - 2)
			return false;
		// SPDX-SnippetEnd

		data = &cookie.next[2];
		cookie.next += 2 + size;
		bytesLeft -= 2 + size;

		if (option == OPTION_OVERLOAD) {
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
			// SPDX-License-Identifier: MIT
			if (size != 1)
				return false;
			// SPDX-SnippetEnd
			cookie.file_has_options = data[0] & 1;
			cookie.server_name_has_options = data[0] & 2;
			continue;
		}

		return true;
	}
}


const uint8*
dhcp_message::FindOption(message_option which) const
{
	dhcp_option_cookie cookie;
	message_option option;
	const uint8* data;
	size_t size;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
		// SPDX-License-Identifier: MIT
		while (NextOption(cookie, option, data, size, sizeof(dhcp_message))) {
		// SPDX-SnippetEnd
		// iterate through all options
		if (option == which)
			return data;
	}

	return NULL;
}


const uint8*
dhcp_message::LastOption() const
{
	dhcp_option_cookie cookie;
	message_option option;
	const uint8* data;
	size_t size;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
		// SPDX-License-Identifier: MIT
		while (NextOption(cookie, option, data, size, sizeof(dhcp_message))) {
		// SPDX-SnippetEnd
		// iterate through all options
	}

	return cookie.next;
}


message_type
dhcp_message::Type() const
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
	// SPDX-License-Identifier: MIT
	return Type(sizeof(dhcp_message));
}


message_type
dhcp_message::Type(size_t receivedSize) const
{
	dhcp_option_cookie cookie;
	message_option option;
	const uint8* data;
	size_t size;
	while (NextOption(cookie, option, data, size, receivedSize)) {
		if (option == OPTION_MESSAGE_TYPE) {
			if (size != 1)
				return DHCP_NONE;
	// SPDX-SnippetEnd
			return (message_type)data[0];
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
		// SPDX-License-Identifier: MIT
		}
	}
		// SPDX-SnippetEnd

	return DHCP_NONE;
}

size_t
dhcp_message::Size() const
{
	const uint8* last = LastOption();

	if (last < options) {
		// if last option is stored above "options" field, it means
		// the whole options field and message is already filled...
		return sizeof(dhcp_message);
	}

	return sizeof(dhcp_message) - sizeof(options) + last + 1 - options;
}


uint8*
dhcp_message::PrepareMessage(uint8 type)
{
	uint8* next = options;
	next = PutOption(next, OPTION_MESSAGE_TYPE, type);
	next = PutOption(next, OPTION_MAX_MESSAGE_SIZE,
		(uint16)htons(sizeof(dhcp_message)));
	return next;
}


uint8*
dhcp_message::PutOption(uint8* options, message_option option)
{
	options[0] = option;
	return options + 1;
}


uint8*
dhcp_message::PutOption(uint8* options, message_option option, uint8 data)
{
	return PutOption(options, option, &data, 1);
}


uint8*
dhcp_message::PutOption(uint8* options, message_option option, uint16 data)
{
	return PutOption(options, option, (uint8*)&data, sizeof(data));
}


uint8*
dhcp_message::PutOption(uint8* options, message_option option, uint32 data)
{
	return PutOption(options, option, (uint8*)&data, sizeof(data));
}


uint8*
dhcp_message::PutOption(uint8* options, message_option option,
	const uint8* data, uint32 size)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
	// SPDX-License-Identifier: MIT
	if (options == NULL || size > 255)
		return NULL;

	uintptr_t end = reinterpret_cast<uintptr_t>(this->options + sizeof(this->options));
	uintptr_t current = reinterpret_cast<uintptr_t>(options);
	uintptr_t needed = 3 + size;
		// option header, payload, and space for OPTION_END
	if (current < reinterpret_cast<uintptr_t>(this->options)
		|| current > end || needed > end - current) {
		return NULL;
	}
	// SPDX-SnippetEnd

	options[0] = option;
	options[1] = size;
	memcpy(&options[2], data, size);

	return options + 2 + size;
}


uint8*
dhcp_message::FinishOptions(uint8* options)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
	// SPDX-License-Identifier: MIT
	if (options == NULL)
		return NULL;
	// SPDX-SnippetEnd
	return PutOption(options, OPTION_END);
}


/*static*/ const char*
dhcp_message::TypeToString(message_type type)
{
	switch (type) {
#define CASE(x) case x: return #x;
		CASE(DHCP_NONE)
		CASE(DHCP_DISCOVER)
		CASE(DHCP_OFFER)
		CASE(DHCP_REQUEST)
		CASE(DHCP_DECLINE)
		CASE(DHCP_ACK)
		CASE(DHCP_NACK)
		CASE(DHCP_RELEASE)
		CASE(DHCP_INFORM)
#undef CASE
	}

	return "<unknown>";
}


void
socket_timeout::UpdateSocket(int socket) const
{
	struct timeval value;
	value.tv_sec = timeout / 1000000;
	value.tv_usec = timeout % 1000000;
	setsockopt(socket, SOL_SOCKET, SO_RCVTIMEO, &value, sizeof(value));
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
bool
socket_timeout::Shift(int socket, bigtime_t stateMaxTime, dhcp_state state,
	const char* device)
{
	if (tries == UINT8_MAX)
		return false;

	tries++;

	// _TimeoutShift() has checked that the time is not up.
	timeout = dhcp_next_timeout(timeout, tries, state,
		std::max(stateMaxTime - system_time(), (bigtime_t)0));

	syslog(LOG_DEBUG, "%s: Timeout shift: %" B_PRIdTIME " msecs (try %" B_PRIu8 ")\n",
		device, timeout / 1000, tries);

	UpdateSocket(socket);
	return true;
}
// SPDX-SnippetEnd


//	#pragma mark -


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
// SPDX-License-Identifier: MIT
static void
replace_string_field(BMessage& target, BMessage& source, const char* name)
{
	if (!source.HasString(name))
		return;

	target.RemoveName(name);
	const char* value = NULL;
	for (int32 index = 0; source.FindString(name, index, &value) == B_OK;
		index++) {
		target.AddString(name, value);
	}
}


static void
replace_int32_field(BMessage& target, BMessage& source, const char* name)
{
	if (!source.HasInt32(name))
		return;

	int32 value;
	if (source.FindInt32(name, &value) != B_OK)
		return;
	target.RemoveName(name);
	target.AddInt32(name, value);
}
// SPDX-SnippetEnd


DHCPClient::DHCPClient(BMessenger target, const char* device)
	:
	AutoconfigClient("dhcp", target, device),
	fConfiguration(kMsgConfigureInterface),
	fResolverConfiguration(kMsgConfigureResolver),
	fRunner(NULL),
	fNegotiateThread(-1),
	fAssignedAddress(0),
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
	// SPDX-License-Identifier: MIT
	fLeaseInstalled(false),
	// SPDX-SnippetEnd
	fServer(AF_INET, NULL, DHCP_SERVER_PORT, B_UNCONFIGURED_ADDRESS_FAMILIES),
	fStartTime(0),
	fRequestTime(0),
	fRenewalTime(0),
	fRebindingTime(0),
	fLeaseTime(0),
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
	// SPDX-License-Identifier: MIT
	fRenewalDuration(0),
	fRebindingDuration(0),
	fLeaseDuration(0)
	// SPDX-SnippetEnd
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
	// SPDX-License-Identifier: MIT
	if (getentropy(&fTransactionID, sizeof(fTransactionID)) != 0)
		fTransactionID = (uint32)system_time() ^ ((uint32)getpid() << 16);
	// SPDX-SnippetEnd

	BNetworkAddress link;
	BNetworkInterface interface(device);
	fStatus = interface.GetHardwareAddress(link);
	if (fStatus != B_OK)
		return;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The same check NetServer makes before it uses the MAC: a link address
	// of another length would copy the wrong bytes into the DHCP request.
	if (link.LinkLevelAddressLength() != sizeof(fMAC)) {
		fStatus = B_BAD_VALUE;
		return;
	}
	// SPDX-SnippetEnd

	memcpy(fMAC, link.LinkLevelAddress(), sizeof(fMAC));

	if ((interface.Flags() & IFF_AUTO_CONFIGURED) != 0) {
		// Check for interface previous auto-configured address, if any.
		BNetworkInterfaceAddress interfaceAddress;
		int index = interface.FindFirstAddress(AF_INET);
		if (index >= 0
			&& interface.GetAddressAt(index, interfaceAddress) == B_OK) {
			BNetworkAddress address = interfaceAddress.Address();
			const sockaddr_in& addr = (sockaddr_in&)address.SockAddr();
			fAssignedAddress = addr.sin_addr.s_addr;

			if ((ntohl(fAssignedAddress) & IN_CLASSB_NET) == 0xa9fe0000) {
				// previous auto-configured address is a link-local one:
				// there is no point asking a DHCP server to renew such
				// server-less assigned address...
				fAssignedAddress = 0;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
			// SPDX-License-Identifier: MIT
			} else if (fAssignedAddress != 0) {
				fLeaseInstalled = true;
			}
			// SPDX-SnippetEnd
		}
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
// SPDX-License-Identifier: MIT
void
DHCPClient::_RemoveLease()
{
	if (!fLeaseInstalled || fAssignedAddress == 0)
		return;

	BNetworkInterface interface(Device());
	BNetworkAddress address(fAssignedAddress, 0);
	status_t removed = interface.RemoveAddress(address);
	if (removed != B_OK) {
		syslog(LOG_DEBUG, "%s: removing DHCP address %s failed: %s\n",
			Device(), _AddressToString(fAssignedAddress).String(),
			strerror(removed));
	}

	// A restart can leave the lease on the interface without the original
	// configuration message, so do not depend on remembering the gateway.
	// A lease without a gateway simply has no default route to remove.
	status_t routeRemoved = interface.RemoveDefaultRoute(AF_INET);
	if (routeRemoved != B_OK) {
		syslog(LOG_DEBUG, "%s: removing DHCP default route failed: %s\n",
			Device(), strerror(routeRemoved));
	}

	if (removed == B_OK) {
		syslog(LOG_INFO, "%s: DHCP address %s removed\n", Device(),
			_AddressToString(fAssignedAddress).String());
	}
	fAssignedAddress = 0;
	fLeaseInstalled = false;
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Removing the address removes the interface's only IPv4 entry. A
	// unicast DHCP offer is then not for this interface: ipv4_receive_data()
	// asks is_local_link_address() for an unconfigured IPv4 entry, finds
	// none and drops the offer, so the next join never gets an address.
	// Put back the empty entry the interface had when it was added.
	if (removed == B_OK && interface.Exists()
		&& interface.FindFirstAddress(AF_INET) < 0) {
		status_t restored = BNetworkRoster::Default().AddInterface(interface);
		syslog(restored == B_OK ? LOG_INFO : LOG_ERR,
			"%s: empty IPv4 entry for the next lease: %s\n", Device(),
			strerror(restored));
	}
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
// SPDX-License-Identifier: MIT
}


void
DHCPClient::_FailNegotiation()
{
	if (fNegotiateThread == -1)
		return;

	// A renewal or rebind that reaches the end of the valid lifetime
	// leaves no grace period: the expired lease and its route must not
	// stay behind when the link-local fallback is configured.
	if (fLeaseTime != 0 && system_time() >= fLeaseTime)
		_RemoveLease();

	// Keep looking for a DHCP server. The looper may configure a
	// link-local address meanwhile; a later lease replaces it.
	_RestartLease(system_time() + kDHCPFailedRetryDelay);
	Looper()->PostMessage(kMsgAutoConfigureFailed, Looper(), this);
}


status_t
DHCPClient::_SendNetServerMessage(BMessage& message, BMessage& reply)
{
	// NetServer may be waiting for this looper while it answers. Do not
	// hold the looper lock across the synchronous reply; the timeout stays
	// as a backstop for a net_server that is busy elsewhere.
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// net_server takes network changes only from its own team (audit P9).
	r5_admin_mark_local(&message);
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
	// SPDX-License-Identifier: MIT
	UnlockLooper();
	status_t status = Target().SendMessage(&message, &reply,
		AS_USECS(NET_SERVER_REPLY_TIMEOUT),
		AS_USECS(NET_SERVER_REPLY_TIMEOUT));
	LockLooper();

	if (fNegotiateThread == -1)
		return B_CANCELED;
	return status;
}
// SPDX-SnippetEnd


DHCPClient::~DHCPClient()
{
	thread_id thread = fNegotiateThread;
	if (thread != -1) {
		fNegotiateThread = -1;
		suspend_thread(thread);
		resume_thread(thread);

		UnlockLooper();
		wait_for_thread(thread, NULL);
		LockLooper();
	}

	delete fRunner;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
	// SPDX-License-Identifier: MIT
	if (fStatus == B_OK) {
		int socket = ::socket(AF_INET, SOCK_DGRAM, 0);
		if (socket >= 0) {
			// release lease

			dhcp_message release(DHCP_RELEASE);
			_PrepareMessage(release, BOUND);

			_SendMessage(socket, release, fServer);
			close(socket);
		}
	}

	// A released lease must not stay on the interface. This also covers a
	// lease whose renewal failed and a device removed while it was in use.
	_RemoveLease();
	// SPDX-SnippetEnd
}


status_t
DHCPClient::Start()
{
	if (fNegotiateThread != -1)
		return EINPROGRESS;

	fNegotiateThread = spawn_thread(_NegotiatorThread, "DHCP negotiator",
		B_NORMAL_PRIORITY, this);
	return resume_thread(fNegotiateThread);
}


status_t
DHCPClient::_NegotiatorThread(void* data)
{
	openlog_thread("DHCP", 0, LOG_DAEMON);

	DHCPClient* client = (DHCPClient*)data;
	client->LockLooper();
	client->fStatus = client->_Negotiate();
	syslog(LOG_DEBUG, "%s: DHCP status = %s\n", client->Device(), strerror(client->fStatus));
	client->fNegotiateThread = -1;
	client->UnlockLooper();

	closelog_thread();
	return B_OK;
}


status_t
DHCPClient::_Negotiate()
{
	dhcp_state state = _CurrentState();
	if (state == BOUND)
		return B_OK;

	fStartTime = system_time();
	fTransactionID++;

	char hostName[MAXHOSTNAMELEN];
	if (gethostname(hostName, MAXHOSTNAMELEN) == 0)
		fHostName.SetTo(hostName, MAXHOSTNAMELEN);
	else
		fHostName.Truncate(0);

	int socket = ::socket(AF_INET, SOCK_DGRAM, 0);
	if (socket < 0)
		return errno;

	// Enable reusing the port. This is needed in case there is more
	// than 1 interface that needs to be configured. Note that the only reason
	// this works is because there is code below to bind to a specific
	// interface.
	int option = 1;
	setsockopt(socket, SOL_SOCKET, SO_REUSEPORT, &option, sizeof(option));

	BNetworkAddress local;
	local.SetToWildcard(AF_INET, DHCP_CLIENT_PORT);

	option = 1;
	setsockopt(socket, SOL_SOCKET, SO_BROADCAST, &option, sizeof(option));

	if (bind(socket, local, local.Length()) < 0) {
		close(socket);
		return errno;
	}

	status_t status = B_OK;
	while (state != BOUND && fNegotiateThread != -1) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// _TimeoutShift() moves a timed-out SELECTING back to INIT, so the
		// state alone never shows that a whole DISCOVER round went
		// unanswered, and the loop would run forever. Remember where the
		// transition started instead.
		dhcp_state previous = state;
		status = _StateTransition(socket, state);
		if (status != B_OK && (previous == INIT || state == SELECTING
				|| state == REBOOTING))
			break;
		// SPDX-SnippetEnd
	}

	close(socket);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
	// SPDX-License-Identifier: MIT
	if (status == B_OK) {
		if (fLeaseDuration == 0)
			fLeaseDuration = 60 * 1000000LL;
		if (fRenewalDuration == 0 || fRenewalDuration >= fLeaseDuration)
			fRenewalDuration = fLeaseDuration / 2;
		if (fRebindingDuration == 0 || fRebindingDuration <= fRenewalDuration
			|| fRebindingDuration >= fLeaseDuration) {
			fRebindingDuration = fLeaseDuration * 7 / 8;
		}

		fLeaseTime = fRequestTime + fLeaseDuration;
		fRenewalTime = fRequestTime + fRenewalDuration;
		fRebindingTime = fRequestTime + fRebindingDuration;
	// SPDX-SnippetEnd
		_RestartLease(fRenewalTime);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
	// SPDX-License-Identifier: MIT
	}
	// SPDX-SnippetEnd

	fStatus = status;
	if (status != B_OK) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
		// SPDX-License-Identifier: MIT
		_FailNegotiation();
		// SPDX-SnippetEnd
		return status;
	}

	// configure interface
	BMessage reply;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
	// SPDX-License-Identifier: MIT
	// Mark the lease before the synchronous send. NetServer can still apply
	// it after a reply timeout, and teardown must not lose track of it.
	fLeaseInstalled = true;
	status = _SendNetServerMessage(fConfiguration, reply);
	if (status == B_OK) {
		int32 configureStatus = B_ERROR;
		if (reply.FindInt32("status", &configureStatus) == B_OK)
			status = (status_t)configureStatus;
		else
			status = B_ERROR;
	}
	if (status != B_OK) {
		_FailNegotiation();
		return status;
	}
	// SPDX-SnippetEnd

	// configure resolver
	reply.MakeEmpty();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
	// SPDX-License-Identifier: MIT
	fResolverConfiguration.RemoveName("device");
	// SPDX-SnippetEnd
	fResolverConfiguration.AddString("device", Device());
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
	// SPDX-License-Identifier: MIT
	status = _SendNetServerMessage(fResolverConfiguration, reply);
	if (status == B_OK) {
		int32 resolverStatus = B_ERROR;
		if (reply.FindInt32("status", &resolverStatus) == B_OK)
			status = (status_t)resolverStatus;
		else
			status = B_ERROR;
	}
	if (status != B_OK) {
		_FailNegotiation();
		return status;
	}
	// SPDX-SnippetEnd
	return status;
}


status_t
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
// SPDX-License-Identifier: MIT
DHCPClient::_GotMessage(dhcp_state& state, dhcp_message* message,
	size_t receivedSize)
{
	message_type type = message->Type(receivedSize);
// SPDX-SnippetEnd
	switch (state) {
		case SELECTING:
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
			// SPDX-License-Identifier: MIT
			if (type == DHCP_OFFER) {
			// SPDX-SnippetEnd
				state = REQUESTING;

				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
				// SPDX-License-Identifier: MIT
				if (!is_valid_unicast_ipv4_address(
						reinterpret_cast<const uint8*>(&message->your_address)))
					return B_BAD_VALUE;
				// SPDX-SnippetEnd

				fAssignedAddress = message->your_address;
				syslog(LOG_INFO, "  your_address: %s\n",
						_AddressToString(fAssignedAddress).String());

				fConfiguration.MakeEmpty();
				fConfiguration.AddString("device", Device());
				fConfiguration.AddBool("auto_configured", true);

				BMessage address;
				address.AddString("family", "inet");
				address.AddString("address", _AddressToString(fAssignedAddress));
				fResolverConfiguration.MakeEmpty();
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
				// SPDX-License-Identifier: MIT
				_ParseOptions(*message, address, fResolverConfiguration,
					receivedSize);
				// SPDX-SnippetEnd

				fConfiguration.AddMessage("address", &address);
				return B_OK;
			}

			return B_BAD_VALUE;

		case REBOOTING:
		case REBINDING:
		case RENEWING:
		case REQUESTING:
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
			// SPDX-License-Identifier: MIT
			if (type == DHCP_ACK) {
				if (message->your_address != fAssignedAddress)
					return B_BAD_VALUE;

				// Parse the ACK into separate messages first. A repeated
				// option replaces the old lease's value, while an omitted
				// option keeps the value from the original offer. This also
				// avoids duplicate BMessage fields on every renewal.
				BMessage ackAddress;
				BMessage ackResolver(kMsgConfigureResolver);
				_ParseOptions(*message, ackAddress, ackResolver,
					receivedSize);
			// SPDX-SnippetEnd

				BMessage address;
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
				// SPDX-License-Identifier: MIT
				if (fConfiguration.FindMessage("address", &address) != B_OK) {
					address.AddString("family", "inet");
					address.AddString("address",
						_AddressToString(fAssignedAddress));
				}
				replace_string_field(address, ackAddress, "mask");
				replace_string_field(address, ackAddress, "gateway");
				replace_string_field(address, ackAddress, "broadcast");
				fConfiguration.RemoveName("address");
				fConfiguration.AddMessage("address", &address);

				replace_string_field(fResolverConfiguration, ackResolver,
					"nameserver");
				replace_int32_field(fResolverConfiguration, ackResolver,
					"nameserver_count");
				replace_string_field(fResolverConfiguration, ackResolver,
					"domain");
				// SPDX-SnippetEnd

				// our address request has been acknowledged
				state = BOUND;

				return B_OK;
			}

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
			// SPDX-License-Identifier: MIT
			if (type == DHCP_NACK) {
			// SPDX-SnippetEnd
				// server reject our request on previous assigned address
				// back to square one...
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
				// SPDX-License-Identifier: MIT
				_RemoveLease();
				// SPDX-SnippetEnd
				fAssignedAddress = 0;
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
				// SPDX-License-Identifier: MIT
				fLeaseDuration = 0;
				fRenewalDuration = 0;
				fRebindingDuration = 0;
				// SPDX-SnippetEnd
				state = INIT;
				return B_OK;
			}

		default:
			return B_BAD_VALUE;
	}
}


status_t
DHCPClient::_StateTransition(int socket, dhcp_state& state)
{
	if (state == INIT) {
		// The local interface does not have an address yet, bind the socket
		// to the device directly.
		BNetworkDevice device(Device());
		int index = device.Index();

		setsockopt(socket, SOL_SOCKET, SO_BINDTODEVICE, &index, sizeof(int));
	}

	BNetworkAddress broadcast;
	broadcast.SetToBroadcast(AF_INET, DHCP_SERVER_PORT);

	socket_timeout timeout(socket);

	dhcp_message discover(DHCP_DISCOVER);
	_PrepareMessage(discover, state);

	dhcp_message request(DHCP_REQUEST);
	_PrepareMessage(request, state);

	bool skipRequest = false;
	dhcp_state originalState = state;
	fRequestTime = system_time();
	while (true) {
		if (!skipRequest) {
			_SendMessage(socket, originalState == INIT ? discover : request,
				originalState == RENEWING ? fServer : broadcast);

			if (originalState == INIT)
				state = SELECTING;
			else if (originalState == INIT_REBOOT)
				state = REBOOTING;
		}

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
		// SPDX-License-Identifier: MIT
		char buffer[2048] = {};
		// SPDX-SnippetEnd
		struct sockaddr_in from;
		socklen_t fromLength = sizeof(from);

		UnlockLooper();
		ssize_t bytesReceived = recvfrom(socket, buffer, sizeof(buffer),
			0, (struct sockaddr*)&from, &fromLength);
		LockLooper();

		if (bytesReceived < 0 && errno == B_TIMED_OUT) {
			// depending on the state, we'll just try again
			if (!_TimeoutShift(socket, state, timeout))
				return B_TIMED_OUT;
			skipRequest = false;
			continue;
		} else if (bytesReceived < 0)
			return errno;

		skipRequest = true;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
		// SPDX-License-Identifier: MIT
		if (static_cast<size_t>(bytesReceived) < offsetof(dhcp_message, options))
			continue;
		// SPDX-SnippetEnd

		dhcp_message* message = (dhcp_message*)buffer;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
		// SPDX-License-Identifier: MIT
		if (message->opcode != BOOT_REPLY
			|| message->hardware_type != ARP_HARDWARE_TYPE_ETHER
			|| message->hardware_address_length != discover.hardware_address_length)
			continue;
		// SPDX-SnippetEnd
		if (message->transaction_id != htonl(fTransactionID)
			|| !message->HasOptions()
			|| memcmp(message->mac_address, discover.mac_address,
				discover.hardware_address_length)) {
			// this message is not for us
			syslog(LOG_DEBUG, "%s: Ignoring %s not for us from %s\n",
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
			// SPDX-License-Identifier: MIT
			Device(), dhcp_message::TypeToString(message->Type(bytesReceived)),
			// SPDX-SnippetEnd
				_AddressToString(from.sin_addr.s_addr).String());
			continue;
		}

		syslog(LOG_DEBUG, "%s: Received %s from %s\n",
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
			// SPDX-License-Identifier: MIT
			Device(), dhcp_message::TypeToString(message->Type(bytesReceived)),
			// SPDX-SnippetEnd
			_AddressToString(from.sin_addr.s_addr).String());

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
		// SPDX-License-Identifier: MIT
		if (_GotMessage(state, message, (size_t)bytesReceived) == B_OK)
		// SPDX-SnippetEnd
			break;
	}

	return B_OK;
}


void
DHCPClient::_RestartLease(bigtime_t leaseTime)
{
	if (leaseTime == 0)
		return;

	BMessage lease(kMsgLeaseTime);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
	// SPDX-License-Identifier: MIT
	delete fRunner;
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fRunner = NULL;
	bigtime_t delay = leaseTime - system_time();
	// Negotiation can outlast a short renewal. A negative interval is not
	// a delay; renew on the next turn of the looper instead.
	if (delay < 1000)
		delay = 1000;
	fRunner = new BMessageRunner(this, &lease, delay, 1);
	// SPDX-SnippetEnd
}


void
DHCPClient::_ParseOptions(dhcp_message& message, BMessage& address,
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
	// SPDX-License-Identifier: MIT
	BMessage& resolverConfiguration, size_t receivedSize)
	// SPDX-SnippetEnd
{
	dhcp_option_cookie cookie;
	message_option option;
	const uint8* data;
	size_t size;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
	// SPDX-License-Identifier: MIT
	while (message.NextOption(cookie, option, data, size, receivedSize)) {
	// SPDX-SnippetEnd
		// iterate through all options
		switch (option) {
			case OPTION_ROUTER_ADDRESS:
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
				// SPDX-License-Identifier: MIT
				if (size < 4 || size % 4 != 0
					|| !is_valid_unicast_ipv4_address(data))
					break;
				// SPDX-SnippetEnd
				syslog(LOG_DEBUG, "  gateway: %s\n",
					_AddressToString(data).String());
				address.AddString("gateway", _AddressToString(data));
				break;
			case OPTION_SUBNET_MASK:
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
				// SPDX-License-Identifier: MIT
				if (size != 4 || !is_valid_ipv4_netmask(data))
					break;
				// SPDX-SnippetEnd
				syslog(LOG_DEBUG, "  subnet: %s\n",
					_AddressToString(data).String());
				address.AddString("mask", _AddressToString(data));
				break;
			case OPTION_BROADCAST_ADDRESS:
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
				// SPDX-License-Identifier: MIT
				if (size != 4)
					break;
				// SPDX-SnippetEnd
				syslog(LOG_DEBUG, "  broadcast: %s\n",
					_AddressToString(data).String());
				address.AddString("broadcast", _AddressToString(data));
				break;
			case OPTION_DOMAIN_NAME_SERVER:
			{
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
				// SPDX-License-Identifier: MIT
				if (size == 0 || size % 4 != 0)
					break;
				int32 nameserverCount = 0;
				// SPDX-SnippetEnd
				for (uint32 i = 0; i < size / 4; i++) {
					// SPDX-SnippetBegin
					// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
					// SPDX-License-Identifier: MIT
					if (!is_valid_unicast_ipv4_address(&data[i * 4])) {
						syslog(LOG_INFO, "  invalid nameserver[%d] ignored\n", i);
						continue;
					}
					// SPDX-SnippetEnd
					syslog(LOG_DEBUG, "  nameserver[%d]: %s\n", i,
						_AddressToString(&data[i * 4]).String());
					resolverConfiguration.AddString("nameserver",
						_AddressToString(&data[i * 4]).String());
					// SPDX-SnippetBegin
					// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
					// SPDX-License-Identifier: MIT
					nameserverCount++;
				}
				if (nameserverCount > 0) {
					resolverConfiguration.AddInt32("nameserver_count",
						nameserverCount);
					// SPDX-SnippetEnd
				}
				break;
			}
			case OPTION_SERVER_ADDRESS:
			{
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
				// SPDX-License-Identifier: MIT
				if (size != 4)
					break;
				// SPDX-SnippetEnd
				syslog(LOG_DEBUG, "  server: %s\n",
					_AddressToString(data).String());
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
				// SPDX-License-Identifier: MIT
				in_addr_t serverAddress;
				memcpy(&serverAddress, data, sizeof(serverAddress));
				status_t status = fServer.SetAddress(serverAddress);
				// SPDX-SnippetEnd
				if (status != B_OK) {
					syslog(LOG_ERR, "   BNetworkAddress::SetAddress failed with %s!\n",
						strerror(status));
					fServer.Unset();
				}
				break;
			}

			case OPTION_ADDRESS_LEASE_TIME:
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
			// SPDX-License-Identifier: MIT
			{
				if (size != 4)
					break;
				uint32 lease;
				memcpy(&lease, data, sizeof(lease));
				lease = ntohl(lease);
				if (lease == 0)
					lease = 60;
				syslog(LOG_DEBUG, "  lease time: %lu seconds\n", lease);
				fLeaseDuration = (bigtime_t)lease * 1000000LL;
				break;
			}
			// SPDX-SnippetEnd
			case OPTION_RENEWAL_TIME:
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
			// SPDX-License-Identifier: MIT
			{
				if (size != 4)
					break;
				uint32 renewal;
				memcpy(&renewal, data, sizeof(renewal));
				renewal = ntohl(renewal);
				syslog(LOG_DEBUG, "  renewal time: %lu seconds\n", renewal);
				fRenewalDuration = (bigtime_t)renewal * 1000000LL;
				break;
			}
			// SPDX-SnippetEnd
			case OPTION_REBINDING_TIME:
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
			// SPDX-License-Identifier: MIT
			{
				if (size != 4)
					break;
				uint32 rebinding;
				memcpy(&rebinding, data, sizeof(rebinding));
				rebinding = ntohl(rebinding);
				syslog(LOG_DEBUG, "  rebinding time: %lu seconds\n", rebinding);
				fRebindingDuration = (bigtime_t)rebinding * 1000000LL;
				break;
			}
			// SPDX-SnippetEnd

			case OPTION_HOST_NAME:
				syslog(LOG_DEBUG, "  host name: \"%.*s\"\n", (int)size,
					(const char*)data);
				break;

			case OPTION_DOMAIN_NAME:
			{
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 jmgasper
				// SPDX-License-Identifier: MIT
				// not NUL terminated: strlcpy() read on past the option
				char domain[256];
				size_t length = min_c(size, sizeof(domain) - 1);
				memcpy(domain, data, length);
				domain[length] = '\0';
				// SPDX-SnippetEnd

				syslog(LOG_DEBUG, "  domain name: \"%s\"\n", domain);

				resolverConfiguration.AddString("domain", domain);
				break;
			}

			case OPTION_MESSAGE_TYPE:
				break;

			case OPTION_ERROR_MESSAGE:
				syslog(LOG_INFO, "  error message: \"%.*s\"\n", (int)size,
					(const char*)data);
				break;

			default:
				syslog(LOG_DEBUG, "  UNKNOWN OPTION %" B_PRIu32 " (0x%" B_PRIx32 ")\n",
					(uint32)option, (uint32)option);
				break;
		}
	}
}


void
DHCPClient::_PrepareMessage(dhcp_message& message, dhcp_state state)
{
	message.opcode = BOOT_REQUEST;
	message.hardware_type = ARP_HARDWARE_TYPE_ETHER;
	message.hardware_address_length = 6;
	message.transaction_id = htonl(fTransactionID);
	message.seconds_since_start = htons(min_c((system_time() - fStartTime)
		/ 1000000LL, 65535));
	memcpy(message.mac_address, fMAC, 6);

	message_type type = message.Type();

	uint8 *next = message.PrepareMessage(type);

	switch (type) {
		case DHCP_DISCOVER:
			next = message.PutOption(next, OPTION_REQUEST_PARAMETERS,
				kRequestParameters, sizeof(kRequestParameters));

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
			// SPDX-License-Identifier: MIT
			if (fHostName.Length() > 0 && fHostName.Length() <= 255) {
			// SPDX-SnippetEnd
				next = message.PutOption(next, OPTION_HOST_NAME,
					reinterpret_cast<const uint8*>(fHostName.String()),
					fHostName.Length());
			}
			break;

		case DHCP_REQUEST:
			next = message.PutOption(next, OPTION_REQUEST_PARAMETERS,
				kRequestParameters, sizeof(kRequestParameters));

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
			// SPDX-License-Identifier: MIT
			if (fHostName.Length() > 0 && fHostName.Length() <= 255) {
			// SPDX-SnippetEnd
				next = message.PutOption(next, OPTION_HOST_NAME,
					reinterpret_cast<const uint8*>(fHostName.String()),
					fHostName.Length());
			}

			if (state == REQUESTING) {
				const sockaddr_in& server = (sockaddr_in&)fServer.SockAddr();
				next = message.PutOption(next, OPTION_SERVER_ADDRESS,
					(uint32)server.sin_addr.s_addr);
			}

			if (state == INIT || state == INIT_REBOOT
				|| state == REQUESTING) {
				next = message.PutOption(next, OPTION_REQUEST_IP_ADDRESS,
					(uint32)fAssignedAddress);
			} else
				message.client_address = fAssignedAddress;
			break;

		case DHCP_RELEASE: {
			const sockaddr_in& server = (sockaddr_in&)fServer.SockAddr();
			next = message.PutOption(next, OPTION_SERVER_ADDRESS,
				(uint32)server.sin_addr.s_addr);

			message.client_address = fAssignedAddress;
			break;
		}

		default:
			break;
	}

	message.FinishOptions(next);
}


bool
DHCPClient::_TimeoutShift(int socket, dhcp_state& state,
	socket_timeout& timeout)
{
	bigtime_t stateMaxTime = -1;

	// Compute the date at which we must consider the DHCP negociation failed.
	// This varies depending on the current state. In renewing and rebinding
	// states, it is based on the lease expiration.
	// We can stay for up to 1 minute in the selecting and requesting states
	// (these correspond to sending DHCP_DISCOVER and DHCP_REQUEST,
	// respectively).
	// All other states time out immediately after a single try.
	// If this timeout expires, the DHCP negociation is aborted and starts
	// over. As long as the timeout is not expired, we repeat the message with
	// increasing delays (the delay is computed in timeout.shift below, and is
	// at most equal to the timeout, but usually much shorter).
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (state == RENEWING)
		stateMaxTime = fRebindingTime;
	else if (state == REBINDING)
		stateMaxTime = fLeaseTime;
	else if (state == SELECTING || state == REQUESTING)
		stateMaxTime = fRequestTime + kDHCPMaxTimeout;
	// SPDX-SnippetEnd

	if (system_time() > stateMaxTime) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		state = dhcp_state_after_timeout(state);
		// SPDX-SnippetEnd
		return false;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	return timeout.Shift(socket, stateMaxTime, state, Device());
	// SPDX-SnippetEnd
}


/*static*/ BString
DHCPClient::_AddressToString(const uint8* data)
{
	BString target = inet_ntoa(*(in_addr*)data);
	return target;
}


/*static*/ BString
DHCPClient::_AddressToString(in_addr_t address)
{
	BString target = inet_ntoa(*(in_addr*)&address);
	return target;
}


status_t
DHCPClient::_SendMessage(int socket, dhcp_message& message,
	const BNetworkAddress& address) const
{
	message_type type = message.Type();
	BString text;
	text << dhcp_message::TypeToString(type);

	const uint8* requestAddress = message.FindOption(OPTION_REQUEST_IP_ADDRESS);
	if (type == DHCP_REQUEST && requestAddress != NULL)
		text << " for " << _AddressToString(requestAddress).String();

	syslog(LOG_DEBUG, "%s: Send %s to %s\n", Device(), text.String(),
		address.ToString().String());

	ssize_t bytesSent = sendto(socket, &message, message.Size(),
		address.IsBroadcast() ? MSG_BCAST : 0, address, address.Length());
	if (bytesSent < 0)
		return errno;

	return B_OK;
}


dhcp_state
DHCPClient::_CurrentState() const
{
	bigtime_t now = system_time();

	if (now > fLeaseTime || fStatus != B_OK)
		return fAssignedAddress == 0 ? INIT : INIT_REBOOT;
	if (now >= fRebindingTime)
		return REBINDING;
	if (now >= fRenewalTime)
		return RENEWING;
	return BOUND;
}


void
DHCPClient::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgLeaseTime:
			Start();
			break;

		default:
			BHandler::MessageReceived(message);
			break;
	}
}
