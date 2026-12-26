/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What TakeNotes decides without a window: names, addresses, old links.
 */
#ifndef NOTE_RULES_H
#define NOTE_RULES_H


#include <stddef.h>

#include <string>
#include <utility>
#include <vector>


// Plain C++, so tests/run.sh can test it on the build computer. All text is
// UTF-8.

// The name of the file of a note: its first line with text, without what a
// file name cannot have, at most 60 bytes. "" when there is no text.
std::string	note_name(const std::string& text);

// The name with a number behind it ("Shopping 2") for number 2 and up; the
// name itself for 1. Never longer than a file name may be.
std::string	numbered_name(const std::string& name, int number);

// The web or mail address in the text between from and to, or around the
// caret when they are the same. With a selection, "haiku-os.org" counts as
// one too. "" when there is none. The result has its scheme (https:,
// http:, ftp:, mailto:) and no spaces or control characters.
std::string	find_address(const std::string& text, size_t from, size_t to);

// An address that a link in a note may open: one of the schemes above.
bool		is_safe_address(const std::string& address);

// The links between notes and programs that TakeNotes 1.5 kept in its
// settings file "config": "path:signature:path:signature:". The file can
// have other bytes in front, because Save wrote into it as well.
typedef std::pair<std::string, std::string> NoteLink;
	// path, signature
std::vector<NoteLink> read_old_links(const char* data, size_t size);

// For a tag or an alarm that Tracker or another program can change while the
// note is open. "known" is what the file had when this window last read or
// wrote it, "found" is what it has now. Takes over a change from outside,
// unless "mine" has a change that is not saved yet. Returns whether "mine"
// is another value now.
template<typename Value>
bool
take_over(Value& mine, Value& known, const Value& found)
{
	if (found == known)
		return false;
	const bool unsaved = mine != known;
	known = found;
	if (unsaved)
		return false;
	mine = found;
	return true;
}


#endif	// NOTE_RULES_H
