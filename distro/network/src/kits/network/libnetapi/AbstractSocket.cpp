/*
 * Copyright 2011, Axel Dörfler, axeld@pinc-software.de.
 * Copyright 2016, Rene Gollent, rene@gollent.com.
 * Distributed under the terms of the MIT License.
 */


#include <AbstractSocket.h>

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/poll.h>
#include <sys/time.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <unistd.h>

#include <NetworkAddressResolver.h>
#include <OS.h>
// SPDX-SnippetEnd


//#define TRACE_SOCKET
#ifdef TRACE_SOCKET
#	define TRACE(x...) printf(x)
#else
#	define TRACE(x...) ;
#endif


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT

// Connecting to a host name tries every address of that host, the way
// RFC 8305 ("Happy Eyeballs" version 2) describes: the address the caller
// gave goes first; when it has not answered within the connection attempt
// delay, the host's other addresses follow one by one, alternating between
// IPv6 and IPv4, while the earlier attempts keep running. The first
// connection that is made wins. Before this, a host with an IPv6 address
// that could not be reached cost the whole TCP connect timeout and then
// failed, even when its IPv4 address worked.

static const bigtime_t kConnectionAttemptDelay = 250000;
	// RFC 8305, section 5: the recommended connection attempt delay
static const bigtime_t kMaxConnectTimeout = 75000000;
	// TCP_CONNECTION_TIMEOUT of the TCP module: no single connect() waits
	// longer than this, so all attempts together do not either
static const int32 kMaxConnectAttempts = 16;


/*!	Opens a non-blocking socket for \a address, binds it like Connect()
	does, and starts connecting.
	Returns \c B_OK when the connection was made at once,
	\c B_WOULD_BLOCK when it is under way, or an error; \a _fd is set in
	the first two cases.
*/
static status_t
start_connect_attempt(const BNetworkAddress& address, int type, int& _fd)
{
	int fd = socket(address.Family(), type, 0);
	if (fd < 0)
		return errno;

	status_t status = B_OK;
	int value = 1;
	BNetworkAddress local;
	if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &value, sizeof(value)) != 0)
		status = errno;
	else if (local.SetToWildcard(address.Family()) == B_OK
		&& bind(fd, local, local.Length()) != 0) {
		status = errno;
	}

	int flags = fcntl(fd, F_GETFL, 0);
	if (status == B_OK
		&& (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) != 0)) {
		status = errno;
	}

	if (status == B_OK) {
		if (connect(fd, address, address.Length()) == 0)
			status = B_OK;
		else if (errno == EINPROGRESS || errno == EALREADY)
			status = B_WOULD_BLOCK;
		else
			status = errno;
	}

	if (status != B_OK && status != B_WOULD_BLOCK) {
		TRACE("connect attempt to %s: %s\n", address.ToString().String(),
			strerror(status));
		close(fd);
		return status;
	}

	_fd = fd;
	return status;
}


/*!	Adds the addresses of \a peer's host name to \a candidates, after the
	first one (\a peer itself), alternating between the address families,
	starting with the family \a peer does not have (RFC 8305, section 4).
	Every candidate keeps the host name and port of \a peer, so that a
	secure socket still sends the right server name.
*/
static void
add_other_addresses(const BNetworkAddress& peer, BNetworkAddress* candidates,
	int32& _count)
{
	BReference<const BNetworkAddressResolver> resolver
		= BNetworkAddressResolver::Resolve(peer.HostName().String(),
			peer.Port(), 0);
	if (!resolver.IsSet() || resolver->InitCheck() != B_OK)
		return;

	// Collect the other addresses per family, in the resolver's order
	BNetworkAddress sameFamily[kMaxConnectAttempts];
	BNetworkAddress otherFamily[kMaxConnectAttempts];
	int32 sameCount = 0;
	int32 otherCount = 0;

	uint32 cookie = 0;
	BNetworkAddress address = peer;
		// BNetworkAddressResolver::GetNextAddress() only replaces the
		// socket address, the host name of the copy stays
	while (resolver->GetNextAddress(&cookie, address) == B_OK) {
		if (address.Equals(peer))
			continue;
		if (address.Family() == peer.Family()) {
			if (sameCount < kMaxConnectAttempts)
				sameFamily[sameCount++] = address;
		} else if (address.Family() == AF_INET || address.Family() == AF_INET6) {
			if (otherCount < kMaxConnectAttempts)
				otherFamily[otherCount++] = address;
		}
	}

	int32 count = _count;
	int32 same = 0;
	int32 other = 0;
	while (count < kMaxConnectAttempts
		&& (same < sameCount || other < otherCount)) {
		if (other < otherCount)
			candidates[count++] = otherFamily[other++];
		if (count < kMaxConnectAttempts && same < sameCount)
			candidates[count++] = sameFamily[same++];
	}
	_count = count;
}


