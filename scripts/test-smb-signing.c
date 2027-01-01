/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
/* Host test for the client side of libsmb2: which answers of a server it takes
 * in a session that is signed or encrypted (#6513). It builds the real library
 * and talks to a made-up server in this program, over 127.0.0.1. Only the
 * sign-in itself (ntlmssp.c) has a stand-in, with a key that both sides know.
 */
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <time.h>
#include <unistd.h>

#include "compat.h"
#include "slist.h"
#include "smb2.h"
#include "libsmb2.h"
#include "libsmb2-raw.h"
#include "libsmb2-private.h"
#include "aes128ccm.h"
#include "hmac-md5.h"
#include "ntlmssp.h"
#include "sha.h"
#include "sha-private.h"

void smb2_derive_key(uint8_t *key, uint32_t keyLength, const char *label,
	uint32_t labelLength, const char *context, uint32_t contextLength,
	uint8_t derived[SMB2_KEY_SIZE]);
void smb3_aes_cmac_128(uint8_t key[16], uint8_t *message, uint64_t length,
	uint8_t mac[16]);


/* What the server does wrong, or in an unusual way. */
enum {
	/* the last answer of the sign-in */
	SETUP_UNSIGNED		= 1 << 0,
	SETUP_WRONG			= 1 << 1,
	/* the answer to the request after the sign-in */
	TREE_UNSIGNED		= 1 << 2,
	/* the answers to what is asked in the session */
	ANSWER_UNSIGNED		= 1 << 3,
	ANSWER_WRONG		= 1 << 4,
	ANSWER_OTHER_NAME	= 1 << 5,	/* unsigned, says it is for the sign-in */
	ANSWER_ENCRYPTED	= 1 << 6,	/* with the key of a session without one */
	LAST_UNSIGNED		= 1 << 7,	/* of a chain */
	LAST_WRONG			= 1 << 8,
	IN_PARTS			= 1 << 9,	/* a chain comes in more than one read */
	PENDING_FIRST		= 1 << 10,
	BREAK_FIRST			= 1 << 11,	/* a notification, message id -1 */
	NO_SIGNING			= 1 << 12,	/* says it cannot sign */
	SHARE_ENCRYPTED		= 1 << 13,
	PLAIN				= 1 << 14,	/* nothing encrypted that should be */
	REQUIRES_SIGNING	= 1 << 15
};

struct test_case {
	const char *name;
	uint16_t dialect;
	const char *password;
	bool seal;
	int faults;
	uint16_t session_flags;
	/* what has to come out */
	bool connects;
	bool works;
	uint32_t nterror;
};

#define REFUSED SMB2_STATUS_INVALID_SIGNATURE

