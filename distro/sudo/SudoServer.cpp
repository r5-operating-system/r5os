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


#include "SudoProtocol.h"

#include <Locker.h>
#include <Message.h>
#include <OS.h>
#include <R5Admin.h>
#include <R5Security.h>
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
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <syslog.h>
#include <time.h>
#include <unistd.h>


static const char* const kRootHome = "/boot/system/var/root";
static const char* const kDefaultRootShell = "/bin/bash";
static const char* const kCleanPath
	= "/boot/system/non-packaged/bin:/bin:/boot/system/apps:/boot/system/preferences";
static const bigtime_t kSessionExpiry = 15 * 1000000LL;
static const int32 kMaxPendingSessions = 32;
static const char* const kNotAdminMessage = "Only an administrator can do this.";


namespace {


static bool
user_in_admin_group(const char* userName)
{
	if (userName == NULL || userName[0] == '\0')
		return false;

	struct group entry;
	struct group* adminGroup = NULL;
	char buffer[4096];
	if (getgrnam_r("admin", &entry, buffer, sizeof(buffer), &adminGroup) != 0
		|| adminGroup == NULL || adminGroup->gr_mem == NULL) {
		return false;
	}

	for (int32 i = 0; adminGroup->gr_mem[i] != NULL; i++) {
		if (strcmp(adminGroup->gr_mem[i], userName) == 0)
			return true;
	}
	return false;
}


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

	pid_t child = fork();
	if (child == 0) {
		// Child process: wire stdin/stdout/stderr to the caller's FDs.
		int tmp[3] = { dup(fds[0]), dup(fds[1]), dup(fds[2]) };
		close(fds[0]);
		close(fds[1]);
		close(fds[2]);
		close(clientFd);
		dup2(tmp[0], STDIN_FILENO);
		dup2(tmp[1], STDOUT_FILENO);
		dup2(tmp[2], STDERR_FILENO);
		close_extra_fds(STDERR_FILENO);

		setgid(0);
		initgroups("root", 0);
		setuid(0);

		if (chdir(targetCwd.String()) != 0)
			chdir(kRootHome);

		execve(execPath.String(), argv, envp);
		_exit(126);
	}

	delete[] argv;
	delete[] envp;
	for (int i = 0; i < 3; i++)
		close(fds[i]);

	int waitStatus = 1 << 8;
	if (child > 0) {
		for (;;) {
			pid_t done = waitpid(child, &waitStatus, WNOHANG);
			if (done == child)
				break;
			if (done < 0 && errno != EINTR) {
				waitStatus = 1 << 8;
				break;
			}

			struct pollfd pfd;
			pfd.fd = clientFd;
			pfd.events = POLLIN;
			pfd.revents = 0;
			int ready = poll(&pfd, 1, 50);
			if (ready > 0) {
				uint8 sigByte = 0;
				ssize_t n = recv(clientFd, &sigByte, 1, 0);
				if (n <= 0) {
					// Client disconnected: terminate child cleanly.
					kill(child, SIGHUP);
				} else if (sigByte == SIGINT || sigByte == SIGTERM
					|| sigByte == SIGHUP) {
					kill(child, (int)sigByte);
				}
			}
		}
	}

	int32 resultStatus = (int32)waitStatus;
	send(clientFd, &resultStatus, sizeof(resultStatus), 0);
	close(clientFd);
	delete session;
	return B_OK;
}


// Mirror uid/gid from source tree to target tree without following symlinks,
// staying on targetDev. Used by Installer when launched from a non-root
// administrator desktop.
static void
mirror_ownership_tree(const char* sourceRoot, const char* targetRoot,
	const char* relative, dev_t targetDev)
{
	BString targetPath(targetRoot);
	BString sourcePath(sourceRoot);
	if (relative[0] != '\0') {
		targetPath << '/' << relative;
		sourcePath << '/' << relative;
	}

	struct stat targetStat;
	if (lstat(targetPath.String(), &targetStat) != 0
		|| targetStat.st_dev != targetDev) {
		return;
	}

	struct stat sourceStat;
	if (lstat(sourcePath.String(), &sourceStat) == 0) {
		if (targetStat.st_uid != sourceStat.st_uid
			|| targetStat.st_gid != sourceStat.st_gid) {
			lchown(targetPath.String(), sourceStat.st_uid, sourceStat.st_gid);
		}
	}

	if (!S_ISDIR(targetStat.st_mode))
		return;

	DIR* dir = opendir(targetPath.String());
	if (dir == NULL)
		return;

	struct dirent* ent;
	while ((ent = readdir(dir)) != NULL) {
		if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0)
			continue;
		BString childRel;
		if (relative[0] != '\0')
			childRel.SetToFormat("%s/%s", relative, ent->d_name);
		else
			childRel.SetTo(ent->d_name);
		mirror_ownership_tree(sourceRoot, targetRoot, childRel.String(),
			targetDev);
	}
	closedir(dir);
}


