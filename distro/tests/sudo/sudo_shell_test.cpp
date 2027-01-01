// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
//
// QEMU check of #5200 (sudo -s gives a root shell that works). Runs as root
// (scripts/sudo-shell-root.sh); not part of the image.
//
// It adds a test administrator through Login's admin port, the request
// Users & Accounts sends (kMsgAdminAdd 'r5aa'), with a random password that
// only lives in this program's memory: never in argv, the environment, a
// file or the log. It then starts bash as that account in a pseudo
// terminal of its own, the way Terminal starts its shell (setsid(),
// TIOCSCTTY), and types into it like a person:
//
//   sudo-root   sudo -s asks the password and gives a root prompt, id -u 0
//   own-pty     the root shell's terminal is not the caller's terminal
//   job-control sleep 100, ^Z, bg, fg, ^C
//   winsize     the caller's window changes size, stty size follows
//   exit-echo   exit returns to the account's own shell, with echo on
//   pipe        sudo ls / | head works, both exit 0
//
// One line per check on standard output: "PASS name" or "FAIL name: why".
// The terminal transcript goes to the file named by the first argument.
// At the end the test account is deleted again (kMsgAdminDelete 'r5ad'),
// with its files:
//
//   home-removed    the test administrator's home folder is gone
//   bystander-kept  a standard account made after it (the last passwd
//                   entry) keeps its home and a file in it (#5390: Login
//                   took the home of the last passwd entry)
//
// Then that standard account is deleted too.
//
// Build (scripts/build-stability-tests.sh):
//   g++ -o sudo_shell_test sudo_shell_test.cpp -lbe -lr5admin -lr5security
// Run: sudo_shell_test TRANSCRIPT

#include <Message.h>
#include <Messenger.h>
#include <OS.h>
#include <String.h>

#include <R5Admin.h>
#include <R5Security.h>

#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <poll.h>
#include <pwd.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

#include <string>


static const char* const kAccount = "sudotest";
static const char* const kBystander = "bystander";
static const char* const kBystanderFile = "keep-5390.txt";
static const char kBystanderText[] = "5390 must stay\n";
static const char* const kLoginSignature = "application/x-vnd.Haiku-Login";
static const uint32 kMsgAdminAdd = 'r5aa';
static const uint32 kMsgAdminDelete = 'r5ad';

static char sPassword[24];
static int sMaster = -1;
static std::string sOutput;
	// everything the terminal showed since the last Expect()
static FILE* sTranscript = NULL;
static int sFailures = 0;


static void
wipe(void* buffer, size_t size)
{
	volatile char* bytes = (volatile char*)buffer;
	while (size-- > 0)
		*bytes++ = 0;
}


static bool
make_password()
{
	static const char kChars[] = "abcdefghijkmnpqrstuvwxyz23456789";
	uint8 random[sizeof(sPassword) - 1];
	int fd = open("/dev/urandom", O_RDONLY);
	if (fd < 0)
		return false;
	bool ok = read(fd, random, sizeof(random)) == (ssize_t)sizeof(random);
	close(fd);
	for (size_t i = 0; i < sizeof(random); i++)
		sPassword[i] = kChars[random[i] % (sizeof(kChars) - 1)];
	sPassword[sizeof(sPassword) - 1] = '\0';
	wipe(random, sizeof(random));
	return ok;
}


/*!	Returns false when Login did not answer (not running yet); otherwise
	\a status is Login's answer.
*/
static bool
send_to_login(BMessage& request, status_t& status, BString& text)
{
	BMessenger login(kLoginSignature);
	if (!login.IsValid()) {
		status = B_NAME_NOT_FOUND;
		return false;
	}
	BMessage reply;
	status = r5_admin_send(login, &request, &reply, 30000000LL);
	if (status != B_OK)
		return false;
	text = reply.GetString("text", "");
	status = reply.GetInt32("error", B_ERROR);
	return true;
}


