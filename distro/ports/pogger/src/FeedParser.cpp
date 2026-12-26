/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What is in a feed: RSS 0.9 to 2.0, RSS 1.0 (RDF) and Atom.
 */


#include "FeedParser.h"

#include <ctype.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <algorithm>

#include <pugixml.hpp>


static const size_t kMostArticles = 500;
	// of one feed; a feed gives the newest first
static const size_t kLongestName = 200;
	// bytes; B_FILE_NAME_LENGTH is 256, and a number may follow
static const size_t kLongestEntity = 10;
	// bytes from the '&' to the ';'
static const int kDeepest = 64;
	// levels of XHTML; a deeper one is no article


static std::string
trimmed(const std::string& text)
{
	const char* const kSpace = " \t\r\n\f\v";
	const size_t first = text.find_first_not_of(kSpace);
	if (first == std::string::npos)
		return "";
	return text.substr(first, text.find_last_not_of(kSpace) - first + 1);
}


static std::string
lowered(std::string text)
{
	for (size_t i = 0; i < text.size(); i++)
		text[i] = (char)tolower((unsigned char)text[i]);
	return text;
}


static bool
same_word(const char* a, const char* b)
{
	return strcasecmp(a, b) == 0;
}


// #pragma mark - dates


// Days since 1 January 1970 in the calendar of today. timegm() depends on
// the C library for what is out of range; this does not.
static int64_t
days_since_1970(int64_t year, int month, int day)
{
	year -= month <= 2;
	const int64_t era = (year >= 0 ? year : year - 399) / 400;
	const int64_t ofEra = year - era * 400;
	const int64_t ofYear = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5
		+ day - 1;
	return era * 146097 + ofEra * 365 + ofEra / 4 - ofEra / 100 + ofYear
		- 719468;
}


static time_t
make_time(int year, int month, int day, int hour, int minute, int second,
	int offsetMinutes)
{
	if (year < 1970 || year > 9999 || month < 1 || month > 12 || day < 1
		|| day > 31 || hour > 24 || minute > 59 || second > 60) {
		return 0;
	}
	const int64_t seconds = days_since_1970(year, month, day) * 86400
		+ hour * 3600 + minute * 60 + second - offsetMinutes * 60;
	return seconds > 0 ? (time_t)seconds : 0;
}


// Reads at most digits digits.
static bool
read_number(const char*& at, int digits, int* _number)
{
	int number = 0;
	int count = 0;
	while (count < digits && isdigit((unsigned char)*at)) {
		number = number * 10 + (*at++ - '0');
		count++;
	}
	*_number = number;
	return count > 0;
}


// "+0100", "+01:00", "Z", "GMT", "EST". What is not known is UTC.
static int
read_zone(const char* at)
{
	while (*at == ' ')
		at++;
	if (*at == '+' || *at == '-') {
		const int sign = *at++ == '-' ? -1 : 1;
		int hours = 0;
		int minutes = 0;
		if (!read_number(at, 2, &hours))
			return 0;
		if (*at == ':')
			at++;
		read_number(at, 2, &minutes);
		if (hours > 14 || minutes > 59)
			return 0;
		return sign * (hours * 60 + minutes);
	}
	static const struct {
		const char*	name;
		int			hours;
	} kZones[] = { { "EST", -5 }, { "EDT", -4 }, { "CST", -6 }, { "CDT", -5 },
		{ "MST", -7 }, { "MDT", -6 }, { "PST", -8 }, { "PDT", -7 },
		{ "CET", 1 }, { "CEST", 2 }, { "BST", 1 } };
	std::string name;
	while (isalpha((unsigned char)*at))
		name += *at++;
	for (size_t i = 0; i < sizeof(kZones) / sizeof(kZones[0]); i++) {
		if (same_word(name.c_str(), kZones[i].name))
			return kZones[i].hours * 60;
	}
	return 0;
}