static const struct test_case kCases[] = {
	{ "signed, SMB 2.1", 0x0210, "secret", false, 0, 0, true, true, 0 },
	{ "signed, SMB 3.0.2", 0x0302, "secret", false, 0, 0, true, true, 0 },
	{ "signed, SMB 3.1.1", 0x0311, "secret", false, 0, 0, true, true, 0 },
	{ "end of the sign-in not signed, 2.1", 0x0210, "secret", false,
		SETUP_UNSIGNED, 0, false, false, REFUSED },
	{ "end of the sign-in not signed, 3.0.2", 0x0302, "secret", false,
		SETUP_UNSIGNED, 0, false, false, REFUSED },
	{ "end of the sign-in not signed, 3.1.1", 0x0311, "secret", false,
		SETUP_UNSIGNED, 0, false, false, REFUSED },
	{ "end of the sign-in, wrong signature", 0x0311, "secret", false,
		SETUP_WRONG, 0, false, false, REFUSED },
	{ "share opened, not signed", 0x0311, "secret", false,
		TREE_UNSIGNED, 0, false, false, REFUSED },
	{ "answer not signed, 2.1", 0x0210, "secret", false,
		ANSWER_UNSIGNED, 0, true, false, REFUSED },
	{ "answer not signed, 3.1.1", 0x0311, "secret", false,
		ANSWER_UNSIGNED, 0, true, false, REFUSED },
	{ "answer with a wrong signature", 0x0311, "secret", false,
		ANSWER_WRONG, 0, true, false, REFUSED },
	{ "answer not signed, under another name", 0x0311, "secret", false,
		ANSWER_UNSIGNED | ANSWER_OTHER_NAME, 0, true, false, REFUSED },
	{ "encrypted answer in a signed session, 2.1", 0x0210, "secret", false,
		ANSWER_ENCRYPTED, 0, true, false, REFUSED },
	{ "chain, last part not signed", 0x0311, "secret", false,
		LAST_UNSIGNED, 0, true, false, REFUSED },
	{ "chain, last part with a wrong signature", 0x0311, "secret", false,
		LAST_WRONG, 0, true, false, REFUSED },
	{ "chain in more than one read", 0x0311, "secret", false,
		IN_PARTS, 0, true, true, 0 },
	{ "pending first, not signed", 0x0311, "secret", false,
		PENDING_FIRST, 0, true, true, 0 },
	{ "notification first, not signed", 0x0311, "secret", false,
		BREAK_FIRST, 0, true, true, 0 },
	{ "server cannot sign", 0x0210, "secret", false,
		NO_SIGNING, 0, false, false, REFUSED },
	{ "guest instead of the password", 0x0311, "secret", false,
		SETUP_UNSIGNED, SMB2_SESSION_FLAG_IS_GUEST, false, false,
		SMB2_STATUS_LOGON_FAILURE },
	{ "nobody instead of the password", 0x0302, "secret", false,
		SETUP_UNSIGNED, SMB2_SESSION_FLAG_IS_NULL, false, false,
		SMB2_STATUS_LOGON_FAILURE },
	{ "guest instead of the password, encrypted", 0x0311, "secret", true,
		SETUP_UNSIGNED, SMB2_SESSION_FLAG_IS_GUEST, false, false,
		SMB2_STATUS_LOGON_FAILURE },
	{ "guest without a password, nothing signed", 0x0311, NULL, false,
		SETUP_UNSIGNED | TREE_UNSIGNED | ANSWER_UNSIGNED,
		SMB2_SESSION_FLAG_IS_GUEST, true, true, 0 },
	{ "guest without a password, server asks to sign", 0x0302, NULL, false,
		SETUP_UNSIGNED | TREE_UNSIGNED | ANSWER_UNSIGNED | REQUIRES_SIGNING,
		SMB2_SESSION_FLAG_IS_GUEST, true, true, 0 },
	{ "name without a password", 0x0302, NULL, false,
		SETUP_UNSIGNED | TREE_UNSIGNED | ANSWER_UNSIGNED, 0, true, true, 0 },
	{ "encrypted, 3.0.2", 0x0302, "secret", true, 0, 0, true, true, 0 },
	{ "encrypted, 3.1.1", 0x0311, "secret", true, 0, 0, true, true, 0 },
	{ "encrypted, the server asks for it", 0x0311, "secret", false, 0,
		SMB2_SESSION_FLAG_IS_ENCRYPT_DATA, true, true, 0 },
	{ "encrypted, only this share", 0x0311, "secret", false,
		SHARE_ENCRYPTED, 0, true, true, 0 },
	{ "encryption asked for, share opened without", 0x0311, "secret", true,
		PLAIN, 0, false, false, REFUSED },
	{ "encrypted share, answer without", 0x0311, "secret", false,
		SHARE_ENCRYPTED | PLAIN, 0, true, false, REFUSED },
	{ "encryption asked for, end of the sign-in not signed", 0x0311, "secret",
		true, SETUP_UNSIGNED, 0, false, false, REFUSED },
	{ "encryption asked for, server has SMB 2.1", 0x0210, "secret", true,
		0, 0, false, false, REFUSED },
};

static uint8_t sKey[SMB2_KEY_SIZE] = "made-up key 123";


/* #pragma mark - the stand-in for ntlmssp.c */


