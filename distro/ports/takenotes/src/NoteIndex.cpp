/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The settings of TakeNotes, and which notes have an alarm or a program.
 */


#include "NoteIndex.h"

#include <Directory.h>
#include <Entry.h>
#include <File.h>
#include <FindDirectory.h>
#include <Menu.h>
#include <MenuItem.h>
#include <Node.h>
#include <NodeInfo.h>
#include <Path.h>

#include <AutoLocker.h>
#include <R5Storage.h>
#include <R5UI.h>

#include <string.h>

#include <algorithm>
#include <utility>

#include "NoteFile.h"
#include "NoteRules.h"
#include "TakeNotes.h"


static const off_t kLargestFile = 4 * 1024 * 1024;
static const size_t kMostRecent = 20;


static status_t
settings_path(BPath* path, const char* name, bool create = false)
{
	status_t status = find_directory(B_USER_SETTINGS_DIRECTORY, path, create);
	if (status == B_OK)
		status = path->Append("TakeNotes");
	if (status == B_OK && create)
		status = create_directory(path->Path(), 0700);
	if (status == B_OK)
		status = path->Append(name);
	return status;
}


static status_t
read_message(const char* name, BMessage* message)
{
	BPath path;
	status_t status = settings_path(&path, name);
	if (status != B_OK)
		return status;
	BFile file(path.Path(), B_READ_ONLY);
	status = file.InitCheck();
	off_t size = 0;
	if (status == B_OK)
		status = file.GetSize(&size);
	if (status == B_OK && size > kLargestFile)
		status = B_FILE_TOO_LARGE;
	if (status == B_OK)
		status = message->Unflatten(&file);
	return status;
}


static status_t
write_message(const char* name, const BMessage& message)
{
	BPath path;
	status_t status = settings_path(&path, name, true);
	if (status != B_OK)
		return status;
	const ssize_t size = message.FlattenedSize();
	if (size < 0)
		return (status_t)size;
	std::vector<char> buffer(size);
	status = message.Flatten(buffer.data(), size);
	if (status != B_OK)
		return status;
	return r5_replace_file(path.Path(), buffer.data(), size);
}


IndexedNote::IndexedNote()
	:
	alarm(0)
{
}


status_t
index_path(BPath* path)
{
	return settings_path(path, "index");
}


status_t
read_index(std::vector<IndexedNote>& notes)
{
	BMessage index;
	status_t status = read_message("index", &index);
	if (status != B_OK)
		return status;
	notes.clear();
	BMessage entry;
	for (int32 i = 0; index.FindMessage("note", i, &entry) == B_OK; i++) {
		IndexedNote note;
		note.path = entry.GetString("path", "");
		note.title = entry.GetString("title", "");
		note.alarm = entry.GetInt64("alarm", 0);
		entry.FindStrings("program", &note.programs);
		if (note.path.Length() > 0)
			notes.push_back(note);
	}
	return B_OK;
}


int32
add_recent_notes(BMenu* menu)
{
	BPath folder;
	if (notes_folder(&folder, false) != B_OK)
		return 0;
	typedef std::pair<time_t, BString> Recent;
	std::vector<Recent> found;
	BDirectory directory(folder.Path());
	BEntry entry;
	while (directory.GetNextEntry(&entry, true) == B_OK) {
		BNode node(&entry);
		char type[B_MIME_TYPE_LENGTH];
		time_t changed;
		BPath path;
		if (entry.IsFile() && node.InitCheck() == B_OK
			&& BNodeInfo(&node).GetType(type) == B_OK
			&& strcmp(type, kNoteType) == 0
			&& entry.GetModificationTime(&changed) == B_OK
			&& entry.GetPath(&path) == B_OK) {
			found.push_back(Recent(changed, path.Path()));
		}
	}
	std::sort(found.begin(), found.end(),
		[](const Recent& a, const Recent& b) {
			return a.first != b.first ? a.first > b.first
				: a.second < b.second;
		});
	if (found.size() > kMostRecent)
		found.resize(kMostRecent);
	for (size_t i = 0; i < found.size(); i++) {
		BMessage* message = new BMessage(kMsgOpenPath);
		message->AddString("path", found[i].second);
		menu->AddItem(new BMenuItem(BPath(found[i].second).Leaf(), message));
	}
	return found.size();
}


// #pragma mark - NoteIndex


NoteIndex&
NoteIndex::Default()
{
	static NoteIndex sIndex;
	return sIndex;
}


NoteIndex::NoteIndex()
	:
	fLock("note index")
{
}


void
NoteIndex::Load()
{
	AutoLocker<BLocker> lock(fLock);
	read_message("settings", &fSettings);
	if (read_index(fNotes) == B_ENTRY_NOT_FOUND)
		_TakeOver();
}


std::vector<IndexedNote>
NoteIndex::Notes()
{
	AutoLocker<BLocker> lock(fLock);
	return fNotes;
}


status_t
NoteIndex::SetAlarm(const char* path, const char* title, int64 alarm)
{
	AutoLocker<BLocker> lock(fLock);
	if (alarm == 0 && _Find(path) == NULL)
		return B_OK;
	IndexedNote* note = _Add(path, title);
	note->alarm = alarm;
	return _Save();
}