static void
result(const char* name, bool passed, const char* why = "")
{
	if (passed)
		printf("PASS %s\n", name);
	else {
		printf("FAIL %s: %s\n", name, why);
		sFailures++;
	}
	fflush(stdout);
	if (sTranscript != NULL) {
		fprintf(sTranscript, "\n==== %s %s %s\n", passed ? "PASS" : "FAIL",
			name, why);
		fflush(sTranscript);
	}
}


//! Reads what the terminal shows for up to \a ms milliseconds.
static void
pump(int ms)
{
	bigtime_t end = system_time() + (bigtime_t)ms * 1000;
	for (;;) {
		bigtime_t left = end - system_time();
		if (left <= 0)
			return;
		struct pollfd pfd = { sMaster, POLLIN, 0 };
		if (poll(&pfd, 1, (int)(left / 1000) + 1) <= 0)
			continue;
		char buffer[1024];
		ssize_t n = read(sMaster, buffer, sizeof(buffer));
		if (n <= 0) {
			if (n < 0 && (errno == EINTR || errno == EAGAIN))
				continue;
			return;
		}
		std::string chunk(buffer, n);
		// The password is typed with echo off; should it ever show, it
		// does not reach the transcript.
		size_t at;
		while ((at = chunk.find(sPassword)) != std::string::npos)
			chunk.replace(at, strlen(sPassword), "********");
		sOutput += chunk;
		if (sTranscript != NULL) {
			fwrite(chunk.data(), 1, chunk.size(), sTranscript);
			fflush(sTranscript);
		}
	}
}


/*!	Waits until the terminal has shown \a text, for up to \a seconds. On a
	match the output up to and including it is dropped, and \a before gets
	what came before it.
*/
static bool
expect(const char* text, int seconds, std::string* before = NULL)
{
	bigtime_t end = system_time() + (bigtime_t)seconds * 1000000;
	for (;;) {
		size_t at = sOutput.find(text);
		if (at != std::string::npos) {
			if (before != NULL)
				*before = sOutput.substr(0, at);
			sOutput.erase(0, at + strlen(text));
			return true;
		}
		if (system_time() >= end)
			return false;
		pump(100);
	}
}


/*!	Waits for "TAG:value:" and returns value. The command that prints it
	writes the tag as "T""AG", so the echo of the command never matches.
*/
static bool
expect_value(const char* tag, int seconds, std::string& value)
{
	std::string start = std::string(tag) + ":";
	if (!expect(start.c_str(), seconds))
		return false;
	std::string rest;
	if (!expect(":", seconds, &rest))
		return false;
	value = rest;
	return true;
}


static void
type(const char* text)
{
	size_t length = strlen(text);
	while (length > 0) {
		ssize_t n = write(sMaster, text, length);
		if (n < 0 && (errno == EINTR || errno == EAGAIN)) {
			pump(10);
			continue;
		}
		if (n <= 0)
			return;
		text += n;
		length -= n;
	}
}


static bool
answer_password()
{
	if (!expect("password for sudotest:", 20))
		return false;
	pump(300);
	type(sPassword);
	type("\n");
	return true;
}


