/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-FileCopyrightText: 2026 Janos Szenfner
 * SPDX-License-Identifier: MIT
 * DHCPv6 (RFC 8415) for IA_NA and DNS (RFC 3646).
 */


#include "DHCPv6Client.h"

#include "IPv6Dad.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <net/if.h>
#include <netinet/in.h>
#include <netinet6/in6.h>
#include <stdio.h>
#include <string.h>
#include <syslog.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <atomic>

#include <Message.h>
#include <NetworkAddress.h>
#include <NetworkDevice.h>
#include <NetworkInterface.h>
#include <OS.h>
#include <String.h>

#include <R5Admin.h>

#include "NetServer.h"


static const uint16 kClientPort = 546;
static const uint16 kServerPort = 547;

static const uint8 kSolicit = 1;
static const uint8 kAdvertise = 2;
static const uint8 kRequest = 3;
static const uint8 kRenew = 5;
static const uint8 kRebind = 6;
static const uint8 kReply = 7;
static const uint8 kInformationRequest = 11;

static const uint16 kOptClientId = 1;
static const uint16 kOptServerId = 2;
static const uint16 kOptIaNa = 3;
static const uint16 kOptIaAddr = 5;
static const uint16 kOptOro = 6;
static const uint16 kOptElapsed = 8;
static const uint16 kOptStatusCode = 13;
static const uint16 kOptDnsServers = 23;

static const uint16 kStatusSuccess = 0;
static const uint16 kStatusUnspecFail = 1;
static const uint16 kStatusNoAddrsAvail = 2;
static const uint16 kStatusNoBinding = 3;
static const size_t kClientDuidSize = 10;

// _HandleReply results besides B_OK and errors.
static const status_t kGotAdvertise = 1;
static const status_t kIgnored = 2;
	// not for this exchange (another transaction, type or server): dropped
static const status_t kNoBinding = 3;
	// the server has no binding for our lease: Request it again

// Retransmission (RFC 8415 section 7.6), in seconds.
static const bigtime_t kSecond = 1000000;


static void
retransmit_limits(uint8 type, bigtime_t& initial, bigtime_t& maximum)
{
	switch (type) {
		case kRequest:
			initial = 1 * kSecond;
			maximum = 30 * kSecond;
			break;
		case kRenew:
		case kRebind:
			initial = 10 * kSecond;
			maximum = 600 * kSecond;
			break;
		case kSolicit:
		case kInformationRequest:
		default:
			initial = 1 * kSecond;
			maximum = 3600 * kSecond;
			break;
	}
}


/*!	RT with the +/-10 % jitter of RFC 8415 section 15. */
static bigtime_t
jittered(bigtime_t rt)
{
	bigtime_t span = rt / 5;
	if (span <= 0)
		return rt;
	return rt - rt / 10 + (bigtime_t)((uint64)system_time() % (uint64)span);
}


static bool
append_option(uint8* out, size_t& used, size_t cap, uint16 code,
	const void* data, uint16 length)
{
	if (used + 4 + length > cap)
		return false;
	uint16 netCode = htons(code);
	uint16 netLength = htons(length);
	memcpy(out + used, &netCode, 2);
	memcpy(out + used + 2, &netLength, 2);
	if (length > 0 && data != NULL)
		memcpy(out + used + 4, data, length);
	used += 4 + length;
	return true;
}


static void
build_client_duid(const uint8 mac[6], uint8 duid[kClientDuidSize])
{
	uint16 duidType = htons(3);
	uint16 hwType = htons(1);
	memcpy(duid, &duidType, 2);
	memcpy(duid + 2, &hwType, 2);
	memcpy(duid + 4, mac, 6);
}


/*!	RFC 8415 section 16.1: every new exchange gets a transaction ID that
	cannot easily be guessed; retransmissions keep the ID they started with.
*/
static uint32
random_transaction_id()
{
	uint32 value = 0;
	if (getentropy(&value, sizeof(value)) == 0)
		return value & 0x00ffffff;

	return ((uint32)system_time() ^ (uint32)find_thread(NULL)
		^ (uint32)getpid()) & 0x00ffffff;
}


static bool
valid_lease_address(const in6_addr& address)
{
	return !IN6_IS_ADDR_UNSPECIFIED(&address)
		&& !IN6_IS_ADDR_LOOPBACK(&address)
		&& !IN6_IS_ADDR_MULTICAST(&address)
		&& !IN6_IS_ADDR_LINKLOCAL(&address)
		&& !IN6_IS_ADDR_V4MAPPED(&address)
		&& !IN6_IS_ADDR_V4COMPAT(&address);
}