struct auth_data {
	int unused;
};


struct auth_data *
ntlmssp_init_context(const char *user, const char *password,
	const char *domain, const char *workstation, const char *challenge)
{
	(void)user; (void)password; (void)domain; (void)workstation;
	(void)challenge;
	return calloc(1, sizeof(struct auth_data));
}


void
ntlmssp_destroy_context(struct auth_data *auth)
{
	free(auth);
}


void
ntlmssp_set_spnego_wrapping(struct auth_data *auth, int wrap)
{
	(void)auth; (void)wrap;
}


int
ntlmssp_get_spnego_wrapping(struct auth_data *auth)
{
	(void)auth;
	return 0;
}


int
ntlmssp_get_message_type(struct smb2_context *smb2, uint8_t *buffer, int length,
	uint32_t *type, uint8_t **_message, int *_length, int *_wrapped)
{
	(void)smb2; (void)buffer; (void)length; (void)type; (void)_message;
	(void)_length; (void)_wrapped;
	return -1;
}


int
ntlmssp_generate_blob(struct smb2_server *server, struct smb2_context *smb2,
	time_t t, struct auth_data *auth, unsigned char *input, int inputLength,
	unsigned char **_output, uint16_t *_outputLength)
{
	static unsigned char blob[16];
	(void)server; (void)smb2; (void)t; (void)auth; (void)input;
	(void)inputLength;
	*_output = blob;
	*_outputLength = sizeof(blob);
	return 0;
}


int
ntlmssp_authenticate_blob(struct smb2_server *server, struct smb2_context *smb2,
	struct auth_data *auth, unsigned char *input, int inputLength)
{
	(void)server; (void)smb2; (void)auth; (void)input; (void)inputLength;
	return -1;
}


int
ntlmssp_get_authenticated(struct auth_data *auth)
{
	(void)auth;
	return 0;
}


int
ntlmssp_get_session_key(struct auth_data *auth, uint8_t **_key, uint8_t *_size)
{
	(void)auth;
	*_key = malloc(SMB2_KEY_SIZE);
	memcpy(*_key, sKey, SMB2_KEY_SIZE);
	*_size = SMB2_KEY_SIZE;
	return 0;
}


/* #pragma mark - the server */


struct server {
	const struct test_case *test;
	struct smb2_context *client;
		/* only for the hash of 3.1.1, which covers the client's own bytes */
	int fd;
	uint8_t in[65536];
	size_t in_length;
	int setups;
	bool signed_in;
	bool encrypts;
	uint8_t signing_key[SMB2_KEY_SIZE];
	uint8_t in_key[SMB2_KEY_SIZE];
	uint8_t out_key[SMB2_KEY_SIZE];
	uint8_t late[4096];
	size_t late_length;
};


static uint32_t
get32(const uint8_t *data)
{
	return data[0] | data[1] << 8 | data[2] << 16 | (uint32_t)data[3] << 24;
}


static void
put16(uint8_t *data, uint16_t value)
{
	data[0] = value & 0xff;
	data[1] = value >> 8;
}


static void
put32(uint8_t *data, uint32_t value)
{
	put16(data, value & 0xffff);
	put16(data + 2, value >> 16);
}


static void
make_keys(struct server *server)
{
	if (server->test->dialect < 0x0300) {
		memcpy(server->signing_key, sKey, SMB2_KEY_SIZE);
		return;
	}
	if (server->test->dialect < 0x0311) {
		smb2_derive_key(sKey, 16, "SMB2AESCMAC", 12, "SmbSign", 8,
			server->signing_key);
		smb2_derive_key(sKey, 16, "SMB2AESCCM", 11, "ServerIn ", 10,
			server->in_key);
		smb2_derive_key(sKey, 16, "SMB2AESCCM", 11, "ServerOut", 10,
			server->out_key);
		return;
	}
	const char *hash = (const char *)server->client->preauthhash;
	smb2_derive_key(sKey, 16, "SMBSigningKey", 14, hash, 64,
		server->signing_key);
	smb2_derive_key(sKey, 16, "SMBC2SCipherKey", 16, hash, 64, server->in_key);
	smb2_derive_key(sKey, 16, "SMBS2CCipherKey", 16, hash, 64, server->out_key);
}


