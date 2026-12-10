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
#include <image.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <syslog.h>
#include <unistd.h>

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
// the test of launch_daemon's "if setting" (Haiku's SettingCondition::Test(),
// Copyright 2015 Axel Dörfler, MIT; without a value). <file> is relative to
// the person's own settings folder. Called after the uid drop, so the file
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
	const char* settingFile = NULL;
	const char* settingField = NULL;
	if (argc >= cmdIndex + 4 && strcmp(argv[cmdIndex], "--if-setting") == 0) {
		settingFile = argv[cmdIndex + 1];
		settingField = argv[cmdIndex + 2];
		cmdIndex += 3;
	}

	if (argc <= cmdIndex || argv[cmdIndex] == NULL
		|| argv[cmdIndex][0] == '\0') {
		r5_session_log("missing command");
		syslog(LOG_ERR, "r5-desktop: missing command");
		return 1;
	}

	if (name[0] == '\0' && !read_session_name(name, sizeof(name))) {
		r5_session_log("no session file for %s", argv[cmdIndex]);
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
		(int)pwd->pw_gid, argv[cmdIndex]);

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
