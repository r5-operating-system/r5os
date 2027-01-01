/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * sudo_server: uid 0 system service for R5's sudo (#4755) and Installer
 * post-copy ownership handoff (#68).
 *
 * Started by launch_daemon from data/launch/system without no_safemode, so
 * sudo works in Safe mode, over SSH, and without app_server or Login.
 * Headless BServer (initGUI = false).
 */


#include "BootTry.h"
#include "EfiBootEntry.h"
#include "SudoProtocol.h"

#include <Entry.h>
#include <FindDirectory.h>
#include <Locker.h>
#include <Message.h>
#include <OS.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <image.h>
// SPDX-SnippetEnd
#include <Path.h>
#include <R5Admin.h>
#include <R5Security.h>
#include <Roster.h>
#include <Server.h>
#include <String.h>
#include <StringList.h>

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <new>
#include <poll.h>
#include <pwd.h>
#include <shadow.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <syslog.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>


static const char* const kRootHome = "/boot/system/var/root";
static const char* const kDefaultRootShell = "/bin/bash";
static const char* const kCleanPath
	= "/boot/system/non-packaged/bin:/bin:/boot/system/apps:/boot/system/preferences";
static const bigtime_t kSessionExpiry = 15 * 1000000LL;
static const int32 kMaxPendingSessions = 32;
// Audit P15: how long a client of the socket has to send its token.
static const int kSudoTokenWaitMs = 2000;
static const char* const kNotAdminMessage = "Only an administrator can do this.";


namespace {


static bool
is_safe_env_var(const char* entry)
{
	if (entry == NULL)
		return false;
	const char* eq = strchr(entry, '=');
	if (eq == NULL || eq == entry)
		return false;
	size_t nameLen = (size_t)(eq - entry);
	if (nameLen == 4 && strncmp(entry, "TERM", 4) == 0)
		return true;
	if (nameLen == 4 && strncmp(entry, "LANG", 4) == 0)
		return true;
	if (nameLen == 2 && strncmp(entry, "TZ", 2) == 0)
		return true;
	if (nameLen == 9 && strncmp(entry, "COLORTERM", 9) == 0)
		return true;
	if (nameLen > 3 && strncmp(entry, "LC_", 3) == 0)
		return true;
	return false;
}


static BString
resolve_command(const char* cmd)
{
	if (cmd == NULL || cmd[0] == '\0')
		return BString();
	if (strchr(cmd, '/') != NULL)
		return BString(cmd);

	BString pathList(kCleanPath);
	int32 pos = 0;
	while (pos <= pathList.Length()) {
		int32 colon = pathList.FindFirst(':', pos);
		BString dir;
		if (colon < 0) {
			pathList.CopyInto(dir, pos, pathList.Length() - pos);
			pos = pathList.Length() + 1;
		} else {
			pathList.CopyInto(dir, pos, colon - pos);
			pos = colon + 1;
		}
		if (dir.IsEmpty())
			continue;
		BString candidate;
		candidate.SetToFormat("%s/%s", dir.String(), cmd);
		struct stat st;
		if (stat(candidate.String(), &st) == 0 && S_ISREG(st.st_mode)
			&& (st.st_mode & (S_IXUSR | S_IXGRP | S_IXOTH)) != 0) {
			return candidate;
		}
	}
	return BString();
}


static bool
ensure_root_home()
{
	struct stat st;
	if (lstat(kRootHome, &st) == 0) {
		if (!S_ISDIR(st.st_mode))
			return false;
		chmod(kRootHome, 0700);
		return true;
	}
	mkdir("/boot/system/var", 0755);
	return mkdir(kRootHome, 0700) == 0;
}


struct PendingSession {
	uint8		token[kSudoTokenSize];
	bigtime_t	expiresAt;
	uid_t		callerUid;
	gid_t		callerGid;
	BString		callerName;
	BString		cwd;
	BStringList	argv;
	BStringList	env;
	bool		loginShell;
	bool		shellMode;
	PendingSession* next;
};


struct WorkerArgs {
	PendingSession*	session;
	int				clientFd;
	int				fds[3];
};


static void
close_extra_fds(int keepMax)
{
	long maxFd = sysconf(_SC_OPEN_MAX);
	if (maxFd < 0 || maxFd > 4096)
		maxFd = 1024;
	for (int fd = keepMax + 1; fd < (int)maxFd; fd++)
		close(fd);
}


/*!	The command's own terminal (#5200). The command runs in sudo_server's
	session, where the caller's terminal is not the controlling terminal and
	its foreground group is the caller's sudo. A shell that does job control
	(bash) sees that it is not in the foreground and stops itself with
	SIGTTIN, and it cannot take the terminal with tcsetpgrp() (ENOTTY). So,
	when the caller's standard input is a terminal, the command gets a
	pseudo terminal of its own, set up the way Terminal sets up its shell
	(Shell.cpp: posix_openpt(), setsid(), open the slave, tcsetpgrp()), and
	sudo_server passes the bytes between the two terminals.
*/
static int
open_session_pty(BString& slavePath)
{
	int master = posix_openpt(O_RDWR | O_NOCTTY);
	if (master < 0)
		return -1;
	// ptsname_r(): several sudo workers may run at the same time, and
	// ptsname() returns a buffer they would share.
	char name[B_PATH_NAME_LENGTH];
	if (grantpt(master) != 0 || unlockpt(master) != 0
		|| ptsname_r(master, name, sizeof(name)) != 0) {
		int error = errno;
		close(master);
		errno = error;
		return -1;
	}
	slavePath = name;
	fcntl(master, F_SETFD, FD_CLOEXEC);
	return master;
}


/*!	In the child: a new session with the pseudo terminal as its controlling
	terminal, with the caller's terminal settings and window size. Returns
	the slave above standard error, so that dup2() onto 0, 1 and 2 never
	overwrites it. Haiku does not make a terminal the controlling one on
	open(); without TIOCSCTTY the shell would stop again, so that is an
	error.
*/
static int
open_session_terminal(const char* slavePath, const struct termios& settings,
	struct winsize size)
{
	if (setsid() < 0)
		return -1;
	int slave = open(slavePath, O_RDWR);
	if (slave < 0)
		return -1;
	if (slave <= STDERR_FILENO) {
		int high = fcntl(slave, F_DUPFD, STDERR_FILENO + 1);
		close(slave);
		if (high < 0)
			return -1;
		slave = high;
	}
	if (ioctl(slave, TIOCSCTTY, NULL) != 0) {
		close(slave);
		return -1;
	}
	tcsetattr(slave, TCSANOW, &settings);
	ioctl(slave, TIOCSWINSZ, &size, sizeof(size));
	return slave;
}


static bool
write_all(int fd, const char* buffer, ssize_t length)
{
	while (length > 0) {
		ssize_t written = write(fd, buffer, length);
		if (written < 0 && errno == EINTR)
			continue;
		if (written <= 0)
			return false;
		buffer += written;
		length -= written;
	}
	return true;
}


/*!	Gives the child of fork() the signal state of a program started fresh,
	like Terminal's shell (src/apps/terminal/Shell.cpp). execve() keeps an
	ignored signal ignored and keeps the signal mask, so without this the
	program inherits the server's SIG_IGN for SIGPIPE (#5312). Only call
	this in the child, between fork() and execve(): it uses only
	async-signal-safe calls.
*/
static void
reset_signals_for_exec()
{
	struct sigaction defaultAction;
	memset(&defaultAction, 0, sizeof(defaultAction));
	defaultAction.sa_handler = SIG_DFL;
	sigemptyset(&defaultAction.sa_mask);

	// SIGKILL and SIGSTOP cannot be changed; sigaction() fails for them
	// and leaves them at their default.
	for (int sig = 1; sig < NSIG; sig++)
		sigaction(sig, &defaultAction, NULL);

	sigset_t blockedSignals;
	sigemptyset(&blockedSignals);
	pthread_sigmask(SIG_SETMASK, &blockedSignals, NULL);
}


static status_t
run_session_worker(void* cookie)
{
	WorkerArgs* args = static_cast<WorkerArgs*>(cookie);
	PendingSession* session = args->session;
	int clientFd = args->clientFd;
	int fds[3] = { args->fds[0], args->fds[1], args->fds[2] };
	delete args;

	BString execPath;
	BStringList execArgs;
	BString commandSummary;

	if (session->loginShell || session->shellMode) {
		execPath = kDefaultRootShell;
		if (session->loginShell)
			execArgs.Add("-bash");
		else
			execArgs.Add(kDefaultRootShell);
		if (session->argv.CountStrings() > 0) {
			execArgs.Add("-c");
			BString joined;
			for (int32 i = 0; i < session->argv.CountStrings(); i++) {
				if (i > 0)
					joined << ' ';
				joined << session->argv.StringAt(i);
			}
			execArgs.Add(joined);
			commandSummary = joined;
		} else {
			commandSummary = session->loginShell ? "-i" : "-s";
		}
	} else {
		if (session->argv.CountStrings() == 0) {
			int32 status = 1 << 8;
			send(clientFd, &status, sizeof(status), 0);
			for (int i = 0; i < 3; i++)
				close(fds[i]);
			close(clientFd);
			delete session;
			return B_OK;
		}
		execPath = resolve_command(session->argv.StringAt(0).String());
		if (execPath.IsEmpty()) {
			BString errMsg;
			errMsg.SetToFormat("sudo: %s: command not found\n",
				session->argv.StringAt(0).String());
			write(fds[2], errMsg.String(), errMsg.Length());
			int32 status = 127 << 8;
			send(clientFd, &status, sizeof(status), 0);
			for (int i = 0; i < 3; i++)
				close(fds[i]);
			close(clientFd);
			delete session;
			return B_OK;
		}
		for (int32 i = 0; i < session->argv.CountStrings(); i++) {
			execArgs.Add(session->argv.StringAt(i));
			if (i > 0)
				commandSummary << ' ';
			commandSummary << session->argv.StringAt(i);
		}
	}

	ensure_root_home();
	BString targetCwd = session->loginShell ? BString(kRootHome) : session->cwd;
	if (targetCwd.IsEmpty())
		targetCwd = kRootHome;

	// Build clean argv and envp before fork().
	int32 argc = execArgs.CountStrings();
	char** argv = new(std::nothrow) char*[argc + 1];
	if (argv == NULL) {
		int32 status = 1 << 8;
		send(clientFd, &status, sizeof(status), 0);
		for (int i = 0; i < 3; i++)
			close(fds[i]);
		close(clientFd);
		delete session;
		return B_NO_MEMORY;
	}
	for (int32 i = 0; i < argc; i++)
		argv[i] = const_cast<char*>(execArgs.StringAt(i).String());
	argv[argc] = NULL;

	BStringList cleanEnv;
	BString item;
	item.SetToFormat("PATH=%s", kCleanPath);
	cleanEnv.Add(item);
	cleanEnv.Add("USER=root");
	cleanEnv.Add("LOGNAME=root");
	item.SetToFormat("HOME=%s", kRootHome);
	cleanEnv.Add(item);
	item.SetToFormat("SHELL=%s", kDefaultRootShell);
	cleanEnv.Add(item);
	item.SetToFormat("SUDO_USER=%s", session->callerName.String());
	cleanEnv.Add(item);
	item.SetToFormat("SUDO_UID=%d", (int)session->callerUid);
	cleanEnv.Add(item);
	item.SetToFormat("SUDO_GID=%d", (int)session->callerGid);
	cleanEnv.Add(item);
	item.SetToFormat("SUDO_COMMAND=%s", commandSummary.String());
	cleanEnv.Add(item);
	for (int32 i = 0; i < session->env.CountStrings(); i++) {
		if (is_safe_env_var(session->env.StringAt(i).String()))
			cleanEnv.Add(session->env.StringAt(i));
	}

	int32 envc = cleanEnv.CountStrings();
	char** envp = new(std::nothrow) char*[envc + 1];
	if (envp == NULL) {
		delete[] argv;
		int32 status = 1 << 8;
		send(clientFd, &status, sizeof(status), 0);
		for (int i = 0; i < 3; i++)
			close(fds[i]);
		close(clientFd);
		delete session;
		return B_NO_MEMORY;
	}
	for (int32 i = 0; i < envc; i++)
		envp[i] = const_cast<char*>(cleanEnv.StringAt(i).String());
	envp[envc] = NULL;

	// The caller's terminal, when standard input is one (#5200).
	struct termios callerSettings;
	struct winsize callerSize;
	memset(&callerSize, 0, sizeof(callerSize));
	BString slavePath;
	int master = -1;
	if (isatty(fds[0]) && tcgetattr(fds[0], &callerSettings) == 0) {
		ioctl(fds[0], TIOCGWINSZ, &callerSize, sizeof(callerSize));
		master = open_session_pty(slavePath);
		if (master < 0) {
			syslog(LOG_WARNING, "sudo_server: no pseudo terminal: %s",
				strerror(errno));
		}
	}

	// Until the child has opened the slave, the master reports a hang-up
	// (the tty driver selects B_SELECT_DISCONNECTED while the other side
	// has no open file), and the relay below would take that for the end
	// of the command's output. So, as Terminal does with its handshake
	// (Shell.cpp), the child says when its terminal is ready.
	int readyPipe[2] = { -1, -1 };
	if (master >= 0) {
		if (pipe(readyPipe) == 0) {
			fcntl(readyPipe[0], F_SETFD, FD_CLOEXEC);
			fcntl(readyPipe[1], F_SETFD, FD_CLOEXEC);
		} else {
			syslog(LOG_WARNING, "sudo_server: no pipe for the terminal: %s",
				strerror(errno));
			close(master);
			master = -1;
		}
	}

	pid_t child = fork();
	if (child == 0) {
		// Child process: wire stdin/stdout/stderr to the caller's FDs, or
		// to the command's own terminal where the caller has a terminal.
		int tmp[3] = { dup(fds[0]), dup(fds[1]), dup(fds[2]) };
		close(fds[0]);
		close(fds[1]);
		close(fds[2]);
		close(clientFd);
		if (master >= 0) {
			close(master);
			close(readyPipe[0]);
			int slave = open_session_terminal(slavePath.String(),
				callerSettings, callerSize);
			if (slave < 0)
				_exit(126);
			for (int i = 0; i < 3; i++)
				dup2(i == 0 || isatty(tmp[i]) ? slave : tmp[i], i);
			// As Terminal does: SIGTTOU ignored for tcsetpgrp(), put back
			// to the default by reset_signals_for_exec() below.
			signal(SIGTTOU, SIG_IGN);
			tcsetpgrp(STDIN_FILENO, getpgrp());
			// The terminal is ready; close_extra_fds() closes the pipe.
			char ready = 1;
			write(readyPipe[1], &ready, 1);
		} else {
			dup2(tmp[0], STDIN_FILENO);
			dup2(tmp[1], STDOUT_FILENO);
			dup2(tmp[2], STDERR_FILENO);
		}
		close_extra_fds(STDERR_FILENO);

		setgid(0);
		initgroups("root", 0);
		setuid(0);

		if (chdir(targetCwd.String()) != 0)
			chdir(kRootHome);

		reset_signals_for_exec();
		execve(execPath.String(), argv, envp);
		_exit(126);
	}

	delete[] argv;
	delete[] envp;

	if (readyPipe[1] >= 0)
		close(readyPipe[1]);
	if (readyPipe[0] >= 0) {
		// Wait for the child's terminal. Without the byte (fork() failed,
		// or the child could not set up the terminal and exited), there is
		// nothing to relay: the child's own standard error is the caller's.
		bool ready = false;
		if (child > 0) {
			struct pollfd pfd = { readyPipe[0], POLLIN, 0 };
			char byte = 0;
			if (poll(&pfd, 1, 10000) > 0 && read(readyPipe[0], &byte, 1) == 1)
				ready = true;
		}
		close(readyPipe[0]);
		if (!ready) {
			if (child > 0) {
				syslog(LOG_WARNING, "sudo_server: the command's terminal "
					"did not come up");
			}
			close(master);
			master = -1;
		}
	}

	// With the command's own terminal, the caller's terminal is raw while
	// the command runs: every key, ^C and ^Z too, goes to the command's
	// terminal, whose own settings handle them. Restored at the end.
	const bool relay = master >= 0 && child > 0;
	int callerIn = -1;
	int callerOut = -1;
	if (relay) {
		callerIn = fds[0];
		callerOut = isatty(fds[1]) ? fds[1]
			: isatty(fds[2]) ? fds[2] : fds[0];
		struct termios raw = callerSettings;
		cfmakeraw(&raw);
		tcsetattr(callerIn, TCSADRAIN, &raw);
		fcntl(master, F_SETFL, fcntl(master, F_GETFL) | O_NONBLOCK);
	}
	for (int i = 0; i < 3; i++) {
		if (fds[i] != callerIn && fds[i] != callerOut)
			close(fds[i]);
	}

	int waitStatus = 1 << 8;
	if (child > 0) {
		bool clientGone = false;
		bool masterOpen = relay;
		char input[1024];
		ssize_t inputLength = 0;
		ssize_t inputOffset = 0;
		for (;;) {
			pid_t done = waitpid(child, &waitStatus, WNOHANG);
			if (done == child)
				break;
			if (done < 0 && errno != EINTR) {
				waitStatus = 1 << 8;
				break;
			}

			struct pollfd pfd[3];
			memset(pfd, 0, sizeof(pfd));
			pfd[0].fd = clientGone ? -1 : clientFd;
			pfd[0].events = POLLIN;
			pfd[1].fd = masterOpen ? master : -1;
			pfd[1].events = POLLIN | (inputLength > 0 ? POLLOUT : 0);
			pfd[2].fd = inputLength > 0 ? -1 : callerIn;
			pfd[2].events = POLLIN;
			int ready = poll(pfd, 3, 50);
			if (ready <= 0)
				continue;

			if ((pfd[0].revents & (POLLIN | POLLHUP | POLLERR)) != 0) {
				uint8 sigByte = 0;
				ssize_t n = recv(clientFd, &sigByte, 1, 0);
				if (n <= 0) {
					// Client disconnected: terminate child cleanly.
					kill(child, SIGHUP);
					clientGone = true;
				} else if (sigByte == SIGINT || sigByte == SIGTERM
					|| sigByte == SIGHUP) {
					kill(child, (int)sigByte);
				} else if (sigByte == SIGWINCH && relay) {
					// The caller's window changed size: the command's
					// terminal follows, which signals its foreground group.
					struct winsize size;
					if (ioctl(fds[0], TIOCGWINSZ, &size, sizeof(size))
							== 0) {
						ioctl(master, TIOCSWINSZ, &size, sizeof(size));
					}
				}
			}
			if (!masterOpen)
				continue;

			if ((pfd[1].revents & POLLIN) != 0) {
				char output[4096];
				ssize_t n = read(master, output, sizeof(output));
				if (n > 0)
					write_all(callerOut, output, n);
				else if (n == 0 || (errno != EAGAIN && errno != EINTR))
					masterOpen = false;
			} else if ((pfd[1].revents & (POLLHUP | POLLERR)) != 0) {
				// Nothing has the command's terminal open any more; the
				// command may still run.
				masterOpen = false;
			}
			if (inputLength > 0 && (pfd[1].revents & POLLOUT) != 0) {
				ssize_t n = write(master, input + inputOffset,
					inputLength - inputOffset);
				if (n > 0)
					inputOffset += n;
				if (inputOffset >= inputLength || (n < 0 && errno != EAGAIN
						&& errno != EINTR)) {
					inputLength = 0;
					inputOffset = 0;
				}
			}
			if ((pfd[2].revents & (POLLIN | POLLHUP | POLLERR)) != 0) {
				ssize_t n = read(callerIn, input, sizeof(input));
				if (n > 0) {
					inputLength = n;
					inputOffset = 0;
				} else if (n == 0
					|| (errno != EINTR && errno != EAGAIN)) {
					// The caller's terminal is gone.
					callerIn = -1;
				}
			}
		}
	}

	if (relay) {
		// What the command wrote last is still in its terminal.
		char output[4096];
		ssize_t n;
		while ((n = read(master, output, sizeof(output))) > 0)
			write_all(callerOut, output, n);
		tcsetattr(fds[0], TCSADRAIN, &callerSettings);
		close(fds[0]);
		if (callerOut != fds[0])
			close(callerOut);
	}
	if (master >= 0)
		close(master);

	int32 resultStatus = (int32)waitStatus;
	send(clientFd, &resultStatus, sizeof(resultStatus), 0);
	close(clientFd);
	delete session;
	return B_OK;
}


// #pragma mark - DriveSetup as root (installer audit C1)


/*!	Starts /boot/system/apps/DriveSetup as uid 0 (sudo_server's own uid and
	environment). It shows on the desktop that is shown (AppServer gives a
	uid 0 program that one), the person's own. The path is fixed: the
	package's own copy, never one from a person's non-packaged folders.
*/
static const char* const kDriveSetupSignature
	= "application/x-vnd.Haiku-DriveSetup";


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Accounts and privilege audit P11 (9 Dec 2026): a Yes is given to one
	program for what it asked, but any program with a Yes could have
	DriveSetup started as root. Only DriveSetup itself, the system's copy,
	may ask: the program image of the sender team, as the kernel lists it.
*/
static bool
sender_is_drivesetup(team_id team)
{
	BPath path;
	if (find_directory(B_SYSTEM_APPS_DIRECTORY, &path) != B_OK
		|| path.Append("DriveSetup") != B_OK)
		return false;
	image_info info;
	int32 cookie = 0;
	while (get_next_image_info(team, &cookie, &info) == B_OK) {
		if (info.type == B_APP_IMAGE)
			return strcmp(info.name, path.Path()) == 0;
	}
	return false;
}
// SPDX-SnippetEnd


/*!	Accounts and privilege audit P16 (9 Dec 2026): after a wrong password
	the same uid waits 1, 2, 4 ... up to 300 seconds before sudo checks
	another, so a program cannot try passwords one after the other. The
	admin port has one thread, so no lock.
*/
struct password_failures {
	uid_t		uid;
	int32		count;
	bigtime_t	notBefore;
};
static password_failures sPasswordFailures[16];


static password_failures*
password_failures_for(uid_t uid, bool create)
{
	password_failures* oldest = NULL;
	for (size_t i = 0; i < B_COUNT_OF(sPasswordFailures); i++) {
		password_failures& entry = sPasswordFailures[i];
		if (entry.count > 0 && entry.uid == uid)
			return &entry;
		if (oldest == NULL || entry.notBefore < oldest->notBefore)
			oldest = &entry;
	}
	if (!create)
		return NULL;
	oldest->uid = uid;
	oldest->count = 0;
	oldest->notBefore = 0;
	return oldest;
}


static void
password_failed(uid_t uid)
{
	password_failures* entry = password_failures_for(uid, true);
	if (entry->count < 30)
		entry->count++;
	bigtime_t wait = (bigtime_t)1000000 << min_c(entry->count - 1, 9);
	if (wait > 300000000LL)
		wait = 300000000LL;
	entry->notBefore = system_time() + wait;
}


static void
password_matched(uid_t uid)
{
	password_failures* entry = password_failures_for(uid, false);
	if (entry != NULL) {
		entry->count = 0;
		entry->notBefore = 0;
	}
}


static bool
password_must_wait(uid_t uid)
{
	password_failures* entry = password_failures_for(uid, false);
	return entry != NULL && system_time() < entry->notBefore;
}


static status_t
start_drivesetup_as_root()
{
	BPath path;
	status_t status = find_directory(B_SYSTEM_APPS_DIRECTORY, &path);
	if (status != B_OK)
		return status;
	status = path.Append("DriveSetup");
	if (status != B_OK)
		return status;

	struct stat st;
	if (lstat(path.Path(), &st) != 0)
		return errno;
	if (!S_ISREG(st.st_mode) || st.st_uid != 0
		|| (st.st_mode & (S_IWGRP | S_IWOTH)) != 0) {
		return B_NOT_ALLOWED;
	}

	entry_ref ref;
	status = get_ref_for_path(path.Path(), &ref);
	if (status != B_OK)
		return status;

	// DriveSetup is B_SINGLE_LAUNCH. R5's registrar keys a single launch on
	// the launching uid (TRoster::HandleAddApplication() looks it up with
	// InfoFor(&ref, appUid)), so the person's own DriveSetup, which is still
	// running while it waits for this reply, does not block a uid 0 launch.
	// B_ALREADY_RUNNING therefore means a uid 0 DriveSetup already runs;
	// it only counts as success when that is checked here, team by team.
	status = be_roster->Launch(&ref);
	if (status != B_ALREADY_RUNNING)
		return status;

	BList teams;
	be_roster->GetAppList(kDriveSetupSignature, &teams);
	for (int32 i = 0; i < teams.CountItems(); i++) {
		team_id team = (team_id)(addr_t)teams.ItemAt(i);
		team_info info;
		if (get_team_info(team, &info) == B_OK && info.uid == 0) {
			be_roster->ActivateApp(team);
			return B_OK;
		}
	}
	return B_ALREADY_RUNNING;
}


// #pragma mark - Installer account (docs/design/INSTALLER.md, step 1)


static const char* const kInstallHome = "/boot/home";
static const char* const kInstallUsers = "/boot/home/users";
static const char* const kInstallUsersPrefix = "/boot/home/users/";
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Home layout (owner, 9 Dec 2026): the image's account "user" has its home
// in /boot/home/users like every person. A disk from before keeps its
// administrator at /boot/home (kInstallHome) when its account files are
// kept; Login moves those files at the first sign-in.
static const char* const kInstallImageAccount = "user";
static const char* const kInstallImageHome = "/boot/home/users/user";
// SPDX-SnippetEnd


// The files are opened in the etc folder of the new disk by name, through
// a descriptor of that folder: a link anywhere on the way was refused when
// the folder was opened (r5_admin_open_nofollow()), so a link on the new
// disk cannot lead to the running system's account files.
static status_t
read_lines(int dirFd, const char* name, BStringList& lines)
{
	int fd = openat(dirFd, name, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
	if (fd < 0)
		return errno;
	BString text;
	char buf[4096];
	ssize_t n;
	while ((n = read(fd, buf, sizeof(buf))) > 0)
		text.Append(buf, n);
	status_t status = n < 0 ? errno : B_OK;
	BSecurityKit::BSecureBuffer::WipeMemory(buf, sizeof(buf));
	close(fd);
	if (status != B_OK)
		return status;
	if (!text.Split("\n", false, lines))
		status = B_NO_MEMORY;
	BSecurityKit::BSecureBuffer::WipeMemory(text.LockBuffer(0), text.Length());
	text.UnlockBuffer();
	// A final new line leaves one empty item.
	if (lines.CountStrings() > 0
		&& lines.StringAt(lines.CountStrings() - 1).Length() == 0)
		lines.Remove(lines.CountStrings() - 1);
	return status;
}


/*!	Writes \a lines to \a name in \a dirFd through a file beside it and a
	rename, owned by 0:0 with \a mode.
*/
static status_t
write_lines(int dirFd, const char* name, const BStringList& lines,
	mode_t mode)
{
	BString temp(name);
	temp << ".r5-installer";
	unlinkat(dirFd, temp.String(), 0);
	int fd = openat(dirFd, temp.String(), O_WRONLY | O_CREAT | O_EXCL
		| O_NOFOLLOW | O_CLOEXEC, mode);
	if (fd < 0)
		return errno;
	status_t status = B_OK;
	for (int32 i = 0; status == B_OK && i < lines.CountStrings(); i++) {
		BString line(lines.StringAt(i));
		line << '\n';
		ssize_t written = 0;
		while (written < line.Length()) {
			ssize_t w = write(fd, line.String() + written,
				line.Length() - written);
			if (w <= 0) {
				status = w < 0 ? errno : B_IO_ERROR;
				break;
			}
			written += w;
		}
		BSecurityKit::BSecureBuffer::WipeMemory(line.LockBuffer(0),
			line.Length());
		line.UnlockBuffer();
	}
	if (status == B_OK && fsync(fd) != 0)
		status = errno;
	fchown(fd, 0, 0);
	fchmod(fd, mode);
	close(fd);
	if (status == B_OK && renameat(dirFd, temp.String(), dirFd, name) != 0)
		status = errno;
	if (status != B_OK)
		unlinkat(dirFd, temp.String(), 0);
	return status;
}


static status_t
install_account_in(int etcFd, const char* login, const char* realName,
	const char* password, BString& error, bool& imageHome);


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static status_t
rename_image_home(const char* targetRoot, dev_t device, const char* login,
	BString& error)
{
	int usersFd = r5_admin_open_nofollow(targetRoot, "home/users",
		O_RDONLY | O_DIRECTORY, 0, 0);
	if (usersFd < 0) {
		error = "The home folder of the new disk could not be found.";
		return errno;
	}
	struct stat usersStat;
	if (fstat(usersFd, &usersStat) != 0 || usersStat.st_dev != device) {
		close(usersFd);
		return B_NOT_ALLOWED;
	}
	struct stat st;
	status_t status = B_OK;
	if (fstatat(usersFd, login, &st, AT_SYMLINK_NOFOLLOW) == 0) {
		status = B_FILE_EXISTS;
		for (int32 i = 1; i < 100 && status != B_OK; i++) {
			BString aside;
			aside.SetToFormat(".%s.old-%" B_PRId32, login, i);
			if (fstatat(usersFd, aside.String(), &st, AT_SYMLINK_NOFOLLOW) != 0
				&& renameat(usersFd, login, usersFd, aside.String()) == 0)
				status = B_OK;
		}
	}
	if (status == B_OK
		&& renameat(usersFd, kInstallImageAccount, usersFd, login) != 0)
		status = errno;
	close(usersFd);
	if (status != B_OK)
		error = "The home folder could not be given the new name.";
	syslog(LOG_INFO, "sudo_server: home folder %s on the new disk: %s", login,
		strerror(status));
	return status;
}
// SPDX-SnippetEnd


// The password inside the request: its bytes are wiped where the message
// keeps them, then the field goes (RemoveName() alone frees the bytes
// without wiping them).
static void
remove_password(BMessage* request)
{
	BSecurityKit::BSecureBuffer::WipeMessageField(*request, "password");
}


static status_t
handle_install_account(const char* targetRoot, const char* login,
	const char* realName, const char* password, BString& error)
{
	if (targetRoot == NULL || targetRoot[0] != '/'
		|| strcmp(targetRoot, "/") == 0 || strcmp(targetRoot, "/boot") == 0
		|| strncmp(targetRoot, "/boot/", 6) == 0) {
		return B_NOT_ALLOWED;
	}
	struct stat bootStat;
	struct stat targetStat;
	if (lstat("/boot", &bootStat) != 0 || lstat(targetRoot, &targetStat) != 0
		|| !S_ISDIR(targetStat.st_mode))
		return B_ENTRY_NOT_FOUND;
	if (targetStat.st_dev == bootStat.st_dev)
		return B_NOT_ALLOWED;

	// The same rules as the installer window and Settings (libr5admin).
	if (!r5_admin_valid_login_name(login)) {
		error = "The username can only have small letters, digits, - and _.";
		return B_BAD_VALUE;
	}
	if (!r5_admin_valid_real_name(realName)) {
		error = "The name cannot contain a colon or a new line.";
		return B_BAD_VALUE;
	}
	if (password == NULL || password[0] == '\0') {
		error = "Please enter a password.";
		return B_BAD_VALUE;
	}

	// No link on the way to the etc folder, and the folder is on the new
	// disk, not on the running system.
	int etcFd = r5_admin_open_nofollow(targetRoot, "system/settings/etc",
		O_RDONLY | O_DIRECTORY, 0, 0);
	if (etcFd < 0) {
		status_t openError = errno;
		error = "The account files of the new disk could not be found.";
		return openError;
	}
	struct stat etcStat;
	if (fstat(etcFd, &etcStat) != 0 || etcStat.st_dev != targetStat.st_dev
		|| etcStat.st_dev == bootStat.st_dev) {
		close(etcFd);
		return B_NOT_ALLOWED;
	}
	bool imageHome = false;
	status_t status = install_account_in(etcFd, login, realName, password,
		error, imageHome);
	close(etcFd);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The image's home folder gets the new name (home layout, 9 Dec 2026).
	// A folder with that name left on the disk is set aside, never deleted.
	if (status == B_OK && imageHome && strcmp(login, kInstallImageAccount) != 0)
		status = rename_image_home(targetRoot, targetStat.st_dev, login, error);
	// SPDX-SnippetEnd
	return status;
}


static status_t
install_account_in(int etcFd, const char* login, const char* realName,
	const char* password, BString& error, bool& imageHome)
{
	// passwd: the image's account (kInstallImageHome), or on a disk whose
	// account files were kept the administrator whose home is /boot/home.
	imageHome = false;
	BStringList passwd;
	status_t status = read_lines(etcFd, "passwd", passwd);
	if (status != B_OK) {
		error = "The account file of the new disk could not be read.";
		return status;
	}
	// Installer audit H2: the people made while R5 ran from the medium
	// (a home in /boot/home/users, the guest included) do not come to the
	// new disk; the installer leaves their homes out as well. Their
	// password lines and group memberships go below.
	BStringList dropped;
	for (int32 i = 0; i < passwd.CountStrings(); i++) {
		BStringList fields;
		passwd.StringAt(i).Split(":", false, fields);
		if (fields.CountStrings() >= 7
			&& !(fields.StringAt(0) == kInstallImageAccount
				&& fields.StringAt(5) == kInstallImageHome)
			&& (fields.StringAt(5) == kInstallUsers
				|| fields.StringAt(5).StartsWith(kInstallUsersPrefix))) {
			dropped.Add(fields.StringAt(0));
			passwd.Remove(i--);
		}
	}
	BString oldLogin;
	int32 adminLine = -1;
	for (int32 i = 0; i < passwd.CountStrings() && adminLine < 0; i++) {
		BStringList fields;
		passwd.StringAt(i).Split(":", false, fields);
		if (fields.CountStrings() >= 7
			&& fields.StringAt(5) == kInstallImageHome) {
			adminLine = i;
			oldLogin = fields.StringAt(0);
			imageHome = true;
		}
	}
	for (int32 i = 0; i < passwd.CountStrings() && adminLine < 0; i++) {
		BStringList fields;
		passwd.StringAt(i).Split(":", false, fields);
		if (fields.CountStrings() >= 7
			&& fields.StringAt(5) == kInstallHome) {
			adminLine = i;
			oldLogin = fields.StringAt(0);
		}
	}
	if (adminLine < 0) {
		error = "The new disk has no administrator account to set up.";
		return B_ENTRY_NOT_FOUND;
	}
	for (int32 i = 0; i < passwd.CountStrings(); i++) {
		BStringList fields;
		passwd.StringAt(i).Split(":", false, fields);
		if (i != adminLine && fields.CountStrings() > 0
			&& fields.StringAt(0) == login) {
			error = "That username is already used by the system.";
			return B_FILE_EXISTS;
		}
	}
	{
		BStringList fields;
		passwd.StringAt(adminLine).Split(":", false, fields);
		BString home(kInstallHome);
		if (imageHome)
			home.SetToFormat("%s%s", kInstallUsersPrefix, login);
		BString line;
		line << login << ":x:" << fields.StringAt(2) << ':'
			<< fields.StringAt(3) << ':' << realName << ':' << home
			<< ':' << fields.StringAt(6);
		passwd.Replace(adminLine, line);
	}

	// group: the memberships follow the new name.
	BStringList group;
	status = read_lines(etcFd, "group", group);
	if (status != B_OK && status != ENOENT) {
		error = "The group file of the new disk could not be read.";
		return status;
	}
	for (int32 i = 0; i < group.CountStrings(); i++) {
		BStringList fields;
		group.StringAt(i).Split(":", false, fields);
		if (fields.CountStrings() < 3)
			continue;
		BString name = fields.StringAt(0);
		// A login is never the name of another group (#5046): tools that
		// look a name up would find one of the two.
		if (name == login && name != oldLogin) {
			error = "That username is already the name of a group.";
			return B_FILE_EXISTS;
		}
		if (name == oldLogin)
			name = login;
		BString members;
		if (fields.CountStrings() >= 4) {
			BStringList list;
			fields.StringAt(3).Split(",", false, list);
			for (int32 j = 0; j < list.CountStrings(); j++) {
				BString member = list.StringAt(j);
				if (dropped.HasString(member))
					continue;
				if (member == oldLogin)
					member = login;
				if (members.Length() > 0)
					members << ',';
				members << member;
			}
		}
		BString line;
		line << name << ':' << fields.StringAt(1) << ':' << fields.StringAt(2)
			<< ':' << members;
		group.Replace(i, line);
	}

	// shadow: an Argon2id hash, as make_password_hash() in AccountAdmin.
	BString hash;
	status = BSecurityKit::BPasswordHash::Hash(password, hash,
		BSecurityKit::BPasswordHash::DefaultParameters());
	if (status != B_OK) {
		error = "Could not encrypt the password.";
		return status;
	}
	BStringList shadow;
	status = read_lines(etcFd, "shadow", shadow);
	if (status != B_OK && status != ENOENT) {
		error = "The password file of the new disk could not be read.";
		return status;
	}
	BString shadowLine;
	shadowLine << login << ':' << hash << ':' << (int32)(time(NULL) / 86400)
		<< ":0:99999:7:::";
	bool replaced = false;
	for (int32 i = 0; i < shadow.CountStrings(); i++) {
		BStringList fields;
		shadow.StringAt(i).Split(":", false, fields);
		if (fields.CountStrings() > 0 && dropped.HasString(fields.StringAt(0))) {
			shadow.Remove(i--);
			continue;
		}
		if (fields.CountStrings() > 0 && (fields.StringAt(0) == oldLogin
				|| fields.StringAt(0) == login)) {
			if (replaced)
				shadow.Remove(i--);
			else {
				shadow.Replace(i, shadowLine);
				replaced = true;
			}
		}
	}
	if (!replaced)
		shadow.Add(shadowLine);
	BSecurityKit::BSecureBuffer::WipeMemory(hash.LockBuffer(0),
		hash.Length());
	hash.UnlockBuffer();

	// The shadow file first: an account with a name but no password would
	// ask for a first password again, which is safe.
	status = write_lines(etcFd, "shadow", shadow, 0600);
	if (status == B_OK && group.CountStrings() > 0)
		status = write_lines(etcFd, "group", group, 0644);
	if (status == B_OK)
		status = write_lines(etcFd, "passwd", passwd, 0644);
	if (status != B_OK)
		error = "The account could not be written to the new disk.";
	syslog(LOG_INFO, "sudo_server: installer account %s (was %s): %s", login,
		oldLogin.String(), strerror(status));
	return status;
}

}	// namespace


class SudoServer : public BServer {
public:
	SudoServer(status_t* error)
		:
		BServer(kSudoServerSignature, false, error),
		fAdminPort(-1),
		fListenFd(-1),
		fAcceptThread(-1),
		fSessionsLock("sudo sessions"),
		fSessions(NULL),
		fSessionCount(0),
		fQuitting(false)
	{
	}

	~SudoServer()
	{
		fQuitting = true;
		if (fAdminPort >= 0) {
			r5_admin_port_stop(fAdminPort);
			fAdminPort = -1;
		}
		if (fListenFd >= 0) {
			shutdown(fListenFd, SHUT_RDWR);
			close(fListenFd);
			fListenFd = -1;
		}
		if (fSocketPath.Length() > 0)
			unlink(fSocketPath.String());
		if (fAcceptThread >= 0) {
			status_t dummy;
			wait_for_thread(fAcceptThread, &dummy);
			fAcceptThread = -1;
		}
		fSessionsLock.Lock();
		while (fSessions != NULL) {
			PendingSession* next = fSessions->next;
			delete fSessions;
			fSessions = next;
		}
		fSessionsLock.Unlock();
	}

	status_t Init()
	{
		status_t status = r5_admin_port_start("sudo_server admin",
			_AdminRequest, this, &fAdminPort);
		if (status != B_OK) {
			syslog(LOG_ERR, "sudo_server: failed to start admin port: %s",
				strerror(status));
			return status;
		}

		// The socket only carries a sudo command's input and output. The
		// admin port above also answers the installer's account and boot
		// steps, so a missing socket must not take the service down: on a
		// DVD /boot is a write_overlay that cannot hold a socket, and
		// launch_daemon would restart sudo_server without end (8 Dec 2026).
		char varRun[B_PATH_NAME_LENGTH];
		if (find_directory(B_SYSTEM_VAR_DIRECTORY, -1, true, varRun,
				sizeof(varRun)) != B_OK) {
			strlcpy(varRun, "/boot/system/var", sizeof(varRun));
		}
		strlcat(varRun, "/run", sizeof(varRun));

		if (_StartSocket(varRun, false) != B_OK
			&& _StartSocket(kSudoRuntimeSocketDir, true) != B_OK) {
			syslog(LOG_ERR, "sudo_server: no socket; the sudo command is "
				"not available, the admin port stays up");
		}

		syslog(LOG_INFO, "sudo_server: ready");
		return B_OK;
	}

	void MessageReceived(BMessage* message)
	{
		if (r5_admin_port_reply(message, fAdminPort))
			return;
		BServer::MessageReceived(message);
	}

private:
	static void _AdminRequest(BMessage* request, const r5_admin_sender& sender,
		BMessage* reply, void* cookie)
	{
		static_cast<SudoServer*>(cookie)->_HandleAdmin(request, sender, reply);
	}

	void _HandleAdmin(BMessage* request, const r5_admin_sender& sender,
		BMessage* reply)
	{
		if (request->what == kMsgSudoInstallAccount) {
			// The installer runs only as uid 0, from the welcome screen of
			// the installation media (WorkerThread::_PerformR5Install()
			// refuses any other uid), so only uid 0 may ask; an elevated
			// administrator of a desktop is not the installer.
			if (sender.uid != 0) {
				remove_password(request);
				reply->AddInt32("status", B_NOT_ALLOWED);
				reply->AddString("error",
					"Only the installer can install R5 Operating System.");
				return;
			}
			BString password(request->GetString("password", ""));
			remove_password(request);
			BString error;
			status_t status = handle_install_account(
				request->GetString("target", NULL),
				request->GetString("login", NULL),
				request->GetString("name", NULL), password.String(), error);
			BSecurityKit::BSecureBuffer::WipeMemory(password.LockBuffer(0),
				password.Length());
			password.UnlockBuffer();
			reply->AddInt32("status", status);
			if (error.Length() > 0)
				reply->AddString("error", error);
			return;
		}

		if (request->what == kMsgSudoEfiAddBootEntry
			|| request->what == kMsgSudoEfiAddExtraBootEntry
			|| request->what == kMsgSudoEfiSetBootNext) {
			// The firmware's boot list (7 Dec 2026): uid 0 only, like the
			// account above. The installer runs as root; a Yes from the
			// administrator prompt is for a settings change, not for what
			// the firmware starts before R5 (installer audit M1). The
			// efi_vars driver itself also refuses every other uid.
			if (sender.uid != 0) {
				reply->AddInt32("status", B_NOT_ALLOWED);
				reply->AddString("error",
					"Only the installer can change the firmware's start menu.");
				return;
			}
			status_t status;
			if (request->what == kMsgSudoEfiAddBootEntry) {
				uint16 number = 0;
				status = efi_add_boot_entry(
					request->GetString("partition", NULL),
					request->GetString("loader", NULL), &number);
				if (status == B_OK)
					reply->AddInt32("number", number);
			} else if (request->what == kMsgSudoEfiAddExtraBootEntry) {
				uint16 number = 0;
				status = efi_add_extra_boot_entry(
					request->GetString("partition", NULL),
					request->GetString("loader", NULL),
					request->GetString("description", NULL), &number);
				if (status == B_OK)
					reply->AddInt32("number", number);
			} else {
				int32 number = request->GetInt32("number", -1);
				status = number >= 0 && number <= 0xffff
					? efi_set_boot_next((uint16)number) : B_BAD_VALUE;
			}
			reply->AddInt32("status", status);
			return;
		}

		if (request->what == kMsgSudoBootTryRead
			|| request->what == kMsgSudoBootTryArm
			|| request->what == kMsgSudoBootTryConfirm) {
			// The boot counter (docs/BOOT-TRY.md, 8 Dec 2026): uid 0 only,
			// like the firmware's start menu above. It decides which build
			// the loader starts.
			if (sender.uid != 0) {
				reply->AddInt32("status", B_NOT_ALLOWED);
				return;
			}
			status_t status;
			if (request->what == kMsgSudoBootTryRead) {
				r5_boot_try bootTry;
				status = boot_try_read(bootTry);
				if (status == B_OK) {
					reply->AddInt32("mode", bootTry.mode);
					reply->AddInt32("tries left", bootTry.tries_left);
					reply->AddInt32("failed starts", bootTry.failed_starts);
					reply->AddString("fallback state",
						bootTry.fallback_state);
				}
			} else if (request->what == kMsgSudoBootTryArm) {
				status = boot_try_arm(
					request->GetString("fallback state", NULL));
			} else {
				status = boot_try_confirm(
					request->GetBool("newest", false));
			}
			reply->AddInt32("status", status);
			return;
		}

		if (request->what == kMsgSudoStartDriveSetup) {
			// Installer audit C1 (8 Dec 2026): the kernel lets only root
			// change disks and partitions. A person's DriveSetup asks the
			// administrator prompt first; with that Yes (or as uid 0) it
			// may have DriveSetup started again as root. Only this one
			// program, from the system's own apps folder, so the Yes cannot
			// start anything else as root.
			if (!r5_admin_sender_elevated(sender)
				|| (sender.uid != 0 && !sender_is_drivesetup(sender.team))) {
				syslog(LOG_AUTH | LOG_WARNING,
					"sudo_server: DriveSetup as root refused for uid %d",
					(int)sender.uid);
				reply->AddInt32("status", B_NOT_ALLOWED);
				reply->AddString("error",
					"An administrator has to allow this first.");
				return;
			}
			status_t status = start_drivesetup_as_root();
			syslog(LOG_AUTH | LOG_INFO,
				"sudo_server: DriveSetup as root for uid %d: %s",
				(int)sender.uid, strerror(status));
			reply->AddInt32("status", status);
			return;
		}

		if (request->what != kMsgSudoCheck && request->what != kMsgSudoRun) {
			remove_password(request);
			reply->AddInt32("status", B_BAD_VALUE);
			return;
		}

		// Resolve caller from kernel-verified sender.uid.
		BString callerName;
		bool allowed = false;
		bool needsPassword = true;

		if (sender.uid == 0) {
			callerName = "root";
			allowed = true;
			needsPassword = false;
		} else if (!r5_admin_is_system_guest(sender.uid)) {
			struct passwd entry;
			struct passwd* pwd = NULL;
			char buf[2048];
			if (getpwuid_r(sender.uid, &entry, buf, sizeof(buf), &pwd) == 0
				&& pwd != NULL && pwd->pw_name != NULL) {
				callerName = pwd->pw_name;
				allowed = r5_admin_in_admin_group(callerName.String());
			}
		}

		// No password that is typed will do, so say it before one is asked.
		if (allowed && needsPassword
			&& r5_admin_has_no_password(callerName.String())) {
			remove_password(request);
			reply->AddInt32("status", B_NOT_ALLOWED);
			reply->AddBool("allowed", false);
			reply->AddString("error", "Your account has no password yet. Set "
				"one in Settings, Users and accounts.");
			return;
		}

		if (request->what == kMsgSudoCheck) {
			reply->AddInt32("status", allowed ? B_OK : B_NOT_ALLOWED);
			reply->AddBool("allowed", allowed);
			reply->AddBool("needsPassword", needsPassword);
			if (!callerName.IsEmpty())
				reply->AddString("user", callerName);
			if (!allowed)
				reply->AddString("error", kNotAdminMessage);
			return;
		}

		// kMsgSudoRun
		const char* password = NULL;
		request->FindString("password", &password);
		BString passwordCopy(password != NULL ? password : "");
		// Wipe password from request immediately.
		remove_password(request);

		const char* cmdName = request->GetString("argv", 0,
			request->GetBool("loginShell", false) ? "-i"
			: (request->GetBool("shell", false) ? "-s" : "(validate)"));

		if (!allowed) {
			BSecurityKit::BSecureBuffer::WipeMemory(
				passwordCopy.LockBuffer(0), (size_t)passwordCopy.Length());
			passwordCopy.UnlockBuffer(0);
			syslog(LOG_AUTH | LOG_WARNING,
				"sudo: refused uid %d (%s): not in admin group (cmd=%s)",
				(int)sender.uid,
				callerName.IsEmpty() ? "?" : callerName.String(), cmdName);
			reply->AddInt32("status", B_NOT_ALLOWED);
			reply->AddString("error", kNotAdminMessage);
			return;
		}

		if (needsPassword) {
			if (password_must_wait(sender.uid)) {
				BSecurityKit::BSecureBuffer::WipeMemory(
					passwordCopy.LockBuffer(0),
					(size_t)passwordCopy.Length());
				passwordCopy.UnlockBuffer(0);
				syslog(LOG_AUTH | LOG_WARNING,
					"sudo: uid %d waits after wrong passwords",
					(int)sender.uid);
				reply->AddInt32("status", B_BUSY);
				reply->AddString("error",
					"Too many wrong passwords. Wait a moment and try again.");
				return;
			}
			bool matched = r5_admin_verify_password(callerName.String(),
				passwordCopy.String());
			BSecurityKit::BSecureBuffer::WipeMemory(
				passwordCopy.LockBuffer(0), (size_t)passwordCopy.Length());
			passwordCopy.UnlockBuffer(0);
			if (matched)
				password_matched(sender.uid);
			else
				password_failed(sender.uid);
			if (!matched) {
				syslog(LOG_AUTH | LOG_WARNING,
					"sudo: authentication failed for uid %d (%s)",
					(int)sender.uid, callerName.String());
				reply->AddInt32("status", B_PERMISSION_DENIED);
				reply->AddString("error", "Sorry, try again.");
				return;
			}
		} else {
			BSecurityKit::BSecureBuffer::WipeMemory(
				passwordCopy.LockBuffer(0), (size_t)passwordCopy.Length());
			passwordCopy.UnlockBuffer(0);
		}

		if (request->GetBool("validate", false)) {
			syslog(LOG_AUTH | LOG_INFO, "sudo: validated uid %d (%s)",
				(int)sender.uid, callerName.String());
			reply->AddInt32("status", B_OK);
			return;
		}

		if (fListenFd < 0) {
			reply->AddInt32("status", B_NOT_SUPPORTED);
			reply->AddString("error", "sudo_server has no socket on this "
				"system (see the syslog)");
			return;
		}

		PendingSession* session = new(std::nothrow) PendingSession;
		if (session == NULL) {
			reply->AddInt32("status", B_NO_MEMORY);
			return;
		}
		if (BSecurityKit::BRandom::Fill(session->token, kSudoTokenSize)
				!= B_OK) {
			delete session;
			reply->AddInt32("status", B_ERROR);
			return;
		}
		session->expiresAt = system_time() + kSessionExpiry;
		session->callerUid = sender.uid;
		session->callerGid = sender.gid;
		session->callerName = callerName;
		session->cwd = request->GetString("cwd", "");
		session->loginShell = request->GetBool("loginShell", false);
		session->shellMode = request->GetBool("shell", false);
		session->next = NULL;

		const char* arg = NULL;
		for (int32 i = 0; request->FindString("argv", i, &arg) == B_OK; i++)
			session->argv.Add(arg);
		const char* envItem = NULL;
		for (int32 i = 0; request->FindString("env", i, &envItem) == B_OK; i++)
			session->env.Add(envItem);

		uint8 tokenCopy[kSudoTokenSize];
		memcpy(tokenCopy, session->token, kSudoTokenSize);

		fSessionsLock.Lock();
		_PruneExpiredLocked();
		if (fSessionCount >= kMaxPendingSessions) {
			fSessionsLock.Unlock();
			delete session;
			reply->AddInt32("status", B_BUSY);
			return;
		}
		session->next = fSessions;
		fSessions = session;
		fSessionCount++;
		fSessionsLock.Unlock();

		syslog(LOG_AUTH | LOG_INFO, "sudo: uid %d (%s) -> root: %s",
			(int)sender.uid, callerName.String(), cmdName);

		reply->AddInt32("status", B_OK);
		reply->AddData("token", B_RAW_TYPE, tokenCopy, kSudoTokenSize);
		reply->AddString("socket", fSocketPath.String());
		BSecurityKit::BSecureBuffer::WipeMemory(tokenCopy, sizeof(tokenCopy));
	}

	void _PruneExpiredLocked()
	{
		bigtime_t now = system_time();
		PendingSession** link = &fSessions;
		while (*link != NULL) {
			if ((*link)->expiresAt < now) {
				PendingSession* expired = *link;
				*link = expired->next;
				fSessionCount--;
				delete expired;
			} else {
				link = &(*link)->next;
			}
		}
	}

	PendingSession* _TakeSession(const uint8 token[kSudoTokenSize])
	{
		fSessionsLock.Lock();
		_PruneExpiredLocked();
		PendingSession** link = &fSessions;
		while (*link != NULL) {
			uint8 diff = 0;
			for (size_t i = 0; i < kSudoTokenSize; i++)
				diff |= (*link)->token[i] ^ token[i];
			if (diff == 0) {
				PendingSession* found = *link;
				*link = found->next;
				found->next = NULL;
				fSessionCount--;
				fSessionsLock.Unlock();
				return found;
			}
			link = &(*link)->next;
		}
		fSessionsLock.Unlock();
		return NULL;
	}

	// Makes the listening socket in directory, and starts the accept
	// thread. A runtime directory must be a folder of uid 0 on the root
	// file system ("/"), which lives in memory and is never read-only.
	status_t _StartSocket(const char* directory, bool runtimeDirectory)
	{
		BString path(directory);
		path << "/" << kSudoSocketName;

		mkdir(directory, 0755);
		struct stat dirStat;
		if (lstat(directory, &dirStat) != 0 || !S_ISDIR(dirStat.st_mode)) {
			syslog(LOG_ERR, "sudo_server: %s is not a folder", directory);
			return B_ERROR;
		}
		if (runtimeDirectory) {
			struct stat rootStat;
			if (stat("/", &rootStat) != 0 || dirStat.st_dev != rootStat.st_dev
				|| dirStat.st_uid != 0) {
				syslog(LOG_ERR, "sudo_server: %s is not a root-owned folder "
					"in memory", directory);
				return B_ERROR;
			}
		}
		chmod(directory, 0755);
		unlink(path.String());

		int fd = socket(AF_UNIX, SOCK_STREAM, 0);
		if (fd < 0) {
			status_t error = errno;
			syslog(LOG_ERR, "sudo_server: socket() failed: %s",
				strerror(error));
			return error;
		}

		struct sockaddr_un addr;
		memset(&addr, 0, sizeof(addr));
		addr.sun_family = AF_UNIX;
		strlcpy(addr.sun_path, path.String(), sizeof(addr.sun_path));
		if (bind(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr))
				!= 0) {
			status_t error = errno;
			syslog(LOG_ERR, "sudo_server: bind(%s) failed: %s",
				path.String(), strerror(error));
			close(fd);
			return error;
		}
		chmod(path.String(), 0666);

		if (listen(fd, 16) != 0) {
			status_t error = errno;
			syslog(LOG_ERR, "sudo_server: listen() failed: %s",
				strerror(error));
			close(fd);
			unlink(path.String());
			return error;
		}

		fListenFd = fd;
		fSocketPath = path;
		fAcceptThread = spawn_thread(_AcceptLoop, "sudo socket accept",
			B_NORMAL_PRIORITY, this);
		if (fAcceptThread < 0) {
			status_t error = fAcceptThread;
			fAcceptThread = -1;
			close(fListenFd);
			fListenFd = -1;
			unlink(path.String());
			fSocketPath = "";
			return error;
		}
		resume_thread(fAcceptThread);
		syslog(LOG_INFO, "sudo_server: socket %s", path.String());
		return B_OK;
	}

	static status_t _AcceptLoop(void* cookie)
	{
		return static_cast<SudoServer*>(cookie)->_RunAcceptLoop();
	}

	status_t _RunAcceptLoop()
	{
		while (!fQuitting) {
			int clientFd = accept(fListenFd, NULL, NULL);
			if (clientFd < 0) {
				if (errno == EINTR)
					continue;
				break;
			}

			// Receive 16-byte token + 3 FDs (stdin, stdout, stderr) via
			// SCM_RIGHTS.
			uint8 token[kSudoTokenSize];
			struct iovec iov;
			iov.iov_base = token;
			iov.iov_len = sizeof(token);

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

			// Accounts and privilege audit P15 (9 Dec 2026): this loop takes
			// one connection at a time, and the socket is open to everybody.
			// A client that connected and sent nothing held every sudo of
			// the machine. It has two seconds to send its token now; a
			// stream socket that polls readable returns at once.
			struct pollfd pfd;
			pfd.fd = clientFd;
			pfd.events = POLLIN;
			pfd.revents = 0;
			int ready;
			do {
				ready = poll(&pfd, 1, kSudoTokenWaitMs);
			} while (ready < 0 && errno == EINTR);
			if (ready <= 0 || (pfd.revents & POLLIN) == 0) {
				close(clientFd);
				continue;
			}

			ssize_t received = recvmsg(clientFd, &msg, MSG_DONTWAIT);
			int fds[3] = { -1, -1, -1 };
			int fdCount = 0;
			for (struct cmsghdr* cmsg = CMSG_FIRSTHDR(&msg); cmsg != NULL;
					cmsg = CMSG_NXTHDR(&msg, cmsg)) {
				if (cmsg->cmsg_level == SOL_SOCKET
					&& cmsg->cmsg_type == SCM_RIGHTS) {
					size_t bytes = cmsg->cmsg_len - CMSG_LEN(0);
					int count = (int)(bytes / sizeof(int));
					int* data = reinterpret_cast<int*>(CMSG_DATA(cmsg));
					for (int i = 0; i < count; i++) {
						if (fdCount < 3)
							fds[fdCount++] = data[i];
						else
							close(data[i]);
					}
				}
			}

			if (received != (ssize_t)sizeof(token) || fdCount != 3) {
				for (int i = 0; i < fdCount; i++)
					close(fds[i]);
				close(clientFd);
				continue;
			}

			PendingSession* session = _TakeSession(token);
			BSecurityKit::BSecureBuffer::WipeMemory(token, sizeof(token));
			if (session == NULL) {
				for (int i = 0; i < 3; i++)
					close(fds[i]);
				close(clientFd);
				continue;
			}

			WorkerArgs* args = new(std::nothrow) WorkerArgs;
			if (args == NULL) {
				for (int i = 0; i < 3; i++)
					close(fds[i]);
				close(clientFd);
				delete session;
				continue;
			}
			args->session = session;
			args->clientFd = clientFd;
			args->fds[0] = fds[0];
			args->fds[1] = fds[1];
			args->fds[2] = fds[2];

			thread_id worker = spawn_thread(run_session_worker,
				"sudo worker", B_NORMAL_PRIORITY, args);
			if (worker < 0) {
				for (int i = 0; i < 3; i++)
					close(fds[i]);
				close(clientFd);
				delete session;
				delete args;
				continue;
			}
			resume_thread(worker);
		}
		return B_OK;
	}

	port_id			fAdminPort;
	int				fListenFd;
	BString			fSocketPath;
	thread_id		fAcceptThread;
	BLocker			fSessionsLock;
	PendingSession*	fSessions;
	int32			fSessionCount;
	bool			fQuitting;
};


int
main()
{
	signal(SIGPIPE, SIG_IGN);
	status_t status = B_OK;
	SudoServer server(&status);
	if (status != B_OK)
		return EXIT_FAILURE;
	if (server.Init() != B_OK)
		return EXIT_FAILURE;
	server.Run();
	return EXIT_SUCCESS;
}
