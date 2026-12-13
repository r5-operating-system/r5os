/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 * R5OS account helper. Login (uid 0) migrates the first home off root
 * and applies Users & Accounts changes for an administrator sender.
 */


#include "AccountAdmin.h"

#include "HomeLock.h"
#include "KeyStoreCrypto.h"
#include "KeyStoreProtocol.h"

#include <fs_attr.h>
#include <Catalog.h>
#include <DataIO.h>
#include <File.h>
#include <FindDirectory.h>
#include <Message.h>
#include <Node.h>
#include <OS.h>
#include <Path.h>
#include <R5Admin.h>
#include <R5Security.h>
#include <R5Storage.h>
#include <R5Wallpaper.h>
#include <Roster.h>
#include <String.h>
#include <StringList.h>

#include <RegistrarDefs.h>
#include <driver_settings.h>
#include <syscalls.h>
#include <user_group.h>
#include <util/KMessage.h>

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <limits.h>
#include <pwd.h>
#include <shadow.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <syslog.h>
#include <time.h>
#include <unistd.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Users: Account admin"


const char* kR5LoginSignature = "application/x-vnd.Haiku-Login";
const char* kAdminGroupName = "admin";
const char* kGuestAccountName = "guest";
const char* kGuestHomePath = "/boot/home/users/guest";

static const char* kHome = "/boot/home";
static const char* kUsersRoot = "/boot/home/users";
static const char* kSessionPath = "/boot/system/settings/r5-desktop-session";
static const char* kGuestEnabledPath = "/boot/system/settings/r5-guest-enabled";
// The uid of the guest account that ensure_guest_account() made. Only that
// account is the guest; an older person who happens to be called "guest" is
// not, and is never locked or wiped.
static const char* kGuestUidPath = "/boot/system/settings/r5-guest-uid";
static const char* kSystemRootName = "root";


// Groups are read with getgrnam_r(): getgrnam() returns one shared buffer
// that another thread of Login may overwrite (reuse audit B6).
static bool
find_group(const char* groupName, gid_t* gid = NULL)
{
	struct group entry;
	struct group* group = NULL;
	char buffer[4096];
	if (groupName == NULL || getgrnam_r(groupName, &entry, buffer,
			sizeof(buffer), &group) != 0 || group == NULL)
		return false;
	if (gid != NULL)
		*gid = group->gr_gid;
	return true;
}


static bool
group_has_member(const char* groupName, const char* user)
{
	if (groupName == NULL || user == NULL)
		return false;
	if (strcmp(groupName, kAdminGroupName) == 0)
		return r5_admin_in_admin_group(user);
	struct group entry;
	struct group* group = NULL;
	char buffer[4096];
	if (getgrnam_r(groupName, &entry, buffer, sizeof(buffer), &group) != 0
		|| group == NULL || group->gr_mem == NULL)
		return false;
	for (int32 i = 0; group->gr_mem[i] != NULL; i++) {
		if (strcmp(group->gr_mem[i], user) == 0)
			return true;
	}
	return false;
}


static bool
read_guest_uid(uid_t& uid)
{
	struct stat st;
	if (lstat(kGuestUidPath, &st) != 0 || !S_ISREG(st.st_mode)
		|| st.st_uid != 0 || (st.st_mode & (S_IWGRP | S_IWOTH)) != 0)
		return false;
	FILE* file = fopen(kGuestUidPath, "r");
	if (file == NULL)
		return false;
	long value = -1;
	bool ok = fscanf(file, "%ld", &value) == 1;
	fclose(file);
	if (!ok || value < (long)kMinPersonUid)
		return false;
	uid = (uid_t)value;
	return true;
}


static bool
write_guest_uid(uid_t uid)
{
	FILE* file = fopen(kGuestUidPath, "w");
	if (file == NULL)
		return false;
	bool ok = fprintf(file, "%d\n", (int)uid) > 0;
	if (fclose(file) != 0)
		ok = false;
	chown(kGuestUidPath, 0, 0);
	chmod(kGuestUidPath, 0644);
	return ok;
}


static bool
is_system_guest(const struct passwd* pwd)
{
	uid_t guestUid;
	return pwd != NULL && pwd->pw_name != NULL
		&& strcmp(pwd->pw_name, kGuestAccountName) == 0
		&& pwd->pw_dir != NULL && strcmp(pwd->pw_dir, kGuestHomePath) == 0
		&& read_guest_uid(guestUid) && pwd->pw_uid == guestUid;
}


bool
is_guest_account(const char* name)
{
	if (name == NULL || strcmp(name, kGuestAccountName) != 0)
		return false;
	// getpwnam_r(): a caller may still hold a getpwnam() result.
	struct passwd entry;
	struct passwd* pwd = NULL;
	char buffer[1024];
	if (getpwnam_r(name, &entry, buffer, sizeof(buffer), &pwd) != 0
		|| pwd == NULL)
		return false;
	return is_system_guest(pwd);
}


bool
guest_session_active()
{
	uid_t guestUid;
	if (!read_guest_uid(guestUid))
		return false;
	int32 cookie = 0;
	team_info info;
	while (get_next_team_info(&cookie, &info) == B_OK) {
		if (info.uid == guestUid && info.team > 0)
			return true;
	}
	return false;
}


bool
is_listed_account(const struct passwd* pwd)
{
	if (pwd == NULL || pwd->pw_name == NULL || pwd->pw_name[0] == '\0')
		return false;
	if (strcmp(pwd->pw_name, "sshd") == 0
		|| strcmp(pwd->pw_name, "ftp") == 0
		|| strcmp(pwd->pw_name, "nobody") == 0
		|| strcmp(pwd->pw_name, "root") == 0
		|| is_system_guest(pwd))
		return false;

	const char* home = pwd->pw_dir;
	if (home == NULL || home[0] == '\0')
		return false;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Home layout (9 Dec 2026): every person has /boot/home/users/<name>.
	// An account whose home is still /boot/home is the administrator of a
	// disk from before; it signs in once, and that sign-in moves its files
	// (move_first_home()).
	// 10 Dec 2026: r5_admin_is_account_home(), which leaves out the shared
	// folder in /boot/home/users.
	return r5_admin_is_account_home(home);
	// SPDX-SnippetEnd
}


bool
is_admin_user(const struct passwd* pwd)
{
	if (pwd == NULL || pwd->pw_name == NULL)
		return false;

	uid_t uid = pwd->pw_uid;
	gid_t gid = pwd->pw_gid;
	BString name(pwd->pw_name);
	if (uid == 0 || gid == 0)
		return true;
	return group_has_member("wheel", name.String())
		|| group_has_member(kAdminGroupName, name.String());
}


bool
is_disabled_user(const char* name)
{
	struct spwd* shadow = getspnam(name);
	if (shadow == NULL || shadow->sp_pwdp == NULL)
		return false;
	return shadow->sp_pwdp[0] == '!';
}


bool
account_password_matches(const struct passwd* pwd, const char* plain)
{
	if (pwd == NULL || pwd->pw_name == NULL)
		return false;
	return r5_admin_verify_password(pwd->pw_name, plain);
}


bool
is_kit_password_hash(const char* hash)
{
	static const char kPrefix[] = "$argon2id$";
	return hash != NULL && strncmp(hash, kPrefix, sizeof(kPrefix) - 1) == 0;
}


status_t
make_password_hash(const char* password, BString& outHash)
{
	outHash.Truncate(0);
	if (password == NULL || password[0] == '\0')
		return B_BAD_VALUE;
	return BSecurityKit::BPasswordHash::Hash(password, outHash,
		BSecurityKit::BPasswordHash::DefaultParameters());
}


bool
current_user_is_admin()
{
	if (geteuid() == 0)
		return true;
	return is_admin_user(getpwuid(getuid()));
}


static status_t
run_argv(char** argv, BString& errorText)
{
	pid_t pid = fork();
	if (pid < 0) {
		errorText = strerror(errno);
		return errno;
	}
	if (pid == 0) {
		int nullFd = open("/dev/null", O_RDWR);
		if (nullFd >= 0) {
			dup2(nullFd, STDIN_FILENO);
			dup2(nullFd, STDOUT_FILENO);
			dup2(nullFd, STDERR_FILENO);
			if (nullFd > 2)
				close(nullFd);
		}
		execv(argv[0], argv);
		_exit(127);
	}

	int status = 0;
	if (waitpid(pid, &status, 0) < 0) {
		errorText = strerror(errno);
		return errno;
	}
	if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
		errorText = B_TRANSLATE("%program% failed");
		errorText.ReplaceFirst("%program%", argv[0]);
		return B_ERROR;
	}
	return B_OK;
}


static status_t
set_shadow_password(const char* user, const char* encrypted)
{
	struct passwd* pwd = getpwnam(user);
	if (pwd == NULL)
		return ENOENT;

	BPrivate::KMessage message(BPrivate::B_REG_UPDATE_USER);
	if (message.AddInt32("uid", pwd->pw_uid) != B_OK
		|| message.AddInt32("last changed", (int32)time(NULL)) != B_OK
		|| message.AddString("password", "x") != B_OK
		|| message.AddString("shadow password", encrypted) != B_OK)
		return B_NO_MEMORY;

	BPrivate::KMessage reply;
	return BPrivate::send_authentication_request_to_registrar(message, reply);
}


bool
is_safe_mode()
{
	char buffer[32];
	size_t size = sizeof(buffer);
	if (_kern_get_safemode_option(B_SAFEMODE_SAFE_MODE, buffer, &size) != B_OK)
		return false;
	return strncasecmp(buffer, "true", size) == 0
		|| strncasecmp(buffer, "yes", size) == 0
		|| strncasecmp(buffer, "on", size) == 0
		|| strncasecmp(buffer, "enabled", size) == 0
		|| strncmp(buffer, "1", size) == 0;
}


status_t
safe_mode_reset_admin_password(const char* login, const char* newPassword,
	BString& error)
{
	error.Truncate(0);
	if (geteuid() != 0 || !is_safe_mode()) {
		error = B_TRANSLATE("Password reset is only available in Safe mode.");
		return B_NOT_ALLOWED;
	}
	if (login == NULL || login[0] == '\0' || is_guest_account(login)) {
		error = B_TRANSLATE("Choose an administrator account.");
		return B_BAD_VALUE;
	}
	if (newPassword == NULL || newPassword[0] == '\0') {
		error = B_TRANSLATE("Please enter a new password.");
		return B_BAD_VALUE;
	}

	struct passwd* pwd = getpwnam(login);
	if (pwd == NULL || strcmp(pwd->pw_name, login) != 0
		|| !is_listed_account(pwd) || !is_admin_user(pwd)
		|| is_disabled_user(login)) {
		error = B_TRANSLATE("That account is not an enabled administrator.");
		return B_NOT_ALLOWED;
	}

	BString account(pwd->pw_name);
	BString home(pwd->pw_dir != NULL ? pwd->pw_dir : "");
	uid_t uid = pwd->pw_uid;
	gid_t gid = pwd->pw_gid;

	BString hash;
	if (make_password_hash(newPassword, hash) != B_OK) {
		error = B_TRANSLATE("Could not encrypt the password.");
		return B_ERROR;
	}

	status_t status = set_shadow_password(account.String(), hash.String());
	if (status != B_OK) {
		error = B_TRANSLATE("The password could not be saved.");
		return status;
	}

	if (home.Length() > 0) {
		// Move the old key store aside (.old / .old2 ..) and start a fresh
		// empty encrypted key store protected by the new password.
		status_t resetStatus = BPrivate::R5KeyStoreCrypto::
			ResetAccountKeyStore(home.String(), uid, gid, newPassword);
		if (resetStatus != B_OK) {
			syslog(LOG_ERR,
				"AccountAdmin: Safe mode ResetAccountKeyStore failed: %s",
				strerror(resetStatus));
		}
	}

	syslog(LOG_AUTH | LOG_NOTICE,
		"Login: Safe mode password reset completed for administrator %s",
		account.String());
	return B_OK;
}


bool
account_has_no_password(const struct passwd* pwd)
{
	if (pwd == NULL || pwd->pw_name == NULL)
		return false;
	const char* required = pwd->pw_passwd;
	if (required != NULL && strcmp(required, "x") == 0) {
		struct spwd* shadow = getspnam(pwd->pw_name);
		if (shadow == NULL)
			return false;
		required = shadow->sp_pwdp;
	}
	return required == NULL || required[0] == '\0';
}


bool
needs_first_password(const char* login)
{
	if (login == NULL || is_guest_account(login) || r5_is_live_medium())
		return false;
	struct passwd* pwd = getpwnam(login);
	return pwd != NULL && is_listed_account(pwd)
		&& account_has_no_password(pwd);
}


status_t
set_first_password(const char* login, const char* realName,
	const char* password, BString& error)
{
	if (geteuid() != 0) {
		error = B_TRANSLATE("Only the sign-in helper can set this password.");
		return B_PERMISSION_DENIED;
	}
	if (!needs_first_password(login)) {
		error = B_TRANSLATE("This account already has a password.");
		return B_NOT_ALLOWED;
	}
	if (password == NULL || password[0] == '\0') {
		error = B_TRANSLATE("Please enter a password.");
		return B_BAD_VALUE;
	}
	// The rule of libr5admin, as sudo_server and the installer use it.
	if (realName != NULL && !r5_admin_valid_real_name(realName)) {
		error = strlen(realName) > 80 ? B_TRANSLATE("That name is too long.")
			: B_TRANSLATE("The name cannot contain a colon or a new line.");
		return B_BAD_VALUE;
	}

	struct passwd* pwd = getpwnam(login);
	if (pwd == NULL) {
		error = B_TRANSLATE("That account does not exist.");
		return ENOENT;
	}
	uid_t uid = pwd->pw_uid;

	BString hash;
	if (make_password_hash(password, hash) != B_OK) {
		error = B_TRANSLATE("Could not encrypt the password.");
		return B_ERROR;
	}
	status_t status = set_shadow_password(login, hash.String());
	if (status != B_OK) {
		error = B_TRANSLATE("The password could not be saved.");
		return status;
	}

	if (realName != NULL && realName[0] != '\0') {
		BPrivate::KMessage message(BPrivate::B_REG_UPDATE_USER);
		if (message.AddInt32("uid", uid) == B_OK
			&& message.AddString("real name", realName) == B_OK) {
			BPrivate::KMessage reply;
			if (BPrivate::send_authentication_request_to_registrar(message,
					reply) != B_OK) {
				// The password is set; only the name is missing.
				syslog(LOG_WARNING, "Login: the name of %s was not saved",
					login);
			}
		}
	}
	return B_OK;
}


static status_t
ensure_admin_group(BString& errorText)
{
	if (find_group(kAdminGroupName))
		return B_OK;
	char* argv[] = {
		const_cast<char*>("/bin/groupadd"),
		const_cast<char*>(kAdminGroupName),
		NULL
	};
	return run_argv(argv, errorText);
}


static status_t
add_to_group(const char* groupName, const char* user, BString& errorText)
{
	if (groupName == NULL || user == NULL)
		return B_BAD_VALUE;
	if (!find_group(groupName))
		return B_NAME_NOT_FOUND;
	if (group_has_member(groupName, user))
		return B_OK;
	char* argv[] = {
		const_cast<char*>("/bin/groupmod"),
		const_cast<char*>("-A"),
		const_cast<char*>(user),
		const_cast<char*>(groupName),
		NULL
	};
	return run_argv(argv, errorText);
}


static status_t
remove_from_group(const char* groupName, const char* user, BString& errorText)
{
	if (groupName == NULL || user == NULL)
		return B_BAD_VALUE;
	if (!find_group(groupName) || !group_has_member(groupName, user))
		return B_OK;
	char* argv[] = {
		const_cast<char*>("/bin/groupmod"),
		const_cast<char*>("-R"),
		const_cast<char*>(user),
		const_cast<char*>(groupName),
		NULL
	};
	return run_argv(argv, errorText);
}


static void ensure_desktop_links(const char* home, uid_t uid, gid_t gid);
static void ensure_private_trash(const char* home, uid_t uid, gid_t gid);
static void ensure_user_mime_db(const char* home, uid_t uid, gid_t gid);


// Haiku's image puts config/settings/first_login in the first home. Login
// runs /boot/system/boot/first-login for a home that has it, and the
// PostInstallScript removes it again.
static void
ensure_first_login_marker(const char* home, uid_t uid, gid_t gid)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// Issue #4643: no part of the path may be a link.
	int fd = r5_admin_open_nofollow(home, "config/settings/first_login",
		O_WRONLY | O_CREAT | O_EXCL, 0, 0600);
	if (fd < 0)
		return;
	r5_admin_set_owner(fd, uid, gid, 0600);
	close(fd);
	// SPDX-SnippetEnd
}


