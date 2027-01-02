/*
 * SPDX-FileCopyrightText: 2026-2027 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "PrivateNames.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include <arpa/inet.h>

#ifdef __HAIKU__
#	include <Directory.h>
#	include <Entry.h>
#	include <NetworkDevice.h>
#	include <NetworkRoster.h>
#	include <Path.h>
#	include <Volume.h>
#	include <VolumeRoster.h>

#	include <pwd.h>
#	include <unistd.h>
#endif


static const char* const kFolder = "[folder]";


static bool
is_word(char c)
{
	return isalnum((unsigned char)c) || c == '_' || (c & 0x80) != 0;
}


// The length of a hardware address (aa:bb:cc:dd:ee:ff) at "text", or 0.
static int32
match_hardware_address(const char* text)
{
	for (int32 i = 0; i < 6; i++) {
		if (!isxdigit((unsigned char)text[i * 3])
			|| !isxdigit((unsigned char)text[i * 3 + 1])) {
			return 0;
		}
		if (i < 5 && text[i * 3 + 2] != ':')
			return 0;
	}
	return is_word(text[17]) || text[17] == ':' ? 0 : 17;
}


// The length of an IPv4 address at "text", or 0. This computer itself
// (127.…) and an empty address say nothing about anybody.
static int32
match_ip_address(const char* text)
{
	const char* at = text;
	for (int32 i = 0; i < 4; i++) {
		int32 digits = 0;
		int32 value = 0;
		while (isdigit((unsigned char)*at) && digits < 4) {
			value = value * 10 + (*at - '0');
			at++;
			digits++;
		}
		if (digits == 0 || digits > 3 || value > 255)
			return 0;
		if (i < 3 && *at++ != '.')
			return 0;
	}
	if (is_word(*at) || (*at == '.' && isdigit((unsigned char)at[1])))
		return 0;
	if (strncmp(text, "127.", 4) == 0 || strncmp(text, "0.0.0.0", 7) == 0)
		return 0;
	return at - text;
}


// The length of an IPv6 address at "text", or 0. The same two as above say
// nothing: "::1" and "::".
static int32
match_ipv6_address(const char* text)
{
	char address[INET6_ADDRSTRLEN];
	const size_t length = strspn(text, "0123456789abcdefABCDEF:.");
	struct in6_addr parsed;
	for (size_t i = length < sizeof(address) ? length : sizeof(address) - 1;
			i > 3; i--) {
		// a full stop or a colon can belong to the sentence
		if (is_word(text[i]))
			return 0;
		memcpy(address, text, i);
		address[i] = '\0';
		if (inet_pton(AF_INET6, address, &parsed) == 1)
			return i;
		if (isxdigit((unsigned char)text[i - 1]))
			return 0;
	}
	return 0;
}


// The length of an e-mail address at "text", or 0.
static int32
match_mail_address(const char* text)
{
	static const char* const kCharacters = "0123456789abcdefghijklmnopqrstuvwxyz"
		"ABCDEFGHIJKLMNOPQRSTUVWXYZ.-_";
	const size_t name = strcspn(text, "@ \t\r\n/\\\"'<>()[]{},;:");
	if (name == 0 || text[name] != '@')
		return 0;
	size_t host = strspn(text + name + 1, kCharacters);
	while (host > 0 && text[name + host] == '.')
		host--;
	if (memchr(text + name + 1, '.', host) == NULL)
		return 0;
	return name + 1 + host;
}


// The length of the name between the quotes in: mounted "name". The file
// systems write it in the log, also of a disk that is not here any more.
static int32
match_disk(const char* text)
{
	static const char* const kMounted = "mounted \"";
	const size_t length = strlen(kMounted);
	if (strncmp(text, kMounted, length) != 0)
		return 0;
	const size_t name = strcspn(text + length, "\n");
	const char* end = text + length + name;
	while (end > text + length && *end != '"')
		end--;
	return end > text + length ? end + 1 - text : 0;
}


// #pragma mark -


PrivateNames::PrivateNames()
{
	AddFolder("/boot/home/");
	// where somebody built a program, from its debug information
	AddFolder("/home/");
}


void
PrivateNames::AddWord(const char* word, const char* replacement)
{
	BString name(word);
	name.Trim();
	// "user" and "r5os" are on every R5 computer, and a very short name would
	// take half of the text with it.
	if (name.CountChars() < 3 || name.ICompare("user") == 0
		|| name.ICompare("root") == 0 || name.ICompare("r5os") == 0
		|| name.ICompare("localhost") == 0) {
		return;
	}
	fWords.push_back(std::make_pair(name, BString(replacement)));
}


void
PrivateNames::AddFolder(const char* path)
{
	fFolders.push_back(path);
}


void
PrivateNames::AddThisComputer()
{
#ifdef __HAIKU__
	setpwent();
	while (struct passwd* entry = getpwent()) {
		if (entry->pw_uid < 1000)
			continue;
		AddWord(entry->pw_name, "[person]");
		BString fullName(entry->pw_gecos);
		const int32 comma = fullName.FindFirst(',');
		if (comma >= 0)
			fullName.Truncate(comma);
		if (fullName != "R5 user")
			AddWord(fullName.String(), "[person]");
	}
	endpwent();

	char host[256];
	if (gethostname(host, sizeof(host)) == 0) {
		host[sizeof(host) - 1] = '\0';
		AddWord(host, "[computer]");
	}

	BNetworkRoster& roster = BNetworkRoster::Default();
	uint32 cookie = 0;
	wireless_network network;
	while (roster.GetNextPersistentNetwork(&cookie, network) == B_OK)
		AddWord(network.name, "[network]");

	BVolumeRoster volumes;
	BVolume volume;
	while (volumes.GetNextVolume(&volume) == B_OK) {
		char name[B_FILE_NAME_LENGTH];
		BDirectory root;
		BEntry entry;
		BPath path;
		if (!volume.IsPersistent() || volume.GetName(name) != B_OK
			|| volume.GetRootDirectory(&root) != B_OK
			|| root.GetEntry(&entry) != B_OK || entry.GetPath(&path) != B_OK
			|| strcmp(path.Path(), "/boot") == 0) {
			continue;
		}
		BString folder(path.Path());
		folder << "/";
		AddFolder(folder.String());
	}
#endif
}


void
PrivateNames::Replace(const BString& text, BString& _out,
	std::vector<Range>* _ranges) const
{
	_out.Truncate(0);
	const char* at = text.String();
	const char* copied = at;
	char before = ' ';
	while (*at != '\0') {
		int32 length = 0;
		const char* replacement = NULL;
		if (*at == '/') {
			length = _MatchFolder(at);
			replacement = kFolder;
		} else if (!is_word(before)) {
			length = _MatchWord(at, &replacement);
			if (length == 0 && (length = match_disk(at)) > 0)
				replacement = "mounted \"[disk]\"";
			if (length == 0 && (length = match_mail_address(at)) > 0)
				replacement = "[address]";
			if (length == 0 && before != ':'
				&& ((length = match_hardware_address(at)) > 0
					|| (length = match_ipv6_address(at)) > 0)) {
				replacement = "[address]";
			}
			if (length == 0 && before != '.'
				&& (length = match_ip_address(at)) > 0) {
				replacement = "[address]";
			}
		}
		if (length == 0) {
			before = *at++;
			continue;
		}
		_out.Append(copied, at - copied);
		if (_ranges != NULL) {
			_ranges->push_back(Range(_out.Length(),
				(int32)strlen(replacement)));
		}
		_out.Append(replacement);
		at += length;
		copied = at;
		before = at[-1];
	}
	_out.Append(copied, at - copied);
}


// The length of the folders in front of the last name of a path. A name can
// have spaces, quotes and brackets in it, so the path goes on to the last
// slash of the line: rather too much is replaced than a part of a name left.
int32
PrivateNames::_MatchFolder(const char* text) const
{
	for (size_t i = 0; i < fFolders.size(); i++) {
		const int32 length = fFolders[i].Length();
		if (strncmp(text, fFolders[i].String(), length) != 0) {
			// the folder itself, without the slash
			if (strncmp(text, fFolders[i].String(), length - 1) == 0
				&& !is_word(text[length - 1])
				&& fFolders[i] != "/boot/home/") {
				return length - 1;
			}
			continue;
		}
		const int32 end = strcspn(text, "\n\r\t");
		int32 slash = end - 1;
		while (slash >= length && text[slash] != '/')
			slash--;
		// A name right in the folder can be that of a person.
		return slash < length ? end : slash;
	}
	return 0;
}


int32
PrivateNames::_MatchWord(const char* text, const char** _replacement) const
{
	int32 longest = 0;
	for (size_t i = 0; i < fWords.size(); i++) {
		const BString& word = fWords[i].first;
		const int32 length = word.Length();
		if (length > longest && strncasecmp(text, word.String(), length) == 0
			&& !is_word(text[length])) {
			longest = length;
			*_replacement = fWords[i].second.String();
		}
	}
	return longest;
}