/*!	Connects a stream socket to \a peer, or to another address of its host
	name if \a peer cannot be reached, as described above.
	On success, \a _fd is a connected, blocking socket, and \a _connected
	is the address it is connected to, with \a peer's host name.
*/
static status_t
connect_to_any_address(const BNetworkAddress& peer, int type,
	bigtime_t timeout, int& _fd, BNetworkAddress& _connected)
{
	if (timeout > kMaxConnectTimeout)
		timeout = kMaxConnectTimeout;
	const bigtime_t deadline = system_time() + timeout;

	BNetworkAddress candidates[kMaxConnectAttempts];
	int32 candidateCount = 1;
	candidates[0] = peer;
	bool resolved = false;

	struct pollfd attempts[kMaxConnectAttempts];
	int32 attemptAddress[kMaxConnectAttempts];
	int32 attemptCount = 0;
	int32 nextCandidate = 0;
	bigtime_t nextStart = 0;

	status_t firstError = B_OK;
	int winner = -1;
	int32 winnerAddress = -1;
	status_t result = B_OK;

	while (winner < 0) {
		bigtime_t now = system_time();
		if (now >= deadline) {
			result = B_TIMED_OUT;
			break;
		}

		bool due = now >= nextStart || attemptCount == 0;

		// Start the next attempt when its time has come, or at once when
		// nothing is running anymore
		if (due && nextCandidate < candidateCount) {
			int fd = -1;
			status_t status = start_connect_attempt(candidates[nextCandidate],
				type, fd);
			if (status == B_OK) {
				winner = fd;
				winnerAddress = nextCandidate;
				break;
			}
			if (status == B_WOULD_BLOCK) {
				attempts[attemptCount].fd = fd;
				attempts[attemptCount].events = POLLOUT;
				attempts[attemptCount].revents = 0;
				attemptAddress[attemptCount] = nextCandidate;
				attemptCount++;
				nextStart = now + kConnectionAttemptDelay;
			} else {
				if (firstError == B_OK)
					firstError = status;
				nextStart = now;
			}
			nextCandidate++;
			continue;
		}

		// The first address did not answer in time: look up the others
		if (due && !resolved) {
			resolved = true;
			add_other_addresses(peer, candidates, candidateCount);
			continue;
		}

		if (attemptCount == 0) {
			// Every address failed
			result = firstError != B_OK ? firstError : B_ERROR;
			break;
		}

		bigtime_t waitUntil = deadline;
		if ((nextCandidate < candidateCount || !resolved)
			&& nextStart < waitUntil) {
			waitUntil = nextStart;
		}
		int millis = 0;
		if (waitUntil > now)
			millis = (int)((waitUntil - now + 999) / 1000);

		int count = poll(attempts, attemptCount, millis);
		if (count < 0) {
			// A signal ends the wait, as it ended a blocking connect():
			// BNetworkRequest::Stop() relies on that.
			result = errno;
			break;
		}
		if (count == 0)
			continue;

		for (int32 i = 0; i < attemptCount; i++) {
			if (attempts[i].revents == 0)
				continue;

			int error = 0;
			socklen_t length = sizeof(error);
			if (getsockopt(attempts[i].fd, SOL_SOCKET, SO_ERROR, &error,
					&length) != 0) {
				error = errno;
			}
			if (error == 0) {
				sockaddr_storage address;
				socklen_t addressLength = sizeof(address);
				if (getpeername(attempts[i].fd, (sockaddr*)&address,
						&addressLength) != 0) {
					error = errno != 0 ? errno : ENOTCONN;
				}
			}

			if (error == 0) {
				winner = attempts[i].fd;
				winnerAddress = attemptAddress[i];
				attempts[i] = attempts[attemptCount - 1];
				attemptAddress[i] = attemptAddress[attemptCount - 1];
				attemptCount--;
				break;
			}

			TRACE("connect attempt to %s: %s\n",
				candidates[attemptAddress[i]].ToString().String(),
				strerror(error));
			if (firstError == B_OK)
				firstError = error;
			close(attempts[i].fd);
			attempts[i] = attempts[attemptCount - 1];
			attemptAddress[i] = attemptAddress[attemptCount - 1];
			attemptCount--;
			i--;

			// RFC 8305, section 5: a failed attempt starts the next one
			nextStart = now;
		}
	}

	for (int32 i = 0; i < attemptCount; i++)
		close(attempts[i].fd);

	if (winner < 0)
		return result;

	int flags = fcntl(winner, F_GETFL, 0);
	if (flags < 0 || fcntl(winner, F_SETFL, flags & ~O_NONBLOCK) != 0) {
		status_t status = errno;
		close(winner);
		return status;
	}

	_fd = winner;
	_connected = candidates[winnerAddress];
	return B_OK;
}
// SPDX-SnippetEnd