// 2026-12-25T14:02:00.5+01:00, and as little of it as 2026-12.
static time_t
parse_rfc3339(const char* at)
{
	int year = 0;
	int month = 1;
	int day = 1;
	int hour = 0;
	int minute = 0;
	int second = 0;
	if (!read_number(at, 4, &year) || *at != '-')
		return 0;
	at++;
	if (!read_number(at, 2, &month))
		return 0;
	if (*at == '-') {
		at++;
		read_number(at, 2, &day);
	}
	if (*at == 'T' || *at == 't' || *at == ' ') {
		at++;
		if (read_number(at, 2, &hour) && *at == ':') {
			at++;
			read_number(at, 2, &minute);
			if (*at == ':') {
				at++;
				read_number(at, 2, &second);
			}
			if (*at == '.') {
				at++;
				while (isdigit((unsigned char)*at))
					at++;
			}
		}
	}
	return make_time(year, month, day, hour, minute, second, read_zone(at));
}


// Fri, 25 Dec 2026 14:02:00 +0100, with or without the day and the seconds.
static time_t
parse_rfc822(const char* at)
{
	const char* const comma = strchr(at, ',');
	if (comma != NULL)
		at = comma + 1;
	while (*at == ' ')
		at++;
	int day = 0;
	if (!read_number(at, 2, &day))
		return 0;
	while (*at == ' ' || *at == '-')
		at++;
	static const char kMonths[] = "janfebmaraprmayjunjulaugsepoctnovdec";
	std::string name;
	while (isalpha((unsigned char)*at))
		name += *at++;
	name = lowered(name).substr(0, 3);
	const char* const found = name.size() == 3
		? strstr(kMonths, name.c_str()) : NULL;
	if (found == NULL || (found - kMonths) % 3 != 0)
		return 0;
	while (*at == ' ' || *at == '-')
		at++;
	int year = 0;
	const char* const yearStart = at;
	if (!read_number(at, 4, &year))
		return 0;
	if (at - yearStart <= 2)
		year += year < 70 ? 2000 : 1900;
	while (*at == ' ')
		at++;
	int hour = 0;
	int minute = 0;
	int second = 0;
	if (read_number(at, 2, &hour) && *at == ':') {
		at++;
		read_number(at, 2, &minute);
		if (*at == ':') {
			at++;
			read_number(at, 2, &second);
		}
	}
	return make_time(year, (int)(found - kMonths) / 3 + 1, day, hour, minute,
		second, read_zone(at));
}


time_t
parse_feed_date(const std::string& text)
{
	const std::string date = trimmed(text);
	if (date.size() > 4 && date[4] == '-' && isdigit((unsigned char)date[0]))
		return parse_rfc3339(date.c_str());
	return parse_rfc822(date.c_str());
}


// #pragma mark - addresses


struct Address {
	std::string	scheme;
	std::string	host;
	std::string	path;
	std::string	query;
		// with its question mark
	bool		hasHost;
};


static Address
split_address(std::string text)
{
	Address result;
	result.hasHost = false;
	const size_t hash = text.find('#');
	if (hash != std::string::npos)
		text.erase(hash);
	size_t colon = 0;
	while (colon < text.size() && (isalnum((unsigned char)text[colon])
			|| strchr("+-.", text[colon]) != NULL)) {
		colon++;
	}
	if (colon > 0 && colon < text.size() && text[colon] == ':'
		&& isalpha((unsigned char)text[0])) {
		result.scheme = lowered(text.substr(0, colon));
		text.erase(0, colon + 1);
	}
	const size_t question = text.find('?');
	if (question != std::string::npos) {
		result.query = text.substr(question);
		text.erase(question);
	}
	if (text.compare(0, 2, "//") == 0) {
		result.hasHost = true;
		const size_t slash = text.find('/', 2);
		result.host = text.substr(2,
			slash == std::string::npos ? slash : slash - 2);
		text.erase(0, slash == std::string::npos ? text.size() : slash);
	}
	result.path = text;
	return result;
}


