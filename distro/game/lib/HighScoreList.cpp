/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * BGameKit::BHighScoreList (docs/LIBR5.md, "Game Kit").
 */


#include "HighScoreList.h"

#include <DataIO.h>
#include <File.h>
#include <FindDirectory.h>
#include <Message.h>
#include <OS.h>
#include <Path.h>
#include <R5UI.h>
#include <String.h>
#include <UnicodeChar.h>

#include <new>
#include <pwd.h>
#include <string.h>
#include <unistd.h>


namespace BGameKit {


struct BHighScoreList::Data {
	BString				settingsName;
	BString				variant;
	high_score_entry	entries[B_HIGH_SCORE_COUNT];
	int32				count;
	status_t			status;
	high_score_order	order;

	// Whether `score` belongs above `other`. With
	// B_HIGH_SCORE_FASTEST_FEWEST and `useDetail`, an equal score goes
	// above when its detail is lower (fewer moves).
	bool Beats(int64 score, int64 detail, int64 other, int64 otherDetail,
		bool useDetail) const
	{
		if (order == B_HIGH_SCORE_HIGHER_FIRST)
			return score > other;
		if (score != other || order != B_HIGH_SCORE_FASTEST_FEWEST
			|| !useDetail)
			return score < other;
		return detail < otherDetail;
	}

	// Sorts the rows; an older row keeps its place among equal ones.
	void Sort()
	{
		for (int32 i = 1; i < count; i++) {
			int32 at = i;
			while (at > 0 && Beats(entries[at].score, entries[at].detail,
					entries[at - 1].score, entries[at - 1].detail, true)) {
				high_score_entry swap = entries[at - 1];
				entries[at - 1] = entries[at];
				entries[at] = swap;
				at--;
			}
		}
	}

