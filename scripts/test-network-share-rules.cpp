/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host test of what Tracker and the mount server have to do the same way for
 * a network share (NetworkShareRules.h): if they do not, the password is
 * stored under one name and looked for under another.
 * g++ -std=c++17 scripts/test-network-share-rules.cpp && ./a.out
 */

#include "../distro/smb/headers/private/mount/NetworkShareRules.h"

#include <stdio.h>


using namespace BPrivate;


static int sFailed = 0;


static void
expect(const char* what, const std::string& got, const std::string& wanted)
{
	if (got != wanted) {
		fprintf(stderr, "fail %s: \"%s\", not \"%s\"\n", what, got.c_str(),
			wanted.c_str());
		sFailed++;
	}
}


static network_share_address
share(const char* server, const char* name, const char* path = "",
	const char* user = "")
{
	network_share_address address;
	address.server = server;
	address.share = name;
	address.path = path;
	address.user = user;
	normalize_network_share(address);
	return address;
}


static std::string
list(const std::vector<uid_t>& people)
{
	std::string text;
	for (size_t i = 0; i < people.size(); i++)
		text += std::to_string(people[i]) + " ";
	return text;
}


int
main(void)
{
	network_share_address address = share("\\\\nas", " \\Music\\Albums\\ ");
	expect("pasted server", address.server, "nas");
	expect("pasted share", address.share, "Music");
	expect("pasted folder", address.path, "Albums");
	expect("name is the share", address.name, "Music");
	expect("key", network_share_key(address), "smb://nas/Music");

	expect("a folder that was given stays",
		share("nas", "Music/Albums", "/Other/").path, "Other");
	expect("nothing but slashes", share("//", " / / ").share, "");

	// Every way to write it has to end at once, and stay there: Tracker does
	// this before it stores the password, the mount server does it again.
	static const char* const kParts[] = { "a", "b c", "/", "\\", " ", "\t",
		"//", " /", "/ " };
	const size_t count = sizeof(kParts) / sizeof(kParts[0]);
	for (size_t i = 0; i < count * count * count * count; i++) {
		const std::string text = std::string(kParts[i % count])
			+ kParts[i / count % count] + kParts[i / count / count % count]
			+ kParts[i / count / count / count];
		network_share_address once = share(text.c_str(), text.c_str(), "",
			text.c_str());
		once.name = text;
		normalize_network_share(once);
		network_share_address twice = once;
		normalize_network_share(twice);
		expect("server twice", twice.server, once.server);
		expect("share twice", twice.share, once.share);
		expect("path twice", twice.path, once.path);
		expect("name twice", twice.name, once.name);
		expect("user twice", twice.user, once.user);
	}

	const network_share_address mine = share("nas", "Music", "", "anna");
	expect("a folder has the same password", have_same_network_share_key(mine,
		share("nas", "Music/Albums", "", " anna")) ? "yes" : "no", "yes");
	expect("another user has not", have_same_network_share_key(mine,
		share("nas", "Music", "", "ben")) ? "yes" : "no", "no");
	expect("another server has not", have_same_network_share_key(mine,
		share("nas2", "Music", "", "anna")) ? "yes" : "no", "no");

	std::vector<uid_t> came;
	std::vector<uid_t> left;
	compare_signed_in_people({ 1000, 1001 }, { 1002, 1001, 1002 }, came, left);
	expect("came", list(came), "1002 ");
	expect("left", list(left), "1000 ");
	came.clear();
	left.clear();
	compare_signed_in_people({ 1000, 1001 }, { 1001, 1000 }, came, left);
	expect("a switch is not a sign in", list(came), "");
	expect("a switch is not a log out", list(left), "");

	if (sFailed != 0)
		return 1;
	printf("network share rules: passed\n");
	return 0;
}
