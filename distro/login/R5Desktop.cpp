/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 * Drop to the account named in the session file and start the job as a
 * new team. Exec would keep the team name r5-desktop in Deskbar.
 * The helper then exits. Do not wrap launch_daemon jobs with this
 * binary: a service whose team exits is restarted forever.
 * launch_daemon and Login stay uid 0.
 */


#include "SessionLog.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <poll.h>
#include <image.h>
#include <pwd.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <syslog.h>
#include <unistd.h>

#include <vector>

#include <driver_settings.h>
#include <File.h>
#include <FindDirectory.h>
#include <Message.h>
#include <OS.h>
#include <Path.h>
#include <R5Admin.h>
#include <String.h>


extern char** environ;


// The person whose desktop is shown, from Login's root-owned session file
// (r5_admin_active_session(), libr5admin.so).
static bool
read_session_name(char* name, size_t nameSize)
{
	BString login;
	if (r5_admin_active_session(login) != B_OK)
		return false;
	return strlcpy(name, login.String(), nameSize) < nameSize;
}


// Startup programs (issue #5196, owner, 10 Dec 2026): "--if-setting <file>
// <field>" starts the program only when that setting of the person is on,
// the same test as launch_daemon's "if setting" without a value
// (SettingCondition::Test() in Haiku's Conditions.cpp, MIT). <file> is
// relative to the person's own settings folder. Called after the uid drop, so the file
// is read as the person and never as root.
static bool
setting_is_on(const char* relative, const char* field)
{
	if (relative == NULL || relative[0] == '\0' || relative[0] == '/'
		|| field == NULL || field[0] == '\0') {
		return false;
	}

	BPath path;
	if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) != B_OK
		|| path.Append(relative) != B_OK) {
		return false;
	}

	BFile file(path.Path(), B_READ_ONLY);
	if (file.InitCheck() != B_OK)
		return false;

	BMessage settings;
	if (settings.Unflatten(&file) == B_OK) {
		type_code type;
		int32 count;
		if (settings.GetInfo(field, &type, &count) != B_OK)
			return false;
		if (type == B_BOOL_TYPE)
			return settings.GetBool(field);
		if (type == B_STRING_TYPE)
			return settings.GetString(field)[0] != '\0';
		return false;
	}

	bool on = false;
	void* handle = load_driver_settings(path.Path());
	if (handle != NULL) {
		char buffer[512];
		size_t bufferSize = sizeof(buffer);
		if (get_driver_settings_string(handle, buffer, &bufferSize, true)
				== B_OK) {
			on = strstr(buffer, field) != NULL;
		}
		unload_driver_settings(handle);
	}
	return on;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// Issue #4643: this runs as uid 0, before the drop, in a home that the
// person owns. Every part of the path is opened without following a link
// (r5_admin_open_nofollow(), libr5admin.so), and the owner and mode are set
// on the open directory or file, so nothing outside the home changes owner.
static void
own_directory(const struct passwd* pwd, const char* relative)
{
	int fd = r5_admin_open_nofollow(pwd->pw_dir, relative,
		O_RDONLY | O_DIRECTORY, 0700);
	if (fd < 0) {
		r5_session_log("settings %s/%s: %s", pwd->pw_dir, relative,
			strerror(errno));
		return;
	}
	status_t status = r5_admin_set_owner(fd, pwd->pw_uid, pwd->pw_gid, 0700);
	if (status != B_OK) {
		r5_session_log("settings own %s/%s: %s", pwd->pw_dir, relative,
			strerror(status));
	}
	close(fd);
}


static void
ensure_user_cache(const struct passwd* pwd)
{
	if (pwd->pw_dir == NULL || pwd->pw_dir[0] == '\0')
		return;
	// The image creates this directory as root, mode 0755. Mesa then
	// cannot create mesa_shader_cache for the session user.
	own_directory(pwd, "config/cache");
}


