/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What Mr. Peeps makes of the fields of a person.
 */


#include "PersonFields.cpp"

#include <stdio.h>
#include <time.h>


#define CHECK(expression) check(expression, #expression, __LINE__)

static int sFailed = 0;


static void
check(bool ok, const char* what, int line)
{
	if (ok)
		return;
	printf("line %d: %s\n", line, what);
	sFailed++;
}


static PersonValues
person(const std::vector<std::pair<const char*, const char*> >& fields)
{
	PersonValues values(kPersonFieldCount);
	for (size_t i = 0; i < fields.size(); i++) {
		const int index = field_index(fields[i].first);
		CHECK(index >= 0);
		if (index >= 0)
			values[index] = fields[i].second;
	}
	return values;
}


static void
test_fields()
{
	for (int i = 0; i < kPersonFieldCount; i++)
		CHECK(field_index(kPersonFields[i].attribute) == i);
	CHECK(field_index("META:nothing") == -1);
}


static void
test_groups()
{
	CHECK(split_groups("").empty());
	CHECK(split_groups(" , ,").empty());
	const std::vector<std::string> groups
		= split_groups("Family, Work,Family ,, Chess club");
	CHECK(groups.size() == 3 && groups[0] == "Family" && groups[1] == "Work"
		&& groups[2] == "Chess club");

	std::string many;
	for (int i = 0; i < 200000; i++)
		many += "a group with a long name " + std::to_string(i) + ",";
	const clock_t start = clock();
	CHECK(split_groups(many + many).size() == 200000);
	CHECK((clock() - start) / CLOCKS_PER_SEC < 20);
}


static void
test_names()
{
	CHECK(shown_name(PersonValues()) == "");
	CHECK(shown_name(person({ { "META:name", " Anna " } })) == "Anna");
	CHECK(shown_name(person({ { "META:lastname", "Vries" },
		{ "META:company", "R5" } })) == "Vries");
	CHECK(shown_name(person({ { "META:firstname", "Anna" },
		{ "META:lastname", "de Vries" } })) == "Anna de Vries");
	CHECK(shown_name(person({ { "META:email2", "a@b.nl" } })) == "a@b.nl");
	CHECK(initial_of("anna") == "A");
	CHECK(initial_of(" \xC3\x89va") == "\xC3\x89");
	CHECK(initial_of("  ") == "");
	CHECK(initial_of("\xC3") == "\xC3");
	CHECK(file_name_for("a/b") == "a-b");
	CHECK(file_name_for("..") == "Unnamed");
	CHECK(file_name_for("") == "Unnamed");
	CHECK(file_name_for("a\nb") == "a b");
	CHECK(file_name_for(std::string(500, 'x')).size() == 200);
}


static void
test_card()
{
	const PersonValues anna = person({ { "META:address", "Dorpsstraat 1" },
		{ "META:zip", "3511 AB" }, { "META:city", "Utrecht" },
		{ "META:mphone", "06 1234 5678" }, { "META:wcity", "Delft" } });
	CHECK(place_text(anna, kContactSection)
		== "Dorpsstraat 1, 3511 AB Utrecht");
	CHECK(place_text(anna, kWorkSection) == "Delft");
	const std::vector<PersonRow> rows = card_rows(anna, kContactSection,
		"Place");
	CHECK(rows.size() == 2);
	CHECK(rows.size() == 2 && rows[0].value == "06 1234 5678"
		&& rows[1].label == "Place" && rows[1].kind == kPlace);
	CHECK(card_rows(anna, kPersonalSection, "").empty());
	CHECK(matches(anna, ""));
	CHECK(matches(anna, "utrecht 06"));
	CHECK(!matches(anna, "utrecht amsterdam"));
}


static void
test_addresses()
{
	CHECK(web_page("example.org") == "https://example.org");
	CHECK(web_page(" HTTP://example.org/a ") == "HTTP://example.org/a");
	CHECK(web_page("file:///boot") == "");
	CHECK(web_page("https://") == "");
	CHECK(web_page("https:///x") == "");
	CHECK(web_page("a b") == "");
	CHECK(web_page("") == "");
	CHECK(is_mail_address("a@b.nl"));
	CHECK(!is_mail_address("a@b.nl; rm -rf /"));
	CHECK(!is_mail_address("a@b.nl?bcc=c@d.nl"));
	CHECK(!is_mail_address("@b"));
	CHECK(!is_mail_address("a@"));
	CHECK(!is_mail_address(""));
}


static void
test_vcard()
{
	const std::string card = vcard_text(person({ { "META:name",
		"Anna de Vries" }, { "META:company", "Vries, Zn; Co" },
		{ "META:city", "Utrecht" }, { "META:group", "Family,Work" },
		{ "META:notes", "one\ntwo\\" } }));
	CHECK(card.find("N:de Vries;Anna;;;\r\n") != std::string::npos);
	CHECK(card.find("FN:Anna de Vries\r\n") != std::string::npos);
	CHECK(card.find("ORG:Vries\\, Zn\\; Co\r\n") != std::string::npos);
	CHECK(card.find("ADR;TYPE=HOME:;;;Utrecht;;;\r\n") != std::string::npos);
	CHECK(card.find("ADR;TYPE=WORK") == std::string::npos);
	CHECK(card.find("CATEGORIES:Family,Work\r\n") != std::string::npos);
	CHECK(card.find("NOTE:one\\ntwo\\\\\r\n") != std::string::npos);

	std::string notes;
	for (int i = 0; i < 100; i++)
		notes += "\xE2\x82\xAC";
	const std::string longCard = vcard_text(person({ { "META:notes",
		notes.c_str() } }));
	size_t at = 0;
	std::string together;
	while (at < longCard.size()) {
		const size_t end = longCard.find("\r\n", at);
		CHECK(end - at <= 75);
		std::string line = longCard.substr(at, end - at);
		CHECK(((unsigned char)line[line[0] == ' ' ? 1 : 0] & 0xc0) != 0x80);
		together += line[0] == ' ' ? line.substr(1) : "\n" + line;
		at = end + 2;
	}
	CHECK(together.find("\nNOTE:" + notes + "\n") != std::string::npos);
}


int
main()
{
	test_fields();
	test_groups();
	test_names();
	test_card();
	test_addresses();
	test_vcard();
	if (sFailed != 0)
		return 1;
	printf("person_fields_test: ok\n");
	return 0;
}
