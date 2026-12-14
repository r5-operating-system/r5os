/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "R5InstallAccount.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>


static bool
is_lower(unsigned char c)
{
	return c >= 'a' && c <= 'z';
}


static bool
is_digit(unsigned char c)
{
	return c >= '0' && c <= '9';
}


/*!	BString::Split(separator, false, list): empty fields are kept. */
static std::vector<std::string>
split(const std::string& text, char separator)
{
	std::vector<std::string> fields;
	std::string::size_type start = 0;
	while (true) {
		std::string::size_type at = text.find(separator, start);
		if (at == std::string::npos) {
			fields.push_back(text.substr(start));
			break;
		}
		fields.push_back(text.substr(start, at - start));
		start = at + 1;
	}
	return fields;
}


static std::string
join(const std::vector<std::string>& fields, char separator)
{
	std::string text;
	for (size_t i = 0; i < fields.size(); i++) {
		if (i > 0)
			text += separator;
		text += fields[i];
	}
	return text;
}


static bool
has(const std::vector<std::string>& list, const std::string& name)
{
	for (size_t i = 0; i < list.size(); i++) {
		if (list[i] == name)
			return true;
	}
	return false;
}


static void
wipe(std::string& text)
{
	if (!text.empty()) {
		volatile char* bytes = &text[0];
		for (size_t i = 0; i < text.size(); i++)
			bytes[i] = 0;
	}
	text.clear();
}


int
r5_install_check_login_name(const char* name)
{
	if (name == NULL || name[0] == '\0' || strlen(name) > 31)
		return R5_LOGIN_BAD;

	// strcasecmp(name, "shared"), before the format is looked at.
	if (strlen(name) == 6) {
		static const char kShared[] = "shared";
		bool same = true;
		for (int i = 0; i < 6; i++) {
			char c = name[i];
			if (c >= 'A' && c <= 'Z')
				c = c - 'A' + 'a';
			if (c != kShared[i])
				same = false;
		}
		if (same)
			return R5_LOGIN_RESERVED;
	}
	if (!is_lower((unsigned char)name[0]) && name[0] != '_')
		return R5_LOGIN_BAD;
	for (const char* c = name; *c != '\0'; c++) {
		unsigned char ch = (unsigned char)*c;
		if (!is_lower(ch) && !is_digit(ch) && ch != '_' && ch != '-')
			return R5_LOGIN_BAD;
	}

	static const char* const kReserved[] = { "root", "sshd", "ftp",
		"nobody", "guest", "shared", "admin", "user", "users", "wheel",
		"party" };
	for (size_t i = 0; i < sizeof(kReserved) / sizeof(kReserved[0]); i++) {
		if (strcmp(name, kReserved[i]) == 0)
			return R5_LOGIN_RESERVED;
	}
	return R5_LOGIN_OK;
}


bool
r5_install_valid_real_name(const char* realName)
{
	if (realName == NULL || strlen(realName) > 80)
		return false;
	return strchr(realName, ':') == NULL && strchr(realName, '\n') == NULL
		&& strchr(realName, '\r') == NULL;
}


bool
r5_install_lock_empty_lines(R5Lines& shadow)
{
	bool changed = false;
	for (size_t i = 0; i < shadow.size(); i++) {
		std::vector<std::string> fields = split(shadow[i], ':');
		if (fields.size() < 2 || !fields[1].empty())
			continue;
		fields[1] = "!";
		shadow[i] = join(fields, ':');
		changed = true;
	}
	return changed;
}


void
r5_install_split_lines(const std::string& text, R5Lines& lines)
{
	lines = split(text, '\n');
	if (!lines.empty() && lines.back().empty())
		lines.pop_back();
}


std::string
r5_install_join_lines(const R5Lines& lines)
{
	std::string text;
	for (size_t i = 0; i < lines.size(); i++) {
		text += lines[i];
		text += '\n';
	}
	return text;
}