static void
own_file_if_present(const struct passwd* pwd, const char* relative)
{
	int fd = r5_admin_open_nofollow(pwd->pw_dir, relative, O_RDONLY);
	if (fd < 0)
		return;
	struct stat st;
	if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
		close(fd);
		return;
	}
	status_t status = r5_admin_set_owner(fd, pwd->pw_uid, pwd->pw_gid, 0644);
	if (status != B_OK) {
		r5_session_log("settings own %s/%s: %s", pwd->pw_dir, relative,
			strerror(status));
	}
	close(fd);
}
// SPDX-SnippetEnd


static void
ensure_user_settings(const struct passwd* pwd)
{
	if (pwd->pw_dir == NULL || pwd->pw_dir[0] == '\0')
		return;

	// config is the packagefs root. packagefs has no write_stat, so chown
	// and chmod on config itself fail. The image still creates
	// config/settings and config/cache as root, mode 0755. Those, and the
	// directories under settings, are the ones the session user must own.
	char configPath[B_PATH_NAME_LENGTH];
	int configWritten = snprintf(configPath, sizeof(configPath),
		"%s/config", pwd->pw_dir);
	if (configWritten > 0 && (size_t)configWritten < sizeof(configPath)) {
		int stamp = open("/tmp/r5-config-note", O_CREAT | O_EXCL | O_WRONLY,
			0644);
		if (stamp >= 0) {
			close(stamp);
			r5_session_log("config %s is the package root and is left alone",
				configPath);
		}
	}
	const char* suffixes[] = {
		"config/settings",
		"config/settings/system",
		// No kernel/drivers: driver settings belong to the computer since
		// the home layout of 9 Dec 2026 (/boot/system/settings).
		"config/settings/r5",
		"config/settings/deskbar",
		NULL
	};
	for (int i = 0; suffixes[i] != NULL; i++)
		own_directory(pwd, suffixes[i]);
	const char* files[] = {
		"config/settings/r5/theme",
		"config/settings/deskbar/settings",
		NULL
	};
	for (int i = 0; files[i] != NULL; i++)
		own_file_if_present(pwd, files[i]);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Issue #5084: the image (common-tail) makes config/non-packaged and the
// folders under it as root, mode 0755, and the installer copies them so.
// config is the packagefs root, so Login's walk that gives the first
// administrator /boot/home stops there. These are the person's own add-on,
// library and font folders: each sign-in gives every folder in them that
// root still owns to the person, keeping its mode. Files, links, other
// volumes and folders of another account are left alone. That also repairs
// a system installed before this fix.
static const int kOwnTreeMaxDepth = 8;


static void
own_folder_tree(const struct passwd* pwd, const BString& relative,
	dev_t device, int depth)
{
	int fd = r5_admin_open_nofollow(pwd->pw_dir, relative.String(),
		O_RDONLY | O_DIRECTORY);
	if (fd < 0)
		return;
	struct stat st;
	if (fstat(fd, &st) != 0 || !S_ISDIR(st.st_mode)
		|| (device >= 0 && st.st_dev != device)) {
		close(fd);
		return;
	}
	if (st.st_uid == 0) {
		status_t status = r5_admin_set_owner(fd, pwd->pw_uid, pwd->pw_gid,
			(mode_t)-1);
		if (status != B_OK) {
			r5_session_log("own %s/%s: %s", pwd->pw_dir, relative.String(),
				strerror(status));
		}
	} else if (st.st_uid != pwd->pw_uid) {
		close(fd);
		return;
	}
	if (depth >= kOwnTreeMaxDepth) {
		close(fd);
		return;
	}
	DIR* dir = fdopendir(fd);
	if (dir == NULL) {
		close(fd);
		return;
	}
	while (struct dirent* entry = readdir(dir)) {
		if (strcmp(entry->d_name, ".") == 0
			|| strcmp(entry->d_name, "..") == 0) {
			continue;
		}
		struct stat childStat;
		if (fstatat(dirfd(dir), entry->d_name, &childStat,
				AT_SYMLINK_NOFOLLOW) != 0
			|| !S_ISDIR(childStat.st_mode)) {
			continue;
		}
		BString child(relative);
		child << "/" << entry->d_name;
		own_folder_tree(pwd, child, st.st_dev, depth + 1);
	}
	closedir(dir);
}


static void
ensure_user_non_packaged(const struct passwd* pwd)
{
	if (pwd->pw_dir == NULL || pwd->pw_dir[0] == '\0')
		return;
	own_folder_tree(pwd, "config/non-packaged", -1, 0);
	own_folder_tree(pwd, "config/var", -1, 0);
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Issue #5530: Haiku gives the desktop PATH, LIBRARY_PATH, ADDON_PATH, the
// locale and the XDG folders with "env /system/boot/SetupEnvironment" in
// target desktop (data/launch/user). On R5, Login starts the desktop through
// this helper instead, with launch_daemon's environment, which has none of
// them. Tracker and Deskbar pass their own environment on to every program
// they start (BRoster::Launch() uses environ), so a program started from
// them had no PATH, and execvp() of a bare name failed.
// The script is read the way launch_daemon reads it
// (BaseJob::_GetSourceFileEnvironment()), after the uid drop: HOME is the
// person's, finddir gives the person's folders, and the person's own
// UserSetupEnvironment is read as that person. "env -0" lists the result, so
// no value needs unquoting. Login runs it once per sign-in
// ("--print-env <fd>") and hands the list to the later calls of that
// session ("--env-fd <fd>"). The list is set only after the uid drop: it
// holds the person's LIBRARY_PATH and ADDON_PATH, which must never reach
// this helper while it is still root.
// The script runs in its own process group with no input and has
// kEnvironmentTimeout in all: a person's UserSetupEnvironment that loops,
// waits, or leaves a program behind that holds the pipe, must not hold up
// Login, which waits for this helper. After the time the group is killed
// and the program starts with PATH=/bin.
// This runs as the person, so r5_session_log() (root only) writes nothing;
// these lines go to the syslog.
static const char* kSetupEnvironment = "/system/boot/SetupEnvironment";
// Login hands the list over in one pipe, which holds 64 KiB
// (VFS_FIFO_BUFFER_CAPACITY).
static const size_t kMaxEnvironmentSize = 48 * 1024;
static const bigtime_t kEnvironmentTimeout = 5000000;
// After the kill: how long to wait for the shell to be reaped.
static const bigtime_t kEnvironmentReapTimeout = 500000;


static bool
is_variable_name(const char* entry, size_t length)
{
	if (length == 0 || (entry[0] >= '0' && entry[0] <= '9'))
		return false;
	for (size_t i = 0; i < length; i++) {
		char c = entry[i];
		if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
				|| (c >= '0' && c <= '9') || c == '_')) {
			return false;
		}
	}
	return true;
}


