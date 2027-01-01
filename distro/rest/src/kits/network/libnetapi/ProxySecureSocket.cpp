/*
 * Copyright 2015 Haiku, Inc.
 * Distributed under the terms of the MIT License.
 */

/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */



#include <ProxySecureSocket.h>

#include <stdio.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// Ported from RenkuOS f3b0660967.
#include <string.h>
// SPDX-SnippetEnd


BProxySecureSocket::BProxySecureSocket(const BNetworkAddress& proxy)
	:
	BSecureSocket(),
	fProxyAddress(proxy)
{
}


BProxySecureSocket::BProxySecureSocket(const BNetworkAddress& proxy, const BNetworkAddress& peer,
	bigtime_t timeout)
	:
	BSecureSocket(),
	fProxyAddress(proxy)
{
	Connect(peer, timeout);
}


BProxySecureSocket::~BProxySecureSocket()
{
}


status_t
BProxySecureSocket::Connect(const BNetworkAddress& peer, bigtime_t timeout)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	return ConnectToHost(peer.HostName(), peer.Port(), timeout);
}


status_t
BProxySecureSocket::ConnectToHost(const char* hostName, uint16 port,
	bigtime_t timeout)
{
// SPDX-SnippetEnd
	status_t status = InitCheck();
	if (status != B_OK)
		return status;

	status = BSocket::Connect(fProxyAddress, timeout);
	if (status != B_OK)
		return status;

	BString connectRequest;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// an IPv6 address needs its brackets before a port, and only there
	BString host(hostName);
	if (host.StartsWith("[") && host.EndsWith("]"))
		host.SetTo(hostName + 1, strlen(hostName) - 2);
	const bool isIPv6 = host.FindFirst(':') >= 0;
	connectRequest.SetToFormat("CONNECT %s%s%s:%d HTTP/1.0\r\n\r\n",
		isIPv6 ? "[" : "", host.String(), isIPv6 ? "]" : "", port);
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// Ported from RenkuOS f3b0660967.
	for (size_t offset = 0; offset < static_cast<size_t>(connectRequest.Length());) {
		ssize_t written = BSocket::Write(connectRequest.String() + offset,
			connectRequest.Length() - offset);
		if (written <= 0)
			return written == 0 ? B_ERROR : written;
		offset += written;
	}

	// Read the complete CONNECT response header. A single read is not
	// guaranteed to contain the full header, and the header must remain bounded
	// so a hostile or broken proxy cannot make this loop consume unbounded
	// memory or time.
	char buffer[4097];
	size_t length = 0;
	char* headerEnd = NULL;
	while (length < sizeof(buffer) - 1) {
		ssize_t bytesRead = BSocket::Read(buffer + length, sizeof(buffer) - 1 - length);
		if (bytesRead <= 0)
			return bytesRead == 0 ? B_ERROR : bytesRead;

		length += bytesRead;
		buffer[length] = '\0';
		headerEnd = strstr(buffer, "\r\n\r\n");
		if (headerEnd != NULL)
			break;
	}

	if (headerEnd == NULL)
		return B_BAD_DATA;

	char* lineEnd = strstr(buffer, "\r\n");
	if (lineEnd == NULL || lineEnd > headerEnd)
		return B_BAD_DATA;

	// Validate: HTTP/<digit(s)>.<digit(s)> SP <three digit status>
	if (lineEnd - buffer < 10 || strncmp(buffer, "HTTP/", 5) != 0)
		return B_BAD_DATA;

	char* cursor = buffer + 5;
	if (*cursor < '0' || *cursor > '9')
		return B_BAD_DATA;
	while (cursor < lineEnd && *cursor >= '0' && *cursor <= '9')
		cursor++;
	if (cursor >= lineEnd || *cursor != '.')
		return B_BAD_DATA;
	cursor++;
	if (cursor >= lineEnd || *cursor < '0' || *cursor > '9')
		return B_BAD_DATA;
	while (cursor < lineEnd && *cursor >= '0' && *cursor <= '9')
		cursor++;

	if (lineEnd - cursor < 4 || *cursor != ' '
		|| cursor[1] < '0' || cursor[1] > '9'
		|| cursor[2] < '0' || cursor[2] > '9'
		|| cursor[3] < '0' || cursor[3] > '9'
		|| (lineEnd - cursor > 4 && cursor[4] != ' ')) {
		return B_BAD_DATA;
	}

	int httpStatus = (cursor[1] - '0') * 100 + (cursor[2] - '0') * 10
		+ cursor[3] - '0';
	// SPDX-SnippetEnd
	if (httpStatus < 200 || httpStatus > 299)
		return B_BAD_VALUE;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	return _SetupConnect(host.String());
	// SPDX-SnippetEnd
}


