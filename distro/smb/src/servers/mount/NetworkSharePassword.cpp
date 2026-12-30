/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "NetworkSharePassword.h"

#include <errno.h>
#include <fcntl.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <syslog.h>
#include <unistd.h>

#include <Key.h>
#include <KeyStore.h>
#include <OS.h>
#include <R5Admin.h>
#include <Roster.h>
#include <Server.h>

#include "MountServer.h"
#include "NetworkShareRules.h"


extern char** environ;


static const char* kHelperArgument = "--share-password";
static const char* kHelperSignature = "application/x-vnd.R5-network-shares";
static const char* kKeyStoreSignature
	= "application/x-vnd.Haiku-keystore_server";

// The descriptor the helper writes the password to. Not its standard output,
// where a library may print something.
static const int kPasswordFD = 3;

// smbfs takes no longer one
static const size_t kMaxPassword = 1024;
static const size_t kMaxRequest = 4096;

// How the helper ends. Not 0: BApplication ends a program with that when it
// does not get to run.
static const int kExitWritten = 80;
static const int kExitNotOpen = 81;
static const int kExitRefused = 82;


status_t
make_network_share_folder()
{
	struct stat st;
	if (lstat(kNetworkShareFolder, &st) != 0) {
		if (mkdir(kNetworkShareFolder, 0755) != 0 && errno != B_FILE_EXISTS)
			return errno;
		if (lstat(kNetworkShareFolder, &st) != 0)
			return errno;
	}
	if (!S_ISDIR(st.st_mode) || st.st_uid != 0)
		return B_NOT_ALLOWED;
	if ((st.st_mode & 0777) != 0755)
		chmod(kNetworkShareFolder, 0755);
	return B_OK;
}


//!	The same file under a number that is not one the helper gets.
static int
move_descriptor(int fd)
{
	if (fd < 0 || fd > kPasswordFD)
		return fd;
	const int moved = fcntl(fd, F_DUPFD_CLOEXEC, kPasswordFD + 1);
	const int error = errno;
	close(fd);
	errno = error;
	return moved;
}


static status_t
start_helper(int requestFD, int passwordFD, pid_t& _helper)
{
	posix_spawn_file_actions_t actions;
	int error = posix_spawn_file_actions_init(&actions);
	if (error != 0)
		return error;

	error = posix_spawn_file_actions_adddup2(&actions, requestFD,
		STDIN_FILENO);
	if (error == 0) {
		error = posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO,
			"/dev/null", O_WRONLY, 0);
	}
	if (error == 0) {
		error = posix_spawn_file_actions_addopen(&actions, STDERR_FILENO,
			"/dev/null", O_WRONLY, 0);
	}
	if (error == 0) {
		error = posix_spawn_file_actions_adddup2(&actions, passwordFD,
			kPasswordFD);
	}
	if (error == 0) {
		const char* const arguments[]
			= { "mount_server", kHelperArgument, NULL };
		error = posix_spawn(&_helper, "/boot/system/servers/mount_server",
			&actions, NULL, (char* const*)arguments, environ);
	}

	posix_spawn_file_actions_destroy(&actions);
	return error;
}


//	#pragma mark - NetworkSharePassword


NetworkSharePassword::NetworkSharePassword()
	:
	fFD(-1)
{
}


NetworkSharePassword::~NetworkSharePassword()
{
	if (fFD >= 0)
		close(fFD);
	if (!fPath.IsEmpty())
		unlink(fPath.String());
}


