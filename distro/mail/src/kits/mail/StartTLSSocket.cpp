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


#include <StartTLSSocket.h>


BStartTLSSocket::BStartTLSSocket()
	:
	BSecureSocket(),
	fSecure(false)
{
}


BStartTLSSocket::~BStartTLSSocket()
{
}


status_t
BStartTLSSocket::Connect(const BNetworkAddress& peer, bigtime_t timeout)
{
	status_t status = InitCheck();
	if (status != B_OK)
		return status;

	fSecure = false;
	status = BSocket::Connect(peer, timeout);
	if (status != B_OK)
		return status;

	fHost = peer.HostName();
	return B_OK;
}


void
BStartTLSSocket::Disconnect()
{
	if (fSecure)
		BSecureSocket::Disconnect();
	else
		BSocket::Disconnect();
	fSecure = false;
}


status_t
BStartTLSSocket::WaitForReadable(bigtime_t timeout) const
{
	if (fSecure)
		return BSecureSocket::WaitForReadable(timeout);
	return BSocket::WaitForReadable(timeout);
}


ssize_t
BStartTLSSocket::Read(void* buffer, size_t size)
{
	if (fSecure)
		return BSecureSocket::Read(buffer, size);
	return BSocket::Read(buffer, size);
}


ssize_t
BStartTLSSocket::Write(const void* buffer, size_t size)
{
	if (fSecure)
		return BSecureSocket::Write(buffer, size);
	return BSocket::Write(buffer, size);
}


status_t
BStartTLSSocket::StartTLS()
{
	if (!IsConnected())
		return B_ERROR;
	if (fSecure)
		return B_OK;

	status_t status = _SetupConnect(fHost.String());
	if (status == B_OK)
		fSecure = true;
	return status;
}
