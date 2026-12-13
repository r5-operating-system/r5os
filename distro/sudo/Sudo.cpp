/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * sudo: run a command as root on R5 Operating System (#4755).
 *
 * Unprivileged binary (never setuid). Sends the request through libr5admin
 * (r5_admin_send()) to sudo_server, where the kernel names sender.uid,
 * sender.gid, and sender.team. Only members of group "admin" may use sudo,
 * with their own password. Never puts a password in argv, env, or logs.
 */


#include "SudoProtocol.h"

#include <Message.h>
#include <Messenger.h>
#include <R5Admin.h>
#include <R5Security.h>
#include <String.h>

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>


static volatile sig_atomic_t gPendingSignal = 0;
static int gSignalSocketFd = -1;


static void
signal_handler(int sig)
{
	gPendingSignal = sig;
	if (gSignalSocketFd >= 0) {
		uint8 b = (uint8)sig;
		(void)send(gSignalSocketFd, &b, 1, MSG_DONTWAIT);
	}
}


static void
print_usage(FILE* out)
{
	fprintf(out,
		"Usage: sudo [-i | -s] [-S] [-v] [command [args ...]]\n"
		"  -i        run an interactive root login shell\n"
		"  -s        run a root shell\n"
		"  -S        read password from standard input\n"
		"  -v        verify credentials without running a command\n"
		"  -h        show this help\n");
}


static bool
read_password_line(const char* prompt, bool fromStdin, char* out,
	size_t outSize)
{
	if (outSize == 0)
		return false;
	out[0] = '\0';

	int fd = -1;
	bool closeFd = false;
	if (fromStdin) {
		fd = STDIN_FILENO;
	} else {
		fd = open("/dev/tty", O_RDWR | O_CLOEXEC);
		if (fd >= 0)
			closeFd = true;
		else
			fd = STDIN_FILENO;
	}

	struct termios oldTerm;
	bool changedTerm = false;
	if (!fromStdin && isatty(fd)) {
		if (prompt != NULL)
			(void)write(fd, prompt, strlen(prompt));
		if (tcgetattr(fd, &oldTerm) == 0) {
			struct termios noEcho = oldTerm;
			noEcho.c_lflag &= ~(tcflag_t)ECHO;
			if (tcsetattr(fd, TCSAFLUSH, &noEcho) == 0)
				changedTerm = true;
		}
	}

	size_t pos = 0;
	bool gotEof = false;
	for (;;) {
		char ch = 0;
		ssize_t n = read(fd, &ch, 1);
		if (n < 0) {
			if (errno == EINTR) {
				gotEof = true;
				break;
			}
			gotEof = true;
			break;
		}
		if (n == 0) {
			if (pos == 0)
				gotEof = true;
			break;
		}
		if (ch == '\n' || ch == '\r')
			break;
		if (pos + 1 < outSize)
			out[pos++] = ch;
	}
	out[pos] = '\0';

	if (changedTerm) {
		tcsetattr(fd, TCSAFLUSH, &oldTerm);
		(void)write(fd, "\n", 1);
	}
	if (closeFd)
		close(fd);
	return !gotEof;
}


static bool
send_token_and_fds(int sockFd, const uint8* token, size_t tokenSize)
{
	struct iovec iov;
	iov.iov_base = const_cast<uint8*>(token);
	iov.iov_len = tokenSize;

	union {
		char buf[CMSG_SPACE(sizeof(int) * 3)];
		struct cmsghdr align;
	} control;
	memset(&control, 0, sizeof(control));

	struct msghdr msg;
	memset(&msg, 0, sizeof(msg));
	msg.msg_iov = &iov;
	msg.msg_iovlen = 1;
	msg.msg_control = control.buf;
	msg.msg_controllen = sizeof(control.buf);

	struct cmsghdr* cmsg = CMSG_FIRSTHDR(&msg);
	cmsg->cmsg_level = SOL_SOCKET;
	cmsg->cmsg_type = SCM_RIGHTS;
	cmsg->cmsg_len = CMSG_LEN(sizeof(int) * 3);
	int fds[3] = { STDIN_FILENO, STDOUT_FILENO, STDERR_FILENO };
	memcpy(CMSG_DATA(cmsg), fds, sizeof(fds));

	return sendmsg(sockFd, &msg, 0) == (ssize_t)tokenSize;
}


int
main(int argc, char* argv[])
{
	bool loginShell = false;
	bool shellMode = false;
	bool stdinPassword = false;
	bool validateOnly = false;

	int argIndex = 1;
	while (argIndex < argc && argv[argIndex][0] == '-'
			&& argv[argIndex][1] != '\0') {
		const char* opt = argv[argIndex];
		if (strcmp(opt, "--") == 0) {
			argIndex++;
			break;
		}
		if (strcmp(opt, "-h") == 0 || strcmp(opt, "--help") == 0) {
			print_usage(stdout);
			return EXIT_SUCCESS;
		}
		for (size_t i = 1; opt[i] != '\0'; i++) {
			switch (opt[i]) {
				case 'i':
					loginShell = true;
					break;
				case 's':
					shellMode = true;
					break;
				case 'S':
					stdinPassword = true;
					break;
				case 'v':
					validateOnly = true;
					break;
				default:
					fprintf(stderr, "sudo: unknown option '-%c'\n", opt[i]);
					print_usage(stderr);
					return EXIT_FAILURE;
			}
		}
		argIndex++;
	}

	if (!loginShell && !shellMode && !validateOnly && argIndex >= argc) {
		print_usage(stderr);
		return EXIT_FAILURE;
	}

	status_t messengerError = B_OK;
	BMessenger server(kSudoServerSignature, -1, &messengerError);
	if (!server.IsValid()) {
		fprintf(stderr, "sudo: sudo_server is not running (%s)\n",
			strerror(messengerError));
		return EXIT_FAILURE;
	}

	// Step 1: check authorization before asking for a password so a standard
	// account or the guest gets an immediate refusal.
	BMessage checkReq(kMsgSudoCheck);
	BMessage checkReply;
	status_t status = r5_admin_send(server, &checkReq, &checkReply);
	if (status != B_OK) {
		fprintf(stderr, "sudo: failed to contact sudo_server: %s\n",
			strerror(status));
		return EXIT_FAILURE;
	}

	bool allowed = checkReply.GetBool("allowed", false);
	if (!allowed) {
		const char* err = checkReply.GetString("error",
			"Only an administrator can do this.");
		fprintf(stderr, "sudo: %s\n", err);
		return EXIT_FAILURE;
	}

	bool needsPassword = checkReply.GetBool("needsPassword", true);
	const char* userName = checkReply.GetString("user", "user");

	char cwdBuf[PATH_MAX];
	if (getcwd(cwdBuf, sizeof(cwdBuf)) == NULL)
		strlcpy(cwdBuf, "/", sizeof(cwdBuf));

	BString prompt;
	prompt.SetToFormat("[sudo] password for %s: ", userName);

	const int32 kMaxAttempts = needsPassword ? 3 : 1;
	uint8 token[kSudoTokenSize];
	BString socketPath;
	bool authenticated = false;

	for (int32 attempt = 0; attempt < kMaxAttempts; attempt++) {
		char password[512];
		password[0] = '\0';
		if (needsPassword) {
			if (!read_password_line(prompt.String(), stdinPassword, password,
					sizeof(password))) {
				BSecurityKit::BSecureBuffer::WipeMemory(password,
					sizeof(password));
				return EXIT_FAILURE;
			}
		}

		BMessage runReq(kMsgSudoRun);
		runReq.AddString("password", password);
		BSecurityKit::BSecureBuffer::WipeMemory(password, sizeof(password));

		runReq.AddString("cwd", cwdBuf);
		runReq.AddBool("loginShell", loginShell);
		runReq.AddBool("shell", shellMode);
		runReq.AddBool("validate", validateOnly);
		for (int i = argIndex; i < argc; i++)
			runReq.AddString("argv", argv[i]);

		static const char* const kForwardEnv[] = {
			"TERM", "LANG", "TZ", "COLORTERM", "LC_ALL", "LC_CTYPE",
			"LC_MESSAGES", "LC_TIME", "LC_NUMERIC", "LC_COLLATE", NULL
		};
		for (int i = 0; kForwardEnv[i] != NULL; i++) {
			const char* val = getenv(kForwardEnv[i]);
			if (val != NULL) {
				BString entry;
				entry.SetToFormat("%s=%s", kForwardEnv[i], val);
				runReq.AddString("env", entry);
			}
		}

		BMessage runReply;
		status = r5_admin_send(server, &runReq, &runReply, 15 * 1000000LL);
		// MakeEmpty() frees without wiping (issue #5043).
		BSecurityKit::BSecureBuffer::WipeMessageField(runReq, "password");
		runReq.MakeEmpty();
		if (status != B_OK) {
			fprintf(stderr, "sudo: request failed: %s\n", strerror(status));
			return EXIT_FAILURE;
		}

		status_t replyStatus = runReply.GetInt32("status", B_ERROR);
		if (replyStatus == B_OK) {
			authenticated = true;
			if (validateOnly)
				return EXIT_SUCCESS;

			const void* tokenData = NULL;
			ssize_t tokenSize = 0;
			if (runReply.FindData("token", B_RAW_TYPE, &tokenData, &tokenSize)
					!= B_OK || tokenSize != (ssize_t)kSudoTokenSize) {
				fprintf(stderr, "sudo: invalid session reply\n");
				return EXIT_FAILURE;
			}
			memcpy(token, tokenData, kSudoTokenSize);
			socketPath = runReply.GetString("socket", kSudoSocketPath);
			break;
		}

		const char* err = runReply.GetString("error", strerror(replyStatus));
		fprintf(stderr, "sudo: %s\n", err);
		if (replyStatus != B_PERMISSION_DENIED || stdinPassword)
			return EXIT_FAILURE;
	}

	if (!authenticated) {
		fprintf(stderr, "sudo: 3 incorrect password attempts\n");
		return EXIT_FAILURE;
	}

	// Step 2: connect to sudo_server's Unix socket and hand over the one-time
	// token plus stdin/stdout/stderr via SCM_RIGHTS.
	int sockFd = socket(AF_UNIX, SOCK_STREAM, 0);
	if (sockFd < 0) {
		BSecurityKit::BSecureBuffer::WipeMemory(token, sizeof(token));
		fprintf(stderr, "sudo: socket() failed: %s\n", strerror(errno));
		return EXIT_FAILURE;
	}

	struct sockaddr_un addr;
	memset(&addr, 0, sizeof(addr));
	addr.sun_family = AF_UNIX;
	strlcpy(addr.sun_path, socketPath.String(), sizeof(addr.sun_path));
	if (connect(sockFd, reinterpret_cast<struct sockaddr*>(&addr),
			sizeof(addr)) != 0) {
		BSecurityKit::BSecureBuffer::WipeMemory(token, sizeof(token));
		fprintf(stderr, "sudo: connect() failed: %s\n", strerror(errno));
		close(sockFd);
		return EXIT_FAILURE;
	}

	bool sent = send_token_and_fds(sockFd, token, sizeof(token));
	BSecurityKit::BSecureBuffer::WipeMemory(token, sizeof(token));
	if (!sent) {
		fprintf(stderr, "sudo: failed to pass terminal descriptors: %s\n",
			strerror(errno));
		close(sockFd);
		return EXIT_FAILURE;
	}

	gSignalSocketFd = sockFd;
	struct sigaction sa;
	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = signal_handler;
	sigaction(SIGINT, &sa, NULL);
	sigaction(SIGTERM, &sa, NULL);
	sigaction(SIGHUP, &sa, NULL);
	// The window size: sudo_server passes it on to the command's own
	// terminal (#5200).
	sigaction(SIGWINCH, &sa, NULL);

	int32 waitStatus = 1 << 8;
	ssize_t n = 0;
	for (;;) {
		n = recv(sockFd, &waitStatus, sizeof(waitStatus), 0);
		if (n < 0 && errno == EINTR)
			continue;
		break;
	}

	gSignalSocketFd = -1;
	close(sockFd);

	if (n != (ssize_t)sizeof(waitStatus))
		return EXIT_FAILURE;
	if (WIFEXITED(waitStatus))
		return WEXITSTATUS(waitStatus);
	if (WIFSIGNALED(waitStatus))
		return 128 + WTERMSIG(waitStatus);
	return EXIT_FAILURE;
}