// "/a/b/../c" is "/a/c".
static std::string
without_dots(const std::string& path)
{
	std::vector<std::string> parts;
	size_t at = 0;
	while (at <= path.size()) {
		size_t slash = path.find('/', at);
		if (slash == std::string::npos)
			slash = path.size();
		const std::string part = path.substr(at, slash - at);
		const bool last = slash == path.size();
		if (part == "..") {
			if (parts.size() > 1)
				parts.pop_back();
			if (last)
				parts.push_back("");
		} else if (part == ".") {
			if (last)
				parts.push_back("");
		} else
			parts.push_back(part);
		at = slash + 1;
	}
	std::string result;
	for (size_t i = 0; i < parts.size(); i++) {
		if (i > 0)
			result += '/';
		result += parts[i];
	}
	return result;
}


std::string
resolve_address(const std::string& base, const std::string& link)
{
	const Address from = split_address(trimmed(base));
	Address to = split_address(trimmed(link));
	if (!to.scheme.empty()) {
		// as it is, with what comes after a '#'
		return trimmed(link);
	}
	to.scheme = from.scheme;
	if (!to.hasHost) {
		to.host = from.host;
		if (to.path.empty()) {
			to.path = from.path;
			if (to.query.empty())
				to.query = from.query;
		} else if (to.path[0] != '/') {
			const size_t slash = from.path.rfind('/');
			to.path = (slash == std::string::npos
				? std::string("/") : from.path.substr(0, slash + 1)) + to.path;
		}
	}
	if (to.scheme.empty())
		return "";
	std::string result = to.scheme + "://" + to.host + without_dots(to.path)
		+ to.query;
	const size_t hash = link.find('#');
	if (hash != std::string::npos)
		result += trimmed(link.substr(hash));
	return result;
}


bool
is_web_address(const std::string& address)
{
	const Address parts = split_address(address);
	if ((parts.scheme != "http" && parts.scheme != "https")
		|| parts.host.empty()) {
		return false;
	}
	for (size_t i = 0; i < address.size(); i++) {
		if ((unsigned char)address[i] <= ' ' || address[i] == 0x7f)
			return false;
	}
	return true;
}


// #pragma mark - text


static void
append_utf8(std::string& text, unsigned long code)
{
	if (code == 0 || code > 0x10ffff || (code >= 0xd800 && code < 0xe000))
		return;
	if (code < 0x80)
		text += (char)code;
	else if (code < 0x800) {
		text += (char)(0xc0 | code >> 6);
		text += (char)(0x80 | (code & 0x3f));
	} else if (code < 0x10000) {
		text += (char)(0xe0 | code >> 12);
		text += (char)(0x80 | (code >> 6 & 0x3f));
		text += (char)(0x80 | (code & 0x3f));
	} else {
		text += (char)(0xf0 | code >> 18);
		text += (char)(0x80 | (code >> 12 & 0x3f));
		text += (char)(0x80 | (code >> 6 & 0x3f));
		text += (char)(0x80 | (code & 0x3f));
	}
}