static void
sign(struct server *server, uint8_t *answer, size_t length, bool wrong)
{
	uint8_t mac[USHAMaxHashSize];
	put32(answer + 16, get32(answer + 16) | SMB2_FLAGS_SIGNED);
	memset(answer + 48, 0, 16);
	if (server->test->dialect < 0x0300) {
		HMACContext context;
		hmacReset(&context, SHA256, server->signing_key, SMB2_KEY_SIZE);
		hmacInput(&context, answer, length);
		hmacResult(&context, mac);
	} else
		smb3_aes_cmac_128(server->signing_key, answer, length, mac);
	if (wrong)
		mac[3] ^= 1;
	memcpy(answer + 48, mac, 16);
}


/* The header of an answer to the request; the body follows at 64. */
static void
start_answer(uint8_t *answer, const uint8_t *request, uint32_t status)
{
	memset(answer, 0, 256);
	memcpy(answer, request, 64);
	put32(answer + 8, status);
	put16(answer + 14, 32);
	put32(answer + 16, 1);
	put32(answer + 20, 0);
	memset(answer + 48, 0, 16);
}


static void
send_all(struct server *server, uint8_t *data, size_t length, bool encrypted)
{
	uint8_t packet[8192] = { 0 };
	size_t start = 4;
	if (encrypted) {
		uint8_t *header = packet + 4;
		memcpy(header, "\xfdSMB", 4);
		header[20] = 7;
		put32(header + 36, length);
		put16(header + 42, 1);
		header[44] = 1;
		start += 52;
		aes128ccm_encrypt(server->out_key, header + 20, 11, header + 20, 32,
			data, length, header + 4, 16);
	}
	memcpy(packet + start, data, length);
	length += start;
	packet[2] = (length - 4) >> 8;
	packet[3] = (length - 4) & 0xff;

	size_t now = length;
	if ((server->test->faults & IN_PARTS) != 0 && server->signed_in
		&& length > 150) {
		/* the last part of the chain, and a piece of its header, later */
		now = length - 50;
		memcpy(server->late, packet + now, length - now);
		server->late_length = length - now;
	}
	if (write(server->fd, packet, now) != (ssize_t)now)
		perror("write");
}


