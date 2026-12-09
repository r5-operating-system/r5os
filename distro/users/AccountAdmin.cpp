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
#include <Message.h>
#include <Node.h>
#include <OS.h>
#include <Path.h>
#include <R5Admin.h>
#include <R5Security.h>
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
	if (strcmp(home, kHome) == 0)
		return true;
	if (strncmp(home, "/boot/home/", 11) == 0)
		return true;
	return false;
}


bool
is_admin_user(const struct passwd* pwd)
{
	if (pwd == NULL || pwd->pw_name == NULL)
		return false;

	uid_t uid = pwd->pw_uid;
	gid_t gid = pwd->pw_gid;
	BString name(pwd->pw_name);
	BString home(pwd->pw_dir != NULL ? pwd->pw_dir : "");
	if (uid == 0 || gid == 0)
		return true;
	if (home == kHome)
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
is_first_home_admin(const struct passwd* pwd)
{
	return pwd != NULL && pwd->pw_dir != NULL
		&& strcmp(pwd->pw_dir, kHome) == 0;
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


static void ensure_desktop_links(const char* home);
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


static status_t
create_home(const char* home, uid_t uid, gid_t gid)
{
	mkdir(kUsersRoot, 0755);
	if (mkdir(home, 0700) != 0 && errno != EEXIST)
		return errno;
	// Also the home itself: an old home that was kept can be a link.
	status_t status = own_home_dir(home, NULL, uid, gid, 0700);
	if (status != B_OK)
		return status;

	static const char* kFolders[] = {
		"Desktop", "Documents", "Pictures", "Videos", "Downloads", "Music",
		"config", "config/settings", NULL
	};
	for (int32 i = 0; kFolders[i] != NULL; i++)
		own_home_dir(home, kFolders[i], uid, gid, 0700);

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

	ensure_desktop_links(home);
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
// Issue #4644: the walk that gives the first administrator /boot/home runs
// once, on its own thread (LoginApp), and Sign in shows how far it is.
// /boot/home/users stays uid 0: the other homes are in it, and whoever owns
// it can rename them. The walk does not call getpwnam() (one static
// buffer, also used by Login's own thread).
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
	if (S_ISLNK(st.st_mode))
		return;
	if (strcmp(path, kUsersRoot) == 0)
		return;
	if (strcmp(path, kSharedFolderPath) == 0) {
		// Own /boot/home/Shared itself by the first administrator so the
		// sticky bit lets them delete any file, but never chown files inside.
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


static bool
read_home_owner(uid_t& uid)
{
	struct stat st;
	if (lstat(kHomeOwnerPath, &st) != 0 || !S_ISREG(st.st_mode)
		|| st.st_uid != 0 || (st.st_mode & (S_IWGRP | S_IWOTH)) != 0)
		return false;
	FILE* file = fopen(kHomeOwnerPath, "r");
	if (file == NULL)
		return false;
	long value = -1;
	bool ok = fscanf(file, "%ld", &value) == 1;
	fclose(file);
	if (!ok || value < 0)
		return false;
	uid = (uid_t)value;
	return true;
}


static status_t
write_home_owner(uid_t uid)
{
	char line[32];
	int length = snprintf(line, sizeof(line), "%ld\n", (long)uid);
	return r5_admin_replace_file(kHomeOwnerPath, line, (size_t)length, 0644,
		0, 0);
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Accounts and privilege audit P17 (9 Dec 2026): Login is uid 0 and the
// home belongs to the person. The links are made in the opened folder
// (symlinkat()), so a Desktop or home that is itself a link is not
// followed.
static void
ensure_link_in(const char* home, const char* folder, const char* name,
	const char* target)
{
	int dirFd = r5_admin_open_nofollow(home, folder, O_RDONLY | O_DIRECTORY);
	if (dirFd < 0)
		return;
	struct stat st;
	if (fstatat(dirFd, name, &st, AT_SYMLINK_NOFOLLOW) != 0)
		symlinkat(target, dirFd, name);
	close(dirFd);
}


static void
ensure_desktop_link(const char* home, const char* name, const char* target)
{
	ensure_link_in(home, "Desktop", name, target);
}


static void
ensure_desktop_links(const char* home)
{
	if (home == NULL)
		return;
	ensure_desktop_link(home, "Home", home);
	ensure_desktop_link(home, "Shared", kSharedFolderPath);
	if (strcmp(home, kHome) != 0)
		ensure_link_in(home, NULL, "Shared", kSharedFolderPath);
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
	if (lstat(dest.String(), &st) != 0) {
		if (strcmp(home, kHome) == 0 && lstat("/boot/trash", &st) == 0
			&& S_ISDIR(st.st_mode)) {
			if (rename("/boot/trash", dest.String()) != 0)
				mkdir(dest.String(), 0700);
		} else
			mkdir(dest.String(), 0700);
	}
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


static void
adopt_trash(uid_t uid, gid_t gid)
{
	struct stat st;
	if (lstat("/boot/trash", &st) != 0 || !S_ISDIR(st.st_mode))
		return;
	lchown("/boot/trash", uid, gid);
	chmod("/boot/trash", 0700);
}


static void
ensure_person_dirs(uid_t uid, gid_t gid)
{
	static const char* kRelative[] = {
		"Desktop",
		"Documents",
		"Downloads",
		"Music",
		"Pictures",
		"Videos",
		"mail",
		"config",
		"config/settings",
		"config/settings/deskbar",
		NULL
	};
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// Issue #4643: no part of the path is followed.
	for (int32 i = 0; kRelative[i] != NULL; i++)
		own_home_dir(kHome, kRelative[i], uid, gid, 0700);
	// SPDX-SnippetEnd
}


static status_t
find_first_home_admin(BString& name, uid_t& uid, gid_t& gid)
{
	struct passwd* named = getpwnam("user");
	if (named != NULL && is_first_home_admin(named)) {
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
		if (!is_first_home_admin(pwd) || !is_listed_account(pwd))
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
		// /boot/home itself is given by own_first_home() (LoginApp, off
		// the message loop, first_home_walk_needed()).
		ensure_person_dirs(uid, gid);
		adopt_trash(uid, gid);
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

	ensure_person_dirs(newUid, newGid);
	adopt_trash(newUid, newGid);
	lock_private_homes();
	ensure_shared_folder();
	return B_OK;
}


bool
first_home_walk_needed(uid_t& uid, gid_t& gid)
{
	if (geteuid() != 0)
		return false;
	BString name;
	if (find_first_home_admin(name, uid, gid) != B_OK || uid == 0)
		return false;
	uid_t owner = (uid_t)-1;
	if (read_home_owner(owner) && owner == uid)
		return false;
	// A disk from before the marker: the old walk gave /boot/home itself
	// first, and only when it still had uid 0.
	struct stat homeStat;
	if (!read_home_owner(owner) && lstat(kHome, &homeStat) == 0
		&& S_ISDIR(homeStat.st_mode) && homeStat.st_uid == uid) {
		write_home_owner(uid);
		return false;
	}
	return true;
}


status_t
own_first_home(uid_t uid, gid_t gid, home_walk_progress progress,
	void* cookie)
{
	if (geteuid() != 0)
		return B_PERMISSION_DENIED;
	if (uid == 0)
		return B_BAD_VALUE;
	struct stat homeStat;
	if (lstat(kHome, &homeStat) != 0 || !S_ISDIR(homeStat.st_mode))
		return B_NOT_A_DIRECTORY;

	home_walk walk;
	walk.uid = uid;
	walk.gid = gid;
	walk.device = homeStat.st_dev;
	walk.count = 0;
	walk.lastReport = system_time();
	walk.progress = progress;
	walk.cookie = cookie;
	own_tree(kHome, walk);
	// /boot/home/config is a packagefs mountpoint (st_dev != homeStat.st_dev),
	// so own_tree(kHome) stops before entering it. Walk its writable settings
	// and cache subdirectories explicitly so FirstBootPrompt's Locale settings
	// and Key_map (plus radeon_hd_display_core_marker) are handed over to the
	// administrator.
	static const char* const kConfigSubdirs[] = {
		"/boot/home/config/settings",
		"/boot/home/config/cache",
		NULL
	};
	for (int i = 0; kConfigSubdirs[i] != NULL; i++) {
		struct stat subStat;
		if (lstat(kConfigSubdirs[i], &subStat) == 0
			&& S_ISDIR(subStat.st_mode)) {
			walk.device = subStat.st_dev;
			own_tree(kConfigSubdirs[i], walk);
		}
	}
	if (progress != NULL)
		progress(walk.count, cookie);

	if (lstat(kHome, &homeStat) != 0 || homeStat.st_uid != uid)
		return B_PERMISSION_DENIED;
	status_t status = write_home_owner(uid);
	if (status != B_OK)
		syslog(LOG_WARNING, "Login: home owner marker not written");
	return B_OK;
}
// SPDX-SnippetEnd


static bool
is_session_home(const struct passwd* pwd)
{
	if (pwd == NULL || pwd->pw_dir == NULL || pwd->pw_name == NULL)
		return false;
	if (strcmp(pwd->pw_dir, kHome) == 0)
		return true;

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
	bool firstHome = home == kHome;

	// Do not run ensure_person_dirs() here: that always rewrites /boot/home
	// and would give a standard account the administrator's folders.
	if (firstHome)
		ensure_person_dirs(uid, gid);
	else {
		status_t status = create_home(home.String(), uid, gid);
		if (status != B_OK)
			return status;
	}
	ensure_desktop_links(home.String());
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


status_t
ensure_shared_folder()
{
	if (geteuid() != 0)
		return B_PERMISSION_DENIED;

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

	uid_t ownerUid = 0;
	gid_t ownerGid = 0;
	setpwent();
	for (;;) {
		struct passwd* pwd = getpwent();
		if (pwd == NULL)
			break;
		if (is_first_home_admin(pwd) && pwd->pw_uid >= kMinPersonUid) {
			ownerUid = pwd->pw_uid;
			ownerGid = pwd->pw_gid;
			break;
		}
	}
	endpwent();

	fchown(fd, ownerUid, ownerGid);
	fchmod(fd, 01777);
	close(fd);

	struct stat desktopStat;
	if (lstat("/boot/home/Desktop", &desktopStat) == 0
		&& S_ISDIR(desktopStat.st_mode)) {
		ensure_desktop_link(kHome, "Shared", kSharedFolderPath);
	}
	return B_OK;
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
	if (is_first_home_admin(pwd)) {
		error = B_TRANSLATE("The original administrator account cannot be disabled.");
		return B_NOT_ALLOWED;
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
	struct passwd* pwd = getpwnam(name);
	if (pwd == NULL || !is_listed_account(pwd)) {
		error = B_TRANSLATE("That account was not found.");
		return ENOENT;
	}
	if (is_first_home_admin(pwd)) {
		error = B_TRANSLATE("The original administrator account cannot be deleted.");
		return B_NOT_ALLOWED;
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

	char* argv[] = {
		const_cast<char*>("/bin/userdel"),
		const_cast<char*>(name),
		NULL
	};
	if (run_argv(argv, error) != B_OK)
		return B_ERROR;

	if (deleteFiles && home.FindFirst("/boot/home/users/") == 0) {
		char* rmArgv[] = {
			const_cast<char*>("/bin/rm"),
			const_cast<char*>("-rf"),
			const_cast<char*>(home.String()),
			NULL
		};
		if (run_argv(rmArgv, error) != B_OK) {
			error = B_TRANSLATE("The account was removed, but its files could not be "
				"deleted.");
			return B_ERROR;
		}
	}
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
static const char* kUserPrinters = "/boot/home/config/settings/printers";
static const char* kSwapSettings =
	"/boot/system/settings/kernel/drivers/virtual_memory";
static const char* kUserSwapSettings =
	"/boot/home/config/settings/kernel/drivers/virtual_memory";
static const char* kRepoSettings = "/boot/system/settings/Repositories_settings";
static const char* kUserRepoSettings =
	"/boot/home/config/settings/Repositories_settings";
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


static bool
directory_has_entries(const char* path)
{
	DIR* folder = opendir(path);
	if (folder == NULL)
		return false;
	bool any = false;
	while (struct dirent* entry = readdir(folder)) {
		if (strcmp(entry->d_name, ".") != 0
			&& strcmp(entry->d_name, "..") != 0) {
			any = true;
			break;
		}
	}
	closedir(folder);
	return any;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Accounts and privilege audit P17 (9 Dec 2026): these copy the
// administrator's old settings (in the administrator's own home) into the
// machine settings, as uid 0. "cp -R" and fopen() followed links, so a link
// there copied any file of the system (/etc/shadow) into a folder everybody
// reads. Now only folders and plain files are copied, opened without
// following a link, with their attributes (a printer is a folder whose
// settings are attributes).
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
copy_entry_nofollow(int fromDir, const char* name, int toDir, int32 depth)
{
	int fromFd = openat(fromDir, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK
		| O_CLOEXEC);
	if (fromFd < 0)
		return;
	struct stat st;
	if (fstat(fromFd, &st) != 0) {
		close(fromFd);
		return;
	}
	if (S_ISREG(st.st_mode)) {
		int toFd = openat(toDir, name, O_WRONLY | O_CREAT | O_EXCL
			| O_NOFOLLOW | O_CLOEXEC, 0644);
		if (toFd >= 0) {
			copy_regular_file_fd(fromFd, toFd);
			close(toFd);
		}
	} else if (S_ISDIR(st.st_mode) && depth < 16) {
		if (mkdirat(toDir, name, 0755) == 0 || errno == EEXIST) {
			int toFd = openat(toDir, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW
				| O_CLOEXEC);
			if (toFd >= 0) {
				copy_attributes(fromFd, toFd);
				int listFd = dup(fromFd);
				DIR* folder = listFd >= 0 ? fdopendir(listFd) : NULL;
				if (folder == NULL && listFd >= 0)
					close(listFd);
				while (folder != NULL) {
					struct dirent* entry = readdir(folder);
					if (entry == NULL)
						break;
					if (strcmp(entry->d_name, ".") != 0
						&& strcmp(entry->d_name, "..") != 0) {
						copy_entry_nofollow(fromFd, entry->d_name, toFd,
							depth + 1);
					}
				}
				if (folder != NULL)
					closedir(folder);
				close(toFd);
			}
		}
	}
	close(fromFd);
}


static void
copy_tree_if_empty(const char* from, const char* to)
{
	if (directory_has_entries(to) || !directory_has_entries(from))
		return;
	int fromFd = r5_admin_open_nofollow(from, NULL, O_RDONLY | O_DIRECTORY);
	if (fromFd < 0)
		return;
	int toFd = r5_admin_open_nofollow(to, NULL, O_RDONLY | O_DIRECTORY);
	if (toFd < 0) {
		close(fromFd);
		return;
	}
	int listFd = dup(fromFd);
	DIR* folder = listFd >= 0 ? fdopendir(listFd) : NULL;
	if (folder == NULL && listFd >= 0)
		close(listFd);
	while (folder != NULL) {
		struct dirent* entry = readdir(folder);
		if (entry == NULL)
			break;
		if (strcmp(entry->d_name, ".") != 0 && strcmp(entry->d_name, "..") != 0)
			copy_entry_nofollow(fromFd, entry->d_name, toFd, 0);
	}
	if (folder != NULL)
		closedir(folder);
	close(toFd);
	close(fromFd);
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
	copy_tree_if_empty(kUserPrinters, kMachinePrinters);
	chmod_settings_tree(kMachinePrinters, dirMode, fileMode, owner, gid);

	mkdir("/boot/system/settings/kernel", 0755);
	mkdir("/boot/system/settings/kernel/drivers", 0755);
	chown("/boot/system/settings/kernel", 0, gid);
	chown("/boot/system/settings/kernel/drivers", 0, gid);
	chmod("/boot/system/settings/kernel", 0755);
	chmod("/boot/system/settings/kernel/drivers", 0755);
	copy_file_if_missing(kUserSwapSettings, kSwapSettings);
	if (access(kSwapSettings, F_OK) != 0) {
		FILE* created = fopen(kSwapSettings, "w");
		if (created != NULL)
			fclose(created);
	}
	share_file(kSwapSettings, fileMode, owner, gid);

	copy_file_if_missing(kUserRepoSettings, kRepoSettings);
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
		if (create && i > 0) {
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
		reply.AddBool("first", is_first_home_admin(pwd));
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
	if (is_first_home_admin(pwd)) {
		error = B_TRANSLATE("The first administrator stays an administrator.");
		return B_NOT_ALLOWED;
	}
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


status_t
handle_admin_message(BMessage* request, BMessage& reply)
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
