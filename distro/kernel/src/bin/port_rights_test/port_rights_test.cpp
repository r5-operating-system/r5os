/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * port_rights_test: checks the port rules of accounts audit P2
 * (docs/KERNEL.md, "Ports").
 *
 *   sudo port_rights_test victim	makes a uid 0 port with a message and
 *				waits; Ctrl+C or 5 minutes ends it
 *   port_rights_test attack	as a standard account: may not read, look
 *				at, close, delete or re-own that port, the
 *				ports of uid 0 teams or an admin port
 *   port_rights_test self	as any account: its own ports, the creator
 *				right, the new one-step read, zeros after a
 *				short writev message (kernel audit K3), and
 *				a synchronous BMessage to the registrar
 *
 * Every check prints PASS or FAIL; the exit status is the number of FAILs.
 * attack only uses close_port(), delete_port() and set_port_owner() on the
 * victim port, never on a port of the system.
 */


#include <stdio.h>
#include <string.h>
#include <sys/uio.h>
#include <unistd.h>

#include <List.h>
#include <OS.h>
#include <Roster.h>

#include <syscalls.h>


static const char* kVictimName = "port_rights_victim";
static const char kSecret[] = "port_rights_test secret";
static const int32 kSecretCode = 'prt1';

static int sFailures = 0;


static void
check(bool ok, const char* what, status_t result)
{
	printf("%s  %s (%s)\n", ok ? "PASS" : "FAIL", what, strerror(result));
	if (!ok)
		sFailures++;
}


static void
expect_denied(const char* what, status_t result)
{
	check(result == B_NOT_ALLOWED, what, result);
}


static int
run_victim()
{
	if (geteuid() != 0) {
		fprintf(stderr, "victim must run as uid 0 (sudo port_rights_test "
			"victim)\n");
		return 1;
	}
	port_id port = create_port(4, kVictimName);
	if (port < 0) {
		fprintf(stderr, "create_port: %s\n", strerror(port));
		return 1;
	}
	status_t status = write_port(port, kSecretCode, kSecret, sizeof(kSecret));
	if (status != B_OK) {
		fprintf(stderr, "write_port: %s\n", strerror(status));
		return 1;
	}
	printf("victim port %" B_PRId32 " (uid 0, team %" B_PRId32 ") holds one "
		"message. Run \"port_rights_test attack\" as a standard account.\n",
		port, getpid());
	for (int i = 0; i < 300; i++) {
		port_info info;
		if (get_port_info(port, &info) != B_OK) {
			printf("FAIL  the victim port is gone\n");
			return 1;
		}
		if (info.team != getpid()) {
			printf("FAIL  the victim port now belongs to team %" B_PRId32
				"\n", info.team);
			return 1;
		}
		if (info.queue_count != 1) {
			printf("FAIL  the victim port holds %" B_PRId32 " messages, "
				"not 1\n", info.queue_count);
			return 1;
		}
		snooze(1000000);
	}
	char buffer[sizeof(kSecret)];
	int32 code;
	ssize_t size = read_port_etc(port, &code, buffer, sizeof(buffer),
		B_RELATIVE_TIMEOUT, 0);
	check(size == (ssize_t)sizeof(kSecret) && code == kSecretCode
		&& memcmp(buffer, kSecret, sizeof(kSecret)) == 0,
		"the victim's message is still there and unchanged",
		size < 0 ? size : B_OK);
	delete_port(port);
	return sFailures;
}


static void
attack_port(port_id port, const char* name, bool destructive)
{
	char what[256];
	char buffer[256];
	int32 code;

	snprintf(what, sizeof(what), "read_port_etc() on %s", name);
	expect_denied(what, read_port_etc(port, &code, buffer, sizeof(buffer),
		B_RELATIVE_TIMEOUT, 0));

	snprintf(what, sizeof(what), "port_buffer_size_etc() on %s", name);
	expect_denied(what, port_buffer_size_etc(port, B_RELATIVE_TIMEOUT, 0));

	port_message_info info;
	snprintf(what, sizeof(what), "get_port_message_info_etc() on %s", name);
	expect_denied(what, get_port_message_info_etc(port, &info,
		B_RELATIVE_TIMEOUT, 0));

	snprintf(what, sizeof(what), "_kern_r5_read_port_with_info_etc() on %s",
		name);
	expect_denied(what, _kern_r5_read_port_with_info_etc(port, &code, buffer,
		sizeof(buffer), &info, sizeof(info), B_RELATIVE_TIMEOUT, 0));

	if (!destructive)
		return;

	snprintf(what, sizeof(what), "set_port_owner() of %s to this team",
		name);
	expect_denied(what, set_port_owner(port, getpid()));
	snprintf(what, sizeof(what), "close_port() on %s", name);
	expect_denied(what, close_port(port));
	snprintf(what, sizeof(what), "delete_port() on %s", name);
	expect_denied(what, delete_port(port));
}