/* Answers one request of a chain. Returns the length of the answer. */
static size_t
answer_one(struct server *server, uint8_t *answer, const uint8_t *request,
	bool last, bool chain, bool plain)
{
	const int faults = server->test->faults;
	uint8_t *body = answer + 64;
	bool isSigned = server->signed_in;
	bool wrong = false;
	size_t length;

	start_answer(answer, request, 0);
	switch (request[12]) {
		case SMB2_NEGOTIATE:
			length = 128;
			put16(body, 65);
			body[2] = (faults & NO_SIGNING) != 0 ? 0
				: (faults & REQUIRES_SIGNING) != 0 ? 3 : 1;
			put16(body + 4, server->test->dialect);
			put32(body + 24, SMB2_GLOBAL_CAP_LARGE_MTU
				| SMB2_GLOBAL_CAP_ENCRYPTION);
			put32(body + 28, 65536);
			put32(body + 32, 65536);
			put32(body + 36, 65536);
			put16(body + 56, 128);
			break;
		case SMB2_SESSION_SETUP:
			put16(body, 9);
			answer[40] = 1;
			if (server->setups++ == 0) {
				put32(answer + 8, SMB2_STATUS_MORE_PROCESSING_REQUIRED);
				put16(body + 4, 72);
				put16(body + 6, 16);
				length = 88;
				break;
			}
			length = 72;
			put16(body + 2, server->test->session_flags);
			make_keys(server);
			server->signed_in = true;
			server->encrypts = server->test->seal
				|| (server->test->session_flags
					& SMB2_SESSION_FLAG_IS_ENCRYPT_DATA) != 0;
			isSigned = (faults & SETUP_UNSIGNED) == 0;
			wrong = (faults & SETUP_WRONG) != 0;
			plain = true;
			break;
		case SMB2_TREE_CONNECT:
			length = 80;
			put16(body, 16);
			body[2] = 1;
			put32(answer + 36, 5);
			if ((faults & SHARE_ENCRYPTED) != 0)
				put32(body + 4, SMB2_SHAREFLAG_ENCRYPT_DATA);
			isSigned = (faults & TREE_UNSIGNED) == 0;
			break;
		case SMB2_ECHO:
			length = 68;
			put16(body, 4);
			break;
		default:
			/* the parts of a chain: there is no such file */
			length = 72;
			put32(answer + 8, SMB2_STATUS_OBJECT_NAME_NOT_FOUND);
			put16(body, 9);
			break;
	}
	if (request[12] > SMB2_TREE_CONNECT) {
		if ((faults & ANSWER_UNSIGNED) != 0
			|| (chain && last && (faults & LAST_UNSIGNED) != 0))
			isSigned = false;
		wrong = (faults & ANSWER_WRONG) != 0
			|| (chain && last && (faults & LAST_WRONG) != 0);
		if ((faults & ANSWER_OTHER_NAME) != 0)
			answer[12] = SMB2_SESSION_SETUP;
	}
	if (!last)
		put32(answer + 20, length);
	if (isSigned && plain)
		sign(server, answer, length, wrong);
	return length;
}


static void
handle(struct server *server, uint8_t *request, size_t size)
{
	const int faults = server->test->faults;
	uint8_t answers[2048];
	size_t length = 0;
	bool wasEncrypted = memcmp(request, "\xfdSMB", 4) == 0;
	if (wasEncrypted) {
		if (aes128ccm_decrypt(server->in_key, request + 20, 11, request + 20,
				32, request + 52, size - 52, request + 4, 16) != 0) {
			printf("  the server cannot read a request\n");
			return;
		}
		request += 52;
	}
	const uint8_t command = request[12];
	bool encrypt = wasEncrypted && (faults & PLAIN) == 0;
	const bool asked = command > SMB2_TREE_CONNECT;

	if (asked && (faults & PENDING_FIRST) != 0) {
		start_answer(answers, request, SMB2_STATUS_PENDING);
		put32(answers + 16, 3);
		put16(answers + 64, 9);
		send_all(server, answers, 73, encrypt);
	}
	if (asked && (faults & BREAK_FIRST) != 0) {
		start_answer(answers, request, 0);
		answers[12] = SMB2_OPLOCK_BREAK;
		memset(answers + 24, 0xff, 8);
		put16(answers + 64, 24);
		send_all(server, answers, 88, encrypt);
	}
	if (asked && (faults & ANSWER_ENCRYPTED) != 0)
		encrypt = true;

	const bool chain = get32(request + 20) != 0;
	for (;;) {
		uint32_t next = get32(request + 20);
		length += answer_one(server, answers + length, request, next == 0,
			chain, !encrypt);
		if (next == 0)
			break;
		request += next;
	}
	send_all(server, answers, length, encrypt);
}


static void
serve(struct server *server)
{
	if (server->late_length != 0) {
		if (write(server->fd, server->late, server->late_length) < 0)
			perror("write");
		server->late_length = 0;
	}
	ssize_t count = recv(server->fd, server->in + server->in_length,
		sizeof(server->in) - server->in_length, MSG_DONTWAIT);
	if (count > 0)
		server->in_length += count;
	while (server->in_length >= 4) {
		size_t size = server->in[1] << 16 | server->in[2] << 8 | server->in[3];
		if (server->in_length < size + 4)
			break;
		handle(server, server->in + 4, size);
		server->in_length -= size + 4;
		memmove(server->in, server->in + size + 4, server->in_length);
	}
}