static std::string
decoded(const std::string& text)
{
	static const struct {
		const char*		name;
		unsigned long	code;
	} kEntities[] = { { "amp", '&' }, { "lt", '<' }, { "gt", '>' },
		{ "quot", '"' }, { "apos", '\'' }, { "nbsp", ' ' },
		{ "ndash", 0x2013 }, { "mdash", 0x2014 }, { "lsquo", 0x2018 },
		{ "rsquo", 0x2019 }, { "ldquo", 0x201c }, { "rdquo", 0x201d },
		{ "hellip", 0x2026 }, { "eacute", 0xe9 }, { "euml", 0xeb },
		{ "egrave", 0xe8 }, { "ouml", 0xf6 }, { "uuml", 0xfc },
		{ "auml", 0xe4 }, { "iuml", 0xef }, { "euro", 0x20ac } };
	std::string result;
	for (size_t i = 0; i < text.size(); i++) {
		// Only as far as the longest name goes: a feed can be megabytes of
		// "&" without a ";".
		size_t end = i;
		if (text[i] == '&') {
			const size_t last = std::min(text.size(), i + kLongestEntity + 1);
			while (end < last && text[end] != ';')
				end++;
			if (end == last)
				end = i;
		}
		if (end <= i + 1) {
			result += text[i];
			continue;
		}
		const std::string name = text.substr(i + 1, end - i - 1);
		if (name[0] == '#') {
			const bool hex = name.size() > 1 && (name[1] | 0x20) == 'x';
			append_utf8(result, strtoul(name.c_str() + (hex ? 2 : 1), NULL,
				hex ? 16 : 10));
			i = end;
			continue;
		}
		bool found = false;
		for (size_t j = 0; !found
			&& j < sizeof(kEntities) / sizeof(kEntities[0]); j++) {
			if (name == kEntities[j].name) {
				append_utf8(result, kEntities[j].code);
				found = true;
			}
		}
		if (found)
			i = end;
		else
			result += text[i];
	}
	return result;
}


std::string
plain_line(const std::string& html)
{
	std::string text;
	bool canClose = true;
		// no more ">" after the first time there is none: a feed can be
		// megabytes of "<a"
	for (size_t i = 0; i < html.size(); i++) {
		// "a < b" is not a tag
		if (canClose && html[i] == '<' && i + 1 < html.size()
			&& (isalpha((unsigned char)html[i + 1]) || html[i + 1] == '/'
				|| html[i + 1] == '!')) {
			const size_t end = html.find('>', i);
			if (end != std::string::npos) {
				i = end;
				continue;
			}
			canClose = false;
		}
		text += html[i];
	}
	text = decoded(text);
	std::string line;
	bool space = false;
	for (size_t i = 0; i < text.size(); i++) {
		if ((unsigned char)text[i] <= ' ') {
			space = !line.empty();
			continue;
		}
		if (space)
			line += ' ';
		space = false;
		line += text[i];
	}
	return line;
}


std::string
file_name_for(const std::string& title)
{
	std::string name = plain_line(title);
	for (size_t i = 0; i < name.size(); i++) {
		if (name[i] == '/')
			name[i] = '-';
	}
	if (name.size() > kLongestName) {
		size_t end = kLongestName;
		while (end > 0 && ((unsigned char)name[end] & 0xc0) == 0x80)
			end--;
		name = trimmed(name.substr(0, end));
	}
	const size_t first = name.find_first_not_of(". ");
	if (first == std::string::npos)
		return "Untitled";
	return name.substr(first);
}


// #pragma mark - the feed


// "content:encoded" is "encoded" here: a feed can give its name spaces any
// name.
static const char*
local_name(const pugi::xml_node& node)
{
	const char* const name = node.name();
	const char* const colon = strrchr(name, ':');
	return colon != NULL ? colon + 1 : name;
}


static bool
is_plain(const pugi::xml_node& node)
{
	return strchr(node.name(), ':') == NULL;
}


// The first child with this name. A name without a prefix comes before one
// that has it, so <title> wins from <media:title>.
static pugi::xml_node
child_named(const pugi::xml_node& parent, const char* name)
{
	pugi::xml_node second;
	for (pugi::xml_node child = parent.first_child(); child;
			child = child.next_sibling()) {
		if (!same_word(local_name(child), name))
			continue;
		if (is_plain(child))
			return child;
		if (!second)
			second = child;
	}
	return second;
}


static std::string
all_text(const pugi::xml_node& node)
{
	std::string text;
	for (pugi::xml_node child = node.first_child(); child;
			child = child.next_sibling()) {
		if (child.type() == pugi::node_pcdata
			|| child.type() == pugi::node_cdata) {
			text += child.value();
		}
	}
	return text;
}


