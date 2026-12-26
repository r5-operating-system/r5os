/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What TakeNotes decides without a window: names, addresses, old links.
 */


#include "NoteRules.h"

#include <ctype.h>
#include <string.h>
#include <strings.h>

#include <algorithm>


static const size_t kNameLength = 60;
static const size_t kFileNameLength = 255;


// The length without a character that is cut in the middle.
static size_t
whole_characters(const std::string& text, size_t length)
{
	if (length >= text.size())
		return text.size();
	while (length > 0 && ((unsigned char)text[length] & 0xc0) == 0x80)
		length--;
	return length;
}


static bool
is_blank(char c)
{
	return (unsigned char)c <= ' ' || c == 0x7f;
}


std::string
note_name(const std::string& text)
{
	size_t start = 0;
	while (start < text.size()) {
		size_t end = text.find('\n', start);
		if (end == std::string::npos)
			end = text.size();
		std::string name;
		for (size_t i = start; i < end; i++) {
			char c = text[i];
			if (is_blank(c))
				c = ' ';
			else if (c == '/')
				c = '-';
			// One space at a time, and none in front. A name that starts
			// with a dot is hidden in some programs.
			if (name.empty() && (c == ' ' || c == '.'))
				continue;
			if (c == ' ' && name[name.size() - 1] == ' ')
				continue;
			name += c;
		}
		name.resize(whole_characters(name, kNameLength));
		while (!name.empty() && name[name.size() - 1] == ' ')
			name.resize(name.size() - 1);
		if (!name.empty())
			return name;
		start = end + 1;
	}
	return "";
}


std::string
numbered_name(const std::string& name, int number)
{
	const std::string tail = number > 1 ? " " + std::to_string(number) : "";
	return name.substr(0, whole_characters(name,
		kFileNameLength - tail.size())) + tail;
}


static bool
starts_with(const std::string& text, const char* start)
{
	return strncasecmp(text.c_str(), start, strlen(start)) == 0;
}


bool
is_safe_address(const std::string& address)
{
	for (size_t i = 0; i < address.size(); i++) {
		if (is_blank(address[i]))
			return false;
	}
	static const char* const kSchemes[] = { "https://", "http://", "ftp://",
		"mailto:" };
	for (size_t i = 0; i < sizeof(kSchemes) / sizeof(kSchemes[0]); i++) {
		if (starts_with(address, kSchemes[i])
			&& address.size() > strlen(kSchemes[i])) {
			return true;
		}
	}
	return false;
}


// "haiku-os.org" or "www.example.com/page": a dot between letters or digits
// before the first slash, and nothing a host name cannot have.
static bool
looks_like_host(const std::string& word)
{
	const std::string host = word.substr(0, word.find_first_of("/?#:"));
	const size_t dot = host.rfind('.');
	if (dot == std::string::npos || dot == 0 || host.size() - dot < 3)
		return false;
	for (size_t i = 0; i < host.size(); i++) {
		const unsigned char c = host[i];
		if (!isalnum(c) && c != '-' && c != '.' && c < 0x80)
			return false;
	}
	for (size_t i = dot + 1; i < host.size(); i++) {
		if (isdigit((unsigned char)host[i]))
			return false;
	}
	return true;
}


std::string
find_address(const std::string& text, size_t from, size_t to)
{
	from = std::min(from, text.size());
	to = std::min(std::max(from, to), text.size());
	const bool selected = to > from;
	if (selected) {
		while (from < to && is_blank(text[from]))
			from++;
		while (to > from && is_blank(text[to - 1]))
			to--;
	} else {
		while (from > 0 && !is_blank(text[from - 1]))
			from--;
		while (to < text.size() && !is_blank(text[to]))
			to++;
	}
	while (from < to && strchr("<([{\"'", text[from]) != NULL)
		from++;
	while (to > from && strchr(">)]}\"'.,;:!?", text[to - 1]) != NULL)
		to--;
	std::string word = text.substr(from, to - from);
	for (size_t i = 0; i < word.size(); i++) {
		if (is_blank(word[i]))
			return "";
	}
	if (is_safe_address(word))
		return word;
	if (word.find("://") != std::string::npos)
		return "";
	const size_t at = word.find('@');
	if (at != std::string::npos) {
		if (at == 0 || word.find('@', at + 1) != std::string::npos
			|| word.find_first_of("/:?&") != std::string::npos
			|| !looks_like_host(word.substr(at + 1))) {
			return "";
		}
		return "mailto:" + word;
	}
	if ((selected || starts_with(word, "www.")) && looks_like_host(word))
		return "https://" + word;
	return "";
}


std::vector<NoteLink>
read_old_links(const char* data, size_t size)
{
	std::vector<NoteLink> links;
	// A path can have a colon in it, so the signature, which always starts
	// with "application/", says where it ends.
	static const std::string kSignature = ":application/";
	std::string text(data, size);
	const size_t binary = text.find_last_of('\0');
	if (binary != std::string::npos)
		text.erase(0, binary + 1);
	size_t start = 0;
	for (;;) {
		const size_t middle = text.find(kSignature, start);
		if (middle == std::string::npos)
			break;
		const size_t end = text.find(':', middle + 1);
		if (end == std::string::npos)
			break;
		// what is before the path was not written by the list
		const size_t slash = text.find('/', start);
		if (slash < middle) {
			const NoteLink link(text.substr(slash, middle - slash),
				text.substr(middle + 1, end - middle - 1));
			if (std::find(links.begin(), links.end(), link) == links.end())
				links.push_back(link);
		}
		start = end + 1;
	}
	return links;
}