// The shell's own variables, the ones this helper took from the account, and
// the ones only Login and this helper use.
static bool
is_kept_variable(const char* name)
{
	static const char* const kKept[] = {
		"_", "PWD", "OLDPWD", "SHLVL", "HOME", "USER", "LOGNAME", "SHELL",
		"R5_REPORT_TEAM_FD", NULL
	};
	for (int i = 0; kKept[i] != NULL; i++) {
		if (strcmp(name, kKept[i]) == 0)
			return true;
	}
	return false;
}


static int
parse_fd(const char* text)
{
	if (text == NULL || text[0] == '\0')
		return -1;
	char* end = NULL;
	long parsed = strtol(text, &end, 10);
	if (*end != '\0' || parsed < 3 || parsed >= 1024)
		return -1;
	return (int)parsed;
}


// Runs the script and fills "list" with its variables, each ending in a NUL.
static bool
read_setup_environment(std::vector<char>& list)
{
	list.clear();

	// Only for the commands of the script itself (id, uname, locale,
	// finddir); the script sets the real PATH. It is also what stays when
	// the script fails.
	if (getenv("PATH") == NULL)
		setenv("PATH", "/bin", 1);

	int pipes[2];
	if (pipe2(pipes, O_CLOEXEC) != 0) {
		syslog(LOG_WARNING, "r5-desktop: environment pipe: %s",
			strerror(errno));
		return false;
	}

	posix_spawn_file_actions_t actions;
	posix_spawnattr_t attributes;
	bool actionsReady = false;
	bool attributesReady = false;
	int error = posix_spawn_file_actions_init(&actions);
	if (error == 0) {
		actionsReady = true;
		error = posix_spawn_file_actions_addopen(&actions, STDIN_FILENO,
			"/dev/null", O_RDONLY, 0);
	}
	if (error == 0) {
		error = posix_spawn_file_actions_adddup2(&actions, pipes[1],
			STDOUT_FILENO);
	}
	if (error == 0) {
		error = posix_spawn_file_actions_addopen(&actions, STDERR_FILENO,
			"/dev/null", O_WRONLY, 0);
	}
	if (error == 0)
		error = posix_spawnattr_init(&attributes);
	if (error == 0) {
		attributesReady = true;
		error = posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETPGROUP);
	}
	if (error == 0)
		error = posix_spawnattr_setpgroup(&attributes, 0);

	pid_t child = -1;
	if (error == 0) {
		const char* argv[] = {
			"/bin/sh", "-c", ". \"$0\"; exec /bin/env -0", kSetupEnvironment,
			NULL
		};
		error = posix_spawn(&child, argv[0], &actions, &attributes,
			(char* const*)argv, environ);
	}
	if (actionsReady)
		posix_spawn_file_actions_destroy(&actions);
	if (attributesReady)
		posix_spawnattr_destroy(&attributes);
	close(pipes[1]);
	if (error != 0) {
		close(pipes[0]);
		syslog(LOG_WARNING, "r5-desktop: environment %s: %s",
			kSetupEnvironment, strerror(error));
		return false;
	}

	// Read until the end of the output, or until the shell has exited and
	// nothing more comes (a program it left behind may still hold the
	// pipe), or until the time is up.
	bigtime_t deadline = system_time() + kEnvironmentTimeout;
	bool exited = false;
	bool timedOut = false;
	bool tooLarge = false;
	int exitStatus = 0;
	char buffer[4096];
	while (true) {
		bigtime_t left = deadline - system_time();
		if (left <= 0) {
			timedOut = true;
			break;
		}
		struct pollfd pollFd = { pipes[0], POLLIN, 0 };
		int timeout = left > 100000 ? 100 : (int)(left / 1000) + 1;
		int ready = poll(&pollFd, 1, timeout);
		if (ready < 0 && errno != EINTR)
			break;
		bool readSomething = false;
		if (ready > 0) {
			ssize_t bytesRead = read(pipes[0], buffer, sizeof(buffer));
			if (bytesRead == 0)
				break;
			if (bytesRead > 0) {
				if (list.size() + bytesRead > kMaxEnvironmentSize) {
					tooLarge = true;
					break;
				}
				list.insert(list.end(), buffer, buffer + bytesRead);
				readSomething = true;
			} else if (errno != EINTR && errno != EAGAIN)
				break;
		}
		if (!exited && waitpid(child, &exitStatus, WNOHANG) == child)
			exited = true;
		else if (exited && !readSomething)
			break;
	}
	close(pipes[0]);

	// The output ended, but the shell may not have exited yet: it gets the
	// rest of the time.
	while (!exited && !timedOut && !tooLarge) {
		if (waitpid(child, &exitStatus, WNOHANG) == child)
			exited = true;
		else if (system_time() >= deadline)
			timedOut = true;
		else
			snooze(10000);
	}
	if (timedOut || tooLarge) {
		// The shell is the leader of its own group (POSIX_SPAWN_SETPGROUP
		// with 0): this stops it and everything it started.
		kill(-child, SIGKILL);
		bigtime_t reapDeadline = system_time() + kEnvironmentReapTimeout;
		while (!exited && system_time() < reapDeadline) {
			if (waitpid(child, &exitStatus, WNOHANG) == child)
				exited = true;
			else
				snooze(10000);
		}
	}

	if (timedOut) {
		syslog(LOG_WARNING, "r5-desktop: environment %s: no answer in %d s, "
			"stopped; PATH=/bin", kSetupEnvironment,
			(int)(kEnvironmentTimeout / 1000000));
		list.clear();
		return false;
	}
	if (tooLarge) {
		syslog(LOG_WARNING, "r5-desktop: environment %s: more than %d KiB, "
			"not used; PATH=/bin", kSetupEnvironment,
			(int)(kMaxEnvironmentSize / 1024));
		list.clear();
		return false;
	}
	if (!exited || !WIFEXITED(exitStatus) || WEXITSTATUS(exitStatus) != 0
		|| list.empty()) {
		syslog(LOG_WARNING, "r5-desktop: environment %s: no result "
			"(status %d); PATH=/bin", kSetupEnvironment, exitStatus);
		list.clear();
		return false;
	}
	// The last entry ends with a NUL; anything after it was cut off.
	while (!list.empty() && list.back() != '\0')
		list.pop_back();
	return !list.empty();
}


