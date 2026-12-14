/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _R5_INSTALL_ACCOUNT_H
#define _R5_INSTALL_ACCOUNT_H

/*!	The account of an install: what sudo_server's kMsgSudoInstallAccount
	(install_account_in(), distro/sudo/SudoServer.cpp) does to the new
	disk's passwd, group and shadow, the name rules of libr5admin
	(r5_admin_check_login_name(), r5_admin_valid_real_name()) and the
	installer's r5_lock_empty_lines(), on lines in memory, in plain C++, so
	that R5 Setup for Windows makes the same account.

	sudo_server and the installer still have their own copies; until they
	use these (#5502), a change goes into both.
*/

#include <stdint.h>

#include <string>
#include <vector>


typedef std::vector<std::string> R5Lines;


/*!	The image's account and the homes, as sudo_server names them. */
#define R5_INSTALL_IMAGE_ACCOUNT	"user"
#define R5_INSTALL_HOME				"/boot/home"
#define R5_INSTALL_USERS			"/boot/home/users"
#define R5_INSTALL_USERS_PREFIX		"/boot/home/users/"
#define R5_INSTALL_IMAGE_HOME		"/boot/home/users/user"

/*!	Where the files are, relative to the root of the new volume. */
#define R5_INSTALL_PASSWD_PATH		"system/settings/etc/passwd"
#define R5_INSTALL_GROUP_PATH		"system/settings/etc/group"
#define R5_INSTALL_SHADOW_PATH		"system/settings/etc/shadow"
#define R5_INSTALL_USERS_PATH		"home/users"


enum {
	R5_LOGIN_OK = 0,
	R5_LOGIN_BAD,		// B_BAD_VALUE
	R5_LOGIN_RESERVED	// B_NAME_IN_USE
};

int		r5_install_check_login_name(const char* name);
bool	r5_install_valid_real_name(const char* realName);

/*!	Every shadow line with an empty password gets "!". Returns whether a
	line changed.
*/
bool	r5_install_lock_empty_lines(R5Lines& shadow);

/*!	Text split at '\n' into lines, the last empty one dropped; and back. */
void	r5_install_split_lines(const std::string& text, R5Lines& lines);
std::string r5_install_join_lines(const R5Lines& lines);

/*!	install_account_in() on \a passwd, \a group and \a shadow: the image's
	administrator gets \a login, \a realName and the home under
	R5_INSTALL_USERS_PREFIX, the people made on the medium are dropped,
	group memberships follow, and the shadow line gets \a hash (an encoded
	Argon2id hash) with \a day (days since 1970) as the last change.
	\a group may be empty (no group file).

	Returns 0, or 1 with \a error in the words sudo_server uses.
	\a _imageHome says whether the home folder home/users/user is to be
	renamed to home/users/<login>; \a _oldLogin is the account's old name.
*/
int		r5_install_account(R5Lines& passwd, R5Lines& group, R5Lines& shadow,
			const char* login, const char* realName, const std::string& hash,
			int32_t day, bool& _imageHome, std::string& _oldLogin,
			std::string& error);


/*!	The installer's r5_reset_recovery_accounts() (WorkerThread.cpp): the
	accounts of the recovery partition as the image ships them. The people
	made on the medium leave passwd, group and shadow, and the image's
	account (home R5_INSTALL_IMAGE_HOME) has an empty password again, which
	R5 asks for at the first sign-in after Erase. \a group may be empty.
*/
void	r5_install_reset_recovery_accounts(R5Lines& passwd, R5Lines& group,
			R5Lines& shadow);



/*!	libr5admin's r5_admin_suggest_login_name(): the first word of
	\a realName in lowercase ASCII letters and digits, at most 24
	characters, for the Username field. Returns false when nothing is left.
*/
bool	r5_install_suggest_login_name(const char* realName, char* name,
			size_t size);


/*!	libr5ui's BPasswordStrengthBar::StrengthOf(): 0 for an empty password,
	1 under 8 characters, then 2 to 4 by length and kinds of characters.
*/
int		r5_install_password_strength(const char* password);

#endif	// _R5_INSTALL_ACCOUNT_H