BAbstractSocket::BAbstractSocket()
	:
	fInitStatus(B_NO_INIT),
	fSocket(-1),
	fIsBound(false),
	fIsConnected(false),
	fIsListening(false)
{
}


BAbstractSocket::BAbstractSocket(const BAbstractSocket& other)
	:
	fInitStatus(other.fInitStatus),
	fLocal(other.fLocal),
	fPeer(other.fPeer),
	fIsConnected(other.fIsConnected),
	fIsListening(other.fIsListening)
{
	fSocket = dup(other.fSocket);
	if (fSocket < 0)
		fInitStatus = errno;
}


BAbstractSocket::~BAbstractSocket()
{
	Disconnect();
}


status_t
BAbstractSocket::InitCheck() const
{
	return fInitStatus;
}


bool
BAbstractSocket::IsBound() const
{
	return fIsBound;
}


bool
BAbstractSocket::IsListening() const
{
	return fIsListening;
}


bool
BAbstractSocket::IsConnected() const
{
	return fIsConnected;
}


status_t
BAbstractSocket::Listen(int backlog)
{
	if (!fIsBound)
		return B_NO_INIT;

	if (listen(Socket(), backlog) != 0)
		return fInitStatus = errno;

	fIsListening = true;
	return B_OK;
}


void
BAbstractSocket::Disconnect()
{
	if (fSocket < 0)
		return;

	TRACE("%p: BAbstractSocket::Disconnect()\n", this);

	close(fSocket);
	fSocket = -1;
	fIsConnected = false;
	fIsBound = false;
}


status_t
BAbstractSocket::SetTimeout(bigtime_t timeout)
{
	if (timeout < 0)
		timeout = 0;

	struct timeval tv;
	tv.tv_sec = timeout / 1000000LL;
	tv.tv_usec = timeout % 1000000LL;

	if (setsockopt(fSocket, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(timeval)) != 0
		|| setsockopt(fSocket, SOL_SOCKET, SO_RCVTIMEO, &tv,
			sizeof(timeval)) != 0) {
		return errno;
	}

	return B_OK;
}


bigtime_t
BAbstractSocket::Timeout() const
{
	struct timeval tv;
	socklen_t size = sizeof(tv);
	if (getsockopt(fSocket, SOL_SOCKET, SO_SNDTIMEO, &tv, &size) != 0)
		return B_INFINITE_TIMEOUT;

	return tv.tv_sec * 1000000LL + tv.tv_usec;
}


const BNetworkAddress&
BAbstractSocket::Local() const
{
	return fLocal;
}


const BNetworkAddress&
BAbstractSocket::Peer() const
{
	return fPeer;
}


size_t
BAbstractSocket::MaxTransmissionSize() const
{
	return SSIZE_MAX;
}


status_t
BAbstractSocket::WaitForReadable(bigtime_t timeout) const
{
	return _WaitFor(POLLIN, timeout);
}


status_t
BAbstractSocket::WaitForWritable(bigtime_t timeout) const
{
	return _WaitFor(POLLOUT, timeout);
}


int
BAbstractSocket::Socket() const
{
	return fSocket;
}


//	#pragma mark - protected