static std::string
escaped(const std::string& text)
{
	std::string result;
	for (size_t i = 0; i < text.size(); i++) {
		if (text[i] == '&')
			result += "&amp;";
		else if (text[i] == '<')
			result += "&lt;";
		else if (text[i] == '>')
			result += "&gt;";
		else
			result += text[i];
	}
	return result;
}


// Only the names and the text: attributes are not shown.
static void
append_markup(std::string& html, const pugi::xml_node& node, int depth)
{
	if (depth > kDeepest)
		return;
	for (pugi::xml_node child = node.first_child(); child;
			child = child.next_sibling()) {
		if (child.type() == pugi::node_element) {
			const std::string name = local_name(child);
			html += "<" + name + ">";
			append_markup(html, child, depth + 1);
			html += "</" + name + ">";
		} else if (child.type() == pugi::node_pcdata
			|| child.type() == pugi::node_cdata) {
			html += escaped(child.value());
		}
	}
}


// Text as HTML. Atom says what it is; RSS has HTML in its text.
static std::string
as_html(const pugi::xml_node& node)
{
	if (!node)
		return "";
	const char* const type = node.attribute("type").value();
	if (same_word(type, "xhtml")) {
		std::string html;
		append_markup(html, node, 0);
		return trimmed(html);
	}
	const std::string text = trimmed(all_text(node));
	return same_word(type, "text") ? escaped(text) : text;
}


static time_t
first_date(const pugi::xml_node& node, const char* const* names)
{
	for (; *names != NULL; names++) {
		const time_t when = parse_feed_date(
			all_text(child_named(node, *names)));
		if (when != 0)
			return when;
	}
	return 0;
}


// The page of the article. Atom has it in an attribute, and can have more.
static std::string
link_of(const pugi::xml_node& node, const std::string& address)
{
	std::string link;
	for (pugi::xml_node child = node.first_child(); child && link.empty();
			child = child.next_sibling()) {
		if (!same_word(local_name(child), "link"))
			continue;
		const char* const rel = child.attribute("rel").value();
		if (rel[0] != '\0' && !same_word(rel, "alternate"))
			continue;
		link = trimmed(child.attribute("href").value());
		if (link.empty())
			link = trimmed(all_text(child));
	}
	if (link.empty())
		return "";
	link = resolve_address(address, link);
	return is_web_address(link) ? link : "";
}


static bool
read_article(const pugi::xml_node& node, const std::string& address,
	FeedArticle& article)
{
	static const char* const kDates[] = { "pubDate", "published", "issued",
		"date", "updated", "modified", NULL };
	article.title = plain_line(as_html(child_named(node, "title")));
	article.link = link_of(node, address);
	article.when = first_date(node, kDates);
	article.content = as_html(child_named(node, "encoded"));
	if (article.content.empty())
		article.content = as_html(child_named(node, "content"));
	article.summary = as_html(child_named(node, "description"));
	if (article.summary.empty())
		article.summary = as_html(child_named(node, "summary"));
	if (article.summary.empty()) {
		// a video: <media:group><media:description>
		article.summary = as_html(child_named(child_named(node, "group"),
			"description"));
	}
	if (article.content.empty())
		article.content.swap(article.summary);

	const pugi::xml_node guid = child_named(node, "guid");
	article.id = trimmed(all_text(guid ? guid : child_named(node, "id")));
	if (article.link.empty() && guid
		&& !same_word(guid.attribute("isPermaLink").value(), "false")
		&& is_web_address(article.id)) {
		article.link = article.id;
	}
	if (article.id.empty())
		article.id = article.link;
	if (article.id.empty())
		article.id = article.title;
	if (article.title.empty()) {
		// a feed of short messages has no titles
		article.title = plain_line(article.content);
		if (article.title.size() > 80) {
			size_t end = 80;
			while (end > 0 && ((unsigned char)article.title[end] & 0xc0) == 0x80)
				end--;
			article.title = trimmed(article.title.substr(0, end))
				+ "\xE2\x80\xA6";
		}
	}
	if (article.id.empty())
		article.id = article.title;
	return !article.id.empty();
}