status_t
NoteIndex::SetProgram(const char* path, const char* title,
	const char* signature, bool belongs)
{
	AutoLocker<BLocker> lock(fLock);
	IndexedNote* note = _Add(path, title);
	note->programs.Remove(signature);
	if (belongs)
		note->programs.Add(signature);
	return _Save();
}


bool
NoteIndex::BelongsTo(const char* path, const char* signature)
{
	AutoLocker<BLocker> lock(fLock);
	const IndexedNote* note = _Find(path);
	return note != NULL && note->programs.HasString(signature);
}


bool
NoteIndex::HasAlarms()
{
	AutoLocker<BLocker> lock(fLock);
	for (size_t i = 0; i < fNotes.size(); i++) {
		if (fNotes[i].alarm > 0)
			return true;
	}
	return false;
}


status_t
NoteIndex::Moved(const char* from, const char* to, const char* title)
{
	AutoLocker<BLocker> lock(fLock);
	status_t status = B_OK;
	IndexedNote* note = _Find(from);
	if (note != NULL) {
		note->path = to;
		note->title = title;
		status = _Save();
	}
	if (fSettings.GetString("last_path", "") == BString(from))
		SetLastNote(to);
	return status;
}


status_t
NoteIndex::Remove(const char* path)
{
	AutoLocker<BLocker> lock(fLock);
	const IndexedNote* note = _Find(path);
	if (note == NULL)
		return B_OK;
	fNotes.erase(fNotes.begin() + (note - fNotes.data()));
	return _Save();
}


bool
NoteIndex::OpensLastNote()
{
	AutoLocker<BLocker> lock(fLock);
	return fSettings.GetBool("load_last_note", false);
}


status_t
NoteIndex::SetOpensLastNote(bool opens)
{
	AutoLocker<BLocker> lock(fLock);
	fSettings.SetBool("load_last_note", opens);
	return _SaveSettings();
}


BString
NoteIndex::LastNote()
{
	AutoLocker<BLocker> lock(fLock);
	BString path;
	if (fSettings.FindString("last_path", &path) == B_OK)
		return path;
	// 1.5 kept an entry_ref
	entry_ref ref;
	if (fSettings.FindRef("last_note", &ref) == B_OK)
		return BPath(&ref).Path();
	return path;
}


status_t
NoteIndex::SetLastNote(const char* path)
{
	AutoLocker<BLocker> lock(fLock);
	if (fSettings.GetString("last_path", "") == BString(path))
		return B_OK;
	fSettings.SetString("last_path", path);
	return _SaveSettings();
}


rgb_color
NoteIndex::PaperColor()
{
	AutoLocker<BLocker> lock(fLock);
	rgb_color color = fSettings.GetColor("def_color", kPaperColors[0]);
	color.alpha = 255;
	return color;
}


status_t
NoteIndex::SetPaperColor(rgb_color color)
{
	AutoLocker<BLocker> lock(fLock);
	fSettings.SetColor("def_color", color);
	return _SaveSettings();
}


void
NoteIndex::_TakeOver()
{
	BPath path;
	if (settings_path(&path, "config") != B_OK)
		return;
	BFile file(path.Path(), B_READ_ONLY);
	off_t size;
	if (file.InitCheck() != B_OK || file.GetSize(&size) != B_OK || size <= 0
		|| size > kLargestFile) {
		return;
	}
	std::vector<char> data(size);
	if (file.Read(data.data(), size) != (ssize_t)size)
		return;
	const std::vector<NoteLink> links = read_old_links(data.data(), size);
	for (size_t i = 0; i < links.size(); i++) {
		BString note(links[i].first.c_str());
		r5_update_old_home_path(note);
		if (!BEntry(note).Exists())
			continue;
		_Add(note, BPath(note).Leaf())->programs.Add(links[i].second.c_str());
	}
	if (!fNotes.empty())
		_Save();
}


IndexedNote*
NoteIndex::_Find(const char* path)
{
	for (size_t i = 0; i < fNotes.size(); i++) {
		IndexedNote* note = &fNotes[i];
		if (note->path == path)
			return note;
	}
	return NULL;
}


IndexedNote*
NoteIndex::_Add(const char* path, const char* title)
{
	IndexedNote* note = _Find(path);
	if (note == NULL) {
		fNotes.push_back(IndexedNote());
		note = &fNotes.back();
		note->path = path;
	}
	note->title = title;
	return note;
}


status_t
NoteIndex::_Save()
{
	BMessage index;
	for (size_t i = 0; i < fNotes.size(); i++) {
		const IndexedNote& note = fNotes[i];
		if (note.alarm == 0 && note.programs.IsEmpty())
			continue;
		BMessage entry;
		entry.AddString("path", note.path);
		entry.AddString("title", note.title);
		entry.AddInt64("alarm", note.alarm);
		entry.AddStrings("program", note.programs);
		status_t status = index.AddMessage("note", &entry);
		if (status != B_OK)
			return status;
	}
	return write_message("index", index);
}


status_t
NoteIndex::_SaveSettings()
{
	return write_message("settings", fSettings);
}
