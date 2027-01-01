/*
 * Copyright 2010-2011, Axel Dörfler, axeld@pinc-software.de.
 * Copyright 2015-2017, Adrien Destugues, pulkomandy@pulkomandy.tk.
 * Distributed under the terms of the MIT License.
 */
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#ifndef _HOST_PORT_H
#define _HOST_PORT_H


// strip_port() comes from NetworkAddressResolver.cpp, unchanged. It is here
// because BNetworkAddress needs the same split for its host name.


#include <String.h>
// SPDX-SnippetEnd


static inline bool
strip_port(BString& host, BString& port)
{
	int32 first = host.FindFirst(':');
	int32 separator = host.FindLast(':');
	if (separator != first
			&& (separator == 0 || host.ByteAt(separator - 1) != ']')) {
		return false;
	}

	if (separator != -1) {
		// looks like there is a port
		host.CopyInto(port, separator + 1, -1);
		host.Truncate(separator);

		return true;
	}

	return false;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Takes the port off \a host, and the brackets that an IPv6 address has in
	a URL or before a port: "[2001:db8::1]:443" becomes "2001:db8::1".
	Returns whether there was a port.
*/
static inline bool
split_host_and_port(BString& host, BString& port)
{
	const bool hasPort = strip_port(host, port);
	const int32 length = host.Length();
	if (length > 2 && host.ByteAt(0) == '[' && host.ByteAt(length - 1) == ']'
		&& host.FindFirst(':') > 0) {
		host.Truncate(length - 1);
		host.Remove(0, 1);
	}
	return hasPort;
}


#endif	// _HOST_PORT_H
// SPDX-SnippetEnd
