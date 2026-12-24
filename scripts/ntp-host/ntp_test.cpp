// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// Runs Time's NTP client (distro/rest/src/preferences/time/ntp.cpp, #5668
// and audit N15) against a server in this program that gives good and bad
// answers. Only a good one may set the clock. Start: scripts/test-ntp-client.sh

#include <functional>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <thread>
#include <unistd.h>

#include "OS.h"
#include "ntp.h"

int gServerPort;
static bigtime_t sClockSet;
static const uint32 k1900To1970 = 2208988800UL;
static int sFailures;


bigtime_t
real_time_clock_usecs()
{
	timespec now;
	clock_gettime(CLOCK_REALTIME, &now);
	return now.tv_sec * 1000000LL + now.tv_nsec / 1000;
}


void set_real_time_clock_usecs(bigtime_t time) { sClockSet = time; }
void r5_admin_set_clock(time_t time) { sClockSet = time * 1000000LL; }


static int
udp_socket(int* port)
{
	int fd = socket(AF_INET, SOCK_DGRAM, 0);
	sockaddr_in address = {};
	address.sin_family = AF_INET;
	address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	socklen_t length = sizeof(address);
	if (fd < 0 || bind(fd, (sockaddr*)&address, length) != 0
		|| getsockname(fd, (sockaddr*)&address, &length) != 0) {
		perror("socket");
		exit(2);
	}
	*port = ntohs(address.sin_port);
	return fd;
}


/*!	One question. The server's clock is an hour ahead. "change" may spoil the
	answer; with "stranger" it is sent from another port.
*/
static void
run(const char* name, bool wantSet, std::function<void(uint32*)> change,
	bool stranger = false)
{
	int strangerPort;
	int server = udp_socket(&gServerPort);
	int other = udp_socket(&strangerPort);
	sClockSet = 0;

	std::thread thread([&]() {
		uint32 packet[12];
		sockaddr_in client;
		socklen_t length = sizeof(client);
		if (recvfrom(server, packet, sizeof(packet), 0, (sockaddr*)&client,
				&length) != sizeof(packet)) {
			return;
		}
		uint32 question[2] = {packet[10], packet[11]};
		memset(packet, 0, sizeof(packet));
		uint8* bytes = (uint8*)packet;
		bytes[0] = (3 << 3) | 4;
			// no leap warning, version 3, server
		bytes[1] = 2;
			// stratum
		packet[6] = question[0];
		packet[7] = question[1];
		bigtime_t now = real_time_clock_usecs() + 3600 * 1000000LL;
		packet[8] = packet[10] = htonl(now / 1000000 + k1900To1970);
		packet[9] = packet[11]
			= htonl((uint64_t)(now % 1000000) * 0x100000000ULL / 1000000);
		change(packet);
		sendto(stranger ? other : server, packet, sizeof(packet), 0,
			(sockaddr*)&client, length);
	});

	const char* error = "";
	int32 code = 0;
	status_t status = ntp_update_time("test", &error, &code);
	thread.join();
	close(server);
	close(other);

	bigtime_t ahead = sClockSet - real_time_clock_usecs();
	bool good = wantSet
		? status == B_OK && llabs(ahead - 3600 * 1000000LL) < 1100000
		: status != B_OK && sClockSet == 0;
	printf("%s %s\n", good ? "PASS" : "FAIL", name);
	if (!good)
		sFailures++;
}


int
main()
{
	run("a good answer sets the clock", true, [](uint32*) {});
	run("an answer to another question", false,
		[](uint32* packet) { packet[7] ^= 1; });
	run("no question in the answer", false,
		[](uint32* packet) { packet[6] = packet[7] = 0; });
	run("a client packet", false,
		[](uint32* packet) { ((uint8*)packet)[0] = (3 << 3) | 3; });
	run("asked too often (stratum 0)", false,
		[](uint32* packet) { ((uint8*)packet)[1] = 0; });
	run("a server without the time (stratum 16)", false,
		[](uint32* packet) { ((uint8*)packet)[1] = 16; });
	run("a server that is not in sync", false,
		[](uint32* packet) { ((uint8*)packet)[0] |= 3 << 6; });
	run("an empty time", false,
		[](uint32* packet) { packet[10] = 0; });
	run("a good answer from another port", false, [](uint32*) {}, true);
	return sFailures == 0 ? 0 : 1;
}