// The R5 wallpaper, as the image sets it on the first home's Desktop
// (distro/rest/src/data/directory_attrs/home-desktop.rdef). A Desktop
// without this attribute showed Haiku's plain blue. A background the
// account chose itself stays.
static void
ensure_default_wallpaper(const char* home)
{
	static const char* kAttribute = "be:bgndimginfo";
	static const char* kWallpaper = R5_WALLPAPER_DEFAULT_PATH;

	if (access(kWallpaper, R_OK) != 0)
		return;

	BString path;
	path.SetToFormat("%s/Desktop", home);
	int fd = open(path.String(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW
		| O_CLOEXEC);
	if (fd < 0)
		return;
	attr_info info;
	if (fs_stat_attr(fd, kAttribute, &info) == 0) {
		close(fd);
		return;
	}

	BMessage background;
	background.AddString("be:bgndimginfopath", kWallpaper);
	background.AddInt32("be:bgndimginfomode", 2);
	background.AddInt32("be:bgndimginfoworkspaces", -1);
	background.AddPoint("be:bgndimginfooffset", BPoint(0, 0));
	background.AddBool("be:bgndimginfoerasetext", true);
	background.AddInt32("be:bgndimginfoset", 0);

	ssize_t size = background.FlattenedSize();
	char* buffer = size > 0 ? (char*)malloc(size) : NULL;
	if (buffer != NULL && background.Flatten(buffer, size) == B_OK)
		fs_write_attr(fd, kAttribute, B_MESSAGE_TYPE, 0, buffer, size);
	free(buffer);
	close(fd);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// Issue #4643: a directory in a person's home, owned by that person. Login
// runs as uid 0, and the person can put a link anywhere in their own home:
// no part of the path is followed (libr5admin.so). A missing directory is
// made with "mode"; its parents must already exist.
static status_t
own_home_dir(const char* home, const char* relative, uid_t uid, gid_t gid,
	mode_t mode)
{
	int fd = r5_admin_open_nofollow(home, relative, O_RDONLY | O_DIRECTORY,
		mode);
	if (fd < 0)
		return errno;
	status_t status = r5_admin_set_owner(fd, uid, gid, mode);
	close(fd);
	return status;
}


static void own_root_home(const char* home, uid_t uid, gid_t gid);
static void seed_sign_in_settings(const char* home, uid_t uid, gid_t gid);


static status_t
create_home(const char* home, uid_t uid, gid_t gid)
{
	mkdir(kUsersRoot, 0755);
	if (mkdir(home, 0700) != 0 && errno != EEXIST)
		return errno;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The image's own home folder still belongs to root (home layout,
	// 9 Dec 2026): it is given to the person once, all of it.
	own_root_home(home, uid, gid);
	// SPDX-SnippetEnd
	// Also the home itself: an old home that was kept can be a link.
	status_t status = own_home_dir(home, NULL, uid, gid, 0700);
	if (status != B_OK)
		return status;

	static const char* kFolders[] = {
		"Desktop", "mail", "config", "config/settings", NULL
	};
	for (int32 i = 0; kFolders[i] != NULL; i++)
		own_home_dir(home, kFolders[i], uid, gid, 0700);
	// The standard folders (Documents, Pictures, Videos, Downloads, Music),
	// from libr5storage's one list. This runs at every sign-in, so a
	// standard folder that was removed in Terminal comes back, empty
	// (owner, 10 Dec 2026; docs/MULTIUSER.md, "Standard folders").
	const char* folder;
	for (int32 i = 1;
			(folder = r5_user_folder_name((r5_user_folder)i)) != NULL; i++)
		own_home_dir(home, folder, uid, gid, 0700);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A new home starts with the language and keyboard of the Sign in
	// screen (root's own copy).
	seed_sign_in_settings(home, uid, gid);
	// SPDX-SnippetEnd

	int existing = r5_admin_open_nofollow(home, "config/settings/deskbar",
		O_RDONLY | O_DIRECTORY);
	bool newDeskbar = existing < 0 && errno == ENOENT;
	if (existing >= 0)
		close(existing);
	own_home_dir(home, "config/settings/deskbar", uid, gid, 0700);

	// What the image gives the first home (5625U, stick 81): the first-login
	// marker, so Login runs default_deskbar_items.sh once (the battery), and
	// the R5 wallpaper. A new and a wiped guest home get both again.
	if (newDeskbar)
		ensure_first_login_marker(home, uid, gid);
	ensure_default_wallpaper(home);

	ensure_desktop_links(home, uid, gid);
	ensure_private_trash(home, uid, gid);
	ensure_user_mime_db(home, uid, gid);
	lock_private_homes();
	return B_OK;
}
// SPDX-SnippetEnd


int32
admin_count()
{
	int32 count = 0;
	setpwent();
	for (;;) {
		struct passwd* pwd = getpwent();
		if (pwd == NULL)
			break;
		if (!is_listed_account(pwd) || !is_admin_user(pwd))
			continue;
		if (!is_disabled_user(pwd->pw_name))
			count++;
	}
	endpwent();
	return count;
}


// The sender the kernel named for the request being handled (Login's admin
// port, libr5admin.so); unset for a request on the normal messenger.
static bool sSenderVerified = false;
static uid_t sSenderUid = (uid_t)-1;
static team_id sSenderTeam = -1;


void
set_admin_sender(bool verified, uid_t uid, team_id team)
{
	sSenderVerified = verified;
	sSenderUid = verified ? uid : (uid_t)-1;
	sSenderTeam = verified ? team : -1;
}


// The sender's team: from the kernel, or (normal messenger, only for the
// query) the reply address.
static team_id
sender_team(BMessage* request)
{
	if (sSenderVerified)
		return sSenderTeam;
	return request != NULL ? request->ReturnAddress().Team() : -1;
}


static bool
sender_is_admin(BMessage* request)
{
	if (request == NULL)
		return false;
	if (sSenderVerified) {
		if (sSenderUid == 0)
			return true;
		return is_admin_user(getpwuid(sSenderUid));
	}
	if (geteuid() == 0 && !request->IsSourceRemote())
		return true;

	team_id team = request->ReturnAddress().Team();
	team_info info;
	if (get_team_info(team, &info) != B_OK)
		return false;
	if (info.uid == 0)
		return true;
	return is_admin_user(getpwuid(info.uid));
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
static bool
sender_is_root(BMessage* request)
{
	if (request == NULL)
		return false;
	if (sSenderVerified)
		return sSenderUid == 0;
	team_info info;
	return get_team_info(request->ReturnAddress().Team(), &info) == B_OK
		&& info.uid == 0;
}
// SPDX-SnippetEnd


static uid_t
first_free_person_uid()
{
	uid_t uid = kMinPersonUid;
	while (getpwuid(uid) != NULL)
		uid++;
	return uid;
}


static gid_t
users_gid()
{
	gid_t gid;
	if (find_group("users", &gid))
		return gid;
	return 100;
}


static status_t
add_unix_user(const char* name, uid_t uid, gid_t gid, const char* home,
	const char* shell, const char* realName, const char* shadow)
{
	BPrivate::KMessage message(BPrivate::B_REG_UPDATE_USER);
	if (message.AddInt32("uid", uid) != B_OK
		|| message.AddInt32("gid", gid) != B_OK
		|| message.AddString("name", name) != B_OK
		|| message.AddString("password", "x") != B_OK
		|| message.AddString("home", home != NULL ? home : "") != B_OK
		|| message.AddString("shell",
			shell != NULL && shell[0] != '\0' ? shell : "/bin/sh") != B_OK
		|| message.AddString("real name",
			realName != NULL ? realName : "") != B_OK
		|| message.AddString("shadow password",
			shadow != NULL ? shadow : "") != B_OK
		|| message.AddInt32("last changed", (int32)time(NULL)) != B_OK
		|| message.AddInt32("min", -1) != B_OK
		|| message.AddInt32("max", -1) != B_OK
		|| message.AddInt32("warn", 7) != B_OK
		|| message.AddInt32("inactive", -1) != B_OK
		|| message.AddInt32("expiration", 99999) != B_OK
		|| message.AddInt32("flags", 0) != B_OK
		|| message.AddBool("add user", true) != B_OK)
		return B_NO_MEMORY;

	BPrivate::KMessage reply;
	return BPrivate::send_authentication_request_to_registrar(message, reply);
}


static status_t
ensure_system_root()
{
	mkdir("/boot/system/var", 0755);
	mkdir("/boot/system/var/root", 0700);

	struct passwd* root = getpwuid(0);
	if (root == NULL) {
		if (getpwnam(kSystemRootName) != NULL)
			return B_NAME_IN_USE;
		return add_unix_user(kSystemRootName, 0, 0, "/boot/system/var/root",
			"/bin/sh", "System", "!");
	}
	if (root->pw_name == NULL
		|| strcmp(root->pw_name, kSystemRootName) != 0)
		return B_OK;

	char name[64];
	if (snprintf(name, sizeof(name), "%s", root->pw_name) >= (int)sizeof(name))
		return B_NAME_TOO_LONG;
	BString home(root->pw_dir != NULL ? root->pw_dir : "");
	bool disabled = is_disabled_user(name);
	if (home == "/boot/system/var/root" && disabled)
		return B_OK;

	// A test disk can leave root with the person's home. Sign in would
	// then list it. Keep the system account locked and out of /boot/home.
	BPrivate::KMessage message(BPrivate::B_REG_UPDATE_USER);
	if (message.AddInt32("uid", 0) != B_OK
		|| message.AddString("name", name) != B_OK
		|| message.AddString("home", "/boot/system/var/root") != B_OK
		|| message.AddString("password", "x") != B_OK
		|| message.AddString("shadow password", "!") != B_OK
		|| message.AddInt32("last changed", (int32)time(NULL)) != B_OK)
		return B_NO_MEMORY;

	BPrivate::KMessage reply;
	return BPrivate::send_authentication_request_to_registrar(message, reply);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// Issue #4644: the walk that gives a home to its person runs once, on its
// own thread (LoginApp), and Sign in shows how far it is. Since the home
// layout of 9 Dec 2026 it is part of move_first_home(). The walk does not
// call getpwnam() (one static buffer, also used by Login's own thread).
// The marker of the old walk; move_first_home() removes it.
static const char* kHomeOwnerPath = "/boot/system/settings/r5-home-owner";


struct home_walk {
	uid_t				uid;
	gid_t				gid;
	dev_t				device;
	int64				count;
	bigtime_t			lastReport;
	home_walk_progress	progress;
	void*				cookie;
};


static void
own_tree(const char* path, home_walk& walk)
{
	struct stat st;
	if (lstat(path, &st) != 0)
		return;
	if (st.st_dev != walk.device)
		return;
	if (S_ISLNK(st.st_mode)) {
		// Lead QEMU check of #5219 (10 Dec 2026): the image's links (the
		// Desktop's Home link) stayed root's. lchown() changes the link
		// itself and never follows it.
		if (st.st_uid != walk.uid || st.st_gid != walk.gid)
			lchown(path, walk.uid, walk.gid);
		return;
	}
	if (strcmp(path, kUsersRoot) == 0)
		return;
	if (strcmp(path, kSharedFolderPath) == 0
		|| strcmp(path, kOldSharedFolderPath) == 0) {
		// Own Shared itself by the first administrator so the sticky bit
		// lets them delete any file, but never chown files inside. Since
		// 10 Dec 2026 it is in users/, which is not walked; the old name
		// stays here for a disk whose folder could not be moved
		// (move_old_shared_folder()).
		if (S_ISDIR(st.st_mode)) {
			int fd = r5_admin_open_nofollow(path, NULL,
				O_RDONLY | O_DIRECTORY);
			if (fd >= 0) {
				r5_admin_set_owner(fd, walk.uid, walk.gid, 01777);
				close(fd);
			}
		}
		return;
	}

	if (S_ISDIR(st.st_mode)) {
		DIR* dir = opendir(path);
		if (dir != NULL) {
			while (struct dirent* entry = readdir(dir)) {
				if (strcmp(entry->d_name, ".") == 0
					|| strcmp(entry->d_name, "..") == 0)
					continue;
				char child[PATH_MAX];
				if (snprintf(child, sizeof(child), "%s/%s", path,
						entry->d_name) >= (int)sizeof(child))
					continue;
				own_tree(child, walk);
			}
			closedir(dir);
		}
	}

	// A folder after what is in it: /boot/home itself last, so a walk that
	// stopped half way leaves /boot/home with uid 0.
	if (st.st_uid != walk.uid || st.st_gid != walk.gid)
		lchown(path, walk.uid, walk.gid);
	walk.count++;
	if (walk.progress != NULL) {
		bigtime_t now = system_time();
		if (now - walk.lastReport >= 200000) {
			walk.lastReport = now;
			walk.progress(walk.count, walk.cookie);
		}
	}
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Accounts and privilege audit P17 (9 Dec 2026): Login is uid 0 and the
// home belongs to the person. The links are made in the opened folder
// (symlinkat()), so a Desktop or home that is itself a link is not
// followed. Lead review of #5219 (10 Dec 2026): a link Login makes belongs
// to the person (fchownat() on the link itself), not to root. An existing
// link with the expected target ("target", or "otherTarget" when not NULL)
// that someone else owns, such as the image's Desktop Home link, is given
// to the person too; any other entry of that name is left alone.
static void
ensure_link_in(const char* home, const char* folder, const char* name,
	const char* target, const char* otherTarget, uid_t uid, gid_t gid)
{
	int dirFd = r5_admin_open_nofollow(home, folder, O_RDONLY | O_DIRECTORY);
	if (dirFd < 0)
		return;
	struct stat st;
	if (fstatat(dirFd, name, &st, AT_SYMLINK_NOFOLLOW) != 0) {
		if (symlinkat(target, dirFd, name) == 0)
			fchownat(dirFd, name, uid, gid, AT_SYMLINK_NOFOLLOW);
	} else if (S_ISLNK(st.st_mode)
		&& (st.st_uid != uid || st.st_gid != gid)) {
		char current[PATH_MAX];
		ssize_t length = readlinkat(dirFd, name, current,
			sizeof(current) - 1);
		if (length > 0) {
			current[length] = '\0';
			if (strcmp(current, target) == 0 || (otherTarget != NULL
					&& strcmp(current, otherTarget) == 0))
				fchownat(dirFd, name, uid, gid, AT_SYMLINK_NOFOLLOW);
		}
	}
	close(dirFd);
}


static void
ensure_desktop_link(const char* home, const char* name, const char* target,
	const char* otherTarget, uid_t uid, gid_t gid)
{
	ensure_link_in(home, "Desktop", name, target, otherTarget, uid, gid);
}


static bool new_shared_link_target(const char* target, BString& newTarget);


// 10 Dec 2026: the "Shared" links R5 made before point at
// /boot/home/Shared, which is no longer there (no compatibility links in
// /boot/home). At every sign-in a "Shared" link into the old folder is
// pointed at the same place in the new one.
static void
update_old_shared_link(const char* home, const char* folder, uid_t uid,
	gid_t gid)
{
	int dirFd = r5_admin_open_nofollow(home, folder, O_RDONLY | O_DIRECTORY);
	if (dirFd < 0)
		return;
	char target[PATH_MAX];
	ssize_t length = readlinkat(dirFd, "Shared", target, sizeof(target) - 1);
	BString newTarget;
	if (length > 0) {
		target[length] = '\0';
		if (new_shared_link_target(target, newTarget)
			&& unlinkat(dirFd, "Shared", 0) == 0
			&& symlinkat(newTarget.String(), dirFd, "Shared") == 0)
			fchownat(dirFd, "Shared", uid, gid, AT_SYMLINK_NOFOLLOW);
	}
	close(dirFd);
}


static void
ensure_desktop_links(const char* home, uid_t uid, gid_t gid)
{
	if (home == NULL)
		return;
	// The image's Home link is ".." (distro/image/r5_late_image), so it
	// stays right when the installer renames the home.
	ensure_desktop_link(home, "Home", home, "..", uid, gid);
	update_old_shared_link(home, "Desktop", uid, gid);
	ensure_desktop_link(home, "Shared", kSharedFolderPath, NULL, uid, gid);
	if (strcmp(home, kHome) != 0) {
		update_old_shared_link(home, NULL, uid, gid);
		ensure_link_in(home, NULL, "Shared", kSharedFolderPath, NULL, uid,
			gid);
	}
}
// SPDX-SnippetEnd



// Trash follows the account home ($h/trash). The image only had /boot/trash,
// which was mode 0700 for the administrator, so a standard account got no icon.
static void
ensure_private_trash(const char* home, uid_t uid, gid_t gid)
{
	if (home == NULL)
		return;

	BString dest;
	dest.SetToFormat("%s/trash", home);
	struct stat st;
	if (lstat(dest.String(), &st) != 0)
		mkdir(dest.String(), 0700);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// Issue #4643: a link at $h/trash is left alone.
	own_home_dir(home, "trash", uid, gid, 0700);
	// SPDX-SnippetEnd
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// Issue #4643: the copy of the MIME database goes into the person's own
// config/settings as uid 0. Everything on the person's side is opened from
// the directory above it, never through a link, and a file is only made
// new (O_EXCL), never written through an existing name.
static void
copy_attributes_to(const char* srcPath, int dstFd)
{
	BNode src(srcPath);
	if (src.InitCheck() != B_OK)
		return;
	src.RewindAttrs();
	char name[B_ATTR_NAME_LENGTH];
	while (src.GetNextAttrName(name) == B_OK) {
		attr_info info;
		if (src.GetAttrInfo(name, &info) != B_OK || info.size < 0
			|| info.size > 1024 * 1024)
			continue;
		if (info.size == 0) {
			fs_write_attr(dstFd, name, info.type, 0, NULL, 0);
			continue;
		}
		void* buffer = malloc((size_t)info.size);
		if (buffer == NULL)
			return;
		ssize_t bytes = src.ReadAttr(name, info.type, 0, buffer, info.size);
		if (bytes > 0)
			fs_write_attr(dstFd, name, info.type, 0, buffer, bytes);
		free(buffer);
	}
}


static void
copy_mime_entry_at(const char* srcPath, int dstDir, const char* name,
	uid_t uid, gid_t gid, int32 depth)
{
	struct stat st;
	if (depth > 16 || lstat(srcPath, &st) != 0)
		return;

	if (S_ISDIR(st.st_mode)) {
		mkdirat(dstDir, name, 0755);
		int fd = openat(dstDir, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW
			| O_CLOEXEC);
		if (fd < 0)
			return;
		r5_admin_set_owner(fd, uid, gid, 0755);
		copy_attributes_to(srcPath, fd);

		DIR* dir = opendir(srcPath);
		if (dir != NULL) {
			while (struct dirent* entry = readdir(dir)) {
				if (strcmp(entry->d_name, ".") == 0
					|| strcmp(entry->d_name, "..") == 0)
					continue;
				BString childSrc;
				childSrc.SetToFormat("%s/%s", srcPath, entry->d_name);
				copy_mime_entry_at(childSrc.String(), fd, entry->d_name, uid,
					gid, depth + 1);
			}
			closedir(dir);
		}
		close(fd);
		return;
	}
	if (!S_ISREG(st.st_mode))
		return;

	int in = open(srcPath, O_RDONLY | O_CLOEXEC);
	if (in < 0)
		return;
	int out = openat(dstDir, name, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW
		| O_CLOEXEC, 0644);
	if (out < 0) {
		close(in);
		return;
	}

	char buffer[4096];
	ssize_t n;
	while ((n = read(in, buffer, sizeof(buffer))) > 0) {
		if (write(out, buffer, n) != n)
			break;
	}
	close(in);
	r5_admin_set_owner(out, uid, gid, 0644);
	copy_attributes_to(srcPath, out);
	close(out);
}


static void
ensure_user_mime_db(const char* home, uid_t uid, gid_t gid)
{
	if (home == NULL)
		return;

	static const char* kSystemMime = "/boot/system/data/mime_db";
	struct stat st;
	if (lstat(kSystemMime, &st) != 0 || !S_ISDIR(st.st_mode))
		return;

	int mimeFd = r5_admin_open_nofollow(home, "config/settings/mime_db",
		O_RDONLY | O_DIRECTORY, 0700);
	if (mimeFd < 0)
		return;
	r5_admin_set_owner(mimeFd, uid, gid, 0700);

	int appFd = openat(mimeFd, "application", O_RDONLY | O_DIRECTORY
		| O_NOFOLLOW | O_CLOEXEC);
	if (appFd < 0 && errno == ENOENT) {
		copy_attributes_to(kSystemMime, mimeFd);
		DIR* dir = opendir(kSystemMime);
		if (dir != NULL) {
			while (struct dirent* entry = readdir(dir)) {
				if (strcmp(entry->d_name, ".") == 0
					|| strcmp(entry->d_name, "..") == 0)
					continue;
				BString childSrc;
				childSrc.SetToFormat("%s/%s", kSystemMime, entry->d_name);
				copy_mime_entry_at(childSrc.String(), mimeFd, entry->d_name,
					uid, gid, 1);
			}
			closedir(dir);
		}
	}
	if (appFd >= 0)
		close(appFd);

	// Tracker reads the user mime_db first. The leaf menu draws merged
	// folders as application/x-vnd.haiku-virtual-directory (blue). Ordinary
	// folders use application/x-vnd.be-directory (yellow). Keep both on the
	// yellow system icon, including when this database already existed.
	mkdirat(mimeFd, "application", 0755);
	appFd = openat(mimeFd, "application", O_RDONLY | O_DIRECTORY | O_NOFOLLOW
		| O_CLOEXEC);
	close(mimeFd);
	if (appFd < 0)
		return;
	r5_admin_set_owner(appFd, uid, gid, 0755);
	static const char* kYellowTypes[] = {
		"x-vnd.be-directory",
		"x-vnd.haiku-virtual-directory",
		NULL
	};
	for (int32 i = 0; kYellowTypes[i] != NULL; i++) {
		BString srcType;
		srcType.SetToFormat("%s/application/%s", kSystemMime,
			kYellowTypes[i]);
		unlinkat(appFd, kYellowTypes[i], 0);
		copy_mime_entry_at(srcType.String(), appFd, kYellowTypes[i], uid, gid,
			2);
	}
	close(appFd);
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// The administrator of a disk from before the home layout of 9 Dec 2026,
// whose home is still /boot/home itself.
static bool
is_old_layout_home(const struct passwd* pwd)
{
	return pwd != NULL && pwd->pw_dir != NULL
		&& strcmp(pwd->pw_dir, kHome) == 0;
}
// SPDX-SnippetEnd


static status_t
find_first_home_admin(BString& name, uid_t& uid, gid_t& gid)
{
	struct passwd* named = getpwnam("user");
	if (named != NULL && is_old_layout_home(named)) {
		name = named->pw_name;
		uid = named->pw_uid;
		gid = named->pw_gid;
		return B_OK;
	}

	setpwent();
	for (;;) {
		struct passwd* pwd = getpwent();
		if (pwd == NULL)
			break;
		if (!is_old_layout_home(pwd) || !is_listed_account(pwd))
			continue;
		name = pwd->pw_name;
		uid = pwd->pw_uid;
		gid = pwd->pw_gid;
		endpwent();
		return B_OK;
	}
	endpwent();
	return B_NAME_NOT_FOUND;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// Issue #4640: moves the account to another uid in one registrar request
// ("new uid", distro/desktop/src/servers/registrar/AuthenticationManager.cpp).
// The account, its password and its name stay; it is never deleted.
static status_t
move_unix_user(const char* name, uid_t uid, gid_t gid)
{
	BPrivate::KMessage message(BPrivate::B_REG_UPDATE_USER);
	if (message.AddString("name", name) != B_OK
		|| message.AddInt32("new uid", uid) != B_OK
		|| message.AddInt32("gid", gid) != B_OK)
		return B_NO_MEMORY;
	BPrivate::KMessage reply;
	status_t status = BPrivate::send_authentication_request_to_registrar(
		message, reply);
	if (status == B_OK)
		status = reply.What();
	return status;
}


// Issue #4641: the groups of the first administrator, by name, so they can
// be set before the uid changes. "admin" is required; "users" and "wheel"
// only where the group exists. "added" gets the groups this call added.
static status_t
set_first_admin_groups(const char* name, BStringList& added)
{
	BString error;
	status_t status = ensure_admin_group(error);
	if (status != B_OK) {
		syslog(LOG_ERR, "Login: no group %s: %s", kAdminGroupName,
			error.String());
		return status;
	}
	static const char* kGroups[] = { kAdminGroupName, "users", "wheel", NULL };
	for (int32 i = 0; kGroups[i] != NULL; i++) {
		if (!find_group(kGroups[i])) {
			syslog(LOG_WARNING, "Login: there is no group %s", kGroups[i]);
			continue;
		}
		if (group_has_member(kGroups[i], name))
			continue;
		status = add_to_group(kGroups[i], name, error);
		if (status == B_OK && !group_has_member(kGroups[i], name))
			status = B_ERROR;
		if (status != B_OK) {
			syslog(LOG_ERR, "Login: %s not put in group %s: %s", name,
				kGroups[i], error.String());
			return status;
		}
		added.Add(kGroups[i]);
	}
	return B_OK;
}


static void
remove_added_groups(const char* name, const BStringList& added)
{
	for (int32 i = 0; i < added.CountStrings(); i++) {
		BString error;
		if (remove_from_group(added.StringAt(i).String(), name, error)
				!= B_OK) {
			syslog(LOG_ERR, "Login: %s still in group %s: %s", name,
				added.StringAt(i).String(), error.String());
		}
	}
}


status_t
migrate_admin_off_root()
{
	if (geteuid() != 0)
		return B_PERMISSION_DENIED;

	BString name;
	uid_t uid = 0;
	gid_t gid = 0;
	status_t status = find_first_home_admin(name, uid, gid);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Home layout (owner, 9 Dec 2026): no account has /boot/home any more
	// on the image and on a disk the Installer wrote (the administrator is
	// already a person, uid 1001, in /boot/home/users/<name>). Then there is
	// nothing to move off uid 0, and the sign-in goes on; returning the
	// error stopped every sign-in with "Could not start the desktop."
	// (w41 install test, 9 Dec 2026).
	if (status == B_NAME_NOT_FOUND) {
		if (ensure_system_root() != B_OK)
			syslog(LOG_WARNING, "Login: the locked root account is missing");
		return B_OK;
	}
	// SPDX-SnippetEnd
	if (status != B_OK)
		return status;
	if (uid != 0) {
		if (ensure_system_root() != B_OK)
			syslog(LOG_WARNING, "Login: the locked root account is missing");
		// A disk from before issue #4641 can have the administrator
		// outside group admin. Put it back; the sign-in goes on.
		if (!group_has_member(kAdminGroupName, name.String())) {
			BStringList added;
			set_first_admin_groups(name.String(), added);
		}
		// The files move to /boot/home/users/<name> in move_first_home()
		// (LoginApp, off the message loop, home_layout_move_needed()).
		return B_OK;
	}

	struct stat homeStat;
	if (lstat(kHome, &homeStat) != 0 || !S_ISDIR(homeStat.st_mode))
		return B_NOT_A_DIRECTORY;

	// First the groups: a failure leaves the account as it was.
	BStringList added;
	status = set_first_admin_groups(name.String(), added);
	if (status != B_OK) {
		remove_added_groups(name.String(), added);
		return status;
	}

	uid_t newUid = first_free_person_uid();
	gid_t newGid = users_gid();
	status = move_unix_user(name.String(), newUid, newGid);
	if (status != B_OK) {
		syslog(LOG_ERR, "Login: %s not moved to uid %d: %s", name.String(),
			(int)newUid, strerror(status));
		remove_added_groups(name.String(), added);
		return status;
	}

	endpwent();
	struct passwd* pwd = getpwnam(name.String());
	if (pwd == NULL || pwd->pw_uid != newUid) {
		syslog(LOG_ERR, "Login: %s is not at uid %d after the move",
			name.String(), (int)newUid);
		return B_ERROR;
	}

	// The account is already off uid 0. Without the locked root the next
	// sign-in tries again (above).
	status = ensure_system_root();
	if (status != B_OK) {
		syslog(LOG_WARNING, "Login: the locked root account was not made: %s",
			strerror(status));
	}

	lock_private_homes();
	ensure_shared_folder();
	return B_OK;
}


static bool
is_session_home(const struct passwd* pwd)
{
	if (pwd == NULL || pwd->pw_dir == NULL || pwd->pw_name == NULL)
		return false;

	BString expected;
	expected.SetToFormat("%s/%s", kUsersRoot, pwd->pw_name);
	return expected == pwd->pw_dir;
}


static void own_shared_folder(uid_t uid, gid_t gid);


status_t
write_desktop_session(const char* login)
{
	if (geteuid() != 0)
		return B_PERMISSION_DENIED;
	if (login == NULL || login[0] == '\0')
		return B_BAD_VALUE;
	bool guestAllowed = is_guest_account(login) && is_guest_enabled();
	if (!guestAllowed && is_disabled_user(login))
		return B_NOT_ALLOWED;

	struct passwd* pwd = getpwnam(login);
	if (pwd == NULL || strcmp(pwd->pw_name, login) != 0)
		return ENOENT;
	bool allowedAccount = is_listed_account(pwd) || guestAllowed;
	if (!allowedAccount || !is_session_home(pwd))
		return B_NOT_ALLOWED;
	if (pwd->pw_uid == 0)
		return B_NOT_ALLOWED;

	// getpwnam() uses one static buffer. Copy before create_home().
	char name[64];
	if (snprintf(name, sizeof(name), "%s", pwd->pw_name) >= (int)sizeof(name))
		return B_NAME_TOO_LONG;
	if (strchr(name, '\n') != NULL || strchr(name, '\r') != NULL)
		return B_BAD_VALUE;
	uid_t uid = pwd->pw_uid;
	gid_t gid = pwd->pw_gid;
	BString home(pwd->pw_dir);

	// Every person, the administrators too, has /boot/home/users/<name>
	// (home layout, 9 Dec 2026).
	status_t homeStatus = create_home(home.String(), uid, gid);
	if (homeStatus != B_OK)
		return homeStatus;
	ensure_desktop_links(home.String(), uid, gid);
	ensure_private_trash(home.String(), uid, gid);
	ensure_user_mime_db(home.String(), uid, gid);

	BString sessionLine(name);
	sessionLine << '\n';
	status_t sessionStatus = r5_admin_replace_file(kSessionPath,
		sessionLine.String(), sessionLine.Length(), 0600, 0, 0);
	if (sessionStatus != B_OK)
		return sessionStatus;

	lock_private_homes();
	ensure_shared_folder();

	struct passwd entry;
	struct passwd* signedIn = NULL;
	char buffer[1024];
	if (!guestAllowed
		&& getpwuid_r(uid, &entry, buffer, sizeof(buffer), &signedIn) == 0
		&& signedIn != NULL && strcmp(signedIn->pw_name, name) == 0
		&& is_admin_user(signedIn)) {
		own_shared_folder(uid, gid);
	}

	// Installer audit C1: CD and DVD drives follow the shown person.
	r5_admin_assign_seat_devices();
	return B_OK;
}


bool
is_guest_enabled()
{
	// Review fix (24 Nov 2026): the same owner and mode check as the uid
	// file. Only a root-owned file that others cannot write turns guest on.
	struct stat st;
	if (lstat(kGuestEnabledPath, &st) != 0 || !S_ISREG(st.st_mode)
		|| st.st_uid != 0 || (st.st_mode & (S_IWGRP | S_IWOTH)) != 0)
		return false;
	FILE* file = fopen(kGuestEnabledPath, "r");
	if (file == NULL)
		return false;
	char buf[16];
	bool enabled = false;
	if (fgets(buf, sizeof(buf), file) != NULL)
		enabled = (buf[0] == '1');
	fclose(file);
	return enabled;
}


// 24 Nov 2026: the sticky bit on Shared lets only uid 0, the owner of a file
// and the owner of Shared delete there; group admin does not count. One
// graphical session runs at a time, so the administrator who signs in becomes
// the owner of Shared (the folder only, never what is in it) and can delete
// any file there. A standard account or the guest leaves the owner as it is.
static void
own_shared_folder(uid_t uid, gid_t gid)
{
	int fd = open(kSharedFolderPath, O_RDONLY | O_DIRECTORY | O_NOFOLLOW
		| O_CLOEXEC);
	if (fd < 0)
		return;
	struct stat st;
	if (fstat(fd, &st) == 0 && S_ISDIR(st.st_mode)) {
		fchown(fd, uid, gid);
		fchmod(fd, 01777);
	}
	close(fd);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static bool free_old_home_name(int dirFd, int otherFd, const char* name,
	BString& target);


/*!	Both /boot/home/Shared and /boot/home/users/Shared are folders: the
	installer put a new, empty Shared on a disk from before. What is in the
	old one goes into the new one, one renameat() each, so a stop half way
	loses nothing and the next start goes on. A name that is in both stays
	in the new folder; the old entry comes next to it as "<name>.old-<n>".
	The old folder is removed when it is empty.
*/
static void
merge_old_shared_folder(int homeFd, int usersFd)
{
	int oldFd = openat(homeFd, "Shared", O_RDONLY | O_DIRECTORY | O_NOFOLLOW
		| O_CLOEXEC);
	int newFd = openat(usersFd, "Shared", O_RDONLY | O_DIRECTORY | O_NOFOLLOW
		| O_CLOEXEC);
	int listFd = oldFd >= 0 ? dup(oldFd) : -1;
	DIR* dir = listFd >= 0 ? fdopendir(listFd) : NULL;
	if (dir == NULL || newFd < 0) {
		if (dir == NULL && listFd >= 0)
			close(listFd);
		if (dir != NULL)
			closedir(dir);
		if (oldFd >= 0)
			close(oldFd);
		if (newFd >= 0)
			close(newFd);
		return;
	}
	while (struct dirent* entry = readdir(dir)) {
		const char* name = entry->d_name;
		if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0)
			continue;
		BString target(name);
		struct stat st;
		if (fstatat(newFd, name, &st, AT_SYMLINK_NOFOLLOW) == 0
			&& !free_old_home_name(newFd, oldFd, name, target)) {
			continue;
		}
		if (renameat(oldFd, name, newFd, target.String()) != 0) {
			syslog(LOG_ERR, "Login: /boot/home/Shared/%s not moved: %s", name,
				strerror(errno));
		}
	}
	closedir(dir);
	close(oldFd);
	close(newFd);
	if (unlinkat(homeFd, "Shared", AT_REMOVEDIR) == 0) {
		syslog(LOG_NOTICE, "Login: the old /boot/home/Shared is now part of "
			"%s", kSharedFolderPath);
	}
}


/*!	The shared folder moved from /boot/home/Shared to
	/boot/home/users/Shared (owner, 10 Dec 2026), next to the homes. On a
	disk from before, the folder is moved once with one renameat(): what is
	in it, its mode, owner and attributes and every node reference to it
	(Tracker, queries) stay. The old place is not made a link (no
	compatibility links in /boot/home, owner, 10 Dec 2026): the links R5
	made are pointed at the new place at sign-in (update_old_shared_link())
	and in a home that moves (relink_old_home_links()). Safe to repeat
	after a power loss: the rename is one BFS transaction. Nothing is
	followed and nothing is deleted.
*/
static void
move_old_shared_folder()
{
	int homeFd = open(kHome, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
	if (homeFd < 0)
		return;
	mkdirat(homeFd, "users", 0755);
	int usersFd = openat(homeFd, "users", O_RDONLY | O_DIRECTORY | O_NOFOLLOW
		| O_CLOEXEC);
	struct stat homeStat;
	struct stat usersStat;
	if (usersFd < 0 || fstat(homeFd, &homeStat) != 0
		|| fstat(usersFd, &usersStat) != 0
		|| usersStat.st_dev != homeStat.st_dev) {
		if (usersFd >= 0)
			close(usersFd);
		close(homeFd);
		return;
	}

	struct stat oldStat;
	struct stat newStat;
	memset(&newStat, 0, sizeof(newStat));
	if (fstatat(homeFd, "Shared", &oldStat, AT_SYMLINK_NOFOLLOW) == 0
		&& S_ISDIR(oldStat.st_mode) && oldStat.st_dev == homeStat.st_dev) {
		bool haveNew = fstatat(usersFd, "Shared", &newStat,
			AT_SYMLINK_NOFOLLOW) == 0;
		if (haveNew && !S_ISDIR(newStat.st_mode)) {
			// Not a folder (a link or a file): set aside, never followed.
			BString aside;
			if (free_old_home_name(usersFd, -1, ".Shared", aside)
				&& renameat(usersFd, "Shared", usersFd, aside.String()) == 0) {
				syslog(LOG_NOTICE, "Login: %s was not a folder; it is now "
					"%s/%s", kSharedFolderPath, R5_ACCOUNT_HOMES_PATH,
					aside.String());
				haveNew = false;
			}
		}
		if (!haveNew) {
			if (renameat(homeFd, "Shared", usersFd, "Shared") == 0) {
				syslog(LOG_NOTICE, "Login: /boot/home/Shared moved to %s",
					kSharedFolderPath);
			} else {
				syslog(LOG_ERR, "Login: /boot/home/Shared not moved to %s: %s",
					kSharedFolderPath, strerror(errno));
			}
		} else if (S_ISDIR(newStat.st_mode))
			merge_old_shared_folder(homeFd, usersFd);
	}
	close(usersFd);
	close(homeFd);
}
// SPDX-SnippetEnd


status_t
ensure_shared_folder()
{
	if (geteuid() != 0)
		return B_PERMISSION_DENIED;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	move_old_shared_folder();
	// SPDX-SnippetEnd

	struct stat st;
	if (lstat(kSharedFolderPath, &st) != 0) {
		if (mkdir(kSharedFolderPath, 01777) != 0 && errno != EEXIST)
			return errno;
		if (lstat(kSharedFolderPath, &st) != 0)
			return errno;
	}
	if (!S_ISDIR(st.st_mode) || S_ISLNK(st.st_mode))
		return B_NOT_A_DIRECTORY;

	int fd = open(kSharedFolderPath, O_RDONLY | O_DIRECTORY | O_NOFOLLOW
		| O_CLOEXEC);
	if (fd < 0)
		return errno;
	struct stat fstatBuf;
	if (fstat(fd, &fstatBuf) != 0 || !S_ISDIR(fstatBuf.st_mode)) {
		close(fd);
		return B_NOT_A_DIRECTORY;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The owner is root or the administrator who signed in last
	// (own_shared_folder()). Every administrator is equal (home layout,
	// 9 Dec 2026): an owner that is no longer an enabled administrator
	// gives Shared back to root.
	struct passwd* owner = getpwuid(fstatBuf.st_uid);
	if (fstatBuf.st_uid != 0 && (owner == NULL || !is_listed_account(owner)
			|| !is_admin_user(owner) || is_disabled_user(owner->pw_name)))
		fchown(fd, 0, 0);
	fchmod(fd, 01777);
	close(fd);
	return B_OK;
	// SPDX-SnippetEnd
}


status_t
ensure_guest_account(BString& error)
{
	if (geteuid() != 0) {
		error = B_TRANSLATE("Guest account setup requires the sign-in helper.");
		return B_PERMISSION_DENIED;
	}

	struct passwd* pwd = getpwnam(kGuestAccountName);
	if (pwd != NULL) {
		if (!is_system_guest(pwd)) {
			// A person made before the name was reserved. Never lock or wipe
			// that account.
			error = B_TRANSLATE("An account named \"guest\" already exists. Rename it "
				"first.");
			return B_NOT_ALLOWED;
		}
		if (pwd->pw_uid < kMinPersonUid || pwd->pw_uid == 0) {
			error = B_TRANSLATE("The existing guest account has an unexpected setup.");
			return B_NOT_ALLOWED;
		}
		// Never allow guest in admin or wheel, and keep shadow locked so only
		// LoginApp::ValidateLogin() (when enabled) can start a guest session.
		BString detail;
		remove_from_group(kAdminGroupName, kGuestAccountName, detail);
		remove_from_group("wheel", kGuestAccountName, detail);
		if (!is_disabled_user(kGuestAccountName))
			set_shadow_password(kGuestAccountName, "!");
		return B_OK;
	}

	uid_t uid = (getpwuid(kGuestUid) == NULL) ? kGuestUid
		: first_free_person_uid();
	gid_t gid = users_gid();
	// Lock the shadow entry ("!") so su/login/sshd cannot authenticate as
	// guest without a password; LoginApp::ValidateLogin() gates guest sign-in.
	status_t status = add_unix_user(kGuestAccountName, uid, gid,
		kGuestHomePath, "/bin/sh", "Guest", "!");
	if (status != B_OK) {
		error = B_TRANSLATE("Could not create the guest account.");
		return status;
	}
	endpwent();
	if (!write_guest_uid(uid)) {
		error = B_TRANSLATE("Could not save the guest account.");
		return B_ERROR;
	}
	return B_OK;
}


static void
kill_guest_teams(uid_t guestUid)
{
	if (guestUid < kMinPersonUid || guestUid == 0)
		return;
	bool any = false;
	int32 cookie = 0;
	team_info info;
	while (get_next_team_info(&cookie, &info) == B_OK) {
		if (info.uid == guestUid && info.team > 0) {
			send_signal(info.team, SIGTERM);
			any = true;
		}
	}
	if (!any)
		return;
	snooze(500000);
	cookie = 0;
	while (get_next_team_info(&cookie, &info) == B_OK) {
		if (info.uid == guestUid && info.team > 0)
			send_signal(info.team, SIGKILL);
	}
	snooze(200000);
}


static status_t
remove_dir_contents_nofollow(int dirFd, dev_t rootDev)
{
	int dupFd = dup(dirFd);
	if (dupFd < 0)
		return errno;
	DIR* dir = fdopendir(dupFd);
	if (dir == NULL) {
		int err = errno;
		close(dupFd);
		return err;
	}

	status_t result = B_OK;
	while (struct dirent* entry = readdir(dir)) {
		if (strcmp(entry->d_name, ".") == 0
			|| strcmp(entry->d_name, "..") == 0)
			continue;

		struct stat st;
		if (fstatat(dirFd, entry->d_name, &st, AT_SYMLINK_NOFOLLOW) != 0) {
			if (errno != ENOENT && result == B_OK)
				result = errno;
			continue;
		}
		// Never follow symlinks or cross mount points out of the guest home.
		if (S_ISDIR(st.st_mode) && !S_ISLNK(st.st_mode)) {
			if (st.st_dev != rootDev)
				continue;
			int subFd = openat(dirFd, entry->d_name,
				O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
			if (subFd < 0) {
				if (errno != ENOENT && result == B_OK)
					result = errno;
				continue;
			}
			struct stat subStat;
			if (fstat(subFd, &subStat) != 0 || subStat.st_dev != rootDev) {
				close(subFd);
				if (result == B_OK)
					result = B_NOT_ALLOWED;
				continue;
			}
			status_t subStatus = remove_dir_contents_nofollow(subFd, rootDev);
			close(subFd);
			if (subStatus != B_OK && result == B_OK)
				result = subStatus;
			if (unlinkat(dirFd, entry->d_name, AT_REMOVEDIR) != 0
				&& errno != ENOENT && result == B_OK) {
				result = errno;
			}
		} else {
			if (unlinkat(dirFd, entry->d_name, 0) != 0
				&& errno != ENOENT && result == B_OK) {
				result = errno;
			}
		}
	}
	closedir(dir);
	return result;
}


status_t
wipe_guest_home()
{
	if (geteuid() != 0)
		return B_PERMISSION_DENIED;

	struct passwd* pwd = getpwnam(kGuestAccountName);
	if (pwd == NULL)
		return B_OK;
	if (!is_system_guest(pwd)) {
		// No guest made by R5, or a person called "guest": nothing to wipe.
		return B_OK;
	}
	if (pwd->pw_uid < kMinPersonUid || pwd->pw_uid == 0
		|| pwd->pw_dir == NULL
		|| strcmp(pwd->pw_dir, kGuestHomePath) != 0) {
		syslog(LOG_ERR, "Login: refusing to wipe guest home (invalid passwd)");
		return B_NOT_ALLOWED;
	}

	uid_t guestUid = pwd->pw_uid;
	gid_t guestGid = pwd->pw_gid;

	// Stop any leftover background processes owned by guest before wiping.
	kill_guest_teams(guestUid);

	struct stat st;
	if (lstat(kGuestHomePath, &st) == 0) {
		if (!S_ISDIR(st.st_mode) || S_ISLNK(st.st_mode)) {
			syslog(LOG_ERR,
				"Login: refusing to wipe %s (not a real directory)",
				kGuestHomePath);
			return B_NOT_ALLOWED;
		}
		if (st.st_uid != guestUid && st.st_uid != 0) {
			syslog(LOG_ERR,
				"Login: refusing to wipe %s (unexpected owner uid %d)",
				kGuestHomePath, (int)st.st_uid);
			return B_NOT_ALLOWED;
		}
		int fd = open(kGuestHomePath,
			O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
		if (fd < 0)
			return errno;
		struct stat fstatBuf;
		if (fstat(fd, &fstatBuf) != 0 || fstatBuf.st_ino != st.st_ino
			|| fstatBuf.st_dev != st.st_dev) {
			close(fd);
			return B_NOT_ALLOWED;
		}
		status_t wipeStatus = remove_dir_contents_nofollow(fd,
			fstatBuf.st_dev);
		close(fd);
		if (wipeStatus != B_OK) {
			syslog(LOG_ERR, "Login: guest wipe failed: %s",
				strerror(wipeStatus));
			return wipeStatus;
		}
		if (rmdir(kGuestHomePath) != 0 && errno != ENOENT) {
			status_t err = errno;
			syslog(LOG_ERR, "Login: rmdir %s failed: %s", kGuestHomePath,
				strerror(err));
			return err;
		}
	}

	return create_home(kGuestHomePath, guestUid, guestGid);
}


static status_t
set_guest_enabled(bool enabled, BString& error)
{
	if (geteuid() != 0) {
		error = B_TRANSLATE("Guest setting requires the sign-in helper.");
		return B_PERMISSION_DENIED;
	}
	if (guest_session_active()) {
		// Turning the guest off while a guest session runs would leave it
		// running; turning it on would wipe a live home.
		error = B_TRANSLATE("Log out Guest first.");
		return B_BUSY;
	}
	if (enabled) {
		status_t status = ensure_guest_account(error);
		if (status != B_OK)
			return status;
	}
	FILE* file = fopen(kGuestEnabledPath, "w");
	if (file == NULL) {
		error = B_TRANSLATE("Could not save the guest setting.");
		return errno;
	}
	if (fprintf(file, "%d\n", enabled ? 1 : 0) < 0) {
		fclose(file);
		error = B_TRANSLATE("Could not save the guest setting.");
		return EIO;
	}
	if (fclose(file) != 0) {
		error = B_TRANSLATE("Could not save the guest setting.");
		return errno;
	}
	chmod(kGuestEnabledPath, 0644);
	chown(kGuestEnabledPath, 0, 0);
	if (enabled) {
		status_t status = wipe_guest_home();
		if (status != B_OK) {
			error = B_TRANSLATE("The guest's old files could not be removed.");
			return status;
		}
	}
	return B_OK;
}


status_t
clear_desktop_session()
{
	if (geteuid() != 0)
		return B_PERMISSION_DENIED;

	unlink(kSessionPath);
	unlink("/tmp/r5-desktop-session");
	// Installer audit C1: nobody shown, the CD and DVD drives go to root.
	r5_admin_assign_seat_devices();
	return B_OK;
}


// Fast user switching: list of all currently signed-in people (one login
// name per line, root-owned, mode 0600). kSessionPath holds the currently
// active (shown) person's login name.
static const char* const kSessionsListPath
	= "/boot/system/settings/r5-desktop-sessions";


static status_t
write_sessions_list(const BStringList& names)
{
	if (geteuid() != 0)
		return B_PERMISSION_DENIED;

	if (names.CountStrings() == 0) {
		unlink(kSessionsListPath);
		return B_OK;
	}

	BString text;
	for (int32 i = 0; i < names.CountStrings(); i++)
		text << names.StringAt(i) << '\n';
	return r5_admin_replace_file(kSessionsListPath, text.String(),
		text.Length(), 0600, 0, 0);
}


int32
list_signed_in_sessions(BStringList& names)
{
	// read by libr5admin, with the root-owner checks every reader uses
	return r5_admin_signed_in_sessions(names);
}


bool
is_user_signed_in(const char* login)
{
	if (login == NULL || login[0] == '\0')
		return false;
	BStringList names;
	list_signed_in_sessions(names);
	return names.HasString(login);
}


status_t
add_signed_in_session(const char* login)
{
	status_t status = write_desktop_session(login);
	if (status != B_OK)
		return status;

	BStringList names;
	list_signed_in_sessions(names);
	if (!names.HasString(login))
		names.Add(login);
	return write_sessions_list(names);
}


status_t
set_active_session(const char* login)
{
	if (geteuid() != 0)
		return B_PERMISSION_DENIED;
	if (login == NULL || login[0] == '\0')
		return clear_desktop_session();

	struct passwd* pwd = getpwnam(login);
	if (pwd == NULL || strcmp(pwd->pw_name, login) != 0 || pwd->pw_uid == 0)
		return ENOENT;

	BString line(login);
	line << '\n';
	status_t status = r5_admin_replace_file(kSessionPath, line.String(),
		line.Length(), 0600, 0, 0);
	if (status != B_OK)
		return status;

	// Q4: Shared belongs to the administrator whose desktop is shown.
	if (!is_guest_account(login) && is_admin_user(pwd))
		own_shared_folder(pwd->pw_uid, pwd->pw_gid);

	// Installer audit C1: CD and DVD drives follow the shown person.
	r5_admin_assign_seat_devices();
	return B_OK;
}


status_t
remove_signed_in_session(const char* login)
{
	if (geteuid() != 0)
		return B_PERMISSION_DENIED;
	if (login == NULL || login[0] == '\0')
		return B_BAD_VALUE;

	BStringList names;
	list_signed_in_sessions(names);
	names.Remove(login);
	status_t status = write_sessions_list(names);

	BString active;
	if (signed_in_name(active) == B_OK && active == login)
		clear_desktop_session();
	return status;
}


int32
count_listed_accounts()
{
	int32 count = 0;
	setpwent();
	for (;;) {
		struct passwd* pwd = getpwent();
		if (pwd == NULL)
			break;
		if (!is_listed_account(pwd) || is_disabled_user(pwd->pw_name))
			continue;
		if (pwd->pw_shell != NULL
			&& (strcmp(pwd->pw_shell, "false") == 0
				|| strcmp(pwd->pw_shell, "true") == 0
				|| strcmp(pwd->pw_shell, "/bin/false") == 0
				|| strcmp(pwd->pw_shell, "/bin/true") == 0)) {
			continue;
		}
		count++;
	}
	endpwent();
	if (is_guest_enabled())
		count++;
	return count;
}


static status_t
create_account(const char* name, const char* real, const char* password,
	bool admin, BString& error)
{
	if (password == NULL || password[0] == '\0') {
		error = B_TRANSLATE("Type a password.");
		return B_BAD_VALUE;
	}
	if (!r5_admin_valid_login_name(name)) {
		error = B_TRANSLATE("Use a lowercase username of letters, digits, underscore "
			"or hyphen.");
		return B_BAD_VALUE;
	}
	if (getpwnam(name) != NULL) {
		error = B_TRANSLATE("That username already exists.");
		return B_NAME_IN_USE;
	}
	// Nor the name of a group (#5046): tools that look a name up would
	// find one of the two.
	if (find_group(name)) {
		error = B_TRANSLATE("That username is already the name of a group.");
		return B_NAME_IN_USE;
	}

	BString home;
	home.SetToFormat("%s/%s", kUsersRoot, name);
	char* argv[] = {
		const_cast<char*>("/bin/useradd"),
		const_cast<char*>("-d"),
		const_cast<char*>(home.String()),
		const_cast<char*>("-n"),
		const_cast<char*>(real != NULL ? real : ""),
		const_cast<char*>("-s"),
		const_cast<char*>("/bin/sh"),
		const_cast<char*>(name),
		NULL
	};
	status_t status = run_argv(argv, error);
	if (status != B_OK)
		return status;

	struct passwd* pwd = getpwnam(name);
	if (pwd == NULL) {
		error = B_TRANSLATE("The account was not created.");
		return B_ERROR;
	}
	if (pwd->pw_uid < kMinPersonUid) {
		char* delArgv[] = {
			const_cast<char*>("/bin/userdel"),
			const_cast<char*>(name),
			NULL
		};
		run_argv(delArgv, error);
		error = B_TRANSLATE("The new account did not get a user id of 1000 or higher.");
		return B_ERROR;
	}

	create_home(home.String(), pwd->pw_uid, pwd->pw_gid);

	BString encrypted;
	if (make_password_hash(password, encrypted) != B_OK) {
		error = B_TRANSLATE("Could not encrypt the password.");
		return B_ERROR;
	}
	if (set_shadow_password(name, encrypted.String()) != B_OK) {
		error = B_TRANSLATE("The account exists, but the password was not set.");
		return B_ERROR;
	}

	if (admin && add_to_group(kAdminGroupName, name, error) != B_OK) {
		ensure_admin_group(error);
		if (add_to_group(kAdminGroupName, name, error) != B_OK) {
			BString text(B_TRANSLATE("The account exists, but it is not an "
				"administrator: %error%"));
			text.ReplaceFirst("%error%", error.String());
			error = text;
			return B_ERROR;
		}
	}

	struct passwd* created = getpwnam(name);
	if (created != NULL && created->pw_dir != NULL
		&& created->pw_dir[0] != '\0') {
		status_t ksStatus = BPrivate::R5KeyStoreCrypto::CreateAccountKeyStore(
			created->pw_dir, created->pw_uid, created->pw_gid, password);
		if (ksStatus != B_OK) {
			syslog(LOG_ERR, "AccountAdmin: CreateAccountKeyStore failed: %s",
				strerror(ksStatus));
		}
	}

	return B_OK;
}


static status_t
set_disabled(const char* name, bool disable, BString& error)
{
	struct passwd* pwd = getpwnam(name);
	if (pwd == NULL || !is_listed_account(pwd)) {
		error = B_TRANSLATE("That account was not found.");
		return ENOENT;
	}

	if (!disable) {
		struct spwd* shadow = getspnam(name);
		const char* current = "";
		if (shadow != NULL && shadow->sp_pwdp != NULL)
			current = shadow->sp_pwdp;
		if (current[0] == '!')
			current++;
		if (set_shadow_password(name, current) != B_OK) {
			error = B_TRANSLATE("Could not enable the account.");
			return B_ERROR;
		}
		return B_OK;
	}

	if (is_admin_user(pwd) && admin_count() <= 1) {
		error = B_TRANSLATE("There must be at least one administrator.");
		return B_NOT_ALLOWED;
	}

	BString locked("!");
	struct spwd* shadow = getspnam(name);
	if (shadow != NULL && shadow->sp_pwdp != NULL
		&& shadow->sp_pwdp[0] != '!')
		locked << shadow->sp_pwdp;
	if (set_shadow_password(name, locked.String()) != B_OK) {
		error = B_TRANSLATE("Could not disable the account.");
		return B_ERROR;
	}
	return B_OK;
}


status_t
signed_in_name(BString& name)
{
	// read by libr5admin, with the root-owner checks every reader uses
	if (r5_admin_active_session(name) != B_OK)
		return B_ENTRY_NOT_FOUND;
	return B_OK;
}


// Issue #5390: removes the home folder of an account that is being deleted.
// The account's programs are stopped first: one that is still ending (a
// shell in a Terminal, a sudo) can write a file while the folder is emptied,
// and then the folder is not empty. The folder is emptied without following
// a link or leaving its volume, like the guest wipe, a few times, and the
// names that stay are written to the syslog. A home of another person is
// left alone.
static status_t
remove_account_home(const char* home, uid_t uid)
{
	struct stat st;
	if (lstat(home, &st) != 0)
		return errno == ENOENT ? B_OK : errno;
	if (!S_ISDIR(st.st_mode)) {
		syslog(LOG_ERR, "Login: not removing %s (not a folder)", home);
		return B_NOT_ALLOWED;
	}
	if (st.st_uid != uid && st.st_uid != 0) {
		syslog(LOG_ERR, "Login: not removing %s (owner uid %d)", home,
			(int)st.st_uid);
		return B_NOT_ALLOWED;
	}

	status_t status = B_OK;
	for (int32 attempt = 1; attempt <= 3; attempt++) {
		kill_guest_teams(uid);
		int fd = open(home, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
		if (fd < 0)
			return errno == ENOENT ? B_OK : errno;
		struct stat fdStat;
		if (fstat(fd, &fdStat) != 0 || fdStat.st_ino != st.st_ino
			|| fdStat.st_dev != st.st_dev) {
			close(fd);
			return B_NOT_ALLOWED;
		}
		status = remove_dir_contents_nofollow(fd, fdStat.st_dev);
		if (rmdir(home) == 0 || errno == ENOENT) {
			close(fd);
			return B_OK;
		}
		if (status == B_OK)
			status = errno;
		syslog(LOG_WARNING, "Login: removing %s, try %d: %s", home,
			(int)attempt, strerror(status));
		int listFd = dup(fd);
		DIR* dir = listFd >= 0 ? fdopendir(listFd) : NULL;
		if (dir == NULL && listFd >= 0)
			close(listFd);
		int32 count = 0;
		while (dir != NULL && count < 8) {
			struct dirent* entry = readdir(dir);
			if (entry == NULL)
				break;
			if (strcmp(entry->d_name, ".") == 0
				|| strcmp(entry->d_name, "..") == 0)
				continue;
			struct stat left;
			if (fstatat(fd, entry->d_name, &left, AT_SYMLINK_NOFOLLOW) == 0) {
				syslog(LOG_WARNING, "Login: left in %s: %s (mode %o, uid %d, "
					"%s volume)", home, entry->d_name, (unsigned)left.st_mode,
					(int)left.st_uid,
					left.st_dev == fdStat.st_dev ? "same" : "another");
			}
			count++;
		}
		if (dir != NULL)
			closedir(dir);
		close(fd);
		if (attempt < 3)
			snooze(1000000);
	}
	return status;
}


static bool
is_signed_in_name(const char* name)
{
	BString session;
	if (name == NULL || signed_in_name(session) != B_OK)
		return false;
	return session == name;
}


static status_t
delete_account(const char* name, bool deleteFiles, BString& error)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// getpwnam_r() (#5390): getpwnam() returns libroot's one static entry,
	// and admin_count() below walks getpwent() through the same entry, so
	// afterwards it held the last account in the passwd file, and the home
	// and uid taken from it were someone else's.
	struct passwd entry;
	struct passwd* pwd = NULL;
	char buffer[1024];
	if (name == NULL
		|| getpwnam_r(name, &entry, buffer, sizeof(buffer), &pwd) != 0)
		pwd = NULL;
	// SPDX-SnippetEnd
	if (pwd == NULL || !is_listed_account(pwd)) {
		error = B_TRANSLATE("That account was not found.");
		return ENOENT;
	}
	// Login is uid 0. The person at the screen is the session file, not getuid().
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Audit P17: also a person signed in on a hidden desktop (fast user
	// switching), not only the one at the screen.
	if (is_signed_in_name(name) || is_user_signed_in(name)) {
// SPDX-SnippetEnd

		error = B_TRANSLATE("You cannot delete the account that is signed in.");
		return B_NOT_ALLOWED;
	}
	if (is_admin_user(pwd) && !is_disabled_user(name) && admin_count() <= 1) {
		error = B_TRANSLATE("There must be at least one administrator.");
		return B_NOT_ALLOWED;
	}

	BString home;
	if (pwd->pw_dir != NULL)
		home = pwd->pw_dir;

	uid_t uid = pwd->pw_uid;
	syslog(LOG_INFO, "Login: deleting account %s (uid %d, home %s, files %s)",
		pwd->pw_name, (int)uid, home.String(), deleteFiles ? "too" : "kept");

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Never the shared folder (10 Dec 2026), never /boot/home itself.
	// The files go first (#5390): when they cannot all be deleted, the
	// account stays, so deleting it again can finish the job.
	if (deleteFiles && home != kHome
		&& r5_admin_is_account_home(home.String())) {
		if (remove_account_home(home.String(), uid) != B_OK) {
			error = B_TRANSLATE("The account's files could not all be "
				"deleted, so the account was kept. Try again.");
			return B_ERROR;
		}
	} else if (deleteFiles) {
		syslog(LOG_WARNING, "Login: not removing %s (not an account home)",
			home.String());
	}
	// SPDX-SnippetEnd

	char* argv[] = {
		const_cast<char*>("/bin/userdel"),
		const_cast<char*>(name),
		NULL
	};
	if (run_argv(argv, error) != B_OK)
		return B_ERROR;
	return B_OK;
}


// The hostname file as sethostname() writes it: the name and one newline.
// The name is letters, digits and '-', at most 63, not starting or ending
// with '-', the rule of Settings' Rename window.
static bool
valid_host_name_file(const char* data, ssize_t size)
{
	if (data == NULL || size < 2 || size > 64 || data[size - 1] != '\n')
		return false;
	ssize_t length = size - 1;
	if (data[0] == '-' || data[length - 1] == '-')
		return false;
	for (ssize_t i = 0; i < length; i++) {
		char c = data[i];
		bool letter = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
		bool digit = c >= '0' && c <= '9';
		if (!letter && !digit && c != '-')
			return false;
	}
	return true;
}


struct admin_grant {
	team_id	team;
	time_t	until;
};

static const int32 kMaxAdminGrants = 8;
static admin_grant sGrants[kMaxAdminGrants];
static const char* kGrantPath = "/boot/system/settings/r5-machine-unlock";
static const char* kNetworkSettings = "/boot/system/settings/network";
static const char* kMachinePrinters = "/boot/system/settings/printers";
static const char* kSwapSettings =
	"/boot/system/settings/kernel/drivers/virtual_memory";
static const char* kRepoSettings = "/boot/system/settings/Repositories_settings";
static const char* kPackageRepos = "/boot/system/settings/package-repositories";

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// The administrator prompt (2 Dec 2026): a Yes lasts until the program
// quits. A grant ends when its team is gone, at the lock screen, when the
// person switches or logs out (clear_admin_grants()), or on relock.
// Accounts and privilege audit P11 (9 Dec 2026, R5 Operating System
// Contributors): the "until" in the grant file was ten years away, so a
// grant outlived a Login that stopped. It is now 15 minutes, and Login's
// elevation tick renews it while the program runs (renew_grants());
// readers check it.
static const time_t kGrantLifetime = 15 * 60;
static const time_t kGrantRenewBelow = 10 * 60;


static bool
forget_expired_grants()
{
	time_t now = time(NULL);
	bool changed = false;
	team_info info;
	for (int32 i = 0; i < kMaxAdminGrants; i++) {
		if (sGrants[i].team <= 0)
			continue;
		if (sGrants[i].until <= now
			|| get_team_info(sGrants[i].team, &info) != B_OK) {
			sGrants[i].team = -1;
			changed = true;
		}
	}
	return changed;
}
// SPDX-SnippetEnd


static bool
team_has_grant(team_id team)
{
	forget_expired_grants();
	if (team <= 0)
		return false;
	time_t now = time(NULL);
	for (int32 i = 0; i < kMaxAdminGrants; i++) {
		if (sGrants[i].team == team && sGrants[i].until > now)
			return true;
	}
	return false;
}


static void
remember_grant(team_id team)
{
	forget_expired_grants();
	time_t until = time(NULL) + kGrantLifetime;
	for (int32 i = 0; i < kMaxAdminGrants; i++) {
		if (sGrants[i].team == team) {
			sGrants[i].until = until;
			return;
		}
	}
	for (int32 i = 0; i < kMaxAdminGrants; i++) {
		if (sGrants[i].team <= 0) {
			sGrants[i].team = team;
			sGrants[i].until = until;
			return;
		}
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//! Audit P11: push "until" forward for the grants of programs still running.
static bool
renew_grants()
{
	time_t now = time(NULL);
	bool changed = false;
	for (int32 i = 0; i < kMaxAdminGrants; i++) {
		if (sGrants[i].team > 0
			&& sGrants[i].until - now < kGrantRenewBelow) {
			sGrants[i].until = now + kGrantLifetime;
			changed = true;
		}
	}
	return changed;
}
// SPDX-SnippetEnd


static void
forget_grant(team_id team)
{
	for (int32 i = 0; i < kMaxAdminGrants; i++) {
		if (sGrants[i].team == team)
			sGrants[i].team = -1;
	}
}


static bool
sender_may_change(BMessage* request)
{
	// Only a request the kernel named a sender for changes anything.
	if (!sSenderVerified || request == NULL)
		return false;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// The administrator prompt: group "admin" alone is not enough. uid 0
	// (a system service, sudo) or a team the person said Yes for.
	if (sSenderUid == 0)
		return true;
	// SPDX-SnippetEnd
	return team_has_grant(sSenderTeam);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// During a grant the granted team owns these folders and can put a link
// in them; nothing here follows one (the review after issue #4643).
static void
chmod_settings_tree_fd(int dirFd, mode_t dirMode, mode_t fileMode,
	uid_t uid, gid_t gid, int32 depth)
{
	r5_admin_set_owner(dirFd, uid, gid, dirMode);
	if (depth > 16)
		return;
	int listFd = dup(dirFd);
	if (listFd < 0)
		return;
	DIR* folder = fdopendir(listFd);
	if (folder == NULL) {
		close(listFd);
		return;
	}
	while (struct dirent* entry = readdir(folder)) {
		if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
			continue;
		int fd = openat(dirFd, entry->d_name, O_RDONLY | O_NOFOLLOW
			| O_NONBLOCK | O_CLOEXEC);
		if (fd < 0)
			continue;
		struct stat st;
		if (fstat(fd, &st) == 0) {
			if (S_ISDIR(st.st_mode)) {
				chmod_settings_tree_fd(fd, dirMode, fileMode, uid, gid,
					depth + 1);
			} else if (S_ISREG(st.st_mode)) {
				// A file its writer made owner-only stays that way: the
				// IPv6 privacy key is a secret (net_server, 0600), and 0644
				// here let every account read it (network audit, Dec 2026).
				mode_t mode = fileMode;
				if ((st.st_mode & 0077) == 0)
					mode = st.st_mode & 0700;
				r5_admin_set_owner(fd, uid, gid, mode);
			}
		}
		close(fd);
	}
	closedir(folder);
}


static void
chmod_settings_tree(const char* dir, mode_t dirMode, mode_t fileMode,
	uid_t uid, gid_t gid)
{
	if (dir == NULL)
		return;
	int fd = r5_admin_open_nofollow(dir, NULL, O_RDONLY | O_DIRECTORY);
	if (fd < 0)
		return;
	chmod_settings_tree_fd(fd, dirMode, fileMode, uid, gid, 0);
	close(fd);
}
// SPDX-SnippetEnd


static void
write_grant_file()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Accounts and privilege audit P17: written beside the file and renamed
	// over it, so a reader never sees half a file, and never through a
	// link.
	forget_expired_grants();
	BString text;
	for (int32 i = 0; i < kMaxAdminGrants; i++) {
		if (sGrants[i].team <= 0)
			continue;
		text << "team " << (int32)sGrants[i].team << " until "
			<< (int64)sGrants[i].until << "\n";
	}
	status_t status = r5_admin_replace_file(kGrantPath, text.String(),
		text.Length(), 0644, 0, 0);
	if (status != B_OK) {
		syslog(LOG_ERR, "Login: cannot write the administrator grants: %s",
			strerror(status));
	}
	// SPDX-SnippetEnd
}


void refresh_machine_settings_access();


void
clear_admin_grants()
{
	for (int32 i = 0; i < kMaxAdminGrants; i++)
		sGrants[i].team = -1;
	refresh_machine_settings_access();
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Accounts and privilege audit P17 (9 Dec 2026): these copy files out of a
// person's home as uid 0. "cp -R" and fopen() followed links, so a link
// there copied any file of the system (/etc/shadow) into a folder everybody
// reads. Now only plain files are copied, opened without following a link,
// with their attributes. (#5165 removed the copies of the old home's
// printers, swap and repository settings into the machine settings.)
static void
copy_attributes(int fromFd, int toFd)
{
	DIR* attributes = fs_fopen_attr_dir(fromFd);
	if (attributes == NULL)
		return;
	while (struct dirent* entry = fs_read_attr_dir(attributes)) {
		attr_info info;
		if (fs_stat_attr(fromFd, entry->d_name, &info) != 0
			|| info.size < 0 || info.size > 1024 * 1024)
			continue;
		void* data = malloc(info.size > 0 ? (size_t)info.size : 1);
		if (data == NULL)
			continue;
		ssize_t got = fs_read_attr(fromFd, entry->d_name, info.type, 0, data,
			(size_t)info.size);
		if (got == info.size) {
			fs_write_attr(toFd, entry->d_name, info.type, 0, data,
				(size_t)info.size);
		}
		free(data);
	}
	fs_close_attr_dir(attributes);
}


static void
copy_regular_file_fd(int fromFd, int toFd)
{
	char buffer[4096];
	ssize_t got;
	while ((got = read(fromFd, buffer, sizeof(buffer))) > 0) {
		if (write(toFd, buffer, (size_t)got) != got)
			break;
	}
	copy_attributes(fromFd, toFd);
}


static void
copy_file_if_missing(const char* from, const char* to)
{
	if (from == NULL || to == NULL)
		return;
	int fromFd = r5_admin_open_nofollow(from, NULL, O_RDONLY);
	if (fromFd < 0)
		return;
	struct stat st;
	if (fstat(fromFd, &st) != 0 || !S_ISREG(st.st_mode)) {
		close(fromFd);
		return;
	}
	// The machine file is in a folder of root's; O_EXCL keeps one that is
	// there.
	int toFd = open(to, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC,
		0644);
	if (toFd >= 0) {
		copy_regular_file_fd(fromFd, toFd);
		close(toFd);
	}
	close(fromFd);
}
// SPDX-SnippetEnd



static void
share_file(const char* path, mode_t mode, uid_t uid, gid_t gid)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// A link put here during a grant is not followed.
	int fd = r5_admin_open_nofollow(path, NULL, O_RDONLY);
	if (fd < 0)
		return;
	r5_admin_set_owner(fd, uid, gid, mode);
	close(fd);
	// SPDX-SnippetEnd
}


void
refresh_machine_settings_access()
{
	BString error;
	ensure_admin_group(error);
	gid_t gid = 0;
	if (!find_group(kAdminGroupName, &gid))
		gid = 0;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// Issue #4786: A Yes belongs only to the team that asked. Machine settings
	// folders stay root-owned (0755/0644) even while a grant is open; elevated
	// teams write through Login, print_server, or package_daemon, which verify
	// the kernel-named sender team.
	const uid_t owner = 0;
	const mode_t dirMode = 0755;
	const mode_t fileMode = 0644;
	// SPDX-SnippetEnd

	mkdir(kNetworkSettings, 0755);
	chmod_settings_tree(kNetworkSettings, dirMode, fileMode, owner, gid);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Accounts and privilege audit P10 (9 Dec 2026): the saved Wi-Fi
	// passwords are root's alone. net_server reads them; the Wi-Fi pages ask
	// net_server, which gives them to an administrator only.
	int networksFd = r5_admin_open_nofollow(kNetworkSettings,
		"wireless_networks", O_RDONLY);
	if (networksFd >= 0) {
		r5_admin_set_owner(networksFd, 0, 0, 0600);
		close(networksFd);
	}
	// SPDX-SnippetEnd

	mkdir(kMachinePrinters, 0755);
	chmod_settings_tree(kMachinePrinters, dirMode, fileMode, owner, gid);

	mkdir("/boot/system/settings/kernel", 0755);
	mkdir("/boot/system/settings/kernel/drivers", 0755);
	chown("/boot/system/settings/kernel", 0, gid);
	chown("/boot/system/settings/kernel/drivers", 0, gid);
	chmod("/boot/system/settings/kernel", 0755);
	chmod("/boot/system/settings/kernel/drivers", 0755);
	if (access(kSwapSettings, F_OK) != 0) {
		FILE* created = fopen(kSwapSettings, "w");
		if (created != NULL)
			fclose(created);
	}
	share_file(kSwapSettings, fileMode, owner, gid);

	share_file(kRepoSettings, fileMode, owner, gid);

	mkdir(kPackageRepos, 0755);
	chmod_settings_tree(kPackageRepos, dirMode, fileMode, owner, gid);

	// Repository cache directory so administrators can refresh package
	// repositories without being uid 0.
	static const char* kPackageRepoCache
		= "/boot/system/cache/package-repositories";
	mkdir(kPackageRepoCache, 0755);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// A cache, not a setting: HaikuDepot refreshes it when it starts.
	// Installing from it still needs a Yes (package_daemon).
	chmod_settings_tree(kPackageRepoCache, 0775, 0664, 0, gid);
	// SPDX-SnippetEnd

	// Keep /etc/shadow readable only by uid 0.
	chmod("/boot/system/settings/etc/shadow", 0600);

	write_grant_file();
}


static bool
sender_uid(BMessage* request, uid_t& uid)
{
	if (request == NULL || !sSenderVerified)
		return false;
	uid = sSenderUid;
	return true;
}


static bool
sender_may_edit(BMessage* request, const struct passwd* pwd)
{
	if (pwd == NULL)
		return false;
	if (sender_may_change(request))
		return true;
	uid_t uid = (uid_t)-1;
	return sender_uid(request, uid) && uid == pwd->pw_uid;
}


// Accounts and privilege audit P3 (9 Dec 2026). Login is uid 0 and the
// account folder is in the person's home, which the person can change: a
// link at any part of the path took root to another file (read the shadow
// file, overwrite and chown a system file). Every part is opened without
// following a link, files are made new with O_EXCL after the old name is
// removed, and owner and mode are set on the open descriptor.
static int
open_account_dir(const struct passwd* pwd, bool create)
{
	if (pwd == NULL || pwd->pw_dir == NULL || pwd->pw_dir[0] == '\0') {
		errno = B_BAD_VALUE;
		return -1;
	}
	static const char* const kParts[] = {
		"config",
		"config/settings",
		"config/settings/r5-account"
	};
	int fd = -1;
	for (size_t i = 0; i < sizeof(kParts) / sizeof(kParts[0]); i++) {
		if (fd >= 0)
			close(fd);
		fd = r5_admin_open_nofollow(pwd->pw_dir, kParts[i],
			O_RDONLY | O_DIRECTORY, create ? 0700 : 0);
		if (fd < 0)
			return -1;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// Review B (9 Dec 2026): also "config", which uid 0 makes when it is
		// missing.
		if (create) {
		// SPDX-SnippetEnd
			status_t status = r5_admin_set_owner(fd, pwd->pw_uid,
				pwd->pw_gid, i == 2 ? 0700 : (mode_t)-1);
			if (status != B_OK) {
				close(fd);
				errno = status;
				return -1;
			}
		}
	}
	return fd;
}


static status_t
write_owned_file(int dirFd, const char* name, const void* data, size_t size,
	uid_t uid, gid_t gid)
{
	if (unlinkat(dirFd, name, 0) != 0 && errno != ENOENT)
		return errno;
	int fd = openat(dirFd, name,
		O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
	if (fd < 0)
		return errno;
	const char* bytes = (const char*)data;
	size_t done = 0;
	while (done < size) {
		ssize_t wrote = write(fd, bytes + done, size - done);
		if (wrote < 0) {
			int error = errno;
			close(fd);
			return error;
		}
		done += wrote;
	}
	status_t status = r5_admin_set_owner(fd, uid, gid, 0600);
	close(fd);
	return status;
}


//! Opens \a name in the account folder for reading: a regular file of the
//! person with one name only (a hard link to a system file is refused).
static int
open_profile_file(int dirFd, const char* name, uid_t uid, struct stat& st)
{
	int fd = openat(dirFd, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK
		| O_CLOEXEC);
	if (fd < 0)
		return -1;
	if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_nlink != 1
		|| st.st_uid != uid) {
		close(fd);
		return -1;
	}
	return fd;
}


static void
read_profile_files(const struct passwd* pwd, BMessage& reply)
{
	if (pwd == NULL || pwd->pw_dir == NULL)
		return;
	int dirFd = open_account_dir(pwd, false);
	if (dirFd < 0)
		return;

	struct stat st;
	int fd = open_profile_file(dirFd, "email", pwd->pw_uid, st);
	if (fd >= 0) {
		char buffer[256];
		ssize_t got = read(fd, buffer, sizeof(buffer) - 1);
		close(fd);
		if (got > 0) {
			buffer[got] = '\0';
			size_t length = strcspn(buffer, "\r\n");
			buffer[length] = '\0';
			reply.AddString("email", buffer);
		}
	}

	fd = open_profile_file(dirFd, "picture", pwd->pw_uid, st);
	close(dirFd);
	if (fd < 0)
		return;
	if (st.st_size < 12 || st.st_size > 512 * 1024) {
		close(fd);
		return;
	}
	char* bytes = new char[st.st_size];
	ssize_t got = read(fd, bytes, st.st_size);
	close(fd);
	if (got == st.st_size)
		reply.AddData("picture", B_RAW_TYPE, bytes, got);
	delete[] bytes;
}


static status_t
rewrap_keystore_for_account(const BString& home, uid_t uid, gid_t gid,
	const BSecurityKit::BSecureBuffer& oldKek,
	const BSecurityKit::BSecureBuffer& newKek, const uint8 newSalt[16],
	const BSecurityKit::BPasswordHash::Parameters& newParams)
{
	static const char* kKeyStoreSig
		= "application/x-vnd.Haiku-keystore_server";
	team_id ksTeam = be_roster->TeamFor(kKeyStoreSig);
	team_info tInfo;
	app_info appInfo;
	if (ksTeam >= 0 && get_team_info(ksTeam, &tInfo) == B_OK
		&& tInfo.uid == uid && tInfo.uid != 0
		&& be_roster->GetRunningAppInfo(ksTeam, &appInfo) == B_OK) {
		BPath imgPath(&appInfo.ref);
		if (imgPath.InitCheck() == B_OK
			&& (strcmp(imgPath.Path(),
				"/boot/system/servers/keystore_server") == 0
			|| strcmp(imgPath.Path(),
				"/system/servers/keystore_server") == 0)) {
			BMessage rewrap(BPrivate::kMsgR5KeyStoreRewrap);
			rewrap.AddData(BPrivate::kR5KSFieldOldKek, B_RAW_TYPE,
				oldKek.Data(), oldKek.Size());
			rewrap.AddData(BPrivate::kR5KSFieldNewKek, B_RAW_TYPE,
				newKek.Data(), newKek.Size());
			rewrap.AddData(BPrivate::kR5KSFieldSalt, B_RAW_TYPE,
				newSalt, 16);
			rewrap.AddUInt32(BPrivate::kR5KSFieldMemKiB, newParams.memoryKiB);
			rewrap.AddUInt32(BPrivate::kR5KSFieldPasses, newParams.passes);
			rewrap.AddUInt32(BPrivate::kR5KSFieldLanes, newParams.lanes);

			BMessage ksReply;
			status_t sendStatus = r5_admin_send(BMessenger(NULL, ksTeam),
				&rewrap, &ksReply);
			BSecurityKit::BSecureBuffer::WipeMessageField(rewrap,
				BPrivate::kR5KSFieldOldKek);
			BSecurityKit::BSecureBuffer::WipeMessageField(rewrap,
				BPrivate::kR5KSFieldNewKek);
			rewrap.MakeEmpty();
			if (sendStatus == B_OK) {
				status_t ksStatus = ksReply.GetInt32(
					BPrivate::kR5KSFieldStatus, B_ERROR);
				if (ksStatus == B_OK)
					return B_OK;
			}
		}
	}

	return BPrivate::R5KeyStoreCrypto::RewrapAccountPasswordProtector(
		home.String(), uid, gid, oldKek, newKek, newSalt, newParams);
}


static status_t
update_profile(BMessage* request, BString& error)
{
	const char* name = NULL;
	request->FindString("name", &name);
	struct passwd* pwd = name != NULL ? getpwnam(name) : NULL;
	if (pwd == NULL || name == NULL || strcmp(pwd->pw_name, name) != 0
		|| !is_listed_account(pwd)) {
		error = B_TRANSLATE("That account was not found.");
		return ENOENT;
	}
	if (!sender_may_edit(request, pwd)) {
		error = B_TRANSLATE("Unlock this with an administrator password.");
		return B_PERMISSION_DENIED;
	}

	char account[64];
	snprintf(account, sizeof(account), "%s", pwd->pw_name);
	uid_t uid = pwd->pw_uid;
	gid_t gid = pwd->pw_gid;
	BString home(pwd->pw_dir != NULL ? pwd->pw_dir : "");
	bool self = false;
	uid_t sender = (uid_t)-1;
	if (sender_uid(request, sender))
		self = sender == uid;

	const char* real = NULL;
	if (request->FindString("real", &real) == B_OK && real != NULL) {
		if (!r5_admin_valid_real_name(real)) {
			error = strlen(real) > 80 ? B_TRANSLATE("That name is too long.")
				: B_TRANSLATE("The name cannot contain a colon or a new line.");
			return B_BAD_VALUE;
		}
		BPrivate::KMessage message(BPrivate::B_REG_UPDATE_USER);
		if (message.AddInt32("uid", uid) != B_OK
			|| message.AddString("real name", real) != B_OK)
			return B_NO_MEMORY;
		BPrivate::KMessage registrarReply;
		status_t status = BPrivate::send_authentication_request_to_registrar(
			message, registrarReply);
		if (status != B_OK) {
			error = B_TRANSLATE("The name could not be saved.");
			return status;
		}
	}

	const char* password = request->GetString("password", NULL);
	if (password != NULL && password[0] != '\0') {
		pwd = getpwnam(account);
		const char* current = request->GetString("current", "");
		if (self && !account_password_matches(pwd, current)) {
			error = B_TRANSLATE("That password is not right.");
			return B_PERMISSION_DENIED;
		}
		BString hash;
		if (make_password_hash(password, hash) != B_OK) {
			error = B_TRANSLATE("Could not encrypt the password.");
			return B_ERROR;
		}

		// For own password change, rewrap the key store protector BEFORE
		// updating /etc/shadow so a rewrap failure never leaves the sign-in
		// password out of sync with the key store.
		bool rewrapped = false;
		BPrivate::R5PasswordProtectorParams oldParams;
		BSecurityKit::BSecureBuffer oldKek;
		BSecurityKit::BSecureBuffer newKek;
		if (self && home.Length() > 0) {
			status_t protStatus = BPrivate::R5KeyStoreCrypto::
				ReadAccountPasswordProtectorParams(home.String(), uid,
					oldParams);
			if (protStatus == B_OK) {
				uint8 newSalt[16];
				BSecurityKit::BPasswordHash::Parameters newParams
					= BSecurityKit::BPasswordHash::DefaultParameters();
				status_t rewrapStatus = B_ERROR;
				if (BSecurityKit::BRandom::Fill(newSalt, sizeof(newSalt))
						== B_OK
					&& BSecurityKit::BPasswordHash::DeriveKey(current,
						strlen(current), oldParams.salt,
						sizeof(oldParams.salt), oldParams.kdf, oldKek,
						BSecurityKit::BSealedData::kKeySize) == B_OK
					&& BSecurityKit::BPasswordHash::DeriveKey(password,
						strlen(password), newSalt, sizeof(newSalt),
						newParams, newKek,
						BSecurityKit::BSealedData::kKeySize) == B_OK) {
					rewrapStatus = rewrap_keystore_for_account(home, uid, gid,
						oldKek, newKek, newSalt, newParams);
				}
				if (rewrapStatus != B_OK) {
					oldKek.Clear();
					newKek.Clear();
					syslog(LOG_ERR,
						"AccountAdmin: keystore rewrap failed: %s",
						strerror(rewrapStatus));
					error = B_TRANSLATE("Your password was not changed because the key "
						"store could not be updated.");
					return rewrapStatus;
				}
				rewrapped = true;
			}
		}

		if (set_shadow_password(account, hash.String()) != B_OK) {
			error = B_TRANSLATE("The password could not be saved.");
			if (rewrapped) {
				status_t rollback = rewrap_keystore_for_account(home, uid,
					gid, newKek, oldKek, oldParams.salt, oldParams.kdf);
				if (rollback != B_OK) {
					// The key store now opens with the new password, which
					// was not applied. At the next sign-in it is moved aside
					// and the "old password" question needs the new one.
					syslog(LOG_ERR, "AccountAdmin: keystore rollback after a "
						"failed password change failed: %s",
						strerror(rollback));
					error = B_TRANSLATE("The password could not be saved. If you are "
						"later asked for your old password for saved "
						"passwords, enter the new password you just typed.");
				}
			}
			oldKek.Clear();
			newKek.Clear();
			return B_ERROR;
		}
		oldKek.Clear();
		newKek.Clear();

		if (!self && home.Length() > 0) {
			// Administrator password reset: preserve existing keystore in the
			// next free .old / .old2 .. .old16 slot and create a new empty
			// encrypted keystore with the new password.
			status_t resetStatus = BPrivate::R5KeyStoreCrypto::
				ResetAccountKeyStore(home.String(), uid, gid, password);
			if (resetStatus != B_OK) {
				syslog(LOG_ERR,
					"AccountAdmin: ResetAccountKeyStore failed: %s",
					strerror(resetStatus));
			}
		}
	}

	pwd = getpwnam(account);
	if (pwd == NULL) {
		error = B_TRANSLATE("That account was not found.");
		return ENOENT;
	}
	home.SetTo(pwd->pw_dir != NULL ? pwd->pw_dir : "");
	uid = pwd->pw_uid;
	gid = pwd->pw_gid;

	const char* email = NULL;
	bool hasEmail = request->FindString("email", &email) == B_OK;
	const void* picture = NULL;
	ssize_t pictureSize = 0;
	bool hasPicture = request->FindData("picture", B_RAW_TYPE, &picture,
		&pictureSize) == B_OK;
	bool clearPicture = request->GetBool("clear_picture", false);
	if (!hasEmail && !hasPicture && !clearPicture)
		return B_OK;

	int dirFd = open_account_dir(pwd, true);
	if (dirFd < 0) {
		error = B_TRANSLATE("The account folder could not be updated.");
		return errno;
	}
	status_t status = B_OK;
	if (hasEmail) {
		if (email == NULL)
			email = "";
		if (strlen(email) > 200 || strchr(email, '\n') != NULL) {
			close(dirFd);
			error = B_TRANSLATE("That email address cannot be saved.");
			return B_BAD_VALUE;
		}
		status = write_owned_file(dirFd, "email", email, strlen(email),
			uid, gid);
		if (status != B_OK) {
			close(dirFd);
			error = B_TRANSLATE("The email address could not be saved.");
			return status;
		}
	}
	if (clearPicture)
		unlinkat(dirFd, "picture", 0);
	else if (hasPicture) {
		if (pictureSize < 12 || pictureSize > 512 * 1024) {
			close(dirFd);
			error = B_TRANSLATE("That picture is too large.");
			return B_BAD_VALUE;
		}
		status = write_owned_file(dirFd, "picture", picture, pictureSize,
			uid, gid);
		if (status != B_OK) {
			close(dirFd);
			error = B_TRANSLATE("The picture could not be saved.");
			return status;
		}
	}
	close(dirFd);
	return B_OK;
}


// Users and Accounts in Settings reads the accounts here: Login runs as
// uid 0, so it can read the shadow entry that says whether an account is
// disabled, which the signed-in account cannot.
static void
list_accounts(BMessage* request, BMessage& reply)
{
	bool all = sender_may_change(request);
	uid_t self = (uid_t)-1;
	bool known = sender_uid(request, self);
	setpwent();
	for (;;) {
		struct passwd* pwd = getpwent();
		if (pwd == NULL)
			break;
		if (!is_listed_account(pwd))
			continue;
		if (!all && (!known || pwd->pw_uid != self))
			continue;
		reply.AddString("name", pwd->pw_name);
		reply.AddString("real", pwd->pw_gecos != NULL ? pwd->pw_gecos : "");
		reply.AddString("home", pwd->pw_dir != NULL ? pwd->pw_dir : "");
		reply.AddInt32("uid", (int32)pwd->pw_uid);
		reply.AddBool("admin", is_admin_user(pwd));
		reply.AddBool("disabled", is_disabled_user(pwd->pw_name));
	}
	endpwent();
	if (all)
		reply.AddInt32("admins", admin_count());
}


static status_t
set_account_type(const char* name, bool admin, BString& error)
{
	struct passwd* pwd = name != NULL ? getpwnam(name) : NULL;
	if (pwd == NULL || strcmp(pwd->pw_name, name) != 0
		|| !is_listed_account(pwd)) {
		error = B_TRANSLATE("That account was not found.");
		return ENOENT;
	}
	char account[64];
	snprintf(account, sizeof(account), "%s", pwd->pw_name);
	bool wasAdmin = is_admin_user(pwd);
	BString detail;
	if (admin) {
		if (wasAdmin)
			return B_OK;
		if (add_to_group(kAdminGroupName, account, detail) != B_OK) {
			ensure_admin_group(detail);
			if (add_to_group(kAdminGroupName, account, detail) != B_OK) {
				error = B_TRANSLATE("The account could not become an administrator.");
				return B_ERROR;
			}
		}
		return B_OK;
	}

	if (!wasAdmin)
		return B_OK;
	if (pwd->pw_uid == 0 || pwd->pw_gid == 0) {
		error = B_TRANSLATE("This account is an administrator through its system group.");
		return B_NOT_ALLOWED;
	}
	if (!is_disabled_user(account) && admin_count() <= 1) {
		error = B_TRANSLATE("The last administrator cannot become a standard account.");
		return B_NOT_ALLOWED;
	}
	if (remove_from_group(kAdminGroupName, account, detail) != B_OK
		|| remove_from_group("wheel", account, detail) != B_OK) {
		error = B_TRANSLATE("The account type could not be changed.");
		return B_ERROR;
	}
	pwd = getpwnam(account);
	if (pwd != NULL && is_admin_user(pwd)) {
		error = B_TRANSLATE("The account type could not be changed.");
		return B_ERROR;
	}
	return B_OK;
}


static void
deny_locked(BMessage& reply)
{
	reply.AddString("text", B_TRANSLATE("Unlock this with an administrator password."));
	reply.AddInt32("error", B_PERMISSION_DENIED);
}


/*!	The clock belongs to the computer. At start, launch_daemon's
	InitRealTimeClockJob sets the time zone and whether the hardware clock
	keeps GMT from "Time settings" and "RTC_time_settings" in uid 0's own
	settings, root's home since the home layout of 9 Dec 2026. The Time
	preference writes those files in the home of whoever changed them, so
	Login, which makes the change, keeps uid 0's copy too. Called after the
	kernel took the new value.
*/
static void
save_machine_clock(const BMessage* request)
{
	BPath path;
	if (find_directory(B_USER_SETTINGS_DIRECTORY, &path, true) != B_OK)
		return;

	status_t status;
	if (request->what == kMsgAdminSetTimezone) {
		const char* name = NULL;
		if (request->FindString("name", &name) != B_OK || name == NULL
			|| name[0] == '\0' || path.Append("Time settings") != B_OK) {
			return;
		}
		// The other fields of uid 0's file stay.
		BMessage settings;
		BFile old(path.Path(), B_READ_ONLY);
		if (old.InitCheck() != B_OK || settings.Unflatten(&old) != B_OK)
			settings.MakeEmpty();
		settings.RemoveName("timezone");
		settings.AddString("timezone", name);
		BMallocIO data;
		status = settings.Flatten(&data);
		if (status == B_OK) {
			status = r5_admin_replace_file(path.Path(), data.Buffer(),
				data.BufferLength(), 0644);
		}
	} else if (request->what == kMsgAdminSetClockGmt) {
		if (path.Append("RTC_time_settings") != B_OK)
			return;
		const char* text = request->GetBool("gmt", false) ? "gmt" : "local";
		status = r5_admin_replace_file(path.Path(), text, strlen(text),
			0644);
	} else
		return;

	if (status != B_OK) {
		syslog(LOG_WARNING, "Login: could not keep the clock setting for "
			"the next start: %s", strerror(status));
	}
}


static status_t
handle_admin_message_fields(BMessage* request, BMessage& reply)
{
	reply.MakeEmpty();
	if (request == NULL)
		return B_BAD_VALUE;
	if (geteuid() != 0) {
		reply.AddString("text", B_TRANSLATE("Account changes require the sign-in helper."));
		reply.AddInt32("error", B_PERMISSION_DENIED);
		return B_PERMISSION_DENIED;
	}

	team_id sender = sender_team(request);
	// On the normal messenger only the query: everything else comes
	// through Login's admin port (libr5admin.so), where the kernel names
	// the sender.
	if (!sSenderVerified && request->what != kMsgAdminQuery) {
		reply.AddString("text", "This request must come through "
			"r5_admin_send().");

		reply.AddInt32("error", B_NOT_ALLOWED);
		return B_NOT_ALLOWED;
	}
	BString error;
	status_t status = B_OK;
	switch (request->what) {
		case kMsgAdminQuery:
		{
			bool admin = sender_is_admin(request);
			reply.AddBool("admin", admin);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			// SPDX-License-Identifier: MIT
			// The administrator prompt: unlocked only for uid 0 or with a
			// Yes, also for an administrator.
			reply.AddBool("unlocked", sender_is_root(request)
				|| team_has_grant(sender));
			// SPDX-SnippetEnd
			reply.AddInt32("error", B_OK);
			refresh_machine_settings_access();
			return B_OK;
		}
		case kMsgAdminUnlock:
		{
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// Accounts and privilege audit P16 (9 Dec 2026): this takes an
			// administrator's password without a window, so any program
			// could try passwords in the background. Only a program of the
			// person whose desktop is shown may ask (not the guest, not a
			// hidden desktop, not behind the lock), and after wrong
			// passwords it waits: 1, 2, 4 ... up to 300 seconds.
			uid_t uid = (uid_t)-1;
			BString shown;
			struct passwd* shownPwd = NULL;
			if (!sender_is_root(request)) {
				if (!sender_uid(request, uid) || signed_in_name(shown) != B_OK
					|| (shownPwd = getpwnam(shown.String())) == NULL
					|| shownPwd->pw_uid != uid
					|| r5_admin_is_system_guest(uid)) {
					status = B_NOT_ALLOWED;
					error = B_TRANSLATE("That account cannot unlock settings.");
					break;
				}
			}
			static int32 sUnlockFailures = 0;
			static bigtime_t sUnlockNotBefore = 0;
			if (system_time() < sUnlockNotBefore) {
				status = B_BUSY;
				error = B_TRANSLATE("Too many wrong passwords. Wait a moment "
					"and try again.");
				syslog(LOG_AUTH | LOG_WARNING, "Login: unlock refused for "
					"uid %d, waiting after wrong passwords", (int)uid);
				break;
			}
			// SPDX-SnippetEnd
			const char* name = NULL;
			request->FindString("name", &name);
			const char* password = request->GetString("password", "");
			status = admin_check_password(name, password, error);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			if (status == B_PERMISSION_DENIED) {
				if (sUnlockFailures < 30)
					sUnlockFailures++;
				bigtime_t wait = (bigtime_t)1000000 << min_c(sUnlockFailures - 1,
					9);
				if (wait > 300000000LL)
					wait = 300000000LL;
				sUnlockNotBefore = system_time() + wait;
				syslog(LOG_AUTH | LOG_WARNING, "Login: wrong administrator "
					"password from uid %d (%" B_PRId32 " in a row)", (int)uid,
					sUnlockFailures);
			} else if (status == B_OK) {
				sUnlockFailures = 0;
				sUnlockNotBefore = 0;
			}
			// SPDX-SnippetEnd
			if (status == B_OK) {
				remember_grant(sender);
				refresh_machine_settings_access();
				reply.AddBool("unlocked", true);
				reply.AddInt32("error", B_OK);
				return B_OK;
			}
			break;
		}
		case kMsgAdminRelock:
			forget_grant(sender);
			refresh_machine_settings_access();
			reply.AddBool("unlocked", sender_is_root(request));
			reply.AddInt32("error", B_OK);
			return B_OK;

		case kMsgAdminGetProfile:
		{
			const char* name = NULL;
			request->FindString("name", &name);
			struct passwd* pwd = name != NULL ? getpwnam(name) : NULL;
			if (pwd == NULL || !is_listed_account(pwd)
				|| !sender_may_edit(request, pwd)) {
				reply.AddString("text", B_TRANSLATE("That account was not found."));
				reply.AddInt32("error", B_PERMISSION_DENIED);
				return B_PERMISSION_DENIED;
			}
			read_profile_files(pwd, reply);
			reply.AddInt32("error", B_OK);
			return B_OK;
		}
		case kMsgAdminListAccounts:
			list_accounts(request, reply);
			reply.AddInt32("error", B_OK);
			return B_OK;
		case kMsgAdminGetGuestEnabled:
			reply.AddBool("enabled", is_guest_enabled());
			reply.AddInt32("error", B_OK);
			return B_OK;
		case kMsgAdminSetProfile:
			status = update_profile(request, error);
			if (status != B_OK) {
				if (error.Length() > 0)
					reply.AddString("text", error.String());
				reply.AddInt32("error", status);
			} else
				reply.AddInt32("error", B_OK);
			return status;

		case kMsgAdminSetClock:
		case kMsgAdminSetTimezone:
		case kMsgAdminSetClockGmt:
			if (!sender_may_change(request)) {
				deny_locked(reply);
				return B_PERMISSION_DENIED;
			}
			if (request->what == kMsgAdminSetClock) {
				int64 seconds = 0;
				if (request->FindInt64("seconds", &seconds) != B_OK)
					status = B_BAD_VALUE;
				else {
					status = _kern_set_real_time_clock(
						(bigtime_t)seconds * 1000000);
				}
			} else if (request->what == kMsgAdminSetTimezone) {
				int32 offset = 0;
				const char* name = NULL;
				request->FindInt32("offset", &offset);
				request->FindString("name", &name);
				if (name == NULL)
					name = "";
				status = _kern_set_timezone(offset, name, strlen(name));
			} else {
				status = _kern_set_real_time_clock_is_gmt(
					request->GetBool("gmt", false));
			}
			if (status != B_OK)
				error = B_TRANSLATE("The clock could not be changed.");
			else
				save_machine_clock(request);
			break;

		default:
			break;
	}

	if (request->what == kMsgAdminUnlock) {
		if (error.Length() > 0)
			reply.AddString("text", error.String());
		reply.AddInt32("error", status);
		return status;
	}
	if (request->what == kMsgAdminSetClock || request->what == kMsgAdminSetTimezone
		|| request->what == kMsgAdminSetClockGmt) {
		if (status != B_OK) {
			if (error.Length() > 0)
				reply.AddString("text", error.String());
			reply.AddInt32("error", status);
		} else
			reply.AddInt32("error", B_OK);
		return status;
	}

	if (!sender_may_change(request)) {
		deny_locked(reply);
		return B_PERMISSION_DENIED;
	}

	status = B_BAD_VALUE;
	switch (request->what) {
		case kMsgAdminAdd:
		{
			const char* name = NULL;
			request->FindString("name", &name);
			status = create_account(name, request->GetString("real"),
				request->GetString("password"),
				request->GetBool("admin", false), error);
			break;
		}
		case kMsgAdminDelete:
		{
			const char* name = NULL;
			request->FindString("name", &name);
			status = delete_account(name, request->GetBool("delete_files",
				false), error);
			break;
		}
		case kMsgAdminSetDisabled:
		{
			const char* name = NULL;
			request->FindString("name", &name);
			status = set_disabled(name, request->GetBool("disable", true),
				error);
			break;
		}
		case kMsgAdminSetAccountType:
		{
			const char* name = NULL;
			request->FindString("name", &name);
			status = set_account_type(name, request->GetBool("admin", false),
				error);
			break;
		}
		case kMsgAdminSetGuestEnabled:
		{
			status = set_guest_enabled(request->GetBool("enabled", false),
				error);
			break;
		}
		case kMsgAdminWriteMachineFile:
		{
			// Issue #4786: allowlisted machine settings writes for an
			// elevated team only (sender_may_change() already checked above).
			const char* target = request->GetString("target", NULL);
			if (target == NULL || target[0] == '\0') {
				status = B_BAD_VALUE;
				break;
			}
			BString fullPath;
			bool allowRemove = false;
			bool hostName = false;
			bool networkTime = false;
			if (strcmp(target, "network/interfaces") == 0
				|| strcmp(target, "network/wireless_networks") == 0
				|| strcmp(target, "network/services") == 0
				// DNS of Settings, Connections (4 Dec 2026)
				|| strcmp(target, "network/resolv.conf") == 0
				// Let other devices find this computer (Settings,
				// Discovery; reuse audit A4, 9 Dec 2026)
				|| strcmp(target, "network/discovery") == 0) {
				mkdir(kNetworkSettings, 0755);
				fullPath.SetToFormat("/boot/system/settings/%s", target);
			} else if (strcmp(target, "Repositories_settings") == 0) {
				fullPath.SetTo(kRepoSettings);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			} else if (strcmp(target, "networktime settings") == 0) {
				// The network time of Time (issue #5196, 10 Dec 2026): the
				// system job update-time reads it as uid 0. Only a flattened
				// message is written.
				fullPath.SetTo("/boot/system/settings/networktime settings");
				networkTime = true;
			// SPDX-SnippetEnd
			} else if (strcmp(target, "network/hostname") == 0) {
				// The computer's name (Settings, Information and Discovery,
				// 9 Dec 2026): sethostname() writes this file, which is
				// root's since #4786. Only a valid name is written.
				mkdir(kNetworkSettings, 0755);
				fullPath.SetTo("/boot/system/settings/network/hostname");
				hostName = true;
			} else if (strncmp(target, "package-repositories/", 21) == 0) {
				const char* leaf = target + 21;
				if (leaf[0] == '\0' || strlen(leaf) >= B_FILE_NAME_LENGTH
					|| strchr(leaf, '/') != NULL
					|| strcmp(leaf, ".") == 0 || strcmp(leaf, "..") == 0) {
					status = B_BAD_VALUE;
					break;
				}
				mkdir(kPackageRepos, 0755);
				fullPath.SetToFormat("%s/%s", kPackageRepos, leaf);
				allowRemove = true;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			} else if (strncmp(target, "kernel/drivers/", 15) == 0) {
				// Home layout (9 Dec 2026): driver settings are the
				// computer's. The stick tools of the test rounds
				// (boot-next, iommu-next, wifi-next through r5-machine-file)
				// write whole files, only these.
				static const char* const kStickFiles[] = {
					"radeon_hd", "radeon_hd_display_core_once", "kernel",
					"mt7922wifi", "cs35l41", "intel_extreme", NULL
				};
				const char* leaf = target + 15;
				bool known = false;
				for (int32 i = 0; kStickFiles[i] != NULL; i++) {
					if (strcmp(leaf, kStickFiles[i]) == 0)
						known = true;
				}
				if (!known) {
					status = B_NOT_ALLOWED;
					break;
				}
				mkdir("/boot/system/settings/kernel", 0755);
				mkdir("/boot/system/settings/kernel/drivers", 0755);
				fullPath.SetToFormat("/boot/system/settings/%s", target);
				allowRemove = true;
			// SPDX-SnippetEnd
			} else {
				status = B_NOT_ALLOWED;
				break;
			}

			if (request->GetBool("remove", false)) {
				if (!allowRemove) {
					status = B_NOT_ALLOWED;
					break;
				}
				if (unlink(fullPath.String()) != 0 && errno != ENOENT)
					status = errno;
				else
					status = B_OK;
				break;
			}

			const void* data = NULL;
			ssize_t size = 0;
			if (request->FindData("data", B_RAW_TYPE, &data, &size) != B_OK
				|| size < 0 || size > 56 * 1024
				|| (size > 0 && data == NULL)) {
				status = B_BAD_VALUE;
				break;
			}
			if (hostName && !valid_host_name_file((const char*)data, size)) {
				status = B_BAD_VALUE;
				break;
			}
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			if (networkTime) {
				BMemoryIO input(data, (size_t)size);
				BMessage settings;
				if (size == 0 || settings.Unflatten(&input) != B_OK) {
					status = B_BAD_VALUE;
					break;
				}
			}
			// SPDX-SnippetEnd

			// root's own file, 0644, written beside it and renamed
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// The saved Wi-Fi passwords: 0600 (audit P10).
			mode_t mode = strcmp(target, "network/wireless_networks") == 0
				? 0600 : 0644;
			// SPDX-SnippetEnd
			status = r5_admin_replace_file(fullPath.String(), data,
				(size_t)size, mode, 0, 0);
			break;
		}
		default:
			error = B_TRANSLATE("Unknown account request.");
			status = B_BAD_VALUE;
			break;
	}

	if (status != B_OK && error.Length() > 0)
		reply.AddString("text", error.String());
	reply.AddInt32("error", status == B_OK ? B_OK : status);
	return status;
}


/*!	#4702: the passwords of an admin request (create, change, unlock) are
	wiped as soon as it is handled, on every path; the message itself lives
	on in Login (uid 0) until its sender's reply is sent and it is freed.
*/
status_t
handle_admin_message(BMessage* request, BMessage& reply)
{
	status_t status = handle_admin_message_fields(request, reply);
	if (request != NULL) {
		BSecurityKit::BSecureBuffer::WipeMessageField(*request, "password");
		BSecurityKit::BSecureBuffer::WipeMessageField(*request, "current");
	}
	return status;
}


bool
admin_sender_may_change(BMessage* request)
{
	return sender_may_change(request);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// The administrator prompt (2 Dec 2026).


status_t
admin_check_password(const char* name, const char* password, BString& error)
{
	error.Truncate(0);
	struct passwd* pwd = name != NULL ? getpwnam(name) : NULL;
	status_t status;
	if (pwd == NULL || name == NULL || strcmp(pwd->pw_name, name) != 0)
		status = ENOENT;
	else if (!is_listed_account(pwd) || !is_admin_user(pwd))
		status = B_NOT_ALLOWED;
	else if (is_disabled_user(name))
		status = B_NOT_ALLOWED;
	else if (!account_password_matches(pwd, password != NULL ? password : ""))
		status = B_PERMISSION_DENIED;
	else
		return B_OK;

	if (status == B_PERMISSION_DENIED)
		error = B_TRANSLATE("That password is not right.");
	else if (status == ENOENT)
		error = B_TRANSLATE("That account was not found.");
	else
		error = B_TRANSLATE("That account cannot unlock settings.");
	return status;
}


void
admin_grant_team(team_id team)
{
	if (team <= 0)
		return;
	remember_grant(team);
	refresh_machine_settings_access();
}


bool
admin_team_has_grant(team_id team)
{
	return team_has_grant(team);
}


void
admin_forget_ended_grants()
{
	if (forget_expired_grants())
		refresh_machine_settings_access();
	else if (renew_grants())
		write_grant_file();
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*	Home layout (owner, 9 Dec 2026). /boot/home is a system folder owned by
	root, like /home on other systems. Every person, the administrators too,
	has /boot/home/users/<name>, and root has /boot/system/var/root. A disk
	from before has its administrator in /boot/home itself; the first
	sign-in on the new build moves those files (move_first_home()).

	Every step can be cut off by a power loss and is safe to repeat. The
	files go into users/.<name>.r5-moving one entry at a time with
	renameat(): one BFS transaction each, so an entry is either still in
	/boot/home or already moved, never both or neither; attributes, links
	and node references (Tracker, queries) stay as they were. The marker
	/boot/system/settings/r5-home-layout says how far it got: "moving",
	"moved" (the folder is users/<name>, the account still says /boot/home)
	or "done".
*/
static const char* kHomeLayoutMarkerPath
	= "/boot/system/settings/r5-home-layout";
static const char* kRootHomePath = "/boot/system/var/root";
static const char* kOldConfigSettings = "/boot/home/config/settings";
static const char* kOldHomePackages = "/boot/home/config/packages";
static const char* kSystemPackagesPath = "/boot/system/packages";

// What the Sign in screen uses before anyone signs in: root's own copy.
static const char* const kSignInSettings[] = {
	"Locale settings", "Key_map", "Keyboard_settings", "Mouse_settings",
	NULL
};
// The clock's time zone and whether the hardware clock keeps GMT, which
// launch_daemon's InitRealTimeClockJob reads from root's settings at start
// (review B follow-up): without them a moved disk started in GMT with a UTC
// hardware clock. Root gets its own copy and the person keeps theirs, like
// kSignInSettings, but a new home is not seeded with them.
static const char* const kClockSettings[] = {
	"Time settings", "RTC_time_settings",
	NULL
};


enum home_layout_phase {
	kHomeLayoutUnknown,
	kHomeLayoutMoving,
	kHomeLayoutMoved,
	kHomeLayoutDone
};


static bool
valid_home_name(const char* name)
{
	if (name == NULL || name[0] == '\0' || name[0] == '.')
		return false;
	size_t length = strlen(name);
	if (length >= 64)
		return false;
	for (size_t i = 0; i < length; i++) {
		char c = name[i];
		if (c == '/' || c == ':' || c == ' ' || (unsigned char)c < 0x20)
			return false;
	}
	return true;
}


static home_layout_phase
read_home_layout_marker(BString& name, uid_t& uid, gid_t& gid)
{
	int fd = open(kHomeLayoutMarkerPath, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
	if (fd < 0)
		return kHomeLayoutUnknown;
	char line[160];
	ssize_t length = -1;
	struct stat st;
	if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_uid == 0
		&& (st.st_mode & (S_IWGRP | S_IWOTH)) == 0)
		length = read(fd, line, sizeof(line) - 1);
	close(fd);
	if (length <= 0)
		return kHomeLayoutUnknown;
	line[length] = '\0';
	if (strncmp(line, "done", 4) == 0)
		return kHomeLayoutDone;

	char state[16];
	char who[64];
	long userID = -1;
	long groupID = -1;
	if (sscanf(line, "%15s %63s %ld %ld", state, who, &userID, &groupID) != 4
		|| userID < (long)kMinPersonUid || groupID < 0
		|| !valid_home_name(who))
		return kHomeLayoutUnknown;
	name = who;
	uid = (uid_t)userID;
	gid = (gid_t)groupID;
	if (strcmp(state, "moving") == 0)
		return kHomeLayoutMoving;
	if (strcmp(state, "moved") == 0)
		return kHomeLayoutMoved;
	return kHomeLayoutUnknown;
}


static status_t
write_home_layout_marker(const char* state, const char* name, uid_t uid,
	gid_t gid)
{
	BString line(state);
	if (name != NULL)
		line << ' ' << name << ' ' << (int32)uid << ' ' << (int32)gid;
	line << '\n';
	return r5_admin_replace_file(kHomeLayoutMarkerPath, line.String(),
		(size_t)line.Length(), 0644, 0, 0);
}


/*!	Root gets its own copy of what the Sign in screen uses. Only plain
	files, opened without following a link. The old home's driver settings
	are not copied (#5165): R5 was not released with the old layout, so no
	disk that is updated still has them.
*/
static void
copy_old_home_settings()
{
	mkdir("/boot/system/var", 0755);
	mkdir(kRootHomePath, 0700);
	BString rootSettings(kRootHomePath);
	rootSettings << "/config";
	mkdir(rootSettings.String(), 0755);
	rootSettings << "/settings";
	mkdir(rootSettings.String(), 0755);
	for (int32 i = 0; kSignInSettings[i] != NULL; i++) {
		BString from(kOldConfigSettings);
		from << '/' << kSignInSettings[i];
		BString to(rootSettings);
		to << '/' << kSignInSettings[i];
		copy_file_if_missing(from.String(), to.String());
	}
	// The clock, when root has none (review B follow-up).
	for (int32 i = 0; kClockSettings[i] != NULL; i++) {
		BString from(kOldConfigSettings);
		from << '/' << kClockSettings[i];
		BString to(rootSettings);
		to << '/' << kClockSettings[i];
		copy_file_if_missing(from.String(), to.String());
	}
}


/*!	No home packages any more (owner, 9 Dec 2026). A valid package file in
	the old home packages folder is moved to /boot/system/packages, so it is
	installed for the whole computer; package_daemon sees it there. A file
	with the same name in the system is left where it is. Each one is
	logged by name.
*/
static void
move_old_home_packages()
{
	int dirFd = r5_admin_open_nofollow(kOldHomePackages, NULL,
		O_RDONLY | O_DIRECTORY);
	if (dirFd < 0)
		return;
	int listFd = dup(dirFd);
	DIR* dir = listFd >= 0 ? fdopendir(listFd) : NULL;
	if (dir == NULL && listFd >= 0)
		close(listFd);
	while (dir != NULL) {
		struct dirent* entry = readdir(dir);
		if (entry == NULL)
			break;
		const char* name = entry->d_name;
		size_t length = strlen(name);
		if (name[0] == '.' || length <= 5
			|| strcmp(name + length - 5, ".hpkg") != 0)
			continue;

		int fromFd = openat(dirFd, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK
			| O_CLOEXEC);
		if (fromFd < 0)
			continue;
		struct stat st;
		char magic[4];
		if (fstat(fromFd, &st) != 0 || !S_ISREG(st.st_mode)
			|| read(fromFd, magic, sizeof(magic)) != (ssize_t)sizeof(magic)
			|| memcmp(magic, "hpkg", 4) != 0
			|| lseek(fromFd, 0, SEEK_SET) != 0) {
			syslog(LOG_WARNING, "Login: home package %s is not a package "
				"file; left in the home", name);
			close(fromFd);
			continue;
		}

		BString target(kSystemPackagesPath);
		target << '/' << name;
		if (access(target.String(), F_OK) == 0) {
			syslog(LOG_WARNING, "Login: home package %s is also in %s; left "
				"in the home", name, kSystemPackagesPath);
			close(fromFd);
			continue;
		}
		BString temporary(kSystemPackagesPath);
		temporary << "/." << name << ".r5-move";
		unlink(temporary.String());
		int toFd = open(temporary.String(), O_WRONLY | O_CREAT | O_EXCL
			| O_NOFOLLOW | O_CLOEXEC, 0644);
		if (toFd < 0) {
			syslog(LOG_ERR, "Login: home package %s not moved: %s", name,
				strerror(errno));
			close(fromFd);
			continue;
		}
		copy_regular_file_fd(fromFd, toFd);
		struct stat written;
		bool complete = fstat(toFd, &written) == 0
			&& written.st_size == st.st_size && fsync(toFd) == 0;
		close(toFd);
		close(fromFd);
		if (!complete || rename(temporary.String(), target.String()) != 0) {
			syslog(LOG_ERR, "Login: home package %s not moved", name);
			unlink(temporary.String());
			continue;
		}
		unlinkat(dirFd, name, 0);
		syslog(LOG_NOTICE, "Login: home package %s moved to %s; it is now "
			"installed for everyone", name, kSystemPackagesPath);
	}
	if (dir != NULL)
		closedir(dir);
	close(dirFd);
}


static bool
is_old_home_link(const char* target)
{
	if (strcmp(target, kHome) == 0)
		return true;
	if (strncmp(target, "/boot/home/", 11) != 0)
		return false;
	const char* rest = target + 11;
	if (strcmp(rest, "users") == 0 || strncmp(rest, "users/", 6) == 0
		|| strcmp(rest, "Shared") == 0 || strncmp(rest, "Shared/", 7) == 0)
		return false;
	return true;
}


/*!	10 Dec 2026: the shared folder moved to kSharedFolderPath, and its old
	place is not a link (no compatibility links in /boot/home, owner, 9 and
	10 Dec 2026). True for a link target that is the old folder or in it;
	\a newTarget is then the same place in the new one.
*/
static bool
new_shared_link_target(const char* target, BString& newTarget)
{
	size_t length = strlen(kOldSharedFolderPath);
	if (strncmp(target, kOldSharedFolderPath, length) != 0
		|| (target[length] != '\0' && target[length] != '/'))
		return false;
	newTarget = kSharedFolderPath;
	newTarget << (target + length);
	return true;
}


/*!	An absolute link that pointed into /boot/home (the Desktop's Home link,
	Deskbar menu entries, the person's own links) points into the new home.
	Nothing is followed; only links on the home's volume are changed.
*/
static void
relink_old_home_links(int dirFd, const char* newHome, dev_t device,
	uid_t uid, gid_t gid, int32 depth)
{
	int listFd = dup(dirFd);
	DIR* dir = listFd >= 0 ? fdopendir(listFd) : NULL;
	if (dir == NULL) {
		if (listFd >= 0)
			close(listFd);
		return;
	}
	while (struct dirent* entry = readdir(dir)) {
		if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
			continue;
		struct stat st;
		if (fstatat(dirFd, entry->d_name, &st, AT_SYMLINK_NOFOLLOW) != 0
			|| st.st_dev != device)
			continue;
		if (S_ISLNK(st.st_mode)) {
			char target[PATH_MAX];
			ssize_t length = readlinkat(dirFd, entry->d_name, target,
				sizeof(target) - 1);
			if (length <= 0)
				continue;
			target[length] = '\0';
			BString newTarget;
			if (!new_shared_link_target(target, newTarget)) {
				if (!is_old_home_link(target))
					continue;
				newTarget = newHome;
				newTarget << (target + strlen(kHome));
			}
			// The new link gets the person as its owner here (lead review
			// of #5219), also when no own_tree() walk follows.
			if (unlinkat(dirFd, entry->d_name, 0) == 0
				&& symlinkat(newTarget.String(), dirFd, entry->d_name) == 0)
				fchownat(dirFd, entry->d_name, uid, gid, AT_SYMLINK_NOFOLLOW);
		} else if (S_ISDIR(st.st_mode) && depth < 64) {
			int childFd = openat(dirFd, entry->d_name, O_RDONLY | O_DIRECTORY
				| O_NOFOLLOW | O_CLOEXEC);
			if (childFd >= 0) {
				relink_old_home_links(childFd, newHome, device, uid, gid,
					depth + 1);
				close(childFd);
			}
		}
	}
	closedir(dir);
}


// What only root uses, even when the old walk gave it to the person:
// mount_server's list of everyone's network shares.
static const char* const kRootOnlySettings[] = {
	"network_shares",
	NULL
};


static bool
is_listed_name(const char* name, const char* const* list)
{
	for (int32 i = 0; list[i] != NULL; i++) {
		if (strcmp(name, list[i]) == 0)
			return true;
	}
	return false;
}


//!	Renames \a name to root's folder; a name already there is kept, and
//!	this one gets ".old-<n>".
static bool
move_to_root_settings(int fromFd, const char* name, int toFd,
	BString& target)
{
	target = name;
	struct stat st;
	for (int32 i = 1; fstatat(toFd, target.String(), &st,
			AT_SYMLINK_NOFOLLOW) == 0; i++) {
		if (i >= 100)
			return false;
		target.SetToFormat("%s.old-%" B_PRId32, name, i);
	}
	if (renameat(fromFd, name, toFd, target.String()) != 0) {
		syslog(LOG_ERR, "Login: root's settings %s not moved: %s", name,
			strerror(errno));
		return false;
	}
	syslog(LOG_NOTICE, "Login: settings %s are root's; now %s/config/"
		"settings/%s", name, kRootHomePath, target.String());
	return true;
}


/*!	Review B (9 Dec 2026). Before the layout change uid 0 services kept
	their settings in /boot/home/config/settings, mount_server the shares
	of every person. What uid 0 wrote there goes to the same place in
	root's settings before own_tree() gives the home to its person, so the
	person never gets a file of root's. The Sign in files and the clock
	files stay with the person: root already has its own copy
	(copy_old_home_settings()).
	Only when the old walk gave the home to the person (\a walkDone) does
	uid 0 tell root's files apart; otherwise every file has uid 0, and
	only kRootOnlySettings move. Nothing is followed and no other volume
	is entered.
*/
static void
move_root_settings(int fromFd, int toFd, dev_t device, bool walkDone,
	int32 depth)
{
	int listFd = dup(fromFd);
	DIR* dir = listFd >= 0 ? fdopendir(listFd) : NULL;
	if (dir == NULL) {
		if (listFd >= 0)
			close(listFd);
		return;
	}
	while (struct dirent* entry = readdir(dir)) {
		const char* name = entry->d_name;
		if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0
			|| (depth == 0 && (is_listed_name(name, kSignInSettings)
				|| is_listed_name(name, kClockSettings))))
			continue;
		struct stat st;
		if (fstatat(fromFd, name, &st, AT_SYMLINK_NOFOLLOW) != 0
			|| st.st_dev != device)
			continue;
		if (depth == 0 && is_listed_name(name, kRootOnlySettings)) {
			BString target;
			if (S_ISREG(st.st_mode) && move_to_root_settings(fromFd, name,
					toFd, target)) {
				int fd = openat(toFd, target.String(), O_RDONLY | O_NOFOLLOW
					| O_NONBLOCK | O_CLOEXEC);
				if (fd >= 0) {
					r5_admin_set_owner(fd, 0, 0, 0600);
					close(fd);
				}
			}
			continue;
		}
		if (!walkDone)
			continue;
		if (st.st_uid == 0) {
			BString target;
			move_to_root_settings(fromFd, name, toFd, target);
			continue;
		}
		if (!S_ISDIR(st.st_mode) || depth >= 16)
			continue;

		// A folder of the person can hold a file of root's.
		int childFd = openat(fromFd, name, O_RDONLY | O_DIRECTORY
			| O_NOFOLLOW | O_CLOEXEC);
		if (childFd < 0)
			continue;
		bool made = mkdirat(toFd, name, 0755) == 0;
		int childToFd = openat(toFd, name, O_RDONLY | O_DIRECTORY
			| O_NOFOLLOW | O_CLOEXEC);
		if (childToFd >= 0) {
			move_root_settings(childFd, childToFd, device, walkDone,
				depth + 1);
			close(childToFd);
		}
		if (made)
			unlinkat(toFd, name, AT_REMOVEDIR);
				// only when nothing was moved into it
		close(childFd);
	}
	closedir(dir);
}


static bool
is_moved_home_entry(const char* name)
{
	return strcmp(name, ".") != 0 && strcmp(name, "..") != 0
		&& strcmp(name, "users") != 0 && strcmp(name, "Shared") != 0;
}


/*!	A name "<name>.old-<n>" that is in neither \a dirFd nor \a otherFd, the
	way move_to_root_settings() sets a second entry aside (review B
	follow-up). False only when a thousand are taken.
*/
static bool
free_old_home_name(int dirFd, int otherFd, const char* name, BString& target)
{
	BString base(name);
	// Room for ".old-<n>" in B_FILE_NAME_LENGTH.
	if (base.Length() > B_FILE_NAME_LENGTH - 16)
		base.Truncate(B_FILE_NAME_LENGTH - 16);
	struct stat st;
	for (int32 i = 1; i <= 1000; i++) {
		target.SetToFormat("%s.old-%" B_PRId32, base.String(), i);
		if (fstatat(dirFd, target.String(), &st, AT_SYMLINK_NOFOLLOW) != 0
			&& (otherFd < 0 || fstatat(otherFd, target.String(), &st,
				AT_SYMLINK_NOFOLLOW) != 0)) {
			return true;
		}
	}
	return false;
}


/*!	Review B (9 Dec 2026): a move that stops half way puts everything in
	"moving" back into /boot/home, so the old layout stays whole (one
	renameat() each). Review B follow-up: a name that is in both places was
	made again in /boot/home after the first was moved, so the one in
	/boot/home is the newer one: it is set aside as "<name>.old-<n>" and the
	moved one goes back under its name. Nothing stays in "moving", so a
	leftover never blocks the next attempt.
*/
static void
put_back_old_home_entries(int homeFd, int movingFd)
{
	int listFd = dup(movingFd);
	DIR* dir = listFd >= 0 ? fdopendir(listFd) : NULL;
	if (dir == NULL) {
		if (listFd >= 0)
			close(listFd);
		return;
	}
	while (struct dirent* entry = readdir(dir)) {
		const char* name = entry->d_name;
		if (!is_moved_home_entry(name))
			continue;
		struct stat st;
		if (fstatat(homeFd, name, &st, AT_SYMLINK_NOFOLLOW) == 0) {
			BString aside;
			if (!free_old_home_name(homeFd, movingFd, name, aside)
				|| renameat(homeFd, name, homeFd, aside.String()) != 0) {
				syslog(LOG_ERR, "Login: %s could not be put back in "
					"/boot/home", name);
				continue;
			}
			syslog(LOG_NOTICE, "Login: the newer /boot/home/%s is now "
				"/boot/home/%s", name, aside.String());
		}
		if (renameat(movingFd, name, homeFd, name) != 0) {
			syslog(LOG_ERR, "Login: %s could not be put back in /boot/home",
				name);
		}
	}
	closedir(dir);
}


/*!	Moves what is in /boot/home (but users and Shared) into "moving".
	Every entry is checked first: on the same volume (B_BUSY when one is a
	mount point, such as /boot/home/config under a kernel from before that
	mounted the home packages there). A name already in "moving" is not
	replaced: the entry from /boot/home goes there as "<name>.old-<n>"
	(review B follow-up). When a rename still fails, what was moved goes
	back (put_back_old_home_entries()).
*/
static status_t
move_old_home_entries(const char* moving, home_walk& walk)
{
	int homeFd = open(kHome, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
	if (homeFd < 0)
		return errno;
	int movingFd = open(moving, O_RDONLY | O_DIRECTORY | O_NOFOLLOW
		| O_CLOEXEC);
	if (movingFd < 0) {
		status_t status = errno;
		close(homeFd);
		return status;
	}
	struct stat homeStat;
	struct stat movingStat;
	if (fstat(homeFd, &homeStat) != 0 || fstat(movingFd, &movingStat) != 0
		|| movingStat.st_dev != homeStat.st_dev || movingStat.st_uid != 0) {
		close(movingFd);
		close(homeFd);
		return B_NOT_ALLOWED;
	}

	status_t status = B_OK;
	int listFd = dup(homeFd);
	DIR* dir = listFd >= 0 ? fdopendir(listFd) : NULL;
	if (dir == NULL) {
		if (listFd >= 0)
			close(listFd);
		close(movingFd);
		close(homeFd);
		return B_NO_MEMORY;
	}

	// First check them all, so a move does not stop half way.
	while (struct dirent* entry = readdir(dir)) {
		const char* name = entry->d_name;
		if (!is_moved_home_entry(name))
			continue;
		struct stat st;
		if (fstatat(homeFd, name, &st, AT_SYMLINK_NOFOLLOW) != 0)
			continue;
		if (st.st_dev != homeStat.st_dev) {
			// readdir() gives the covered entry; a different device here
			// is a volume mounted on it.
			syslog(LOG_ERR, "Login: /boot/home/%s is a mount point; the "
				"home is not moved", name);
			status = B_BUSY;
			break;
		}
	}

	if (status == B_OK) {
		rewinddir(dir);
		while (struct dirent* entry = readdir(dir)) {
			const char* name = entry->d_name;
			if (!is_moved_home_entry(name))
				continue;
			// Review B follow-up: a name already in "moving" (an earlier
			// attempt was cut off, and the name was made again in
			// /boot/home) refused the move on every try, and the only
			// administrator could not sign in. As in move_to_root_settings(),
			// the newer one, the one in /boot/home, gets "<name>.old-<n>";
			// renameat() would replace the one in "moving".
			const char* targetName = name;
			BString aside;
			struct stat st;
			if (fstatat(movingFd, name, &st, AT_SYMLINK_NOFOLLOW) == 0) {
				if (!free_old_home_name(movingFd, homeFd, name, aside)) {
					status = B_FILE_EXISTS;
					syslog(LOG_ERR, "Login: /boot/home/%s is also in %s; no "
						"free name to set it aside", name, moving);
					break;
				}
				targetName = aside.String();
				syslog(LOG_NOTICE, "Login: /boot/home/%s is also in %s; the "
					"newer one is moved as %s", name, moving, targetName);
			}
			if (renameat(homeFd, name, movingFd, targetName) != 0) {
				status = errno;
				syslog(LOG_ERR, "Login: /boot/home/%s not moved: %s", name,
					strerror(status));
				break;
			}
			walk.count++;
			if (walk.progress != NULL)
				walk.progress(walk.count, walk.cookie);
		}
	}
	closedir(dir);

	if (status != B_OK) {
		// Also what an earlier, cut off attempt moved.
		put_back_old_home_entries(homeFd, movingFd);
		syslog(LOG_ERR, "Login: the home stays in /boot/home");
	}
	close(movingFd);
	close(homeFd);
	if (status != B_OK)
		rmdir(moving);
	return status;
}


static status_t
set_account_home(uid_t uid, const char* home)
{
	BPrivate::KMessage message(BPrivate::B_REG_UPDATE_USER);
	if (message.AddInt32("uid", (int32)uid) != B_OK
		|| message.AddString("home", home) != B_OK)
		return B_NO_MEMORY;
	BPrivate::KMessage reply;
	status_t status = BPrivate::send_authentication_request_to_registrar(
		message, reply);
	if (status == B_OK)
		status = reply.What();
	return status;
}


bool
home_layout_move_needed(BString& name, uid_t& uid, gid_t& gid)
{
	if (geteuid() != 0)
		return false;
	home_layout_phase phase = read_home_layout_marker(name, uid, gid);
	if (phase == kHomeLayoutMoving || phase == kHomeLayoutMoved)
		return true;
	BString found;
	uid_t foundUid = 0;
	gid_t foundGid = 0;
	if (find_first_home_admin(found, foundUid, foundGid) != B_OK
		|| foundUid < kMinPersonUid || !valid_home_name(found.String()))
		return false;
	name = found;
	uid = foundUid;
	gid = foundGid;
	return true;
}


status_t
move_first_home(const char* name, uid_t uid, gid_t gid,
	home_walk_progress progress, void* cookie)
{
	if (geteuid() != 0)
		return B_PERMISSION_DENIED;
	if (uid < kMinPersonUid || !valid_home_name(name))
		return B_BAD_VALUE;

	BString target(kUsersRoot);
	target << '/' << name;
	BString moving(kUsersRoot);
	moving << "/." << name << ".r5-moving";

	home_walk walk;
	walk.uid = uid;
	walk.gid = gid;
	walk.device = -1;
	walk.count = 0;
	walk.lastReport = system_time();
	walk.progress = progress;
	walk.cookie = cookie;

	BString markedName;
	uid_t markedUid = 0;
	gid_t markedGid = 0;
	home_layout_phase phase = read_home_layout_marker(markedName, markedUid,
		markedGid);
	if ((phase == kHomeLayoutMoving || phase == kHomeLayoutMoved)
		&& (markedName != name || markedUid != uid))
		return B_BAD_VALUE;

	if (phase != kHomeLayoutMoved) {
		status_t status = write_home_layout_marker("moving", name, uid, gid);
		if (status != B_OK)
			return status;
		syslog(LOG_NOTICE, "Login: moving the home of %s to %s", name,
			target.String());
		mkdir(kUsersRoot, 0755);
		copy_old_home_settings();
		move_old_home_packages();

		struct stat st;
		bool movingExists = lstat(moving.String(), &st) == 0;
		bool targetExists = lstat(target.String(), &st) == 0;
		if (phase == kHomeLayoutMoving && !movingExists && targetExists) {
			// Cut off after the folder got its name.
		} else {
			if (targetExists) {
				// A folder of an account deleted with "Keep files": set
				// aside, never deleted.
				status = B_FILE_EXISTS;
				for (int32 i = 1; i < 100 && status != B_OK; i++) {
					BString aside(kUsersRoot);
					aside << "/." << name << ".old-" << i;
					if (lstat(aside.String(), &st) != 0
						&& rename(target.String(), aside.String()) == 0) {
						syslog(LOG_NOTICE, "Login: the old folder %s is now "
							"%s", target.String(), aside.String());
						status = B_OK;
					}
				}
				if (status != B_OK)
					return status;
			}
			if (!movingExists && mkdir(moving.String(), 0700) != 0)
				return errno;

			status = move_old_home_entries(moving.String(), walk);
			if (status != B_OK)
				return status;

			int movingFd = r5_admin_open_nofollow(moving.String(), NULL,
				O_RDONLY | O_DIRECTORY);
			if (movingFd < 0)
				return errno;
			struct stat movingStat;
			if (fstat(movingFd, &movingStat) != 0) {
				status = errno;
				close(movingFd);
				return status;
			}

			// Root's own settings go to root before own_tree() below. The
			// old walk gave /boot/home itself to the person last.
			struct stat homeStat;
			bool walkDone = lstat(kHome, &homeStat) == 0
				&& homeStat.st_uid == uid;
			BString rootSettings(kRootHomePath);
			rootSettings << "/config/settings";
			int fromFd = r5_admin_open_nofollow(moving.String(),
				"config/settings", O_RDONLY | O_DIRECTORY);
			int toFd = r5_admin_open_nofollow(rootSettings.String(), NULL,
				O_RDONLY | O_DIRECTORY);
			if (fromFd >= 0 && toFd >= 0) {
				move_root_settings(fromFd, toFd, movingStat.st_dev, walkDone,
					0);
			}
			if (fromFd >= 0)
				close(fromFd);
			if (toFd >= 0)
				close(toFd);
			relink_old_home_links(movingFd, target.String(),
				movingStat.st_dev, uid, gid, 0);
			// The Home folder's own window and icon attributes.
			copy_attributes_to(kHome, movingFd);
			close(movingFd);

			walk.device = movingStat.st_dev;
			own_tree(moving.String(), walk);
			int ownFd = r5_admin_open_nofollow(moving.String(), NULL,
				O_RDONLY | O_DIRECTORY);
			if (ownFd >= 0) {
				r5_admin_set_owner(ownFd, uid, gid, 0700);
				close(ownFd);
			}
			if (rename(moving.String(), target.String()) != 0)
				return errno;
		}
		status = write_home_layout_marker("moved", name, uid, gid);
		if (status != B_OK)
			return status;
	}

	status_t status = set_account_home(uid, target.String());
	// Not getpwuid(): its one static buffer is also Login's (issue #4644).
	struct passwd entry;
	struct passwd* pwd = NULL;
	char buffer[1024];
	if (status == B_OK
		&& getpwuid_r(uid, &entry, buffer, sizeof(buffer), &pwd) != 0)
		pwd = NULL;
	if (status != B_OK || pwd == NULL || pwd->pw_dir == NULL
		|| target != pwd->pw_dir) {
		syslog(LOG_ERR, "Login: the account of %s still has the old home",
			name);
		return status != B_OK ? status : B_ERROR;
	}

	status = create_home(target.String(), uid, gid);
	if (status != B_OK)
		return status;

	int homeFd = open(kHome, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
	if (homeFd >= 0) {
		fchown(homeFd, 0, 0);
		fchmod(homeFd, 0755);
		close(homeFd);
	}
	unlink(kHomeOwnerPath);
	status = write_home_layout_marker("done", NULL, 0, 0);
	syslog(LOG_NOTICE, "Login: the home of %s is now %s", name,
		target.String());
	if (progress != NULL)
		progress(walk.count, cookie);
	return status;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	A home folder that still belongs to root (the image's account, a folder
	made by the installer) is given to its person with everything in it.
	Nothing is followed and no other volume is entered. A home the person
	already owns is left alone: they may have put links in it.
*/
static void
own_root_home(const char* home, uid_t uid, gid_t gid)
{
	if (uid == 0)
		return;
	struct stat st;
	if (lstat(home, &st) != 0 || !S_ISDIR(st.st_mode) || st.st_uid != 0)
		return;
	home_walk walk;
	walk.uid = uid;
	walk.gid = gid;
	walk.device = st.st_dev;
	walk.count = 0;
	walk.lastReport = system_time();
	walk.progress = NULL;
	walk.cookie = NULL;
	own_tree(home, walk);
}


/*!	The language and keyboard files of the Sign in screen, copied into a
	home that has none. Made new (O_EXCL) in the person's own settings
	folder, opened without following a link, and given to the person.
*/
static void
seed_sign_in_settings(const char* home, uid_t uid, gid_t gid)
{
	BString rootSettings(kRootHomePath);
	rootSettings << "/config/settings";
	int dirFd = r5_admin_open_nofollow(home, "config/settings",
		O_RDONLY | O_DIRECTORY);
	if (dirFd < 0)
		return;
	for (int32 i = 0; kSignInSettings[i] != NULL; i++) {
		struct stat st;
		if (fstatat(dirFd, kSignInSettings[i], &st, AT_SYMLINK_NOFOLLOW) == 0)
			continue;
		int fromFd = r5_admin_open_nofollow(rootSettings.String(),
			kSignInSettings[i], O_RDONLY);
		if (fromFd < 0)
			continue;
		if (fstat(fromFd, &st) == 0 && S_ISREG(st.st_mode)
			&& st.st_size <= 1024 * 1024) {
			int toFd = openat(dirFd, kSignInSettings[i], O_WRONLY | O_CREAT
				| O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644);
			if (toFd >= 0) {
				copy_regular_file_fd(fromFd, toFd);
				r5_admin_set_owner(toFd, uid, gid, 0644);
				close(toFd);
			}
		}
		close(fromFd);
	}
	close(dirFd);
}
// SPDX-SnippetEnd