/* #pragma mark - the client */


struct request {
	bool finished;
	int status;
};


static void
finished(struct smb2_context *smb2, int status, void *data, void *cookie)
{
	struct request *request = cookie;
	(void)smb2; (void)data;
	request->finished = true;
	request->status = status;
}


static bool
wait_for(struct smb2_context *smb2, struct server *server, int listener,
	struct request *request)
{
	for (int i = 0; i < 2000 && !request->finished; i++) {
		struct pollfd fd = { smb2_get_fd(smb2), smb2_which_events(smb2), 0 };
		if (poll(&fd, 1, 1) < 0)
			return false;
		if (smb2_service(smb2, fd.revents) < 0)
			return false;
		if (server->fd < 0)
			server->fd = accept4(listener, NULL, NULL, 0);
		if (server->fd >= 0)
			serve(server);
	}
	return request->finished;
}


static bool
run(const struct test_case *test, int listener, const char *address)
{
	static struct server server;
	struct request connect = { false, 0 };
	struct request echo = { false, 0 };
	struct request stat = { false, 0 };
	struct smb2_stat_64 info;

	memset(&server, 0, sizeof(server));
	server.test = test;
	server.fd = -1;

	/* as Connection::EnsureConnected() of smbfs does it */
	struct smb2_context *smb2 = smb2_init_context();
	server.client = smb2;
	smb2_set_security_mode(smb2, SMB2_NEGOTIATE_SIGNING_ENABLED);
	if (test->password != NULL) {
		smb2_set_security_mode(smb2, SMB2_NEGOTIATE_SIGNING_ENABLED
			| SMB2_NEGOTIATE_SIGNING_REQUIRED);
		smb2_set_sign(smb2, 1);
		smb2_set_password(smb2, test->password);
	}
	if (test->seal)
		smb2_set_seal(smb2, 1);

	bool connects = smb2_connect_share_async(smb2, address, "share", "someone",
			finished, &connect) == 0
		&& wait_for(smb2, &server, listener, &connect) && connect.status == 0;
	bool works = connects
		&& smb2_echo_async(smb2, finished, &echo) == 0
		&& wait_for(smb2, &server, listener, &echo) && echo.status == 0
		&& smb2_stat_async(smb2, "file", &info, finished, &stat) == 0
		&& wait_for(smb2, &server, listener, &stat) && stat.status == -ENOENT;
	uint32_t error = connects && works ? 0 : (uint32_t)smb2_get_nterror(smb2);

	bool right = connects == test->connects && works == test->works
		&& error == test->nterror;
	printf("%s %s\n", right ? "ok  " : "FAIL", test->name);
	if (!right) {
		printf("     connects %d, works %d, error %#x (%s), statuses %d %d %d\n",
			connects, works, error, smb2_get_error(smb2), connect.status,
			echo.status, stat.status);
	}

	smb2_destroy_context(smb2);
	if (server.fd >= 0)
		close(server.fd);
	return right;
}


int
main(void)
{
	struct sockaddr_in address = { 0 };
	socklen_t length = sizeof(address);
	int listener = socket(AF_INET, SOCK_STREAM, 0);
	address.sin_family = AF_INET;
	address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	if (listener < 0
		|| bind(listener, (struct sockaddr *)&address, sizeof(address)) != 0
		|| listen(listener, 4) != 0
		|| getsockname(listener, (struct sockaddr *)&address, &length) != 0
		|| fcntl(listener, F_SETFL, O_NONBLOCK) != 0) {
		perror("listener");
		return 1;
	}
	char name[32];
	snprintf(name, sizeof(name), "127.0.0.1:%d", ntohs(address.sin_port));

	int failed = 0;
	for (size_t i = 0; i < sizeof(kCases) / sizeof(kCases[0]); i++)
		failed += !run(&kCases[i], listener, name);
	close(listener);
	printf("%d of %zu cases failed\n", failed,
		sizeof(kCases) / sizeof(kCases[0]));
	return failed != 0;
}