	BString FieldName() const
	{
		BString field("high scores ");
		field << variant;
		return field;
	}
};


static status_t
settings_path(const BString& name, BPath& path)
{
	status_t status = find_directory(B_USER_SETTINGS_DIRECTORY, &path);
	if (status != B_OK)
		return status;
	return path.Append(name.String());
}


static void
read_settings(const BString& name, BMessage& settings)
{
	BPath path;
	if (settings_path(name, path) != B_OK)
		return;
	BFile file(path.Path(), B_READ_ONLY);
	if (file.InitCheck() != B_OK || settings.Unflatten(&file) != B_OK)
		settings.MakeEmpty();
}


BHighScoreList::BHighScoreList(const char* settingsName, const char* variant)
	:
	fData(new(std::nothrow) Data)
{
	memset(_reserved, 0, sizeof(_reserved));
	if (fData == NULL)
		return;
	fData->count = 0;
	fData->status = B_OK;
	fData->order = B_HIGH_SCORE_HIGHER_FIRST;
	if (settingsName == NULL || settingsName[0] == '\0'
		|| strchr(settingsName, '/') != NULL || variant == NULL) {
		fData->status = B_BAD_VALUE;
		return;
	}
	fData->settingsName = settingsName;
	fData->variant = variant;
	Load();
}


BHighScoreList::~BHighScoreList()
{
	delete fData;
}


status_t
BHighScoreList::InitCheck() const
{
	if (fData == NULL)
		return B_NO_MEMORY;
	return fData->status;
}


const char*
BHighScoreList::Variant() const
{
	return fData != NULL ? fData->variant.String() : "";
}


status_t
BHighScoreList::Load()
{
	if (InitCheck() != B_OK)
		return InitCheck();

	fData->count = 0;
	BMessage settings;
	read_settings(fData->settingsName, settings);
	BMessage list;
	if (settings.FindMessage(fData->FieldName().String(), &list) != B_OK)
		return B_OK;

	for (int32 i = 0; i < B_HIGH_SCORE_COUNT; i++) {
		const char* name;
		int64 score;
		if (list.FindString("name", i, &name) != B_OK
			|| list.FindInt64("score", i, &score) != B_OK || score <= 0)
			break;
		high_score_entry& entry = fData->entries[fData->count];
		memset(&entry, 0, sizeof(entry));
		CleanName(name, entry.name, sizeof(entry.name));
		entry.score = score;
		entry.detail = list.GetInt64("detail", i, 0);
		entry.when = list.GetInt64("when", i, 0);
		fData->count++;
	}
	// Keep the order even if the file was edited by hand.
	fData->Sort();
	return B_OK;
}


status_t
BHighScoreList::Save()
{
	if (InitCheck() != B_OK)
		return InitCheck();

	// Read the file again, so the game's own fields and the other lists
	// stay as they are.
	BMessage settings;
	read_settings(fData->settingsName, settings);

	BMessage list;
	for (int32 i = 0; i < fData->count; i++) {
		const high_score_entry& entry = fData->entries[i];
		list.AddString("name", entry.name);
		list.AddInt64("score", entry.score);
		list.AddInt64("detail", entry.detail);
		list.AddInt64("when", entry.when);
	}
	BString field = fData->FieldName();
	settings.RemoveName(field.String());
	settings.AddMessage(field.String(), &list);

	BPath path;
	status_t status = settings_path(fData->settingsName, path);
	if (status != B_OK)
		return status;
	// A new file beside it, renamed over it, so a crash never leaves half
	// a file (libr5ui's r5_replace_file()).
	BMallocIO data;
	status = settings.Flatten(&data);
	if (status != B_OK)
		return status;
	return r5_replace_file(path.Path(), data.Buffer(), data.BufferLength());
}


int32
BHighScoreList::CountEntries() const
{
	return fData != NULL ? fData->count : 0;
}


status_t
BHighScoreList::GetEntry(int32 index, high_score_entry* entry) const
{
	if (fData == NULL)
		return B_NO_INIT;
	if (entry == NULL || index < 0 || index >= fData->count)
		return B_BAD_VALUE;
	*entry = fData->entries[index];
	return B_OK;
}


int32
BHighScoreList::PlaceFor(int64 score) const
{
	return _PlaceFor(score, 0, false);
}


int32
BHighScoreList::PlaceFor(int64 score, int64 detail) const
{
	return _PlaceFor(score, detail, true);
}


int32
BHighScoreList::_PlaceFor(int64 score, int64 detail, bool useDetail) const
{
	if (fData == NULL || score <= 0)
		return -1;
	// After the rows that are as good: an older row keeps its place.
	for (int32 i = 0; i < fData->count; i++) {
		if (fData->Beats(score, detail, fData->entries[i].score,
				fData->entries[i].detail, useDetail))
			return i;
	}
	return fData->count < B_HIGH_SCORE_COUNT ? fData->count : -1;
}


int32
BHighScoreList::Add(const char* name, int64 score, int64 detail)
{
	int32 place = _PlaceFor(score, detail, true);
	if (place < 0)
		return -1;
	int32 last = fData->count < B_HIGH_SCORE_COUNT
		? fData->count : B_HIGH_SCORE_COUNT - 1;
	for (int32 i = last; i > place; i--)
		fData->entries[i] = fData->entries[i - 1];
	high_score_entry& entry = fData->entries[place];
	memset(&entry, 0, sizeof(entry));
	CleanName(name != NULL ? name : "", entry.name, sizeof(entry.name));
	entry.score = score;
	entry.detail = detail;
	entry.when = real_time_clock_usecs();
	if (fData->count < B_HIGH_SCORE_COUNT)
		fData->count++;
	return place;
}


status_t
BHighScoreList::SetName(int32 index, const char* name)
{
	if (fData == NULL)
		return B_NO_INIT;
	if (name == NULL || index < 0 || index >= fData->count)
		return B_BAD_VALUE;
	CleanName(name, fData->entries[index].name,
		sizeof(fData->entries[index].name));
	return B_OK;
}


void
BHighScoreList::MakeEmpty()
{
	if (fData != NULL)
		fData->count = 0;
}


void
BHighScoreList::SetOrder(high_score_order order)
{
	if (fData == NULL)
		return;
	fData->order = order;
	fData->Sort();
}


high_score_order
BHighScoreList::Order() const
{
	return fData != NULL ? fData->order : B_HIGH_SCORE_HIGHER_FIRST;
}


/*static*/ bool
BHighScoreList::IsNameCharacter(uint32 character)
{
	if (character == ' ' || character == '.' || character == '-'
		|| character == '_')
		return true;
	// Letters and digits of any script; the name is saved as typed, and
	// a font without the character draws its fallback.
	return BUnicodeChar::IsAlpha(character)
		|| BUnicodeChar::IsDigit(character);
}


/*static*/ void
BHighScoreList::CleanName(const char* name, char* clean, size_t size)
{
	if (clean == NULL || size == 0)
		return;
	size_t length = 0;
	int32 characters = 0;
	while (name != NULL && *name != '\0') {
		const char* start = name;
		uint32 character = BUnicodeChar::FromUTF8(&name);
		size_t bytes = name - start;
		if (bytes == 0)
			break;
		if (!IsNameCharacter(character))
			continue;
		// no space at the start, no two spaces in a row
		if (character == ' ' && (length == 0 || clean[length - 1] == ' '))
			continue;
		if (characters >= B_HIGH_SCORE_NAME_LENGTH
			|| length + bytes >= size)
			break;
		memcpy(clean + length, start, bytes);
		length += bytes;
		characters++;
	}
	while (length > 0 && clean[length - 1] == ' ')
		length--;
	clean[length] = '\0';
}


/*static*/ status_t
BHighScoreList::GetDefaultName(char* name, size_t size)
{
	if (name == NULL || size == 0)
		return B_BAD_VALUE;
	name[0] = '\0';
	struct passwd* entry = getpwuid(getuid());
	if (entry == NULL)
		return B_ENTRY_NOT_FOUND;
	if (entry->pw_gecos != NULL)
		CleanName(entry->pw_gecos, name, size);
	if (name[0] == '\0' && entry->pw_name != NULL)
		CleanName(entry->pw_name, name, size);
	return name[0] != '\0' ? B_OK : B_ENTRY_NOT_FOUND;
}


}	// namespace BGameKit
