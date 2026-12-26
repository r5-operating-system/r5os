/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What is known of a person, without a window or a file.
 */


#include "PersonFields.h"

#include <ctype.h>
#include <string.h>
#include <strings.h>

#include <set>

#ifdef __HAIKU__
#	include <Catalog.h>
#else
#	define B_TRANSLATE_MARK(text) text
#endif


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "PersonFields"


// The names of Haiku's People, and those that Mr. Peeps added. Mr. Peeps had
// META:cell for a mobile phone and People has META:mphone.
const PersonField kPersonFields[] = {
	{ "META:name", B_TRANSLATE_MARK("Name"), kNameSection, kText, NULL },
	{ "META:nickname", B_TRANSLATE_MARK("Nickname"), kNameSection, kText,
		NULL },
	{ "META:group", B_TRANSLATE_MARK("Groups"), kNameSection, kText, NULL },

	{ "META:mphone", B_TRANSLATE_MARK("Mobile"), kContactSection, kPhone,
		"META:cell" },
	{ "META:hphone", B_TRANSLATE_MARK("Phone"), kContactSection, kPhone,
		NULL },
	{ "META:email", B_TRANSLATE_MARK("E-mail"), kContactSection, kMail,
		NULL },
	{ "META:email3", B_TRANSLATE_MARK("E-mail 2"), kContactSection, kMail,
		NULL },
	{ "META:email4", B_TRANSLATE_MARK("E-mail 3"), kContactSection, kMail,
		NULL },
	{ "META:email5", B_TRANSLATE_MARK("E-mail 4"), kContactSection, kMail,
		NULL },
	{ "META:url", B_TRANSLATE_MARK("Website"), kContactSection, kWeb, NULL },
	{ "META:url3", B_TRANSLATE_MARK("Website 2"), kContactSection, kWeb,
		NULL },
	{ "META:address", B_TRANSLATE_MARK("Address"), kContactSection, kPlace,
		NULL },
	{ "META:address2", B_TRANSLATE_MARK("Address, line 2"), kContactSection,
		kPlace, NULL },
	{ "META:zip", B_TRANSLATE_MARK("Postal code"), kContactSection, kPlace,
		NULL },
	{ "META:city", B_TRANSLATE_MARK("City"), kContactSection, kPlace, NULL },
	{ "META:state", B_TRANSLATE_MARK("State or province"), kContactSection,
		kPlace, NULL },
	{ "META:country", B_TRANSLATE_MARK("Country"), kContactSection, kPlace,
		NULL },
	{ "META:fax", B_TRANSLATE_MARK("Fax"), kContactSection, kPhone, NULL },
	{ "META:pager", B_TRANSLATE_MARK("Pager"), kContactSection, kPhone,
		NULL },

	{ "META:title", B_TRANSLATE_MARK("Title"), kPersonalSection, kText,
		NULL },
	{ "META:firstname", B_TRANSLATE_MARK("First name"), kPersonalSection,
		kText, NULL },
	{ "META:lastname", B_TRANSLATE_MARK("Last name"), kPersonalSection, kText,
		NULL },
	{ "META:birthday", B_TRANSLATE_MARK("Birthday"), kPersonalSection, kText,
		NULL },
	{ "META:anniversary", B_TRANSLATE_MARK("Anniversary"), kPersonalSection,
		kText, NULL },
	{ "META:spouse", B_TRANSLATE_MARK("Partner"), kPersonalSection, kText,
		NULL },
	{ "META:children", B_TRANSLATE_MARK("Children"), kPersonalSection, kText,
		NULL },

	{ "META:company", B_TRANSLATE_MARK("Company"), kWorkSection, kText,
		NULL },
	{ "META:position", B_TRANSLATE_MARK("Position"), kWorkSection, kText,
		NULL },
	{ "META:wphone", B_TRANSLATE_MARK("Work phone"), kWorkSection, kPhone,
		NULL },
	{ "META:wcphone", B_TRANSLATE_MARK("Work mobile"), kWorkSection, kPhone,
		NULL },
	{ "META:email2", B_TRANSLATE_MARK("Work e-mail"), kWorkSection, kMail,
		NULL },
	{ "META:url2", B_TRANSLATE_MARK("Work website"), kWorkSection, kWeb,
		NULL },
	{ "META:waddress", B_TRANSLATE_MARK("Address"), kWorkSection, kPlace,
		NULL },
	{ "META:waddress2", B_TRANSLATE_MARK("Address, line 2"), kWorkSection,
		kPlace, NULL },
	{ "META:wzip", B_TRANSLATE_MARK("Postal code"), kWorkSection, kPlace,
		NULL },
	{ "META:wcity", B_TRANSLATE_MARK("City"), kWorkSection, kPlace, NULL },
	{ "META:wstate", B_TRANSLATE_MARK("State or province"), kWorkSection,
		kPlace, NULL },
	{ "META:wcountry", B_TRANSLATE_MARK("Country"), kWorkSection, kPlace,
		NULL },
	{ "META:wfax", B_TRANSLATE_MARK("Work fax"), kWorkSection, kPhone, NULL },
	{ "META:assist", B_TRANSLATE_MARK("Assistant"), kWorkSection, kText,
		NULL },
	{ "META:assistphone", B_TRANSLATE_MARK("Assistant's phone"),
		kWorkSection, kPhone, NULL },

	{ "META:jabber", B_TRANSLATE_MARK("Jabber (XMPP)"), kChatSection, kText,
		NULL },
	{ "META:icq", "ICQ", kChatSection, kOldChat, NULL },
	{ "META:icquin", "ICQ UIN", kChatSection, kOldChat, NULL },
	{ "META:msn", "MSN", kChatSection, kOldChat, NULL },
	{ "META:yahoo", "Yahoo", kChatSection, kOldChat, NULL },
	{ "META:aim", "AIM", kChatSection, kOldChat, NULL },

	{ "META:notes", B_TRANSLATE_MARK("Notes"), kNotesSection, kText, NULL }
};
const int kPersonFieldCount
	= sizeof(kPersonFields) / sizeof(kPersonFields[0]);