static bool
valid_dns_address(const in6_addr& address)
{
	// Link-local DNS servers are valid: NetServer adds the interface zone
	// before writing them to resolv.conf.
	return !IN6_IS_ADDR_UNSPECIFIED(&address)
		&& !IN6_IS_ADDR_LOOPBACK(&address)
		&& !IN6_IS_ADDR_MULTICAST(&address)
		&& !IN6_IS_ADDR_V4MAPPED(&address)
		&& !IN6_IS_ADDR_V4COMPAT(&address);
}


DHCPv6Client::DHCPv6Client(BMessenger target, const char* device)
	:
	AutoconfigClient("dhcpv6", target, device),
	fThread(-1),
	fSocket(-1),
	fWakeRead(-1),
	fWakeWrite(-1),
	fStop(0),
	fRaFlags(0),
	fTransaction(0),
	fExchange(0),
	fServerIdLength(0),
	fHaveMAC(false),
	fHaveOffer(false),
	fInstalled(false),
	fPreferred(0),
	fT1(0),
	fT2(0),
	fValid(0),
	fLeaseStart(0)
{
	memset(fMAC, 0, sizeof(fMAC));
	memset(fServerId, 0, sizeof(fServerId));
	memset(&fLeaseAddress, 0, sizeof(fLeaseAddress));

	int pipeFds[2];
	if (pipe(pipeFds) == 0) {
		fWakeRead = pipeFds[0];
		fWakeWrite = pipeFds[1];
		fcntl(fWakeRead, F_SETFL, O_NONBLOCK);
		fcntl(fWakeWrite, F_SETFL, O_NONBLOCK);
	}

	BNetworkAddress link;
	BNetworkInterface interface(device);
	if (interface.GetHardwareAddress(link) == B_OK
		&& link.LinkLevelAddressLength() == 6) {
		memcpy(fMAC, link.LinkLevelAddress(), sizeof(fMAC));
		fHaveMAC = true;
	}
	fTransaction = random_transaction_id();
}


bool
DHCPv6Client::_Stopped() const
{
	return fStop.load(std::memory_order_acquire) != 0;
}


void
DHCPv6Client::_Wake()
{
	if (fWakeWrite < 0)
		return;
	char byte = 1;
	write(fWakeWrite, &byte, 1);
}


void
DHCPv6Client::_ForgetLease()
{
	if (!fInstalled)
		return;
	BNetworkInterface interface(Device());
	BNetworkAddress address(fLeaseAddress, 0);
	interface.RemoveAddress(address);
	fInstalled = false;
	char text[INET6_ADDRSTRLEN];
	inet_ntop(AF_INET6, &fLeaseAddress, text, sizeof(text));
	syslog(LOG_INFO, "dhcpv6 %s: removed %s\n", Device(), text);
}


DHCPv6Client::~DHCPv6Client()
{
	fStop.store(1, std::memory_order_release);
	_Wake();
	thread_id thread = fThread;
	if (thread != -1) {
		UnlockLooper();
		status_t result;
		wait_for_thread(thread, &result);
		LockLooper();
	}
	// The client goes away with the link: its address goes with it, so a
	// network switch does not leave the old lease on the interface.
	_ForgetLease();
	if (fWakeRead >= 0)
		close(fWakeRead);
	if (fWakeWrite >= 0)
		close(fWakeWrite);
	fWakeRead = -1;
	fWakeWrite = -1;
}


void
DHCPv6Client::SetRouterAdvertisementFlags(bool seen, bool managed, bool other)
{
	// Bit 0/1 are the RA Managed/Other flags. Bit 2 records that a router
	// advertisement is active, because M=0/O=0 is a real routing state and
	// not merely the initial "unknown" state.
	int32 flags = (seen ? 4 : 0) | (managed ? 1 : 0) | (other ? 2 : 0);
	fRaFlags.store(flags, std::memory_order_release);
	_Wake();
}


status_t
DHCPv6Client::Start()
{
	if (!fHaveMAC)
		return B_BAD_VALUE;
	if (fThread != -1)
		return EINPROGRESS;

	fThread = spawn_thread(_Thread, "DHCPv6", B_NORMAL_PRIORITY, this);
	return resume_thread(fThread);
}


status_t
DHCPv6Client::_Thread(void* data)
{
	DHCPv6Client* client = static_cast<DHCPv6Client*>(data);
	status_t status = client->_Run();
	client->fThread = -1;
	return status;
}