static pid_t
start_shell(const struct passwd& account, std::string& slaveName)
{
	sMaster = posix_openpt(O_RDWR | O_NOCTTY);
	if (sMaster < 0)
		return -1;
	char name[B_PATH_NAME_LENGTH];
	if (grantpt(sMaster) != 0 || unlockpt(sMaster) != 0
		|| ptsname_r(sMaster, name, sizeof(name)) != 0) {
		close(sMaster);
		sMaster = -1;
		return -1;
	}
	slaveName = name;
	fcntl(sMaster, F_SETFD, FD_CLOEXEC);

	uid_t uid = account.pw_uid;
	gid_t gid = account.pw_gid;
	// Everything the child needs is made before fork().
	std::string home = account.pw_dir;
	std::string homeVar = "HOME=" + home;
	char user[64];
	snprintf(user, sizeof(user), "USER=%s", kAccount);
	const char* env[] = {
		"PATH=/boot/system/non-packaged/bin:/bin:/boot/system/apps",
		"TERM=xterm", "PS1=OUTER> ", user, homeVar.c_str(), NULL
	};
	const char* argv[] = { "/bin/bash", "--norc", "--noprofile", "-i", NULL };

	pid_t child = fork();
	if (child != 0)
		return child;

	// The child: bash as the test account in the pseudo terminal.
	close(sMaster);
	if (setsid() < 0)
		_exit(120);
	int slave = open(name, O_RDWR);
	if (slave < 0 || ioctl(slave, TIOCSCTTY, NULL) != 0)
		_exit(121);
	struct winsize size = { 24, 80, 0, 0 };
	ioctl(slave, TIOCSWINSZ, &size, sizeof(size));
	dup2(slave, 0);
	dup2(slave, 1);
	dup2(slave, 2);
	if (slave > 2)
		close(slave);
	if (initgroups(kAccount, gid) != 0 || setgid(gid) != 0
		|| setuid(uid) != 0)
		_exit(122);
	signal(SIGTTOU, SIG_IGN);
	tcsetpgrp(0, getpgrp());
	signal(SIGTTOU, SIG_DFL);
	if (chdir(home.c_str()) != 0)
		chdir("/");

	execve(argv[0], (char* const*)argv, (char* const*)env);
	_exit(127);
}


static void
run_checks(const std::string& outerTty)
{
	std::string value;

	// The account's own shell.
	if (!expect("OUTER> ", 20)) {
		result("sudo-root", false, "the account's shell gave no prompt");
		return;
	}
	type("echo \"U\"\"ID:$(id -u):\"\n");
	if (!expect_value("UID", 10, value) || value == "0") {
		result("sudo-root", false, "the account's shell is not a person");
		return;
	}
	std::string ownUid = value;

	// 1. sudo -s: the password, then a root prompt.
	type("sudo -s\n");
	if (!answer_password()) {
		result("sudo-root", false, "no password question");
		return;
	}
	type("PS1='RO''OT> '\n");
	if (!expect("ROOT> ", 20)) {
		result("sudo-root", false, "no root prompt (the shell may have "
			"stopped: look for \"Stopped\" in the transcript)");
		return;
	}
	type("echo \"U\"\"ID:$(id -u):\"\n");
	bool root = expect_value("UID", 10, value) && value == "0";
	result("sudo-root", root, ("id -u = " + value).c_str());
	if (!root)
		return;

	type("echo \"T\"\"TY:$(tty):\"\n");
	bool ownPty = expect_value("TTY", 10, value) && value != outerTty
		&& value.find("/dev/") == 0;
	result("own-pty", ownPty, (value + " / caller " + outerTty).c_str());
	expect("ROOT> ", 5);

	// 2. Job control.
	type("sleep 100\n");
	pump(1500);
	type("\x1a");
	bool stopped = expect("Stopped", 10) && expect("ROOT> ", 10);
	type("bg\n");
	bool background = stopped && expect("sleep 100 &", 10)
		&& expect("ROOT> ", 10);
	type("fg\n");
	bool foreground = background && expect("sleep 100", 10);
	pump(1500);
	type("\x03");
	bool interrupted = foreground && expect("ROOT> ", 10);
	type("echo \"R\"\"C:$?:\"\n");
	bool rc = interrupted && expect_value("RC", 10, value) && value == "130";
	const char* why = !stopped ? "^Z did not stop sleep"
		: !background ? "bg did not resume it"
		: !foreground ? "fg did not bring it back"
		: !interrupted ? "^C did not end it"
		: !rc ? "exit status after ^C is not 130" : "";
	result("job-control", rc, why);
	expect("ROOT> ", 5);

	// 3. The caller's window changes size: the kernel signals sudo, which
	// is in the caller's foreground, and sudo_server resizes the command's
	// terminal.
	struct winsize size = { 40, 100, 0, 0 };
	ioctl(sMaster, TIOCSWINSZ, &size, sizeof(size));
	pump(1500);
	type("echo \"S\"\"IZE:$(stty size):\"\n");
	bool resized = expect_value("SIZE", 10, value) && value == "40 100";
	result("winsize", resized, ("stty size = " + value).c_str());
	expect("ROOT> ", 5);

	// 4. exit: back in the account's own shell, with echo on.
	type("exit\n");
	bool back = expect("OUTER> ", 15);
	type("echo \"U\"\"ID:$(id -u):\"\n");
	back = back && expect_value("UID", 10, value) && value == ownUid;
	expect("OUTER> ", 5);
	// bash's line editor echoes by itself, so the terminal's own settings
	// are read with stty, which bash runs with the settings it found.
	type("echo \"M\"\"ODES:$(stty -a | tr ' ' '\\n' | grep -x -e echo "
		"-e -echo -e icanon -e -icanon | tr '\\n' ,):\"\n");
	bool echoOn = expect_value("MODES", 10, value)
		&& (","  + value).find(",echo,") != std::string::npos
		&& (","  + value).find(",icanon,") != std::string::npos;
	expect("OUTER> ", 5);
	result("exit-echo", back && echoOn, !back ? "not back in the account's "
		"shell" : ("stty: " + value).c_str());

	// 5. A pipe after sudo.
	type("sudo ls / | head -3; echo \"P\"\"IPE:${PIPESTATUS[0]}"
		"/${PIPESTATUS[1]}:\"\n");
	bool asked = answer_password();
	std::string listing;
	bool piped = asked && expect("PIPE:", 20, &listing)
		&& expect(":", 5, &value) && value == "0/0"
		&& listing.find("boot") != std::string::npos;
	result("pipe", piped, !asked ? "no password question"
		: ("exit status " + value).c_str());
	expect("OUTER> ", 5);

	type("exit\n");
}