// Reads the list Login took from an earlier "--print-env" of this session.
// Login wrote all of it and closed its end before it started this helper.
static bool
read_environment_fd(int fd, std::vector<char>& list)
{
	list.clear();
	char buffer[4096];
	while (true) {
		ssize_t bytesRead = read(fd, buffer, sizeof(buffer));
		if (bytesRead < 0 && errno == EINTR)
			continue;
		if (bytesRead < 0) {
			list.clear();
			return false;
		}
		if (bytesRead == 0)
			break;
		if (list.size() + bytesRead > kMaxEnvironmentSize) {
			list.clear();
			return false;
		}
		list.insert(list.end(), buffer, buffer + bytesRead);
	}
	return !list.empty() && list.back() == '\0';
}


static int32
apply_environment(const std::vector<char>& list)
{
	int32 count = 0;
	size_t start = 0;
	while (start < list.size()) {
		const char* entry = &list[start];
		size_t length = strnlen(entry, list.size() - start);
		start += length + 1;
		const char* equals = (const char*)memchr(entry, '=', length);
		if (equals == NULL || !is_variable_name(entry, equals - entry))
			continue;
		BString name(entry, equals - entry);
		if (is_kept_variable(name.String()))
			continue;
		if (setenv(name.String(), equals + 1, 1) == 0)
			count++;
	}
	return count;
}


