/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "IppTls.h"

#include <new>
#include <stdio.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <syslog.h>

#include <Certificate.h>
#include <NetworkAddress.h>
#include <Node.h>
#include <SecureSocket.h>
#include <String.h>

#include <R5PrintServer.h>
#include <SHA256.h>

#include "Socket.h"


static const bigtime_t kConnectTimeout = 10000000;


namespace {


// SHA-256 of the certificate as BCertificate::String() prints it (version,
// serial, issuer, subject, dates, public key and signature), in groups of
// two hex digits. BCertificate gives no access to the encoded certificate,
// so this is R5's own fingerprint, not the one a browser shows; it changes
// whenever the certificate changes.
BString
certificate_fingerprint(BCertificate& certificate)
{
	BString text = certificate.String();
	if (text.IsEmpty())
		return BString();

	SHA256 sha;
	sha.Init();
	sha.Update(text.String(), text.Length());
	const uint8* digest = sha.Digest();

	BString fingerprint;
	for (size_t i = 0; i < sha.DigestLength(); i++) {
		char hex[4];
		snprintf(hex, sizeof(hex), i == 0 ? "%02X" : ":%02X", digest[i]);
		fingerprint << hex;
	}
	return fingerprint;
}


class PrinterSecureSocket : public BSecureSocket {
public:
	PrinterSecureSocket(const char* printerFolder)
		:
		fFolder(printerFolder),
		fDecided(false),
		fTrusted(false),
		fChanged(false)
	{
	}

	bool Changed() const
	{
		return fChanged;
	}

	// Called during the handshake for a certificate that no certificate
	// authority vouches for: the printer's own. OpenSSL may call it more
	// than once for one connection (one call per problem it finds, or per
	// certificate of a chain); the first certificate decides.
	virtual bool CertificateVerificationFailed(BCertificate& certificate,
		const char*)
	{
		if (!fDecided) {
			fDecided = true;
			fTrusted = _Check(certificate);
		}
		return fTrusted;
	}

private:
	bool _Check(BCertificate& certificate)
	{
		if (fFolder == NULL)
			return true;
				// a printer that is being added: nothing to compare with

		BString fingerprint = certificate_fingerprint(certificate);
		if (fingerprint.IsEmpty())
			return false;

		BNode folder(fFolder);
		if (folder.InitCheck() != B_OK)
			return false;

		BString trusted;
		if (folder.ReadAttrString(R5_PSRV_PRINTER_ATTR_CERT, &trusted) != B_OK
			|| trusted.IsEmpty()) {
			// First use: keep it.
			if (folder.WriteAttrString(R5_PSRV_PRINTER_ATTR_CERT,
					&fingerprint) != B_OK) {
				return false;
			}
			folder.RemoveAttr(R5_PSRV_PRINTER_ATTR_CERT_NEW);
			return true;
		}

		if (trusted == fingerprint) {
			folder.RemoveAttr(R5_PSRV_PRINTER_ATTR_CERT_NEW);
			return true;
		}

		// Another certificate than the one this printer showed before: a
		// new one after a firmware update or a reset, or someone in
		// between. An administrator decides in Settings > Printers.
		folder.WriteAttrString(R5_PSRV_PRINTER_ATTR_CERT_NEW, &fingerprint);
		syslog(LOG_WARNING, "print_server: the TLS certificate of %s "
			"changed; refused\n", fFolder);
		fChanged = true;
		return false;
	}

	const char*	fFolder;
	bool		fDecided;
	bool		fTrusted;
	bool		fChanged;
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
ipp_tls_connect(const char* host, int port, const char* printerFolder,
	char* error, int errorSize)
{
	BNetworkAddress address(host, (uint16)port);
	if (address.InitCheck() != B_OK) {
		snprintf(error, errorSize, "cannot find %s", host);
		return NULL;
	}

	// Connect() after the object is made: a BSecureSocket that connects in
	// its constructor does the handshake before CertificateVerificationFailed()
	// above is in place, and BSecureSocket's own refuses every certificate.
	PrinterSecureSocket* socket = new(std::nothrow) PrinterSecureSocket(
		printerFolder);
	if (socket == NULL) {
		snprintf(error, errorSize, "out of memory");
		return NULL;
	}
	status_t status = socket->InitCheck();
	if (status == B_OK)
		status = socket->Connect(address, kConnectTimeout);
	if (status != B_OK) {
		if (socket->Changed()) {
			snprintf(error, errorSize, "The printer's security certificate "
				"has changed, so nothing was sent to it. If you expect this, "
				"for example after a firmware update, trust the new "
				"certificate in Settings > Printers.");
		} else {
			snprintf(error, errorSize, "TLS connection to %s:%d failed", host,
				port);
		}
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