static status_t
copy_shadow_if_missing(const char* sourceRoot, const char* targetRoot)
{
	BString srcPath;
	srcPath.SetToFormat("%s/system/settings/etc/shadow", sourceRoot);
	BString dstPath;
	dstPath.SetToFormat("%s/system/settings/etc/shadow", targetRoot);

	struct stat st;
	if (lstat(dstPath.String(), &st) == 0) {
		// Preserve existing shadow file on reinstall.
		return B_OK;
	}

	int srcFd = open(srcPath.String(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
	if (srcFd < 0)
		return errno == ENOENT ? B_OK : errno;

	int dstFd = open(dstPath.String(),
		O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
	if (dstFd < 0) {
		status_t err = errno;
		close(srcFd);
		return err == EEXIST ? B_OK : err;
	}

	char buf[4096];
	ssize_t n;
	status_t status = B_OK;
	while ((n = read(srcFd, buf, sizeof(buf))) > 0) {
		ssize_t written = 0;
		while (written < n) {
			ssize_t w = write(dstFd, buf + written, n - written);
			if (w <= 0) {
				status = w < 0 ? errno : B_IO_ERROR;
				break;
			}
			written += w;
		}
		if (status != B_OK)
			break;
	}
	BSecurityKit::BSecureBuffer::WipeMemory(buf, sizeof(buf));
	fchown(dstFd, 0, 0);
	fchmod(dstFd, 0600);
	close(dstFd);
	close(srcFd);
	return status;
}


static status_t
handle_finish_install(const char* sourceRoot, const char* targetRoot)
{
	if (sourceRoot == NULL || targetRoot == NULL
		|| sourceRoot[0] != '/' || targetRoot[0] != '/') {
		return B_BAD_VALUE;
	}
	if (strcmp(targetRoot, "/") == 0 || strcmp(targetRoot, "/boot") == 0
		|| strncmp(targetRoot, "/boot/", 6) == 0) {
		return B_NOT_ALLOWED;
	}

	struct stat srcStat;
	struct stat dstStat;
	if (lstat(sourceRoot, &srcStat) != 0 || !S_ISDIR(srcStat.st_mode))
		return B_ENTRY_NOT_FOUND;
	if (lstat(targetRoot, &dstStat) != 0 || !S_ISDIR(dstStat.st_mode))
		return B_ENTRY_NOT_FOUND;
	if (dstStat.st_dev == srcStat.st_dev)
		return B_NOT_ALLOWED;

	mirror_ownership_tree(sourceRoot, targetRoot, "", dstStat.st_dev);
	return copy_shadow_if_missing(sourceRoot, targetRoot);
}



// #pragma mark - Installer account (docs/design/INSTALLER.md, step 1)


static const char* const kInstallHome = "/boot/home";


static bool
valid_login_name(const char* login)
{
	if (login == NULL || login[0] == '\0' || strlen(login) > 32)
		return false;
	if (!(islower((unsigned char)login[0]) || login[0] == '_'))
		return false;
	for (const char* c = login; *c != '\0'; c++) {
		if (!(islower((unsigned char)*c) || isdigit((unsigned char)*c)
				|| *c == '_' || *c == '-'))
			return false;
	}
	// System logins are not people (AGENTS.md, Multi-user).
	static const char* const kReserved[] = { "root", "sshd", "ftp",
		"nobody", "guest", "admin", NULL };
	for (int32 i = 0; kReserved[i] != NULL; i++) {
		if (strcmp(login, kReserved[i]) == 0)
			return false;
	}
	return true;
}


static status_t
read_lines(const char* path, BStringList& lines)
{
	int fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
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


/*!	Writes \a lines to \a path through a file beside it and a rename, owned
	by 0:0 with \a mode.
*/
static status_t
write_lines(const char* path, const BStringList& lines, mode_t mode)
{
	BString temp(path);
	temp << ".r5-installer";
	unlink(temp.String());
	int fd = open(temp.String(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW
		| O_CLOEXEC, mode);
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
	if (status == B_OK && rename(temp.String(), path) != 0)
		status = errno;
	if (status != B_OK)
		unlink(temp.String());
	return status;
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

	if (!valid_login_name(login)) {
		error = "The username can only have small letters, digits, - and _.";
		return B_BAD_VALUE;
	}
	if (realName == NULL || strchr(realName, ':') != NULL
		|| strchr(realName, '\n') != NULL || strchr(realName, '\r') != NULL
		|| strlen(realName) > 80) {
		error = "The name cannot contain a colon or a new line.";
		return B_BAD_VALUE;
	}
	if (password == NULL || password[0] == '\0') {
		error = "Please enter a password.";
		return B_BAD_VALUE;
	}

	BString passwdPath;
	passwdPath.SetToFormat("%s/system/settings/etc/passwd", targetRoot);
	BString groupPath;
	groupPath.SetToFormat("%s/system/settings/etc/group", targetRoot);
	BString shadowPath;
	shadowPath.SetToFormat("%s/system/settings/etc/shadow", targetRoot);

	// passwd: the account whose home is /boot/home (is_first_home_admin()).
	BStringList passwd;
	status_t status = read_lines(passwdPath.String(), passwd);
	if (status != B_OK) {
		error = "The account file of the new disk could not be read.";
		return status;
	}
	BString oldLogin;
	int32 adminLine = -1;
	for (int32 i = 0; i < passwd.CountStrings(); i++) {
		BStringList fields;
		passwd.StringAt(i).Split(":", false, fields);
		if (fields.CountStrings() >= 7
			&& fields.StringAt(5) == kInstallHome) {
			adminLine = i;
			oldLogin = fields.StringAt(0);
			break;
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
		BString line;
		line << login << ":x:" << fields.StringAt(2) << ':'
			<< fields.StringAt(3) << ':' << realName << ':' << kInstallHome
			<< ':' << fields.StringAt(6);
		passwd.Replace(adminLine, line);
	}

	// group: the memberships follow the new name.
	BStringList group;
	status = read_lines(groupPath.String(), group);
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
		if (name == oldLogin)
			name = login;
		BString members;
		if (fields.CountStrings() >= 4) {
			BStringList list;
			fields.StringAt(3).Split(",", false, list);
			for (int32 j = 0; j < list.CountStrings(); j++) {
				BString member = list.StringAt(j);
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
	status = read_lines(shadowPath.String(), shadow);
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
	status = write_lines(shadowPath.String(), shadow, 0600);
	if (status == B_OK && group.CountStrings() > 0)
		status = write_lines(groupPath.String(), group, 0644);
	if (status == B_OK)
		status = write_lines(passwdPath.String(), passwd, 0644);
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
		unlink(kSudoSocketPath);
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

		mkdir("/boot/system/var", 0755);
		mkdir(kSudoSocketDir, 0755);
		chmod(kSudoSocketDir, 0755);
		unlink(kSudoSocketPath);

		fListenFd = socket(AF_UNIX, SOCK_STREAM, 0);
		if (fListenFd < 0) {
			syslog(LOG_ERR, "sudo_server: socket() failed: %s",
				strerror(errno));
			return errno;
		}

		struct sockaddr_un addr;
		memset(&addr, 0, sizeof(addr));
		addr.sun_family = AF_UNIX;
		strlcpy(addr.sun_path, kSudoSocketPath, sizeof(addr.sun_path));
		if (bind(fListenFd, reinterpret_cast<struct sockaddr*>(&addr),
				sizeof(addr)) != 0) {
			syslog(LOG_ERR, "sudo_server: bind(%s) failed: %s",
				kSudoSocketPath, strerror(errno));
			close(fListenFd);
			fListenFd = -1;
			return errno;
		}
		chmod(kSudoSocketPath, 0666);

		if (listen(fListenFd, 16) != 0) {
			syslog(LOG_ERR, "sudo_server: listen() failed: %s",
				strerror(errno));
			close(fListenFd);
			fListenFd = -1;
			return errno;
		}

		fAcceptThread = spawn_thread(_AcceptLoop, "sudo socket accept",
			B_NORMAL_PRIORITY, this);
		if (fAcceptThread < 0) {
			close(fListenFd);
			fListenFd = -1;
			return fAcceptThread;
		}
		resume_thread(fAcceptThread);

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
		if (request->what == kMsgSudoFinishInstall) {
			// The administrator prompt (2 Dec 2026): uid 0 or a Yes.
			if (!r5_admin_sender_elevated(sender)) {
				reply->AddInt32("status", B_NOT_ALLOWED);
				reply->AddString("error",
					"Only an administrator can install R5 Operating System.");
				return;
			}
			const char* source = request->GetString("source", NULL);
			const char* target = request->GetString("target", NULL);
			status_t status = handle_finish_install(source, target);
			reply->AddInt32("status", status);
			return;
		}

		if (request->what == kMsgSudoInstallAccount) {
			if (!r5_admin_sender_elevated(sender)) {
				request->RemoveName("password");
				reply->AddInt32("status", B_NOT_ALLOWED);
				reply->AddString("error",
					"Only an administrator can install R5 Operating System.");
				return;
			}
			BString password(request->GetString("password", ""));
			request->RemoveName("password");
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

		if (request->what != kMsgSudoCheck && request->what != kMsgSudoRun) {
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
				allowed = user_in_admin_group(callerName.String());
			}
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
		request->RemoveName("password");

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
			bool matched = r5_admin_verify_password(callerName.String(),
				passwordCopy.String());
			BSecurityKit::BSecureBuffer::WipeMemory(
				passwordCopy.LockBuffer(0), (size_t)passwordCopy.Length());
			passwordCopy.UnlockBuffer(0);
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
		reply->AddString("socket", kSudoSocketPath);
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

			ssize_t received = recvmsg(clientFd, &msg, 0);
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
