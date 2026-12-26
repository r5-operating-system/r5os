/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What is known of a person, without a window or a file.
 */
#ifndef PERSON_FIELDS_H
#define PERSON_FIELDS_H


#include <string>
#include <vector>


enum field_section {
	kNameSection,
	kContactSection,
	kPersonalSection,
	kWorkSection,
	kChatSection,
	kNotesSection
};

enum field_kind {
	kText,
	kPhone,
	kMail,
	kWeb,
	kPlace,
		// a part of an address; the card shows them as one
	kOldChat
		// a service that is gone: only shown when it is filled in
};

struct PersonField {
	const char*		attribute;
	const char*		label;
		// in English; the catalogs have it
	field_section	section;
	field_kind		kind;
	const char*		other;
		// another program uses this name for the same, or NULL
};


// The attributes of a People file, in the order of the form.
extern const PersonField kPersonFields[];
extern const int kPersonFieldCount;

// The index of a field that a program has to know.
int			field_index(const char* attribute);


typedef std::vector<std::string> PersonValues;
	// one for each field

struct PersonRow {
	std::string		label;
	std::string		value;
	field_kind		kind;
};


// "Family, Work" is two groups. No empty ones, and none twice.
std::vector<std::string> split_groups(const std::string& text);

// The name to show: what is filled in as such, or else the first and the
// last name, the company, or an e-mail address. Can be empty.
std::string	shown_name(const PersonValues& values);

// The first letter, for the round picture.
std::string	initial_of(const std::string& name);

// "Dorpsstraat 1, 3511 AB Utrecht"
std::string	place_text(const PersonValues& values, field_section section);

// What the card shows of a section: only what is filled in.
std::vector<PersonRow> card_rows(const PersonValues& values,
				field_section section, const char* addressLabel);

bool		matches(const PersonValues& values, const std::string& words);

// The address to open, or "" when it is not one for a web browser.
std::string	web_page(const std::string& typed);
bool		is_mail_address(const std::string& text);

// vCard 3.0, which every phone reads.
std::string	vcard_text(const PersonValues& values);

// A name for the file: no slash, no dot in front, and not too long.
std::string	file_name_for(const std::string& name);


#endif	// PERSON_FIELDS_H