status_t
NetworkSharePassword::Fetch(uid_t owner, int32 id, const char* key,
	const char* user)
{
	status_t status = make_network_share_folder();
	if (status != B_OK)
		return status;

	// Open for reading and writing: it keeps what is in it until smbfs has
	// read it, when the helper is long gone.
	fPath.SetToFormat("%s/.password-%" B_PRIu32 "-%" B_PRId32,
		kNetworkShareFolder, (uint32)owner, id);
	unlink(fPath.String());
	if (mkfifo(fPath.String(), 0600) != 0) {
		status = errno;
		fPath = "";
		return status;
	}
	fFD = move_descriptor(open(fPath.String(), O_RDWR | O_CLOEXEC));
	if (fFD < 0)
		return errno;

	// Who and what for. Not as arguments, everyone can read those.
	char request[kMaxRequest];
	const int length = snprintf(request, sizeof(request), "%" B_PRIu32
		"\n%s\n%s", (uint32)owner, key, user);
	if (length < 0 || (size_t)length >= sizeof(request))
		return B_NAME_TOO_LONG;

	int requestFDs[2];
	if (pipe2(requestFDs, O_CLOEXEC) != 0)
		return errno;
	requestFDs[0] = move_descriptor(requestFDs[0]);
	requestFDs[1] = move_descriptor(requestFDs[1]);

	// it fits in the pipe, so this waits for nobody
	pid_t helper = -1;
	if (requestFDs[0] < 0 || requestFDs[1] < 0
		|| write(requestFDs[1], request, length) != length) {
		status = B_IO_ERROR;
	} else
		status = start_helper(requestFDs[0], fFD, helper);
	if (requestFDs[0] >= 0)
		close(requestFDs[0]);
	if (requestFDs[1] >= 0)
		close(requestFDs[1]);
	if (status != B_OK)
		return status;

	int result;
	pid_t ended;
	do {
		ended = waitpid(helper, &result, 0);
	} while (ended < 0 && errno == EINTR);

	if (ended == helper && WIFEXITED(result)) {
		if (WEXITSTATUS(result) == kExitWritten)
			return B_OK;
		if (WEXITSTATUS(result) == kExitRefused)
			return B_CANCELED;
	}
	return B_NO_INIT;
}


//	#pragma mark - the helper


/*static*/ bool
NetworkSharePassword::IsHelper(int argc, char** argv)
{
	return argc == 2 && strcmp(argv[1], kHelperArgument) == 0;
}


/*static*/ int
NetworkSharePassword::RunHelper()
{
	// Only the mount server starts this. A program of the person would get
	// the password without the question of the key store.
	if (geteuid() != 0)
		return kExitRefused;

	// what the mount server had open is not for the person
	for (int fd = kPasswordFD + 1; fd < 1024; fd++)
		close(fd);

	char request[kMaxRequest + 1];
	size_t length = 0;
	while (length < kMaxRequest) {
		const ssize_t bytesRead = read(STDIN_FILENO, request + length,
			kMaxRequest - length);
		if (bytesRead < 0 && errno == EINTR)
			continue;
		if (bytesRead <= 0)
			break;
		length += bytesRead;
	}
	request[length] = '\0';

	char* key = strchr(request, '\n');
	char* user = key != NULL ? strchr(key + 1, '\n') : NULL;
	if (user == NULL)
		return kExitRefused;
	*key++ = '\0';
	*user++ = '\0';

	if (r5_admin_become((uid_t)strtoul(request, NULL, 10)) != B_OK)
		return kExitRefused;

	status_t status = B_OK;
	BServer application(kHelperSignature, false, &status);
	if (status != B_OK)
		return kExitNotOpen;

	// Their own key store, which Login starts. BKeyStore would start one
	// that is of no use, as only Login can open it.
	team_info info;
	const team_id team = be_roster->TeamFor(kKeyStoreSignature);
	if (team < 0 || get_team_info(team, &info) != B_OK
		|| info.uid != getuid()) {
		return kExitNotOpen;
	}

	// Adding a keyring is not asked about, and refused while the store is
	// closed. This is how to tell that from the person saying no.
	BKeyStore keyStore;
	status = keyStore.AddKeyring(BPrivate::kNetworkShareKeyring);
	if (status != B_OK && status != B_NAME_IN_USE)
		return kExitNotOpen;

	BPasswordKey password;
	status = keyStore.GetKey(BPrivate::kNetworkShareKeyring,
		B_KEY_TYPE_PASSWORD, key, user, false, password);
	if (status != B_OK && status != B_NOT_ALLOWED
		&& status != B_ENTRY_NOT_FOUND) {
		// it went away meanwhile
		return kExitNotOpen;
	}
	if (status != B_OK || password.Password() == NULL)
		return kExitRefused;

	const size_t size = strlen(password.Password());
	if (size == 0 || size > kMaxPassword)
		return kExitRefused;
	return write(kPasswordFD, password.Password(), size) == (ssize_t)size
		? kExitWritten : kExitNotOpen;
}
