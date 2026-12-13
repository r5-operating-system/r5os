// Sun, 18 Jun 2000
// Y.Takagi
/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */

#ifndef __Socket_H
#define __Socket_H

#include <iostream>

#include <string>

#if (!__MWERKS__)
using namespace std;
#else 
#define std
#endif

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// An encrypted connection (IPPS) that a Socket reads and writes through
// instead of a plain TCP socket. The IPP transport and print_server make
// one (IppTls.cpp); the other transports never do.
class SocketLayer {
public:
	virtual ~SocketLayer() {}
	virtual int read(char *buffer, int size) = 0;
	virtual int write(const char *buffer, int size) = 0;
};

// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// How long one read waits for the printer, in seconds. A printer that stops
// answering fails the job or the status check, instead of holding the queue
// for ever. Writes have no limit: a printer without paper stops reading
// until someone fills the tray.
static const int kSocketReadTimeout = 60;

// SPDX-SnippetEnd
class Socket {
public:
	Socket(const char *host, int port);
	Socket(const char *host, int port, int localPort);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// Takes "layer", which is already connected.
	explicit Socket(SocketLayer *layer);
// SPDX-SnippetEnd
	~Socket();

	bool operator !() const;
	bool good() const;
	bool fail() const;

	void close();
	int read(char *buffer, int size, int flags = 0);
	int write(const char *buffer, int size, int flags = 0);

	istream &getInputStream();
	ostream &getOutputStream();

	int getPort() const;
	const char *getLastError() const;

private:
	Socket(const Socket &);
	Socket &operator = (const Socket &);
	void open();

	string  __host;
	int     __port;
	int     __localPort;
	int     __sock;
	istream *__is;
	ostream *__os;
	bool    __error;
	char    __error_msg[256];
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	SocketLayer *__layer;
// SPDX-SnippetEnd
};

inline int Socket::getPort() const
{
	return __port;
}

inline const char *Socket::getLastError() const
{
	return __error_msg;
}

#endif // __Socket_H