// "--print-env <fd>": Login's one run per sign-in.
static int
print_session_environment(int fd)
{
	std::vector<char> list;
	if (!read_setup_environment(list)) {
		close(fd);
		return 1;
	}
	size_t written = 0;
	while (written < list.size()) {
		ssize_t bytes = write(fd, &list[written], list.size() - written);
		if (bytes < 0 && errno == EINTR)
			continue;
		if (bytes <= 0) {
			syslog(LOG_WARNING, "r5-desktop: environment to Login: %s",
				strerror(errno));
			close(fd);
			return 1;
		}
		written += bytes;
	}
	close(fd);
	syslog(LOG_INFO, "r5-desktop: session environment of uid %d: %d bytes",
		(int)getuid(), (int)list.size());
	return 0;
}


// "--env-fd": the list Login read at sign-in (when that failed, it is only
// PATH=/bin). "--no-setup-env": Login has a record but could not hand it
// over. Neither runs the script again: a script that hung at sign-in would
// hang every later start of the session. Only without either, when Login
// has no record (it was restarted), is the script read here.
static void
apply_session_environment(int environmentFd, bool noSetupEnvironment)
{
	std::vector<char> list;
	if (environmentFd >= 0) {
		bool readable = read_environment_fd(environmentFd, list);
		close(environmentFd);
		if (readable)
			apply_environment(list);
		else {
			syslog(LOG_WARNING, "r5-desktop: the environment from Login "
				"is unreadable; PATH=/bin");
		}
	} else if (!noSetupEnvironment && read_setup_environment(list)) {
		int32 count = apply_environment(list);
		const char* path = getenv("PATH");
		syslog(LOG_INFO, "r5-desktop: environment %s: %d variables, "
			"PATH=%s", kSetupEnvironment, (int)count,
			path != NULL ? path : "");
	}
	if (getenv("PATH") == NULL)
		setenv("PATH", "/bin", 1);
}
// SPDX-SnippetEnd


