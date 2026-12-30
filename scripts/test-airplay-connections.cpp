/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Host test of the connections of the AirPlay receiver (#6510): how many there
	can be, how long one may say nothing, and which requests end it. Run by
	scripts/quality/host-tests.py --only scripts.
*/


#include "AirPlayRequest.cpp"

#include <stdio.h>


static int sFailed = 0;
static int64_t sLastSound = 0;


static void
check(bool ok, const char* what)
{
	printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok)
		sFailed++;
}


static int64_t
last_sound(void*)
{
	return sLastSound;
}


struct Pair {
	Pair()
	{
		if (socketpair(AF_UNIX, SOCK_STREAM, 0, fSockets) != 0)
			abort();
	}

	~Pair()
	{
		close(fSockets[0]);
		close(fSockets[1]);
	}

	void Send(const char* text)
	{
		if (send(fSockets[1], text, strlen(text), 0) < 0)
			abort();
	}

	int		fSockets[2];
};


/*!	Reads with short times: 200 ms without a word, 600 ms after the last sound,
	300 ms for a request.
*/
static int
read_one(Pair& pair, char* buffer, size_t capacity, char** _body)
{
	return airplay_read_request(pair.fSockets[0], buffer, capacity, _body,
		last_sound, NULL, 200000, 600000, 300000);
}


static void*
drip(void* cookie)
{
	// a byte every 50 ms, and never the end of the request
	for (int i = 0; i < 20; i++) {
		if (send((int)(intptr_t)cookie, "X", 1, MSG_NOSIGNAL) < 0)
			break;
		usleep(50000);
	}
	return NULL;
}


static void
test_requests()
{
	char buffer[256];
	char* body;
	{
		Pair pair;
		pair.Send("OPTIONS * RTSP/1.0\r\nCSeq: 1\r\n\r\n"
			"SET_PARAMETER x RTSP/1.0\r\ncontent-length: 5\r\n\r\nhello");
		check(read_one(pair, buffer, sizeof(buffer), &body) > 0
			&& strncmp(buffer, "OPTIONS", 7) == 0 && body == NULL,
			"a request without a body");
		check(read_one(pair, buffer, sizeof(buffer), &body) > 0 && body != NULL
			&& strcmp(body, "hello") == 0, "the next one, with a body");
		close(pair.fSockets[1]);
		pair.fSockets[1] = -1;
		check(read_one(pair, buffer, sizeof(buffer), &body) < 0,
			"the other side is gone");
	}

	const char* const kLengths[] = { "-1", "230", "2147483647",
		"99999999999999999999" };
	for (const char* length : kLengths) {
		Pair pair;
		char request[128];
		snprintf(request, sizeof(request),
			"ANNOUNCE x RTSP/1.0\r\nContent-Length: %s\r\n\r\nabc", length);
		pair.Send(request);
		char what[64];
		snprintf(what, sizeof(what), "refused: a body of %s", length);
		check(read_one(pair, buffer, sizeof(buffer), &body) < 0, what);
	}
	{
		Pair pair;
		pair.Send("ANNOUNCE x RTSP/1.0\r\nContent-Length: 10\r\n\r\nabc");
		check(read_one(pair, buffer, sizeof(buffer), &body) < 0,
			"refused: a body that stops halfway");
	}
	{
		Pair pair;
		char request[512];
		memset(request, 'A', sizeof(request) - 1);
		request[sizeof(request) - 1] = '\0';
		pair.Send(request);
		check(read_one(pair, buffer, sizeof(buffer), &body) < 0,
			"refused: a header that does not fit");
	}
}


static void
test_quiet()
{
	char buffer[256];
	char* body;
	{
		Pair pair;
		const int64_t start = airplay_now();
		check(read_one(pair, buffer, sizeof(buffer), &body) < 0
			&& airplay_now() - start < 450000, "a quiet connection ends");
	}
	{
		Pair pair;
		sLastSound = airplay_now();
		const int64_t start = airplay_now();
		const bool ended = read_one(pair, buffer, sizeof(buffer), &body) < 0;
		const int64_t time = airplay_now() - start;
		sLastSound = 0;
		check(ended && time > 500000 && time < 900000,
			"one that plays stays until after the last sound");
	}
	{
		Pair pair;
		pthread_t thread;
		pthread_create(&thread, NULL, drip,
			(void*)(intptr_t)pair.fSockets[1]);
		const int64_t start = airplay_now();
		check(read_one(pair, buffer, sizeof(buffer), &body) < 0
			&& airplay_now() - start < 600000,
			"a request that comes in a byte at a time ends");
		pthread_join(thread, NULL);
	}
}


static void
test_clients()
{
	AirPlayClients clients;
	int peers[kAirPlayMaxClients + 1];
	int mine[kAirPlayMaxClients + 1];
	for (int i = 0; i <= kAirPlayMaxClients; i++) {
		int sockets[2];
		if (socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) != 0)
			abort();
		mine[i] = sockets[0];
		peers[i] = sockets[1];
	}

	bool all = true;
	for (int i = 0; i < kAirPlayMaxClients; i++)
		all &= clients.Add(mine[i]);
	check(all, "as many connections as there may be");
	check(!clients.Add(mine[kAirPlayMaxClients]), "refused: one more");

	clients.RemoveAndClose(mine[0]);
	check(clients.Add(mine[kAirPlayMaxClients]), "one more after one left");

	clients.SetClosed(true);
	bool ended = true;
	for (int i = 1; i <= kAirPlayMaxClients; i++) {
		char byte;
		ended &= recv(peers[i], &byte, 1, 0) == 0;
	}
	check(ended, "all end when the desktop leaves the screen");
	for (int i = 1; i <= kAirPlayMaxClients; i++)
		clients.RemoveAndClose(mine[i]);
	check(clients.Count() == 0, "nobody is left");

	int sockets[2];
	if (socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) != 0)
		abort();
	check(!clients.Add(sockets[0]), "refused: a new one, not on the screen");
	clients.SetClosed(false);
	check(clients.Add(sockets[0]), "taken again, on the screen");
	clients.RemoveAndClose(sockets[0]);
	close(sockets[1]);
	for (int peer : peers)
		close(peer);
}


int
main()
{
	test_requests();
	test_quiet();
	test_clients();
	printf("test-airplay-connections: %s\n", sFailed == 0 ? "ok" : "FAILED");
	return sFailed == 0 ? 0 : 1;
}
