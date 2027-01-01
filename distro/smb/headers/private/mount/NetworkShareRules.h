/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _NETWORK_SHARE_RULES_H
#define _NETWORK_SHARE_RULES_H


// What Tracker and the mount server have to do the same way for a network
// share, without anything of R5, so that scripts/test-network-share-rules.cpp
// can try it on another system.


#include <ctype.h>
#include <sys/types.h>

#include <algorithm>
#include <string>
#include <vector>


namespace BPrivate {


// The keyring in each person's own key store that has the passwords.
static const char* const kNetworkShareKeyring = "Network shares";


struct network_share_address {
	std::string	server;
	std::string	share;
	std::string	path;
	std::string	name;
	std::string	user;
	std::string	domain;
};


inline void
trim_network_share_field(std::string& field)
{
	size_t end = field.length();
	while (end > 0 && isspace((unsigned char)field[end - 1]))
		end--;
	size_t start = 0;
	while (start < end && isspace((unsigned char)field[start]))
		start++;
	field = field.substr(start, end - start);
}


//!	Takes blanks and slashes off both ends, in whatever order they come.
inline void
trim_network_share_path(std::string& path)
{
	std::replace(path.begin(), path.end(), '\\', '/');
	size_t length;
	do {
		length = path.length();
		trim_network_share_field(path);
		while (!path.empty() && path[0] == '/')
			path.erase(0, 1);
		while (!path.empty() && path[path.length() - 1] == '/')
			path.erase(path.length() - 1);
	} while (path.length() != length);
}


/*!	Makes one address of the ways to write it: \\server\share gets pasted,
	and what comes after the share is a folder of it. An address that went
	through this stays as it is the next time.
*/
inline void
normalize_network_share(network_share_address& address)
{
	std::string& server = address.server;
	server.erase(std::remove(server.begin(), server.end(), '\\'),
		server.end());
	server.erase(std::remove(server.begin(), server.end(), '/'),
		server.end());
	trim_network_share_field(server);

	trim_network_share_path(address.share);
	trim_network_share_path(address.path);
	const size_t slash = address.share.find('/');
	if (slash != std::string::npos) {
		if (address.path.empty())
			address.path = address.share.substr(slash + 1);
		address.share.erase(slash);
		trim_network_share_path(address.path);
		trim_network_share_path(address.share);
	}

	trim_network_share_field(address.name);
	if (address.name.empty())
		address.name = address.share;
	std::replace(address.name.begin(), address.name.end(), '/', '-');
	trim_network_share_field(address.user);
	trim_network_share_field(address.domain);
}


/*!	What the key store keeps the password under, next to the user name. Two
	shares that are folders of the same one have the same password.
*/
inline std::string
network_share_key(const network_share_address& address)
{
	return "smb://" + address.server + "/" + address.share;
}


inline bool
have_same_network_share_key(const network_share_address& a,
	const network_share_address& b)
{
	return a.server == b.server && a.share == b.share && a.user == b.user;
}


//!	Who is in \a after and not in \a before, and the other way round.
inline void
compare_signed_in_people(const std::vector<uid_t>& before,
	const std::vector<uid_t>& after, std::vector<uid_t>& came,
	std::vector<uid_t>& left)
{
	for (size_t i = 0; i < after.size(); i++) {
		if (std::find(before.begin(), before.end(), after[i]) == before.end()
			&& std::find(came.begin(), came.end(), after[i]) == came.end()) {
			came.push_back(after[i]);
		}
	}
	for (size_t i = 0; i < before.size(); i++) {
		if (std::find(after.begin(), after.end(), before[i]) == after.end()
			&& std::find(left.begin(), left.end(), before[i]) == left.end()) {
			left.push_back(before[i]);
		}
	}
}


}	// namespace BPrivate


#endif	// _NETWORK_SHARE_RULES_H
