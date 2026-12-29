/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */

/*
 * A multicast address added or removed while packets come in. A network
 * driver turns its interrupts off and on for that. Those of the Intel cards
 * (ipro1000, intel22x) could lose the receive interrupt then: the card sent,
 * but received nothing any more until the next such change. It was found after
 * a wake, when the network programs join their groups while the first packets
 * arrive; it needs no sleep.
 *
 * One thread sends echo requests to HOST as fast as it can, the other joins
 * and leaves a group on the interface to HOST. After each change the first one
 * pauses, and HOST has to answer one of three single requests. If it does not,
 * the test makes one more change and says whether the answers came back: with
 * the fault above they do.
 *
 * Usage: multicast_ping_test HOST [ROUNDS]		(root: it needs a raw socket)
 * Lines start with "multicast:". Exit 0 when every change went well.
 */

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <OS.h>


static const uint16 kFloodID = 0x5235;
static const uint16 kProbeID = 0x5236;

struct echo_packet {
	uint8	type;
	uint8	code;
	uint16	checksum;
	uint16	id;
	uint16	sequence;
	uint8	data[56];
};

static int sSocket = -1;
static sockaddr_in sHost;
static int32 sPause = 1;
static int32 sPaused = 0;
static int32 sQuit = 0;
static int32 sSent = 0;


static bool
send_echo(uint16 id, uint16 sequence)
{
	echo_packet packet;
	memset(&packet, 0, sizeof(packet));
	packet.type = 8;
	packet.id = htons(id);
	packet.sequence = htons(sequence);

	const uint16* words = (const uint16*)&packet;
	uint32 sum = 0;
	for (size_t i = 0; i < sizeof(packet) / 2; i++)
		sum += words[i];
	sum = (sum >> 16) + (sum & 0xffff);
	sum += sum >> 16;
	packet.checksum = (uint16)~sum;

	return sendto(sSocket, &packet, sizeof(packet), 0, (sockaddr*)&sHost,
		sizeof(sHost)) == (ssize_t)sizeof(packet);
}


/*!	Reads what came in. Returns true for the answer to the probe \a sequence,
	false when there is nothing more to read.
*/
static bool
read_answers(int flags, uint16 sequence)
{
	static uint8 buffer[1500];
	bigtime_t end = system_time() + 1000000;
	while (system_time() < end) {
		ssize_t length = recv(sSocket, buffer, sizeof(buffer), flags);
		if (length < 0)
			return false;
		// a raw socket gives the IP header, too
		size_t header = (buffer[0] & 0xf) * 4;
		if ((size_t)length < header + 8)
			continue;
		echo_packet packet;
		memcpy(&packet, buffer + header, 8);
		if (packet.type == 0 && ntohs(packet.id) == kProbeID
			&& ntohs(packet.sequence) == sequence) {
			return true;
		}
	}
	return false;
}


static void*
flood(void*)
{
	uint16 sequence = 0;
	while (atomic_get(&sQuit) == 0) {
		if (atomic_get(&sPause) != 0) {
			atomic_set(&sPaused, 1);
			snooze(500);
			continue;
		}
		atomic_set(&sPaused, 0);
		if (send_echo(kFloodID, sequence++))
			atomic_add(&sSent, 1);
		else
			snooze(200);
	}
	return NULL;
}


static bool
host_answers()
{
	static uint16 sSequence = 0;
	for (int i = 0; i < 3; i++) {
		sSequence++;
		send_echo(kProbeID, sSequence);
		if (read_answers(0, sSequence))
			return true;
	}
	return false;
}


int
main(int argc, char** argv)
{
	memset(&sHost, 0, sizeof(sHost));
	sHost.sin_family = AF_INET;
	sHost.sin_len = sizeof(sHost);
	sHost.sin_port = htons(9);
	if (argc < 2 || inet_pton(AF_INET, argv[1], &sHost.sin_addr) != 1) {
		fprintf(stderr, "Usage: multicast_ping_test HOST [ROUNDS]\n");
		return 2;
	}
	int rounds = argc > 2 ? atoi(argv[2]) : 100;

	// the address of this computer on the way to the host
	int groupSocket = socket(AF_INET, SOCK_DGRAM, 0);
	sockaddr_in local;
	socklen_t length = sizeof(local);
	if (groupSocket < 0
		|| connect(groupSocket, (sockaddr*)&sHost, sizeof(sHost)) != 0
		|| getsockname(groupSocket, (sockaddr*)&local, &length) != 0) {
		printf("multicast: FAIL no way to %s: %s\n", argv[1], strerror(errno));
		return 1;
	}

	sHost.sin_port = 0;
	sSocket = socket(AF_INET, SOCK_RAW, IPPROTO_ICMP);
	timeval timeout = { 1, 0 };
	if (sSocket < 0 || setsockopt(sSocket, SOL_SOCKET, SO_RCVTIMEO, &timeout,
			sizeof(timeout)) != 0) {
		printf("multicast: FAIL raw socket: %s\n", strerror(errno));
		return 1;
	}
	if (!host_answers()) {
		printf("multicast: FAIL %s does not answer before the test\n", argv[1]);
		return 1;
	}

	pthread_t thread;
	if (pthread_create(&thread, NULL, &flood, NULL) != 0) {
		printf("multicast: FAIL no thread\n");
		return 1;
	}

	int lost = 0;
	int changes = 0;
	bool joined = false;
	ip_mreq group;
	memset(&group, 0, sizeof(group));
	group.imr_interface = local.sin_addr;
	while (changes < rounds * 2) {
		atomic_set(&sPause, 0);
		// another moment in each round
		snooze(3000 + (changes * 137) % 1000);

		if (!joined) {
			group.imr_multiaddr.s_addr
				= htonl(0xef523500 | (changes / 2 % 254 + 1));
		}
		if (setsockopt(groupSocket, IPPROTO_IP,
				joined ? IP_DROP_MEMBERSHIP : IP_ADD_MEMBERSHIP, &group,
				sizeof(group)) != 0) {
			printf("multicast: FAIL change %d: %s\n", changes, strerror(errno));
			lost++;
			break;
		}
		joined = !joined;
		changes++;

		snooze(1000);
		atomic_set(&sPaused, 0);
		atomic_set(&sPause, 1);
		while (atomic_get(&sPaused) == 0)
			snooze(500);
		read_answers(MSG_DONTWAIT, 0);
		if (host_answers())
			continue;

		lost++;
		printf("multicast: FAIL %s does not answer after change %d (%s)\n",
			argv[1], changes, joined ? "join" : "leave");
		setsockopt(groupSocket, IPPROTO_IP,
			joined ? IP_DROP_MEMBERSHIP : IP_ADD_MEMBERSHIP, &group,
			sizeof(group));
		joined = !joined;
		printf("multicast: after one more change it %s\n",
			host_answers() ? "answers again" : "still does not answer");
		if (lost == 5)
			break;
	}
	atomic_set(&sQuit, 1);
	pthread_join(thread, NULL);

	printf("multicast: %s %s: %d changes, %d without an answer after it, "
		"%" B_PRId32 " requests sent meanwhile\n", argv[1],
		lost == 0 ? "ok" : "FAIL", changes, lost, atomic_get(&sSent));
	return lost == 0 ? 0 : 1;
}