static int
run_attack()
{
	if (geteuid() == 0) {
		fprintf(stderr, "attack must run as a standard account, not uid "
			"0\n");
		return 1;
	}

	port_id victim = find_port(kVictimName);
	if (victim < 0) {
		printf("FAIL  no victim port: run \"sudo port_rights_test victim\" "
			"first\n");
		sFailures++;
	} else
		attack_port(victim, "the victim port (uid 0)", true);

	// The ports of uid 0 teams (the first 8) and every admin port: only
	// reads with a timeout of 0, no close, delete or re-own. A read that is
	// wrongly allowed takes a message of the system: run this in QEMU.
	int32 teamCookie = 0;
	team_info team;
	int rootPorts = 0;
	int adminPorts = 0;
	while (get_next_team_info(&teamCookie, &team) == B_OK) {
		if (team.uid != 0 || team.team == B_SYSTEM_TEAM)
			continue;
		int32 portCookie = 0;
		port_info port;
		while (get_next_port_info(team.team, &portCookie, &port) == B_OK) {
			bool admin = strstr(port.name, "admin") != NULL;
			if (!admin && rootPorts >= 8)
				continue;
			char name[160];
			snprintf(name, sizeof(name), "%s port \"%s\" of %s",
				admin ? "admin" : "uid 0", port.name, team.args);
			attack_port(port.port, name, false);
			if (admin)
				adminPorts++;
			else
				rootPorts++;
		}
	}
	check(rootPorts > 0, "found ports of uid 0 teams", B_OK);
	check(adminPorts > 0, "found admin ports", B_OK);

	// Swap attempt on an admin port: a reader that is not the service
	// cannot take the first message. Covered above by every read of an
	// admin port being refused.
	printf("%d uid 0 ports and %d admin ports checked\n", rootPorts,
		adminPorts);
	return sFailures;
}


static int
run_self()
{
	port_id port = create_port(4, "port_rights_test own");
	check(port >= 0, "create_port()", port < 0 ? port : B_OK);
	if (port < 0)
		return sFailures;

	// One step: the message and its sender.
	status_t status = write_port(port, kSecretCode, kSecret, sizeof(kSecret));
	check(status == B_OK, "write_port() to the own port", status);
	char buffer[sizeof(kSecret)];
	int32 code = 0;
	port_message_info info;
	memset(&info, 0, sizeof(info));
	ssize_t size = _kern_r5_read_port_with_info_etc(port, &code, buffer, 4,
		&info, sizeof(info), B_RELATIVE_TIMEOUT, 0);
	check(size == B_BUFFER_OVERFLOW && info.size == sizeof(kSecret),
		"a message larger than the buffer is B_BUFFER_OVERFLOW with its size",
		size < 0 ? size : B_OK);
	check(port_count(port) == 1, "and it stays in the port", B_OK);
	size = _kern_r5_read_port_with_info_etc(port, &code, buffer,
		sizeof(buffer), &info, sizeof(info), B_RELATIVE_TIMEOUT, 0);
	check(size == (ssize_t)sizeof(kSecret) && code == kSecretCode
		&& memcmp(buffer, kSecret, sizeof(kSecret)) == 0,
		"one-step read returns the message", size < 0 ? size : B_OK);
	check(info.sender == geteuid() && info.sender_group == getegid()
		&& info.sender_team == getpid(),
		"one-step read names this program as the sender", B_OK);

	// Kernel audit K3: a message written from fewer bytes than its size
	// holds zeros after them, not old kernel memory.
	{
		static const size_t kSize = 4096;
		static uint8 sReceived[kSize];
		bool clean = true;
		for (int round = 0; round < 16 && clean; round++) {
			iovec vec = { (void*)kSecret, 4 };
			status = _kern_writev_port_etc(port, kSecretCode, &vec, 1, kSize,
				B_RELATIVE_TIMEOUT, 0);
			if (status != B_OK)
				break;
			memset(sReceived, 0xaa, kSize);
			size = read_port_etc(port, &code, sReceived, kSize,
				B_RELATIVE_TIMEOUT, 0);
			if (size != (ssize_t)kSize) {
				status = size < 0 ? size : B_ERROR;
				break;
			}
			for (size_t i = 4; i < kSize; i++) {
				if (sReceived[i] != 0) {
					clean = false;
					break;
				}
			}
		}
		check(status == B_OK && clean,
			"a short writev message holds zeros after the written bytes (K3)",
			status);
	}

	// The creator keeps its rights after giving the port away, as
	// BMessage does with its reply port.
	app_info registrar;
	status = be_roster->GetAppInfo("application/x-vnd.haiku-registrar",
		&registrar);
	check(status == B_OK, "found the registrar", status);
	if (status == B_OK) {
		status = set_port_owner(port, registrar.team);
		check(status == B_OK, "give the own port to the registrar (uid 0)",
			status);
		status = write_port(port, kSecretCode, kSecret, sizeof(kSecret));
		size = read_port_etc(port, &code, buffer, sizeof(buffer),
			B_RELATIVE_TIMEOUT, 0);
		check(size == (ssize_t)sizeof(kSecret),
			"the maker still reads the port it gave away",
			size < 0 ? size : B_OK);
		status = set_port_owner(port, getpid());
		check(status == B_OK, "the maker takes the port back", status);
	}

	// Synchronous messages to a uid 0 server still work (the reply port is
	// lent to the registrar).
	BList teams;
	be_roster->GetAppList(&teams);
	check(teams.CountItems() > 0,
		"BRoster::GetAppList() (synchronous BMessage to the registrar)",
		B_OK);

	status = delete_port(port);
	check(status == B_OK, "delete_port() of the own port", status);
	return sFailures;
}


int
main(int argc, char** argv)
{
	if (argc == 2 && strcmp(argv[1], "victim") == 0)
		return run_victim();
	if (argc == 2 && strcmp(argv[1], "attack") == 0)
		return run_attack();
	if (argc == 2 && strcmp(argv[1], "self") == 0)
		return run_self();
	fprintf(stderr, "usage: %s victim|attack|self\n", argv[0]);
	return 2;
}
