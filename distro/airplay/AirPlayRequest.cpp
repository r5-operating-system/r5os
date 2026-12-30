/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "AirPlayRequest.h"

#include <errno.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>


int64_t
airplay_now()
{
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	return now.tv_sec * 1000000LL + now.tv_nsec / 1000;
}


int
airplay_header_value(const char* request, const char* name, char* out,
	size_t capacity)
{
	const char* line = request;
	const size_t nameLength = strlen(name);

	out[0] = '\0';
	while (line != NULL && *line != '\0') {
		if (strncasecmp(line, name, nameLength) == 0
			&& line[nameLength] == ':') {
			line += nameLength + 1;
			while (*line == ' ' || *line == '\t')
				line++;
			size_t length = 0;
			while (line[length] != '\0' && line[length] != '\r'
				&& line[length] != '\n' && length + 1 < capacity) {
				length++;
			}
			memcpy(out, line, length);
			out[length] = '\0';
			return 0;
		}
		line = strchr(line, '\n');
		if (line != NULL)
			line++;
	}
	return -1;
}


/*!	Reads what there is, at most \a size bytes. Gives up at \a deadline. */
static ssize_t
receive_before(int socket, char* buffer, size_t size, int64_t deadline)
{
	for (;;) {
		const int64_t left = deadline - airplay_now();
		if (left <= 0)
			return -1;

		struct pollfd descriptor;
		descriptor.fd = socket;
		descriptor.events = POLLIN;
		descriptor.revents = 0;
		const int ready = poll(&descriptor, 1, (int)(left / 1000) + 1);
		if (ready < 0 && errno != EINTR)
			return -1;
		if (ready <= 0)
			continue;

		const ssize_t got = recv(socket, buffer, size, 0);
		if (got < 0 && errno == EINTR)
			continue;
		return got;
	}
}


/*!	Waits for the next request. Returns false when the connection was quiet for
	too long.
*/
static bool
wait_for_request(int socket, int64_t (*last_sound)(void* cookie), void* cookie,
	int64_t quietTimeout, int64_t soundTimeout)
{
	const int64_t start = airplay_now();
	for (;;) {
		const int64_t sound = last_sound != NULL ? last_sound(cookie) : 0;
		int64_t deadline = start + quietTimeout;
		if (sound != 0 && sound + soundTimeout > deadline)
			deadline = sound + soundTimeout;

		int64_t left = deadline - airplay_now();
		if (left <= 0)
			return false;

		struct pollfd descriptor;
		descriptor.fd = socket;
		descriptor.events = POLLIN;
		descriptor.revents = 0;
		const int ready = poll(&descriptor, 1, (int)(left / 1000) + 1);
		if (ready > 0)
			return true;
		if (ready < 0 && errno != EINTR)
			return false;
	}
}


int
airplay_read_request(int socket, char* buffer, size_t capacity, char** _body,
	int64_t (*last_sound)(void* cookie), void* cookie, int64_t quietTimeout,
	int64_t soundTimeout, int64_t requestTimeout)
{
	*_body = NULL;
	if (!wait_for_request(socket, last_sound, cookie, quietTimeout,
			soundTimeout)) {
		return -1;
	}

	const int64_t deadline = airplay_now() + requestTimeout;
	size_t length = 0;
	bool complete = false;
	while (!complete && length + 1 < capacity) {
		if (receive_before(socket, buffer + length, 1, deadline) <= 0)
			return -1;
		length++;
		buffer[length] = '\0';
		complete = length >= 4
			&& strcmp(buffer + length - 4, "\r\n\r\n") == 0;
	}
	if (!complete)
		return -1;

	// A body that does not fit ends the connection: left unread, it would be
	// taken for the next request.
	char value[32];
	long content = 0;
	if (airplay_header_value(buffer, "Content-Length", value, sizeof(value))
			== 0) {
		content = strtol(value, NULL, 10);
	}
	if (content < 0 || (unsigned long)content > capacity - 1 - length)
		return -1;
	if (content == 0)
		return (int)length;

	*_body = buffer + length;
	const size_t end = length + (size_t)content;
	while (length < end) {
		const ssize_t got = receive_before(socket, buffer + length,
			end - length, deadline);
		if (got <= 0)
			return -1;
		length += (size_t)got;
	}
	buffer[length] = '\0';
	return (int)length;
}


// #pragma mark - AirPlayClients


AirPlayClients::AirPlayClients()
	:
	fSockets(),
	fCount(0),
	fClosed(false)
{
	pthread_mutex_init(&fLock, NULL);
}


AirPlayClients::~AirPlayClients()
{
	pthread_mutex_destroy(&fLock);
}


bool
AirPlayClients::Add(int socket)
{
	pthread_mutex_lock(&fLock);
	const bool added = !fClosed && fCount < kAirPlayMaxClients;
	if (added)
		fSockets[fCount++] = socket;
	pthread_mutex_unlock(&fLock);
	return added;
}


void
AirPlayClients::RemoveAndClose(int socket)
{
	pthread_mutex_lock(&fLock);
	for (int i = 0; i < fCount; i++) {
		if (fSockets[i] == socket) {
			fSockets[i] = fSockets[--fCount];
			break;
		}
	}
	close(socket);
	pthread_mutex_unlock(&fLock);
}


void
AirPlayClients::SetClosed(bool closed)
{
	pthread_mutex_lock(&fLock);
	fClosed = closed;
	if (closed) {
		for (int i = 0; i < fCount; i++)
			shutdown(fSockets[i], SHUT_RDWR);
	}
	pthread_mutex_unlock(&fLock);
}


bool
AirPlayClients::IsClosed()
{
	pthread_mutex_lock(&fLock);
	const bool closed = fClosed;
	pthread_mutex_unlock(&fLock);
	return closed;
}


int
AirPlayClients::Count()
{
	pthread_mutex_lock(&fLock);
	const int count = fCount;
	pthread_mutex_unlock(&fLock);
	return count;
}