static const size_t kLongestName = 200;
	// bytes; B_FILE_NAME_LENGTH is 256, and a number may follow


static std::string
trimmed(const std::string& text)
{
	const char* const kSpace = " \t\r\n";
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


int
field_index(const char* attribute)
{
	for (int i = 0; i < kPersonFieldCount; i++) {
		if (strcmp(kPersonFields[i].attribute, attribute) == 0)
			return i;
	}
	return -1;
}


static std::string
value_of(const PersonValues& values, const char* attribute)
{
	const int index = field_index(attribute);
	return index >= 0 && (size_t)index < values.size()
		? trimmed(values[index]) : "";
}


std::vector<std::string>
split_groups(const std::string& text)
{
	std::vector<std::string> groups;
	// Somebody else's file can have a hundred thousand groups.
	std::set<std::string> known;
	size_t at = 0;
	while (at <= text.size()) {
		size_t comma = text.find(',', at);
		if (comma == std::string::npos)
			comma = text.size();
		const std::string group = trimmed(text.substr(at, comma - at));
		if (!group.empty() && known.insert(group).second)
			groups.push_back(group);
		at = comma + 1;
	}
	return groups;
}


std::string
shown_name(const PersonValues& values)
{
	const std::string name = value_of(values, "META:name");
	if (!name.empty())
		return name;
	const std::string both = trimmed(value_of(values, "META:firstname") + " "
		+ value_of(values, "META:lastname"));
	if (!both.empty())
		return both;
	static const char* const kOthers[] = { "META:nickname", "META:company",
		"META:email", "META:email2" };
	for (size_t i = 0; i < sizeof(kOthers) / sizeof(kOthers[0]); i++) {
		const std::string other = value_of(values, kOthers[i]);
		if (!other.empty())
			return other;
	}
	return "";
}


std::string
initial_of(const std::string& name)
{
	const std::string text = trimmed(name);
	if (text.empty())
		return "";
	size_t end = 1;
	while (end < text.size() && ((unsigned char)text[end] & 0xc0) == 0x80)
		end++;
	std::string initial = text.substr(0, end);
	if (end == 1)
		initial[0] = (char)toupper((unsigned char)initial[0]);
	return initial;
}


static void
append_part(std::string& text, const std::string& part, const char* between)
{
	if (part.empty())
		return;
	if (!text.empty())
		text += between;
	text += part;
}


std::string
place_text(const PersonValues& values, field_section section)
{
	const bool work = section == kWorkSection;
	std::string city = value_of(values, work ? "META:wzip" : "META:zip");
	append_part(city, value_of(values, work ? "META:wcity" : "META:city"),
		" ");
	std::string text = value_of(values,
		work ? "META:waddress" : "META:address");
	append_part(text, value_of(values,
		work ? "META:waddress2" : "META:address2"), ", ");
	append_part(text, city, ", ");
	append_part(text, value_of(values, work ? "META:wstate" : "META:state"),
		", ");
	append_part(text, value_of(values,
		work ? "META:wcountry" : "META:country"), ", ");
	return text;
}


std::vector<PersonRow>
card_rows(const PersonValues& values, field_section section,
	const char* addressLabel)
{
	std::vector<PersonRow> rows;
	bool hasPlace = false;
	for (int i = 0; i < kPersonFieldCount; i++) {
		const PersonField& field = kPersonFields[i];
		if (field.section != section)
			continue;
		PersonRow row;
		row.kind = field.kind;
		if (field.kind == kPlace) {
			if (hasPlace)
				continue;
			hasPlace = true;
			row.label = addressLabel;
			row.value = place_text(values, section);
		} else {
			row.label = field.label;
			row.value = value_of(values, field.attribute);
		}
		if (!row.value.empty())
			rows.push_back(row);
	}
	return rows;
}


bool
matches(const PersonValues& values, const std::string& words)
{
	// Every word has to be somewhere.
	const std::string wanted = lowered(words);
	std::string all;
	for (size_t i = 0; i < values.size(); i++)
		all += lowered(values[i]) + "\n";
	size_t at = 0;
	while (at < wanted.size()) {
		size_t end = wanted.find(' ', at);
		if (end == std::string::npos)
			end = wanted.size();
		if (end > at && all.find(wanted.substr(at, end - at))
				== std::string::npos) {
			return false;
		}
		at = end + 1;
	}
	return true;
}


std::string
web_page(const std::string& typed)
{
	std::string address = trimmed(typed);
	if (address.empty())
		return "";
	if (address.find("://") == std::string::npos)
		address = "https://" + address;
	const std::string low = lowered(address);
	const size_t host = low.compare(0, 7, "http://") == 0 ? 7
		: low.compare(0, 8, "https://") == 0 ? 8 : 0;
	if (host == 0 || address.size() == host || address[host] == '/')
		return "";
	for (size_t i = 0; i < address.size(); i++) {
		if ((unsigned char)address[i] <= ' ' || address[i] == 0x7f)
			return "";
	}
	return address;
}


bool
is_mail_address(const std::string& text)
{
	const size_t at = text.find('@');
	if (at == 0 || at == std::string::npos || at + 1 == text.size())
		return false;
	// A '?' would start other parts of a mailto: address.
	for (size_t i = 0; i < text.size(); i++) {
		if ((unsigned char)text[i] <= ' '
			|| strchr("?&,;<>\"%#", text[i]) != NULL) {
			return false;
		}
	}
	return true;
}


// #pragma mark - vCard


static std::string
vcard_value(const std::string& text)
{
	std::string result;
	for (size_t i = 0; i < text.size(); i++) {
		if (text[i] == '\n')
			result += "\\n";
		else if (text[i] == '\r')
			continue;
		else {
			if (strchr("\\,;", text[i]) != NULL)
				result += '\\';
			result += text[i];
		}
	}
	return result;
}


// A line has at most 75 bytes. The rest goes on the next one, after a space.
static void
append_line(std::string& card, const std::string& line)
{
	size_t at = 0;
	size_t room = 75;
	while (line.size() - at > room) {
		size_t end = at + room;
		while (end > at + 1 && ((unsigned char)line[end] & 0xc0) == 0x80)
			end--;
		card += line.substr(at, end - at) + "\r\n ";
		at = end;
		room = 74;
	}
	card += line.substr(at) + "\r\n";
}


static void
append_property(std::string& card, const char* name, const std::string& value)
{
	if (!value.empty())
		append_line(card, std::string(name) + ":" + vcard_value(value));
}


static void
append_address(std::string& card, const char* type,
	const PersonValues& values, const char* const* attributes)
{
	std::string text;
	bool filled = false;
	for (int i = 0; i < 6; i++) {
		const std::string part = value_of(values, attributes[i]);
		filled = filled || !part.empty();
		text += ";" + vcard_value(part);
	}
	if (filled)
		append_line(card, std::string("ADR;TYPE=") + type + ":" + text);
}


std::string
vcard_text(const PersonValues& values)
{
	const std::string name = shown_name(values);
	std::string first = value_of(values, "META:firstname");
	std::string last = value_of(values, "META:lastname");
	if (first.empty() && last.empty()) {
		// "Anna de Vries" is Anna, and the rest
		const size_t space = name.find(' ');
		first = name.substr(0, space);
		if (space != std::string::npos)
			last = trimmed(name.substr(space));
	}
	std::string card = "BEGIN:VCARD\r\nVERSION:3.0\r\n";
	append_line(card, "N:" + vcard_value(last) + ";" + vcard_value(first)
		+ ";;" + vcard_value(value_of(values, "META:title")) + ";");
	append_line(card, "FN:" + vcard_value(name));
	static const char* const kProperties[][2] = {
		{ "NICKNAME", "META:nickname" }, { "ORG", "META:company" },
		{ "TITLE", "META:position" }, { "TEL;TYPE=CELL", "META:mphone" },
		{ "TEL;TYPE=HOME", "META:hphone" },
		{ "TEL;TYPE=WORK", "META:wphone" },
		{ "TEL;TYPE=WORK,CELL", "META:wcphone" },
		{ "TEL;TYPE=HOME,FAX", "META:fax" },
		{ "TEL;TYPE=WORK,FAX", "META:wfax" },
		{ "TEL;TYPE=PAGER", "META:pager" },
		{ "EMAIL;TYPE=HOME", "META:email" },
		{ "EMAIL;TYPE=WORK", "META:email2" }, { "EMAIL", "META:email3" },
		{ "EMAIL", "META:email4" }, { "EMAIL", "META:email5" },
		{ "URL;TYPE=HOME", "META:url" }, { "URL;TYPE=WORK", "META:url2" },
		{ "URL", "META:url3" }, { "NOTE", "META:notes" }
	};
	for (size_t i = 0; i < sizeof(kProperties) / sizeof(kProperties[0]);
			i++) {
		append_property(card, kProperties[i][0],
			value_of(values, kProperties[i][1]));
	}
	static const char* const kHome[] = { "META:address2", "META:address",
		"META:city", "META:state", "META:zip", "META:country" };
	static const char* const kWork[] = { "META:waddress2", "META:waddress",
		"META:wcity", "META:wstate", "META:wzip", "META:wcountry" };
	append_address(card, "HOME", values, kHome);
	append_address(card, "WORK", values, kWork);
	const std::vector<std::string> groups
		= split_groups(value_of(values, "META:group"));
	std::string categories;
	for (size_t i = 0; i < groups.size(); i++)
		categories += (i > 0 ? "," : "") + vcard_value(groups[i]);
	if (!categories.empty())
		append_line(card, "CATEGORIES:" + categories);
	return card + "END:VCARD\r\n";
}


std::string
file_name_for(const std::string& text)
{
	std::string name;
	for (size_t i = 0; i < text.size(); i++) {
		if (text[i] == '/')
			name += '-';
		else if ((unsigned char)text[i] < ' ')
			name += ' ';
		else
			name += text[i];
	}
	if (name.size() > kLongestName) {
		size_t end = kLongestName;
		while (end > 0 && ((unsigned char)name[end] & 0xc0) == 0x80)
			end--;
		name.erase(end);
	}
	name = trimmed(name);
	const size_t first = name.find_first_not_of(". ");
	return first == std::string::npos ? "Unnamed" : name.substr(first);
}