//! Asks Login to delete \a name with its files, up to \a tries times.
static status_t
delete_with_files(const char* name, int tries)
{
	status_t status = B_ERROR;
	BString text;
	for (int attempt = 1; attempt <= tries; attempt++) {
		BMessage remove(kMsgAdminDelete);
		remove.AddString("name", name);
		remove.AddBool("delete_files", true);
		text = "";
		bool answered = send_to_login(remove, status, text);
		if (status == B_OK)
			break;
		printf("note: deleting %s, try %d: %s%s%s\n", name, attempt,
			answered ? "" : "no answer from Login: ", strerror(status),
			text.Length() > 0 ? (BString(" (") << text << ")").String() : "");
		fflush(stdout);
		if (getpwnam(name) == NULL)
			return B_ENTRY_NOT_FOUND;
		if (attempt < tries)
			sleep(5);
	}
	return status;
}


/*!	#5390: a standard account made after the test administrator, with a
	file in its home, so that it is the last passwd entry when the test
	administrator is deleted. Uses a new random password.
*/
static bool
add_bystander(std::string& home)
{
	if (!make_password())
		return false;
	BMessage add(kMsgAdminAdd);
	add.AddString("name", kBystander);
	add.AddString("real", "Bystander test");
	add.AddString("password", sPassword);
	add.AddBool("admin", false);
	status_t status;
	BString text;
	send_to_login(add, status, text);
	BSecurityKit::BSecureBuffer::WipeMessageField(add, "password");
	wipe(sPassword, sizeof(sPassword));
	if (status != B_OK) {
		printf("note: adding %s: %s %s\n", kBystander, strerror(status),
			text.String());
		return false;
	}
	struct passwd* pwd = getpwnam(kBystander);
	if (pwd == NULL || pwd->pw_dir == NULL)
		return false;
	home = pwd->pw_dir;
	uid_t uid = pwd->pw_uid;
	gid_t gid = pwd->pw_gid;
	std::string path = home + "/" + kBystanderFile;
	int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
	if (fd < 0)
		return false;
	bool written = write(fd, kBystanderText, sizeof(kBystanderText) - 1)
		== (ssize_t)(sizeof(kBystanderText) - 1);
	fchown(fd, uid, gid);
	close(fd);

	// Say which account is last in the passwd file: the check needs it.
	std::string last;
	setpwent();
	while (struct passwd* entry = getpwent())
		last = entry->pw_name;
	endpwent();
	printf("note: last passwd entry: %s\n", last.c_str());
	fflush(stdout);
	return written;
}