static void
read_articles(const pugi::xml_node& parent, const char* name,
	const std::string& address, FeedDocument& document)
{
	for (pugi::xml_node child = parent.first_child(); child
			&& document.articles.size() < kMostArticles;
			child = child.next_sibling()) {
		FeedArticle article;
		if (same_word(local_name(child), name)
			&& read_article(child, address, article)) {
			document.articles.push_back(article);
		}
	}
}


bool
parse_feed(const std::string& data, const std::string& address,
	FeedDocument& document)
{
	document.title.clear();
	document.articles.clear();
	// Some feeds have an empty line before <?xml.
	const size_t start = data.find('<');
	if (start == std::string::npos)
		return false;
	const bool trim = data.compare(0, start, std::string(start, '\n')) == 0;
	const size_t skip = trim ? start : 0;
	pugi::xml_document xml;
	// A feed that breaks off keeps the articles before that place.
	xml.load_buffer(data.data() + skip, data.size() - skip,
		pugi::parse_default | pugi::parse_ws_pcdata_single);
	const pugi::xml_node root = xml.document_element();
	const char* const name = local_name(root);
	pugi::xml_node about;
	if (same_word(name, "feed")) {
		about = root;
		read_articles(root, "entry", address, document);
	} else if (same_word(name, "rss")) {
		about = child_named(root, "channel");
		if (!about)
			return false;
		read_articles(about, "item", address, document);
	} else if (same_word(name, "RDF")) {
		about = child_named(root, "channel");
		read_articles(root, "item", address, document);
	} else
		return false;
	document.title = plain_line(as_html(child_named(about, "title")));
	return true;
}


// #pragma mark - the feed of a web page


static std::string
attribute_of(const std::string& tag, const char* name)
{
	const std::string low = lowered(tag);
	size_t at = 0;
	while ((at = low.find(name, at)) != std::string::npos) {
		const bool starts = at > 0 && isspace((unsigned char)low[at - 1]);
		at += strlen(name);
		size_t value = at;
		while (value < tag.size() && isspace((unsigned char)tag[value]))
			value++;
		if (!starts || value >= tag.size() || tag[value] != '=')
			continue;
		value++;
		while (value < tag.size() && isspace((unsigned char)tag[value]))
			value++;
		if (value >= tag.size())
			return "";
		if (tag[value] == '"' || tag[value] == '\'') {
			const size_t end = tag.find(tag[value], value + 1);
			if (end == std::string::npos)
				return "";
			return decoded(tag.substr(value + 1, end - value - 1));
		}
		size_t end = value;
		while (end < tag.size() && !isspace((unsigned char)tag[end])
			&& tag[end] != '>') {
			end++;
		}
		return decoded(tag.substr(value, end - value));
	}
	return "";
}


std::string
find_feed_link(const std::string& html, const std::string& address)
{
	const std::string low = lowered(html);
	size_t at = 0;
	while ((at = low.find("<link", at)) != std::string::npos) {
		const size_t end = html.find('>', at);
		if (end == std::string::npos)
			break;
		const std::string tag = html.substr(at, end - at + 1);
		at = end;
		const std::string type = lowered(attribute_of(tag, "type"));
		if (type != "application/rss+xml" && type != "application/atom+xml")
			continue;
		if (lowered(attribute_of(tag, "rel")).find("alternate")
				== std::string::npos) {
			continue;
		}
		const std::string link = attribute_of(tag, "href");
		if (link.empty())
			continue;
		const std::string found = resolve_address(address, link);
		if (is_web_address(found))
			return found;
	}
	return "";
}
