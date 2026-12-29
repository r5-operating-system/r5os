// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include "AdminLock.h"
// SPDX-SnippetEnd
/*
 * Copyright 2010-2011, Ryan Leavengood. All Rights Reserved.
 * Copyright 2004-2009, pinc Software. All Rights Reserved.
 * Distributed under the terms of the MIT license.
 */

/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */


#include "ntp.h"

#include <errno.h>
#include <netdb.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

#include <OS.h>

#include <Catalog.h>
#include <NetworkAddress.h>
#include <NetworkAddressResolver.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Time"


const uint32 kSecondsBetween1900And1970 = 2208988800UL;


/* This structure and its data fields are described in RFC 1305
 * "Network Time Protocol (Version 3)" in appendix A.
 */

struct fixed32 {
	int16	integer;
	uint16	fraction;

	void
	SetTo(int16 integer, uint16 fraction = 0)
	{
		this->integer = htons(integer);
		this->fraction = htons(fraction);
	}

	int16 Integer() { return htons(integer); }
	uint16 Fraction() { return htons(fraction); }
};

struct ufixed64 {
	uint32	integer;
	uint32	fraction;

	void
	SetTo(uint32 integer, uint32 fraction)
	{
		this->integer = htonl(integer);
		this->fraction = htonl(fraction);
	}

	uint32 Integer() { return htonl(integer); }
	uint32 Fraction() { return htonl(fraction); }

	void SetTo(bigtime_t ts)
	{
		uint32 seconds = ts / 1000000;
		uint32 usecs = ts % 1000000;
		SetTo(seconds + kSecondsBetween1900And1970, usecs * 0x100000000LL / 1000000);
	}
	bigtime_t Usecs()
	{
		uint32 seconds = Integer() - kSecondsBetween1900And1970;
		uint32 usecs = Fraction() * 1000000L / 0x100000000LL;
		return seconds * 1000000LL + usecs;
	}
};

struct ntp_data {
	uint8		mode : 3;
	uint8		version : 3;
	uint8		leap_indicator : 2;

	uint8		stratum;
	int8		poll;
	int8		precision;	/* in seconds of the nearest power of two */

	fixed32		root_delay;
	fixed32		root_dispersion;
	uint32		root_identifier;

	ufixed64	reference_timestamp;
	ufixed64	originate_timestamp;
	ufixed64	receive_timestamp;
	ufixed64	transmit_timestamp;

	/* optional authenticator follows (96 bits) */
};

#define NTP_PORT		123
#define NTP_VERSION_3	3

enum ntp_leap_warnings {
	LEAP_NO_WARNING = 0,
	LEAP_LAST_MINUTE_61_SECONDS,
	LEAP_LAST_MINUTE_59_SECONDS,
	LEAP_CLOCK_NOT_IN_SYNC,
};

enum ntp_modes {
	MODE_RESERVED = 0,
	MODE_SYMMETRIC_ACTIVE,
	MODE_SYMMETRIC_PASSIVE,
	MODE_CLIENT,
	MODE_SERVER,
	MODE_BROADCAST,
	MODE_NTP_CONTROL_MESSAGE,
};