int
main(int argc, char** argv)
{
	int cmdIndex = 1;
	char name[64];
	name[0] = '\0';
	if (argc >= 4 && strcmp(argv[1], "--user") == 0
		&& argv[2] != NULL && argv[2][0] != '\0') {
		strlcpy(name, argv[2], sizeof(name));
		cmdIndex = 3;
	}
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Issue #5530: the session environment from Login ("--env-fd"), or
	// Login's one run per sign-in that asks for it ("--print-env").
	int environmentFd = -1;
	int printEnvironmentFd = -1;
	bool noSetupEnvironment = false;
	while (argc >= cmdIndex + 2) {
		if (strcmp(argv[cmdIndex], "--env-fd") == 0) {
			environmentFd = parse_fd(argv[cmdIndex + 1]);
			// An --env-fd that does not parse still means Login has a
			// record: no second run of the script.
			noSetupEnvironment = true;
			cmdIndex += 2;
		} else if (strcmp(argv[cmdIndex], "--print-env") == 0) {
			printEnvironmentFd = parse_fd(argv[cmdIndex + 1]);
			cmdIndex += 2;
		} else if (strcmp(argv[cmdIndex], "--no-setup-env") == 0) {
			noSetupEnvironment = true;
			cmdIndex++;
		} else
			break;
	}
	// Nothing started from here gets them.
	if (environmentFd >= 0)
		fcntl(environmentFd, F_SETFD, FD_CLOEXEC);
	if (printEnvironmentFd >= 0)
		fcntl(printEnvironmentFd, F_SETFD, FD_CLOEXEC);
	// SPDX-SnippetEnd
	const char* settingFile = NULL;
	const char* settingField = NULL;
	if (argc >= cmdIndex + 4 && strcmp(argv[cmdIndex], "--if-setting") == 0) {
		settingFile = argv[cmdIndex + 1];
		settingField = argv[cmdIndex + 2];
		cmdIndex += 3;
	}
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	const char* command = printEnvironmentFd >= 0
		? "--print-env" : argv[cmdIndex];
	// SPDX-SnippetEnd

	if (printEnvironmentFd < 0 && (argc <= cmdIndex || argv[cmdIndex] == NULL
		|| argv[cmdIndex][0] == '\0')) {
		r5_session_log("missing command");
		syslog(LOG_ERR, "r5-desktop: missing command");
		return 1;
	}

	if (name[0] == '\0' && !read_session_name(name, sizeof(name))) {
		r5_session_log("no session file for %s", command);
		syslog(LOG_ERR, "r5-desktop: no session file");
		return 1;
	}

	struct passwd* pwd = getpwnam(name);
	if (pwd == NULL || strcmp(pwd->pw_name, name) != 0 || pwd->pw_uid == 0) {
		r5_session_log("session user %s uid=%d not allowed", name,
			pwd != NULL ? (int)pwd->pw_uid : -1);
		syslog(LOG_ERR, "r5-desktop: session user %s is not allowed", name);
		return 1;
	}

	r5_session_log("session %s uid=%d gid=%d cmd=%s", name, (int)pwd->pw_uid,
		(int)pwd->pw_gid, command);

	if (pwd->pw_dir != NULL && pwd->pw_dir[0] != '\0')
		setenv("HOME", pwd->pw_dir, 1);
	setenv("USER", pwd->pw_name, 1);
	setenv("LOGNAME", pwd->pw_name, 1);
	if (pwd->pw_shell != NULL && pwd->pw_shell[0] != '\0')
		setenv("SHELL", pwd->pw_shell, 1);

	ensure_user_cache(pwd);
	ensure_user_settings(pwd);
	ensure_user_non_packaged(pwd);

	if (setresgid(pwd->pw_gid, pwd->pw_gid, pwd->pw_gid) != 0) {
		r5_session_log("setresgid: %s", strerror(errno));
		syslog(LOG_ERR, "r5-desktop: setresgid: %s", strerror(errno));
		return 1;
	}
	if (initgroups(pwd->pw_name, pwd->pw_gid) != 0) {
		r5_session_log("initgroups: %s", strerror(errno));
		syslog(LOG_ERR, "r5-desktop: initgroups: %s", strerror(errno));
		return 1;
	}
	if (setresuid(pwd->pw_uid, pwd->pw_uid, pwd->pw_uid) != 0
		|| geteuid() == 0) {
		r5_session_log("setresuid: %s euid=%d", strerror(errno),
			(int)geteuid());
		syslog(LOG_ERR, "r5-desktop: setresuid: %s", strerror(errno));
		return 1;
	}

	// The uid 0 session launch_daemon, and so Login, runs in root's home
	// /boot/system/var/root (mode 0700). Without this chdir the program
	// started here inherits that folder: a Terminal opened from Deskbar
	// while Tracker is gone starts in root's home (7 Dec 2026). Done after
	// the uid drop, so the person's own rights decide.
	const char* home = (pwd->pw_dir != NULL && pwd->pw_dir[0] != '\0')
		? pwd->pw_dir : "/";
	if (chdir(home) != 0) {
		r5_session_log("chdir %s: %s", home, strerror(errno));
		syslog(LOG_WARNING, "r5-desktop: chdir %s: %s", home,
			strerror(errno));
		if (chdir("/") != 0) {
			r5_session_log("chdir /: %s", strerror(errno));
			syslog(LOG_ERR, "r5-desktop: chdir /: %s", strerror(errno));
		}
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (printEnvironmentFd >= 0) {
		if (environmentFd >= 0)
			close(environmentFd);
		return print_session_environment(printEnvironmentFd);
	}
	// SPDX-SnippetEnd

	if (settingFile != NULL && !setting_is_on(settingFile, settingField)) {
		r5_session_log("%s: %s %s is off, not started", argv[cmdIndex],
			settingFile, settingField);
		return 0;
	}

	int reportTeamFd = -1;
	const char* reportFdEnv = getenv("R5_REPORT_TEAM_FD");
	if (reportFdEnv != NULL && reportFdEnv[0] != '\0') {
		char* end = NULL;
		long parsed = strtol(reportFdEnv, &end, 10);
		if (end != reportFdEnv && *end == '\0' && parsed >= 3 && parsed < 1024)
			reportTeamFd = static_cast<int>(parsed);
		unsetenv("R5_REPORT_TEAM_FD");
	}
	if (reportTeamFd >= 0)
		fcntl(reportTeamFd, F_SETFD, FD_CLOEXEC);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Issue #5530: the desktop environment of a Haiku session.
	apply_session_environment(environmentFd, noSetupEnvironment);
	// SPDX-SnippetEnd

	r5_session_log("dropped uid=%d euid=%d, load_image %s", (int)getuid(),
		(int)geteuid(), argv[cmdIndex]);

	thread_id thread = load_image(argc - cmdIndex,
		(const char**)(argv + cmdIndex), (const char**)environ);
	if (thread < B_OK) {
		if (reportTeamFd >= 0)
			close(reportTeamFd);
		r5_session_log("load_image %s: %s", argv[cmdIndex], strerror(thread));
		syslog(LOG_ERR, "r5-desktop: load_image %s: %s", argv[cmdIndex],
			strerror(thread));
		return 1;
	}
	if (reportTeamFd >= 0) {
		thread_info info;
		team_id launchedTeam = (get_thread_info(thread, &info) == B_OK)
			? info.team : -1;
		write(reportTeamFd, &launchedTeam, sizeof(launchedTeam));
		close(reportTeamFd);
	}
	resume_thread(thread);
	r5_session_log("started team thread %d for %s", (int)thread, argv[cmdIndex]);
	return 0;
}
