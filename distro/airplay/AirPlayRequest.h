/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_AIRPLAY_REQUEST_H
#define R5_AIRPLAY_REQUEST_H

#include <pthread.h>
#include <stddef.h>
#include <stdint.h>


// The part of the receiver that only needs POSIX: who is connected, and one
// request from the network. scripts/test-airplay-connections.sh runs it on a
// PC. All times are in microseconds.


// A sender uses one or two connections. Anybody on the network can open more.
static const int kAirPlayMaxClients = 8;

// Between two requests, for a connection that plays nothing.
static const int64_t kAirPlayQuietTimeout = 30 * 1000000LL;
// For the connection that plays: a sender may say nothing on it for hours
// while the sound arrives beside it, so this counts from the last sound. A
// sender that pauses sends none. (Shairport Sync ends a session after 120 s.)
static const int64_t kAirPlaySoundTimeout = 120 * 1000000LL;
// From the first byte of a request to its last one.
static const int64_t kAirPlayRequestTimeout = 10 * 1000000LL;


int64_t	airplay_now();

int		airplay_header_value(const char* request, const char* name, char* out,
			size_t capacity);


// Reads one request, and ends it with a 0 byte. *_body is its body, or NULL.
// "last_sound" gives the time of the last sound for this connection, or 0 when
// it plays nothing; it may be NULL. Returns the length, or -1 when the
// connection has to be closed: the other side did that, was quiet for too long,
// or sent something that does not fit.
int		airplay_read_request(int socket, char* buffer, size_t capacity,
			char** _body, int64_t (*last_sound)(void* cookie), void* cookie,
			int64_t quietTimeout = kAirPlayQuietTimeout,
			int64_t soundTimeout = kAirPlaySoundTimeout,
			int64_t requestTimeout = kAirPlayRequestTimeout);


// The connections there are now. Any thread.
class AirPlayClients {
public:
								AirPlayClients();
								~AirPlayClients();

	// false: there are too many already, or the receiver is closed
			bool				Add(int socket);
	// Closes the socket too, so nobody can shut down a new one of that number.
			void				RemoveAndClose(int socket);

	// While closed, no connection is taken. Those that exist are ended; their
	// threads notice, and remove them.
			void				SetClosed(bool closed);
			bool				IsClosed();
			int					Count();

private:
			pthread_mutex_t		fLock;
			int					fSockets[kAirPlayMaxClients];
			int					fCount;
			bool				fClosed;
};


#endif