status_t
BAbstractSocket::Bind(const BNetworkAddress& local, bool reuseAddr, int type)
{
	fInitStatus = _OpenIfNeeded(local.Family(), type);
	if (fInitStatus != B_OK)
		return fInitStatus;

	if (reuseAddr) {
		int value = 1;
		if (setsockopt(Socket(), SOL_SOCKET, SO_REUSEADDR, &value,
				sizeof(value)) != 0) {
			return fInitStatus = errno;
		}
	}

	if (bind(fSocket, local, local.Length()) != 0)
		return fInitStatus = errno;

	fIsBound = true;
	_UpdateLocalAddress();
	return B_OK;
}


status_t
BAbstractSocket::Connect(const BNetworkAddress& peer, int type,
	bigtime_t timeout)
{
	Disconnect();

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A stream socket to a host name may use any address of that host
	if (type == SOCK_STREAM && timeout > 0 && peer.HostName().Length() > 0
		&& (peer.Family() == AF_INET || peer.Family() == AF_INET6)) {
		int fd = -1;
		BNetworkAddress connected;
		status_t status = connect_to_any_address(peer, type, timeout, fd,
			connected);
		if (status != B_OK)
			return fInitStatus = status;

		fSocket = fd;
		fIsBound = true;
		fInitStatus = SetTimeout(timeout);
		if (fInitStatus != B_OK) {
			status = fInitStatus;
			Disconnect();
			return fInitStatus = status;
		}

		fIsConnected = true;
		fPeer = connected;
		_UpdateLocalAddress();

		TRACE("%p: connected to %s (local %s)\n", this,
			connected.ToString().String(), fLocal.ToString().String());

		return fInitStatus = B_OK;
	}
	// SPDX-SnippetEnd

	fInitStatus = _OpenIfNeeded(peer.Family(), type);
	if (fInitStatus == B_OK)
		fInitStatus = SetTimeout(timeout);

	if (fInitStatus == B_OK && !IsBound()) {
		// Bind to ADDR_ANY, if the address family supports it
		BNetworkAddress local;
		if (local.SetToWildcard(peer.Family()) == B_OK)
			fInitStatus = Bind(local, true);
	}
	if (fInitStatus != B_OK)
		return fInitStatus;

	BNetworkAddress normalized = peer;
	while (true) {
		if (connect(fSocket, normalized, normalized.Length()) == 0)
			break;
		if (errno == EINTR)
			continue;

		TRACE("%p: connecting to %s: %s\n", this,
			normalized.ToString().c_str(), strerror(errno));
		return fInitStatus = errno;
	}

	fIsConnected = true;
	fPeer = normalized;
	_UpdateLocalAddress();

	TRACE("%p: connected to %s (local %s)\n", this, peer.ToString().c_str(),
		fLocal.ToString().c_str());

	return fInitStatus = B_OK;
}


status_t
BAbstractSocket::AcceptNext(int& _acceptedSocket, BNetworkAddress& _peer)
{
	sockaddr_storage source;
	socklen_t sourceLength = sizeof(sockaddr_storage);

	int fd = accept(fSocket, (sockaddr*)&source, &sourceLength);
	if (fd < 0)
		return fd;

	_peer.SetTo(source);
	_acceptedSocket = fd;
	return B_OK;
}


//	#pragma mark - private


status_t
BAbstractSocket::_OpenIfNeeded(int family, int type)
{
	if (fSocket >= 0)
		return B_OK;

	fSocket = socket(family, type, 0);
	if (fSocket < 0)
		return errno;

	TRACE("%p: socket opened FD %d\n", this, fSocket);
	return B_OK;
}


status_t
BAbstractSocket::_UpdateLocalAddress()
{
	socklen_t localLength = sizeof(sockaddr_storage);
	if (getsockname(fSocket, fLocal, &localLength) != 0)
		return errno;

	return B_OK;
}


status_t
BAbstractSocket::_WaitFor(int flags, bigtime_t timeout) const
{
	if (fInitStatus != B_OK)
		return fInitStatus;

	int millis = 0;
	if (timeout == B_INFINITE_TIMEOUT)
		millis = -1;
	if (timeout > 0)
		millis = timeout / 1000;

	struct pollfd entry;
	entry.fd = Socket();
	entry.events = flags;

	int result;
	do {
		result = poll(&entry, 1, millis);
	} while (result == -1 && errno == EINTR);
	if (result < 0)
		return errno;
	if (result == 0)
		return millis > 0 ? B_TIMED_OUT : B_WOULD_BLOCK;

	return B_OK;
}