int
r5_install_account(R5Lines& passwd, R5Lines& group, R5Lines& shadow,
	const char* login, const char* realName, const std::string& hash,
	int32_t day, bool& _imageHome, std::string& _oldLogin,
	std::string& error)
{
	_imageHome = false;
	_oldLogin.clear();

	if (r5_install_check_login_name(login) != R5_LOGIN_OK) {
		error = "The username can only have small letters, digits, - and _.";
		return 1;
	}
	if (!r5_install_valid_real_name(realName)) {
		error = "The name cannot contain a colon or a new line.";
		return 1;
	}
	if (hash.empty()) {
		error = "Please enter a password.";
		return 1;
	}
	std::string loginName(login);

	// The people made while R5 ran from the medium do not come along.
	std::vector<std::string> dropped;
	for (size_t i = 0; i < passwd.size(); i++) {
		std::vector<std::string> fields = split(passwd[i], ':');
		if (fields.size() >= 7
			&& !(fields[0] == R5_INSTALL_IMAGE_ACCOUNT
				&& fields[5] == R5_INSTALL_IMAGE_HOME)
			&& (fields[5] == R5_INSTALL_USERS
				|| fields[5].compare(0, strlen(R5_INSTALL_USERS_PREFIX),
					R5_INSTALL_USERS_PREFIX) == 0)) {
			dropped.push_back(fields[0]);
			passwd.erase(passwd.begin() + i--);
		}
	}

	// The image's account, or on a disk whose account files were kept the
	// administrator whose home is /boot/home.
	int adminLine = -1;
	for (size_t i = 0; i < passwd.size() && adminLine < 0; i++) {
		std::vector<std::string> fields = split(passwd[i], ':');
		if (fields.size() >= 7 && fields[5] == R5_INSTALL_IMAGE_HOME) {
			adminLine = (int)i;
			_oldLogin = fields[0];
			_imageHome = true;
		}
	}
	for (size_t i = 0; i < passwd.size() && adminLine < 0; i++) {
		std::vector<std::string> fields = split(passwd[i], ':');
		if (fields.size() >= 7 && fields[5] == R5_INSTALL_HOME) {
			adminLine = (int)i;
			_oldLogin = fields[0];
		}
	}
	if (adminLine < 0) {
		error = "The new disk has no administrator account to set up.";
		return 1;
	}
	for (size_t i = 0; i < passwd.size(); i++) {
		std::vector<std::string> fields = split(passwd[i], ':');
		if ((int)i != adminLine && !fields.empty() && fields[0] == loginName) {
			error = "That username is already used by the system.";
			return 1;
		}
	}
	{
		std::vector<std::string> fields = split(passwd[adminLine], ':');
		std::string home(R5_INSTALL_HOME);
		if (_imageHome)
			home = std::string(R5_INSTALL_USERS_PREFIX) + loginName;
		passwd[adminLine] = loginName + ":x:" + fields[2] + ':' + fields[3]
			+ ':' + realName + ':' + home + ':' + fields[6];
	}

	// group: the memberships follow the new name.
	for (size_t i = 0; i < group.size(); i++) {
		std::vector<std::string> fields = split(group[i], ':');
		if (fields.size() < 3)
			continue;
		std::string name = fields[0];
		if (name == loginName && name != _oldLogin) {
			error = "That username is already the name of a group.";
			return 1;
		}
		if (name == _oldLogin)
			name = loginName;
		std::string members;
		if (fields.size() >= 4 && !fields[3].empty()) {
			std::vector<std::string> list = split(fields[3], ',');
			for (size_t j = 0; j < list.size(); j++) {
				std::string member = list[j];
				// BString::Split(",", false) keeps empty items, and so
				// does sudo_server; an empty member stays empty.
				if (has(dropped, member))
					continue;
				if (member == _oldLogin)
					member = loginName;
				if (!members.empty())
					members += ',';
				members += member;
			}
		}
		group[i] = name + ':' + fields[1] + ':' + fields[2] + ':' + members;
	}

	// shadow: the new password, the people of the medium gone.
	char tail[48];
	snprintf(tail, sizeof(tail), ":%d:0:99999:7:::", (int)day);
	std::string shadowLine = loginName + ':' + hash + tail;
	bool replaced = false;
	for (size_t i = 0; i < shadow.size(); i++) {
		std::vector<std::string> fields = split(shadow[i], ':');
		if (!fields.empty() && has(dropped, fields[0])) {
			shadow.erase(shadow.begin() + i--);
			continue;
		}
		if (!fields.empty()
			&& (fields[0] == _oldLogin || fields[0] == loginName)) {
			if (replaced)
				shadow.erase(shadow.begin() + i--);
			else {
				wipe(shadow[i]);
				shadow[i] = shadowLine;
				replaced = true;
			}
		}
	}
	if (!replaced)
		shadow.push_back(shadowLine);
	wipe(shadowLine);
	return 0;
}