//! The bystander's file is still there, with its text.
static bool
bystander_intact(const std::string& home)
{
	if (getpwnam(kBystander) == NULL)
		return false;
	std::string path = home + "/" + kBystanderFile;
	int fd = open(path.c_str(), O_RDONLY | O_NOFOLLOW);
	if (fd < 0)
		return false;
	char buffer[64];
	ssize_t size = read(fd, buffer, sizeof(buffer));
	close(fd);
	return size == (ssize_t)(sizeof(kBystanderText) - 1)
		&& memcmp(buffer, kBystanderText, size) == 0;
}


int
main(int argc, char** argv)
{
	if (argc != 2) {
		fprintf(stderr, "usage: %s TRANSCRIPT\n", argv[0]);
		return 2;
	}
	if (getuid() != 0) {
		fprintf(stderr, "sudo_shell_test runs as root\n");
		return 2;
	}
	sTranscript = fopen(argv[1], "w");
	if (!make_password()) {
		result("setup", false, "no random password");
		return 1;
	}

	// Login answers once Sign in is up.
	BString text;
	status_t status = B_NAME_NOT_FOUND;
	for (int i = 0; i < 90; i++) {
		BMessage add(kMsgAdminAdd);
		add.AddString("name", kAccount);
		add.AddString("real", "Sudo test");
		add.AddString("password", sPassword);
		add.AddBool("admin", true);
		bool answered = send_to_login(add, status, text);
		BSecurityKit::BSecureBuffer::WipeMessageField(add, "password");
		if (answered)
			break;
		sleep(2);
	}
	if (status != B_OK) {
		BString why;
		why.SetToFormat("adding the test administrator: %s %s",
			strerror(status), text.String());
		result("setup", false, why.String());
		wipe(sPassword, sizeof(sPassword));
		return 1;
	}

	struct passwd* found = getpwnam(kAccount);
	if (found == NULL) {
		result("setup", false, "the test administrator has no passwd line");
		wipe(sPassword, sizeof(sPassword));
		return 1;
	}
	struct passwd account = *found;
	std::string home = account.pw_dir;
	account.pw_dir = const_cast<char*>(home.c_str());

	std::string outerTty;
	pid_t shell = start_shell(account, outerTty);
	if (shell < 0) {
		result("setup", false, "no pseudo terminal or no fork");
	} else {
		run_checks(outerTty);
		pump(500);
		int waitStatus = 0;
		bool ended = false;
		for (int i = 0; i < 50 && !ended; i++) {
			ended = waitpid(shell, &waitStatus, WNOHANG) == shell;
			if (!ended)
				pump(100);
		}
		if (!ended) {
			kill(-shell, SIGKILL);
			kill(shell, SIGKILL);
			waitpid(shell, &waitStatus, 0);
		}
		close(sMaster);
	}
	wipe(sPassword, sizeof(sPassword));

	std::string bystanderHome;
	bool bystander = add_bystander(bystanderHome);

	// Programs of the account may still be ending (the shell killed above,
	// and its sudo); Login stops them, and keeps the account when its
	// files cannot all be deleted, so try a few times, and say why.
	status = delete_with_files(kAccount, 4);
	if (status != B_OK && status != B_ENTRY_NOT_FOUND)
		printf("note: the test administrator stays\n");

	struct stat st;
	bool homeGone = lstat(home.c_str(), &st) != 0 && errno == ENOENT;
	result("home-removed", homeGone, (home + " stays").c_str());
	if (bystander) {
		result("bystander-kept", bystander_intact(bystanderHome),
			("the home or file of " + bystanderHome
				+ " was touched").c_str());
		if (delete_with_files(kBystander, 2) != B_OK)
			printf("note: %s stays\n", kBystander);
	} else
		result("bystander-kept", false, "the bystander account was not made");

	if (sTranscript != NULL)
		fclose(sTranscript);
	printf("%s\n", sFailures == 0 ? "ALL PASS" : "SOME FAILED");
	return sFailures == 0 ? 0 : 1;
}
