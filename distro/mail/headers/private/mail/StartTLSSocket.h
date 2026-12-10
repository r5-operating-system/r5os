/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */
#ifndef _START_TLS_SOCKET_H
#define _START_TLS_SOCKET_H


#include <SecureSocket.h>
#include <String.h>


/*!	A socket that starts in the clear and turns into TLS when the protocol
	says so: STARTTLS in SMTP (RFC 3207) and IMAP (RFC 2595), in the shape
	of BProxySecureSocket. Private to the mail kit.
*/
class BStartTLSSocket : public BSecureSocket {
public:
								BStartTLSSocket();
	virtual						~BStartTLSSocket();

	virtual	status_t			Connect(const BNetworkAddress& peer,
									bigtime_t timeout = B_INFINITE_TIMEOUT);
	virtual	void				Disconnect();

	virtual	status_t			WaitForReadable(bigtime_t timeout
									= B_INFINITE_TIMEOUT) const;

	virtual	ssize_t				Read(void* buffer, size_t size);
	virtual	ssize_t				Write(const void* buffer, size_t size);

			// After the server agreed: the TLS handshake, with the
			// certificate checked against the server's name.
			status_t			StartTLS();
			bool				IsSecure() const { return fSecure; }

private:
			BString				fHost;
			bool				fSecure;
};


#endif	// _START_TLS_SOCKET_H