void
r5_install_reset_recovery_accounts(R5Lines& passwd, R5Lines& group,
	R5Lines& shadow)
{
	std::vector<std::string> dropped;
	std::string admin;
	for (size_t i = 0; i < passwd.size(); i++) {
		std::vector<std::string> fields = split(passwd[i], ':');
		if (fields.size() < 7)
			continue;
		const std::string& home = fields[5];
		if (home == R5_INSTALL_IMAGE_HOME && admin.empty())
			admin = fields[0];
		else if (home == R5_INSTALL_USERS
			|| home.compare(0, strlen(R5_INSTALL_USERS_PREFIX),
				R5_INSTALL_USERS_PREFIX) == 0) {
			dropped.push_back(fields[0]);
			passwd.erase(passwd.begin() + i--);
		}
	}

	for (size_t i = 0; i < group.size(); i++) {
		std::vector<std::string> fields = split(group[i], ':');
		if (fields.size() < 4)
			continue;
		// BString::Split(",", true): empty members go; then every dropped
		// name is taken out.
		std::vector<std::string> members;
		std::vector<std::string> list = split(fields[3], ',');
		for (size_t j = 0; j < list.size(); j++) {
			if (!list[j].empty() && !has(dropped, list[j]))
				members.push_back(list[j]);
		}
		fields[3] = join(members, ',');
		group[i] = join(fields, ':');
	}

	for (size_t i = 0; i < shadow.size(); i++) {
		std::vector<std::string> fields = split(shadow[i], ':');
		if (fields.size() < 2)
			continue;
		if (has(dropped, fields[0])) {
			wipe(shadow[i]);
			shadow.erase(shadow.begin() + i--);
			continue;
		}
		if (!admin.empty() && fields[0] == admin) {
			wipe(fields[1]);
			fields[1] = "";
			wipe(shadow[i]);
			shadow[i] = join(fields, ':');
		}
	}
}


bool
r5_install_suggest_login_name(const char* realName, char* name, size_t size)
{
	if (name == NULL || size == 0)
		return false;
	name[0] = '\0';
	if (realName == NULL)
		return false;
	size_t length = 0;
	size_t limit = size - 1 < 24 ? size - 1 : 24;
	for (const char* c = realName; *c != '\0' && length < limit; c++) {
		unsigned char ch = (unsigned char)*c;
		if (isspace(ch)) {
			if (length > 0)
				break;
			continue;
		}
		if (ch >= 0x80)
			continue;
		if (isalpha(ch))
			name[length++] = (char)tolower(ch);
		else if (isdigit(ch) && length > 0)
			name[length++] = (char)ch;
	}
	name[length] = '\0';
	return length > 0;
}


int
r5_install_password_strength(const char* password)
{
	if (password == NULL || password[0] == '\0')
		return 0;
	size_t length = strlen(password);
	bool lower = false;
	bool upper = false;
	bool digit = false;
	bool other = false;
	for (const char* c = password; *c != '\0'; c++) {
		unsigned char ch = (unsigned char)*c;
		if (islower(ch))
			lower = true;
		else if (isupper(ch))
			upper = true;
		else if (isdigit(ch))
			digit = true;
		else
			other = true;
	}
	int kinds = (lower ? 1 : 0) + (upper ? 1 : 0) + (digit ? 1 : 0)
		+ (other ? 1 : 0);
	if (length < 8)
		return 1;
	int strength = 2;
	if (length >= 12 || kinds >= 3)
		strength = 3;
	if (length >= 16 && kinds >= 2)
		strength = 4;
	return strength;
}