status_t
DHCPv6Client::_EnsureLinkLocal()
{
	in6_addr local;
	return r5_ipv6_link_local(Device(), local);
}


int
DHCPv6Client::_OpenSocket(uint32& ifIndex)
{
	BNetworkInterface interface(Device());
	ifIndex = interface.Index();
	if (ifIndex == 0)
		ifIndex = if_nametoindex(Device());

	int socket = ::socket(AF_INET6, SOCK_DGRAM, 0);
	if (socket < 0)
		return -1;

	// every card has a client on this port, each with its own address
	int reuse = 1;
	setsockopt(socket, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
	int hops = 1;
	setsockopt(socket, IPPROTO_IPV6, IPV6_MULTICAST_HOPS, &hops, sizeof(hops));
	// the number of the device, which is not that of the interface
	uint32 deviceIndex = BNetworkDevice(Device()).Index();
	if (setsockopt(socket, SOL_SOCKET, SO_BINDTODEVICE, &deviceIndex,
			sizeof(deviceIndex)) < 0) {
		syslog(LOG_ERR, "dhcpv6 %s: SO_BINDTODEVICE: %s\n", Device(),
			strerror(errno));
		close(socket);
		return -1;
	}

	sockaddr_in6 local;
	memset(&local, 0, sizeof(local));
	local.sin6_len = sizeof(local);
	local.sin6_family = AF_INET6;
	local.sin6_port = htons(kClientPort);
	local.sin6_scope_id = ifIndex;
	r5_ipv6_link_local(Device(), local.sin6_addr);

	// The link-local address is tentative until its DAD has finished, and
	// ipv6_bind() refuses a tentative address (B_ERROR). Wait for DAD; a
	// socket bound to :: would send from :: and never get an answer.
	status_t bound = B_ERROR;
	for (int32 i = 0; i < 300 && !_Stopped(); i++) {
		if (bind(socket, reinterpret_cast<sockaddr*>(&local), sizeof(local))
				== 0) {
			bound = B_OK;
			break;
		}
		bound = errno;
		snooze(100000);
	}
	if (bound != B_OK) {
		syslog(LOG_ERR, "dhcpv6 %s: bind: %s\n", Device(), strerror(bound));
		close(socket);
		return -1;
	}

	ipv6_mreq membership;
	memset(&membership, 0, sizeof(membership));
	inet_pton(AF_INET6, "ff02::1:2", &membership.ipv6mr_multiaddr);
	membership.ipv6mr_interface = ifIndex;
	setsockopt(socket, IPPROTO_IPV6, IPV6_JOIN_GROUP, &membership,
		sizeof(membership));
	return socket;
}


static const char*
status_name(uint16 code)
{
	switch (code) {
		case kStatusSuccess:
			return "Success";
		case kStatusUnspecFail:
			return "UnspecFail";
		case kStatusNoAddrsAvail:
			return "NoAddrsAvail";
		case kStatusNoBinding:
			return "NoBinding";
		default:
			return "other";
	}
}


static uint16
read_status(const uint8* data, uint16 length, const char* device,
	const char* where)
{
	if (length < 2) {
		syslog(LOG_ERR, "dhcpv6 %s: malformed %s status option\n", device,
			where);
		return kStatusUnspecFail;
	}
	uint16 code;
	memcpy(&code, data, 2);
	code = ntohs(code);
	if (code == kStatusSuccess) {
		syslog(LOG_INFO, "dhcpv6 %s: %s status Success\n", device, where);
	} else {
		syslog(LOG_ERR, "dhcpv6 %s: %s status %u (%s)\n", device, where, code,
			status_name(code));
	}
	return code;
}


ssize_t
DHCPv6Client::_BuildSolicit(uint8* out, size_t outSize, uint8 type)
{
	if (outSize < 4)
		return -1;
	out[0] = type;
	out[1] = (fTransaction >> 16) & 0xff;
	out[2] = (fTransaction >> 8) & 0xff;
	out[3] = fTransaction & 0xff;
	size_t used = 4;

	uint8 duid[kClientDuidSize];
	build_client_duid(fMAC, duid);
	if (!append_option(out, used, outSize, kOptClientId, duid, sizeof(duid)))
		return -1;

	uint16 elapsed = 0;
	if (!append_option(out, used, outSize, kOptElapsed, &elapsed, 2))
		return -1;

	uint16 dns = htons(kOptDnsServers);
	if (!append_option(out, used, outSize, kOptOro, &dns, 2))
		return -1;

	bool includeServer = type == kRequest || type == kRenew;
	bool includeAddress = (type == kRequest || type == kRenew || type == kRebind)
		&& (fHaveOffer || fInstalled);
	if (type != kInformationRequest) {
		uint8 ia[64];
		memset(ia, 0, sizeof(ia));
		memcpy(ia, fMAC + 2, 4);
		uint32 t1 = htonl(type == kSolicit ? 0 : fT1);
		uint32 t2 = htonl(type == kSolicit ? 0 : fT2);
		memcpy(ia + 4, &t1, 4);
		memcpy(ia + 8, &t2, 4);
		size_t iaLength = 12;
		if (includeAddress) {
			uint16 code = htons(kOptIaAddr);
			uint16 length = htons(24);
			memcpy(ia + iaLength, &code, 2);
			memcpy(ia + iaLength + 2, &length, 2);
			memcpy(ia + iaLength + 4, &fLeaseAddress, 16);
			uint32 preferred = htonl(fPreferred);
			uint32 valid = htonl(fValid);
			memcpy(ia + iaLength + 20, &preferred, 4);
			memcpy(ia + iaLength + 24, &valid, 4);
			iaLength += 28;
		}
		if (!append_option(out, used, outSize, kOptIaNa, ia, (uint16)iaLength))
			return -1;
	}

	if (includeServer && fServerIdLength > 0
		&& !append_option(out, used, outSize, kOptServerId, fServerId,
			fServerIdLength))
		return -1;

	return (ssize_t)used;
}


status_t
DHCPv6Client::_Send(int socket, uint32 ifIndex, const uint8* packet,
	size_t length)
{
	sockaddr_in6 dest;
	memset(&dest, 0, sizeof(dest));
	dest.sin6_len = sizeof(dest);
	dest.sin6_family = AF_INET6;
	dest.sin6_port = htons(kServerPort);
	dest.sin6_scope_id = ifIndex;
	inet_pton(AF_INET6, "ff02::1:2", &dest.sin6_addr);

	if (sendto(socket, packet, length, 0, reinterpret_cast<sockaddr*>(&dest),
			sizeof(dest)) < 0) {
		syslog(LOG_ERR, "dhcpv6 %s: send: %s\n", Device(), strerror(errno));
		return errno;
	}
	return B_OK;
}


status_t
DHCPv6Client::_HandleReply(const uint8* packet, ssize_t bytes, uint32 ifIndex)
{
	// Anything that is not an answer to the exchange in flight is dropped
	// without touching the lease: a stray packet on port 546 must not
	// remove the address (RFC 8415 section 16).
	if (bytes < 4)
		return kIgnored;
	uint8 type = packet[0];
	uint32 xid = ((uint32)packet[1] << 16) | ((uint32)packet[2] << 8) | packet[3];
	if (xid != fTransaction)
		return kIgnored;
	if (type != kAdvertise && type != kReply)
		return kIgnored;
	uint8 serverId[sizeof(fServerId)];
	uint16 serverIdLength = 0;
	uint8 clientId[kClientDuidSize];
	uint16 clientIdLength = 0;
	uint8 expectedClientId[kClientDuidSize];
	build_client_duid(fMAC, expectedClientId);
	memset(clientId, 0, sizeof(clientId));
	bool noBinding = false;

	const uint8* option = packet + 4;
	const uint8* end = packet + bytes;
	in6_addr leased;
	bool haveAddress = false;
	uint32 preferred = 0;
	uint32 valid = 0;
	uint32 t1 = 0;
	uint32 t2 = 0;
	bool haveTiming = false;
	BMessage resolver(kMsgConfigureResolver);
	int32 nameservers = 0;
	bool failed = false;
	bool malformed = false;

	while (option + 4 <= end) {
		uint16 code;
		uint16 length;
		memcpy(&code, option, 2);
		memcpy(&length, option + 2, 2);
		code = ntohs(code);
		length = ntohs(length);
		const uint8* data = option + 4;
		if (data + length > end) {
			malformed = true;
			break;
		}

		if (code == kOptStatusCode) {
			if (read_status(data, length, Device(), "reply") != kStatusSuccess)
				failed = true;
		} else if (code == kOptClientId) {
			clientIdLength = length;
			if (length <= sizeof(clientId))
				memcpy(clientId, data, length);
		} else if (code == kOptServerId && length <= sizeof(serverId)) {
			memcpy(serverId, data, length);
			serverIdLength = length;
		} else if (code == kOptIaNa && length >= 12) {
			memcpy(&t1, data + 4, 4);
			memcpy(&t2, data + 8, 4);
			t1 = ntohl(t1);
			t2 = ntohl(t2);
			haveTiming = true;
			const uint8* inner = data + 12;
			const uint8* innerEnd = data + length;
			bool iaFailed = false;
			while (inner + 4 <= innerEnd) {
				uint16 innerCode;
				uint16 innerLength;
				memcpy(&innerCode, inner, 2);
				memcpy(&innerLength, inner + 2, 2);
				innerCode = ntohs(innerCode);
				innerLength = ntohs(innerLength);
				if (inner + 4 + innerLength > innerEnd)
					break;
				if (innerCode == kOptStatusCode) {
					uint16 iaStatus = read_status(inner + 4, innerLength,
						Device(), "IA_NA");
					if (iaStatus == kStatusNoBinding)
						noBinding = true;
					if (iaStatus != kStatusSuccess)
						iaFailed = true;
				} else if (innerCode == kOptIaAddr && innerLength >= 24
					&& !iaFailed) {
					bool addrFailed = false;
					if (innerLength > 24) {
						const uint8* extra = inner + 4 + 24;
						const uint8* extraEnd = inner + 4 + innerLength;
						while (extra + 4 <= extraEnd) {
							uint16 extraCode;
							uint16 extraLength;
							memcpy(&extraCode, extra, 2);
							memcpy(&extraLength, extra + 2, 2);
							extraCode = ntohs(extraCode);
							extraLength = ntohs(extraLength);
							if (extra + 4 + extraLength > extraEnd)
								break;
							if (extraCode == kOptStatusCode
								&& read_status(extra + 4, extraLength, Device(),
									"IA_ADDR") != kStatusSuccess)
								addrFailed = true;
							extra += 4 + extraLength;
						}
					}
					if (!addrFailed) {
						in6_addr candidate;
						uint32 candidatePreferred;
						uint32 candidateValid;
						memcpy(&candidate, inner + 4, 16);
						memcpy(&candidatePreferred, inner + 20, 4);
						memcpy(&candidateValid, inner + 24, 4);
						candidatePreferred = ntohl(candidatePreferred);
						candidateValid = ntohl(candidateValid);
						if (!valid_lease_address(candidate)) {
							syslog(LOG_ERR, "dhcpv6 %s: non-unicast IA address ignored\n",
								Device());
						} else if (candidatePreferred > candidateValid) {
							// RFC 8415: preferred above valid discards the address.
							syslog(LOG_ERR, "dhcpv6 %s: IA address preferred %" B_PRIu32
								" > valid %" B_PRIu32 " ignored\n", Device(),
								candidatePreferred, candidateValid);
						} else {
							leased = candidate;
							preferred = candidatePreferred;
							valid = candidateValid;
							haveAddress = true;
						}
					}
				}
				inner += 4 + innerLength;
			}
			if (iaFailed)
				haveAddress = false;
			// RFC 8415 section 21.4: T1 greater than T2 discards the IA.
			if (t1 != 0 && t2 != 0 && t1 > t2) {
				syslog(LOG_ERR, "dhcpv6 %s: IA_NA with T1 %" B_PRIu32
					" > T2 %" B_PRIu32 " ignored\n", Device(), t1, t2);
				haveAddress = false;
			}
		} else if (code == kOptDnsServers && length >= 16) {
			for (uint16 offset = 0; offset + 16 <= length; offset += 16) {
				in6_addr dns;
				memcpy(&dns, data + offset, 16);
				if (!valid_dns_address(dns))
					continue;
				char text[INET6_ADDRSTRLEN];
				if (inet_ntop(AF_INET6, &dns, text, sizeof(text)) != NULL) {
					resolver.AddString("nameserver", text);
					nameservers++;
				}
			}
		}

		option += 4 + length;
	}

	if (malformed) {
		syslog(LOG_INFO, "dhcpv6 %s: truncated option, packet ignored\n",
			Device());
		return kIgnored;
	}

	// RFC 8415 sections 16.3 and 16.10: Advertise and Reply must carry the
	// server DUID and echo this client's DUID. Without both checks any host
	// that can guess the 24-bit transaction ID could install a lease or DNS.
	if (serverIdLength == 0) {
		syslog(LOG_INFO, "dhcpv6 %s: type %u without server ID ignored\n",
			Device(), type);
		return kIgnored;
	}
	if (clientIdLength != kClientDuidSize
		|| memcmp(clientId, expectedClientId, kClientDuidSize) != 0) {
		syslog(LOG_INFO, "dhcpv6 %s: type %u with another client ID ignored\n",
			Device(), type);
		return kIgnored;
	}

	// A Reply has to come from the server we are talking to. Rebind is the
	// one exchange that may be answered by any server.
	if (type == kReply && fServerIdLength > 0 && fExchange != kRebind
		&& fExchange != kSolicit && fExchange != kInformationRequest
		&& (serverIdLength != fServerIdLength
			|| memcmp(serverId, fServerId, serverIdLength) != 0))
		return kIgnored;

	if (noBinding && fInstalled)
		return kNoBinding;
	if (failed)
		return B_ERROR;

	if (type == kAdvertise) {
		if (haveAddress) {
			fLeaseAddress = leased;
			fPreferred = preferred;
			fValid = valid;
			fT1 = t1;
			fT2 = t2;
			fHaveOffer = true;
			if (serverIdLength > 0) {
				memcpy(fServerId, serverId, serverIdLength);
				fServerIdLength = serverIdLength;
			}
		}
		return kGotAdvertise;
	}
	if (serverIdLength > 0) {
		memcpy(fServerId, serverId, serverIdLength);
		fServerIdLength = serverIdLength;
	}

	if (haveAddress) {
		char text[INET6_ADDRSTRLEN];
		inet_ntop(AF_INET6, &leased, text, sizeof(text));
		// A different address replaces the one we hold: remove the old one
		// first, so it does not stay on the interface for good.
		if (fInstalled && memcmp(&fLeaseAddress, &leased, sizeof(leased)) != 0)
			_ForgetLease();
		fLeaseAddress = leased;
		fPreferred = preferred;
		fValid = valid;
		if (haveTiming) {
			fT1 = t1;
			fT2 = t2;
		} else {
			fT1 = 0;
			fT2 = 0;
		}
		// RFC 8415 section 21.4: when the server leaves T1 and T2 to us,
		// take 0.5 and 0.8 of the preferred lifetime. An infinite preferred
		// lifetime means no renewal at all, never a renewal right away.
		if (fPreferred == 0xffffffff) {
			if (fT1 == 0)
				fT1 = 0xffffffff;
			if (fT2 == 0)
				fT2 = 0xffffffff;
		} else {
			uint32 base = fPreferred != 0 ? fPreferred : fValid;
			if (fT1 == 0)
				fT1 = base / 2;
			if (fT2 == 0)
				fT2 = base - base / 5;
			if (fT1 == 0)
				fT1 = 1;
			if (fT2 < fT1)
				fT2 = fT1;
		}
		fHaveOffer = true;
		fLeaseStart = system_time();
		if (valid == 0) {
			_ForgetLease();
			fHaveOffer = false;
			syslog(LOG_INFO, "dhcpv6 %s: %s valid lifetime 0\n", Device(),
				text);
		} else if (r5_ipv6_has_address(Device(), leased)) {
			fInstalled = true;
			syslog(LOG_INFO, "dhcpv6 %s: %s already assigned, T1=%" B_PRIu32
				" T2=%" B_PRIu32 " valid=%" B_PRIu32 "\n", Device(), text,
				fT1, fT2, fValid);
		} else {
			BNetworkInterface interface(Device());
			BNetworkAddress address(leased, 0);
			BNetworkAddress mask(AF_INET6,
				"ffff:ffff:ffff:ffff:ffff:ffff:ffff:ffff", (uint16)0,
				B_UNCONFIGURED_ADDRESS_FAMILIES);
			BNetworkInterfaceAddress slot;
			slot.SetAddress(address);
			slot.SetMask(mask);
			slot.SetFlags(IFAF_TENTATIVE);
			status_t status = interface.AddAddress(slot);
			if (status != B_OK && status != B_FILE_EXISTS) {
				syslog(LOG_ERR, "dhcpv6 %s: add tentative address failed: %s\n",
					Device(), strerror(status));
				return status;
			}

			status_t dad = r5_ipv6_dad_until(Device(), ifIndex, fMAC, leased,
				&fStop);
			if (dad != B_OK) {
				interface.RemoveAddress(address);
				return dad;
			}

			slot.SetFlags(0);
			status = interface.SetAddress(slot);
			if (status != B_OK) {
				syslog(LOG_ERR, "dhcpv6 %s: promote address failed: %s\n",
					Device(), strerror(status));
				interface.RemoveAddress(address);
				return status;
			}
			fInstalled = true;
			syslog(LOG_INFO, "dhcpv6 %s: %s/128 T1=%" B_PRIu32 " T2=%" B_PRIu32
				" valid=%" B_PRIu32 "\n", Device(), text, fT1, fT2, fValid);
		}
	}

	if (nameservers > 0) {
		resolver.AddString("device", Device());
		resolver.AddInt32("nameserver_count", nameservers);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		r5_admin_mark_local(&resolver);
		// SPDX-SnippetEnd
		Target().SendMessage(&resolver);
	}

	if (!haveAddress && nameservers == 0)
		return B_BAD_VALUE;
	return B_OK;
}


status_t
DHCPv6Client::_Run()
{
	for (int32 i = 0; i < 15 && !_Stopped(); i++) {
		if (_EnsureLinkLocal() == B_OK)
			break;
		for (int32 slice = 0; slice < 2 && !_Stopped(); slice++)
			snooze(100000);
	}
	if (_Stopped())
		return B_CANCELED;
	if (_EnsureLinkLocal() != B_OK) {
		syslog(LOG_ERR, "dhcpv6 %s: waiting for link-local timed out\n",
			Device());
		return B_TIMED_OUT;
	}

	uint32 ifIndex = 0;
	int socket = _OpenSocket(ifIndex);
	if (socket < 0)
		return errno;
	fSocket = socket;

	// One exchange at a time. A retransmission keeps the transaction id and
	// doubles RT up to the type's maximum (RFC 8415 sections 7.6, 15); a new
	// exchange takes a new id. Solicit backs off to one try an hour, so a
	// LAN without a DHCPv6 server (SLAAC only, or QEMU) stays quiet.
	uint8 phase = kSolicit;
	int32 appliedRaFlags = -1;
	int32 requestTries = 0;
	bool requestAgain = false;
	bigtime_t nextSend = 0;
	bigtime_t rt = 0;
	bigtime_t failDelay = 0;
	status_t status = B_TIMED_OUT;
	fExchange = 0;

	while (!_Stopped()) {
		bigtime_t now = system_time();
		int32 raFlags = fRaFlags.load(std::memory_order_acquire);
		if (raFlags != appliedRaFlags) {
			// A new RA state takes effect immediately. Without this reset a
			// client that was quietly waiting for the first RA could remain
			// asleep until its one-hour fallback timer expired.
			appliedRaFlags = raFlags;
			fExchange = 0;
			phase = kSolicit;
			requestAgain = false;
			nextSend = now;
		}
		if (fInstalled && fValid != 0 && fValid != 0xffffffff) {
			bigtime_t expireAt = fLeaseStart + (bigtime_t)fValid * kSecond;
			if (now >= expireAt) {
				_ForgetLease();
				fHaveOffer = false;
				fServerIdLength = 0;
				phase = kSolicit;
				requestAgain = false;
				fExchange = 0;
				nextSend = now;
				syslog(LOG_INFO, "dhcpv6 %s: lease expired\n", Device());
			}
		}

		if (now >= nextSend) {
			uint8 type = 0;
			bool raSeen = (raFlags & 4) != 0;
			bool managed = (raFlags & 1) != 0;
			bool other = (raFlags & 2) != 0;

			if (fInstalled && requestAgain) {
				type = kRequest;
			} else if (fInstalled) {
				// An installed lease keeps its T1/T2 lifecycle even if a
				// later RA clears M. The valid lifetime, not the newest RA
				// flags, decides when this lease stops being renewed.
				if (fT1 != 0xffffffff) {
					bigtime_t renewAt = fLeaseStart
						+ (bigtime_t)fT1 * kSecond;
					bigtime_t rebindAt = fT2 == 0xffffffff ? B_INFINITE_TIMEOUT
						: fLeaseStart + (bigtime_t)fT2 * kSecond;
					if (now >= rebindAt)
						type = kRebind;
					else if (now >= renewAt)
						type = kRenew;
				}
			} else if (!raSeen || (!managed && !other)) {
				// RFC 4861/8415: the router advertisements decide whether
				// DHCPv6 runs at all. Do not solicit on SLAAC-only or
				// router-less links, and do not guess before the first RA.
				type = 0;
			} else if (!managed) {
				// M=0/O=1 is stateless DHCPv6: ask for configuration such
				// as DNS, but never ask for an IA_NA address.
				type = kInformationRequest;
			} else
				type = phase;

			// A Request that nobody answers ten times starts over (REQ_MAX_RC).
			if (type == kRequest && fExchange == kRequest && requestTries >= 10) {
				syslog(LOG_INFO, "dhcpv6 %s: no answer to Request\n", Device());
				phase = kSolicit;
				requestAgain = false;
				fHaveOffer = false;
				fServerIdLength = 0;
				type = fInstalled ? kRebind : kSolicit;
			}

			if (type != 0) {
				bigtime_t initial;
				bigtime_t maximum;
				retransmit_limits(type, initial, maximum);
				bool fresh = type != fExchange;
				if (fresh) {
					uint32 transaction;
					do {
						transaction = random_transaction_id();
					} while (transaction == fTransaction);
					fTransaction = transaction;
					fExchange = type;
					rt = initial;
					requestTries = 0;
				} else {
					rt *= 2;
					if (rt > maximum)
						rt = maximum;
				}
				uint8 packet[768];
				ssize_t length = _BuildSolicit(packet, sizeof(packet), type);
				if (length > 0)
					_Send(socket, ifIndex, packet, (size_t)length);
				if (type == kRequest)
					requestTries++;
				nextSend = now + jittered(rt);
				if (fresh) {
					syslog(LOG_INFO, "dhcpv6 %s: sent type %u\n", Device(),
						type);
				}
			} else if (fInstalled && fT1 != 0xffffffff) {
				nextSend = fLeaseStart + (bigtime_t)fT1 * kSecond;
				if (nextSend <= now)
					nextSend = now + kSecond;
			} else
				nextSend = now + 60 * kSecond;
		}

		bigtime_t waitUs = 1000000;
		if (nextSend > system_time()) {
			waitUs = nextSend - system_time();
			if (waitUs > 1000000)
				waitUs = 1000000;
		}
		fd_set readSet;
		FD_ZERO(&readSet);
		FD_SET(socket, &readSet);
		int maxFd = socket;
		if (fWakeRead >= 0) {
			FD_SET(fWakeRead, &readSet);
			if (fWakeRead > maxFd)
				maxFd = fWakeRead;
		}
		timeval wait;
		wait.tv_sec = waitUs / 1000000;
		wait.tv_usec = waitUs % 1000000;
		int ready = select(maxFd + 1, &readSet, NULL, NULL, &wait);
		if (ready < 0) {
			if (errno == EINTR)
				continue;
			break;
		}
		if (fWakeRead >= 0 && FD_ISSET(fWakeRead, &readSet)) {
			char ignored;
			while (read(fWakeRead, &ignored, 1) > 0)
				;
		}
		if (ready == 0 || _Stopped() || !FD_ISSET(socket, &readSet))
			continue;

		uint8 incoming[1280];
		sockaddr_in6 from;
		socklen_t fromLen = sizeof(from);
		ssize_t bytes = recvfrom(socket, incoming, sizeof(incoming), 0,
			reinterpret_cast<sockaddr*>(&from), &fromLen);
		if (bytes < 0)
			continue;

		status_t result = _HandleReply(incoming, bytes, ifIndex);
		if (result == kIgnored)
			continue;
		status = result;
		if (result == kGotAdvertise) {
			phase = kRequest;
			nextSend = system_time();
		} else if (result == kNoBinding) {
			// RFC 8415 section 18.2.10.1: Request the same lease again.
			requestAgain = true;
			nextSend = system_time();
		} else if (result == B_OK && fInstalled) {
			requestAgain = false;
			fExchange = 0;
			nextSend = fT1 == 0xffffffff
				? system_time() + 60 * kSecond
				: fLeaseStart + (bigtime_t)fT1 * kSecond;
			if (nextSend <= system_time())
				nextSend = system_time() + kSecond;
		} else if (result == B_OK) {
			// Information only: nothing more to ask until the next start.
			fExchange = 0;
			nextSend = system_time() + 3600 * kSecond;
		} else if (!fInstalled) {
			// The server said no (a status code, or DAD found the address
			// taken). Start over after a delay that doubles each time, so a
			// refusing server is not asked again every few seconds.
			phase = kSolicit;
			fHaveOffer = false;
			fServerIdLength = 0;
			failDelay = failDelay == 0 ? 2 * kSecond : failDelay * 2;
			if (failDelay > 3600 * kSecond)
				failDelay = 3600 * kSecond;
			nextSend = system_time() + jittered(failDelay);
		}
		if (fInstalled)
			failDelay = 0;
		// With a lease, a failed Renew or Rebind keeps the address until its
		// valid lifetime ends; the retransmission schedule carries on.
	}

	fSocket = -1;
	close(socket);
	if (!fInstalled && status != B_OK)
		syslog(LOG_INFO, "dhcpv6 %s: no server\n", Device());
	return _Stopped() ? B_CANCELED : status;
}