status_t
ntp_update_time(const char* hostname, const char** errorString,
	int32* errorCode)
{
	BNetworkAddressResolver resolver(hostname, NTP_PORT);
	BNetworkAddress address;
	uint32 cookie = 0;
	bool success = false;

	if (resolver.InitCheck() != B_OK) {
		*errorString = B_TRANSLATE("Could not resolve server address");
		return B_ENTRY_NOT_FOUND;
	}

	ntp_data message;
	memset(&message, 0, sizeof(ntp_data));

	message.leap_indicator = LEAP_CLOCK_NOT_IN_SYNC;
	message.version = NTP_VERSION_3;
	message.mode = MODE_CLIENT;

	message.stratum = 1;	// primary reference
	message.precision = -5;	// 2^-5 ~ 32-64 Hz precision

	message.root_delay.SetTo(1);	// 1 sec
	message.root_dispersion.SetTo(1);

	int connection = socket(AF_INET, SOCK_DGRAM, 0);
	if (connection < 0) {
		*errorString = B_TRANSLATE("Could not create socket");
		*errorCode = errno;
		return B_ERROR;
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Only an answer to this question counts (audit N15, and issue #5668:
	// the question is asked again every few hours). The socket is connected,
	// so the kernel drops what another address sends, and the transmit
	// timestamp is a random number that the server sends back
	// (RFC 5905 allows it: only the client reads it).
	ufixed64 question;
	if (getentropy(&question, sizeof(question)) != 0) {
		*errorString = B_TRANSLATE("Sending request failed");
		*errorCode = errno;
		close(connection);
		return B_ERROR;
	}
	message.transmit_timestamp = question;

	bigtime_t clientTransmitTime = 0;
	while (resolver.GetNextAddress(&cookie, address) == B_OK) {
		if (connect(connection, &address.SockAddr(), address.Length()) != 0)
			continue;
		clientTransmitTime = real_time_clock_usecs();
		if (send(connection, reinterpret_cast<char*>(&message),
				sizeof(ntp_data), 0) == (ssize_t)sizeof(ntp_data)) {
			success = true;
			break;
		}
	}
// SPDX-SnippetEnd

	if (!success) {
		*errorString = B_TRANSLATE("Sending request failed");
		close(connection);
		return B_ERROR;
	}

	fd_set waitForReceived;
	FD_ZERO(&waitForReceived);
	FD_SET(connection, &waitForReceived);

	struct timeval timeout;
	timeout.tv_sec = 3;
	timeout.tv_usec = 0;
	// we'll wait 3 seconds for the answer

	int status;
	do {
		status = select(connection + 1, &waitForReceived, NULL, NULL,
			&timeout);
	} while (status == -1 && errno == EINTR);
	if (status <= 0) {
		*errorString = B_TRANSLATE("Waiting for answer failed");
		*errorCode = errno;
		close(connection);
		return B_ERROR;
	}

	bigtime_t clientReceiveTime = real_time_clock_usecs();

	message.transmit_timestamp.SetTo(0);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (recv(connection, reinterpret_cast<char*>(&message), sizeof(ntp_data), 0)
			< (ssize_t)sizeof(ntp_data)) {
		*errorString = B_TRANSLATE("Message receiving failed");
		*errorCode = errno;
		close(connection);
		return B_ERROR;
	}
// SPDX-SnippetEnd

	close(connection);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Not an answer of a server, not to this question, or of a server that
	// does not have the time itself. Stratum 0 also is how a server says that
	// it is asked too often.
	if (message.mode != MODE_SERVER
		|| message.originate_timestamp.integer != question.integer
		|| message.originate_timestamp.fraction != question.fraction
		|| message.stratum == 0 || message.stratum > 15
		|| message.leap_indicator == LEAP_CLOCK_NOT_IN_SYNC) {
		*errorString = B_TRANSLATE("Received invalid time");
		return B_BAD_VALUE;
	}
// SPDX-SnippetEnd

	if (message.transmit_timestamp.Integer() == 0) {
		*errorString = B_TRANSLATE("Received invalid time");
		return B_BAD_VALUE;
	}

	bigtime_t serverReceiveTime = message.receive_timestamp.Usecs();
	bigtime_t serverTransmitTime = message.transmit_timestamp.Usecs();

	// offset computation from https://www.ntp.org/reflib/time/#5-on-wire-protocol-implications
	bigtime_t offset = ((serverReceiveTime - clientTransmitTime)
		+ (serverTransmitTime - clientReceiveTime)) / 2;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// The time sync runs as uid 0 (data/launch/r5-time, issue #5196), maybe
	// before Sign in runs: it sets the clock itself, to the microsecond as
	// Haiku does, so that the clock does not jump up to half a second at
	// every sync. A person's Time asks Sign in, which takes whole seconds
	// (rounded).
	bigtime_t now = real_time_clock_usecs() + offset;
	if (geteuid() == 0)
		set_real_time_clock_usecs(now);
	else
		r5_admin_set_clock((time_t)((now + 500000) / 1000000));
// SPDX-SnippetEnd
	return B_OK;
}
