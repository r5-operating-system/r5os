/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "IppTls.h"

#include <new>
#include <stdio.h>
#include <sys/socket.h>
#include <sys/time.h>

#include <Certificate.h>
#include <NetworkAddress.h>
#include <SecureSocket.h>

#include "Socket.h"


static const bigtime_t kConnectTimeout = 10000000;


namespace {


class PrinterSecureSocket : public BSecureSocket {
public:
	PrinterSecureSocket(const BNetworkAddress& peer)
		:
		BSecureSocket(peer, kConnectTimeout)
	{
	}

	// A printer signs its own certificate. Accept it, as CUPS does on the
	// local network; there is no one to ask while a job prints.
	virtual bool CertificateVerificationFailed(BCertificate&, const char*)
	{
		return true;
	}
};


class TlsLayer : public SocketLayer {
public:
	TlsLayer(PrinterSecureSocket* socket)
		:
		fSocket(socket)
	{
	}

	virtual ~TlsLayer()
	{
		delete fSocket;
	}

	virtual int read(char* buffer, int size)
	{
		ssize_t result = fSocket->Read(buffer, size);
		return result < 0 ? -1 : (int)result;
	}

	virtual int write(const char* buffer, int size)
	{
		ssize_t result = fSocket->Write(buffer, size);
		return result < 0 ? -1 : (int)result;
	}

private:
	PrinterSecureSocket*	fSocket;
};


}	// namespace


SocketLayer*
ipp_tls_connect(const char* host, int port, char* error, int errorSize)
{
	BNetworkAddress address(host, (uint16)port);
	if (address.InitCheck() != B_OK) {
		snprintf(error, errorSize, "cannot find %s", host);
		return NULL;
	}

	PrinterSecureSocket* socket = new(std::nothrow) PrinterSecureSocket(
		address);
	if (socket == NULL || socket->InitCheck() != B_OK) {
		snprintf(error, errorSize, "TLS connection to %s:%d failed", host,
			port);
		delete socket;
		return NULL;
	}

	// BSecureSocket gave reads and writes the 10 second connect time. Reads
	// get the same limit as a plain connection (Socket.h). Writes get none:
	// a printer without paper stops reading, and the job must wait for it.
	timeval readTimeout;
	readTimeout.tv_sec = kSocketReadTimeout;
	readTimeout.tv_usec = 0;
	timeval noTimeout;
	noTimeout.tv_sec = 0;
	noTimeout.tv_usec = 0;
	setsockopt(socket->Socket(), SOL_SOCKET, SO_RCVTIMEO, &readTimeout,
		sizeof(readTimeout));
	setsockopt(socket->Socket(), SOL_SOCKET, SO_SNDTIMEO, &noTimeout,
		sizeof(noTimeout));

	SocketLayer* layer = new(std::nothrow) TlsLayer(socket);
	if (layer == NULL)
		delete socket;
	return layer;
}
