/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Reads and writes the file of a note.
 */


#include "NoteFile.h"

#include <Directory.h>
#include <Entry.h>
#include <File.h>
#include <FindDirectory.h>
#include <Node.h>
#include <Path.h>
#include <Volume.h>

#include <R5Storage.h>
#include <R5UI.h>

#include <fs_attr.h>
#include <string.h>

#include <new>
#include <string>
#include <vector>

#include "NoteRules.h"
#include "TakeNotes.h"


static const uint32 kNoteWhat = 'R5nt';
static const int32 kNoteVersion = 1;

static const off_t kLargestNote = 32 * 1024 * 1024;
static const off_t kLargestAttribute = 1024 * 1024;
static const int32 kDeepest = 8;
	// views in views, in an old note

static const char* const kTagAttributes[kTagCount] = { "TAKENOTES:tagone",
	"TAKENOTES:tagtwo", "TAKENOTES:tagthree" };
static const char* const kAlarmAttribute = "TAKENOTES:alarm";
static const char* const kFrameAttribute = "TAKENOTES:frame";
static const char* const kTypeAttribute = "BEOS:TYPE";
static const char* const kOriginalPathAttribute = "_trk/original_path";
	// what Tracker's "Restore" reads


NoteMarks::NoteMarks()
	:
	alarm(0)
{
}


// #pragma mark - reading


// The text view in the archive of an old note.
static bool
find_old_text(const BMessage& view, BMessage* text, int32 depth = 0)
{
	if (view.HasString("_text")) {
		*text = view;
		return true;
	}
	if (depth >= kDeepest)
		return false;
	BMessage child;
	for (int32 i = 0; view.FindMessage("_views", i, &child) == B_OK; i++) {
		if (find_old_text(child, text, depth + 1))
			return true;
	}
	return false;
}


status_t
read_old_archive(const BMessage& archive, NoteData* data)
{
	BMessage text;
	if (!find_old_text(archive, &text))
		return B_BAD_TYPE;
	data->content.MakeEmpty();
	data->content.AddString("text", text.GetString("_text", ""));
	const void* runs;
	ssize_t size;
	if (text.FindData("_runs", B_RAW_TYPE, &runs, &size) == B_OK)
		data->content.AddData("runs", B_RAW_TYPE, runs, size);
	int32 color;
	if (text.FindInt32("_color", 2, &color) == B_OK) {
		// BView keeps its three colours as red, green, blue, alpha
		const uint32 value = (uint32)color;
		data->color = make_color(value >> 24, value >> 16 & 255,
			value >> 8 & 255, value & 255);
		if (data->color == B_TRANSPARENT_COLOR)
			data->color = kPaperColors[0];
		data->color.alpha = 255;
	}
	return B_OK;
}


static void
read_marks(BNode& node, NoteMarks* marks)
{
	for (int32 i = 0; i < kTagCount; i++) {
		if (node.ReadAttrString(kTagAttributes[i], &marks->tags[i]) != B_OK)
			marks->tags[i] = "";
		// 1.5 wrote 30 bytes, whatever the length was
		marks->tags[i].SetTo(marks->tags[i].String());
	}
	int64 alarm;
	if (node.ReadAttr(kAlarmAttribute, B_INT64_TYPE, 0, &alarm, sizeof(alarm))
			== (ssize_t)sizeof(alarm) && alarm > 0) {
		marks->alarm = alarm;
	}
	BRect frame;
	if (node.ReadAttr(kFrameAttribute, B_RECT_TYPE, 0, &frame, sizeof(frame))
			== (ssize_t)sizeof(frame) && frame.IsValid()) {
		marks->frame = frame;
	}
}


status_t
read_note(const char* path, NoteData* data, NoteMarks* marks)
{
	BFile file(path, B_READ_ONLY);
	status_t status = file.InitCheck();
	if (status != B_OK)
		return status;
	if (!file.IsFile())
		return B_BAD_TYPE;
	off_t size;
	status = file.GetSize(&size);
	if (status != B_OK)
		return status;
	if (size > kLargestNote)
		return B_FILE_TOO_LARGE;
	data->color = kPaperColors[0];
	if (marks != NULL)
		read_marks(file, marks);
	BMessage archive;
	if (archive.Unflatten(&file) != B_OK)
		return B_BAD_TYPE;
	if (archive.what != kNoteWhat) {
		BRect frame;
		if (marks != NULL && !marks->frame.IsValid()
			&& archive.FindRect("_frame", &frame) == B_OK
			&& frame.IsValid()) {
			// only the size; its place was not kept
			marks->frame = frame.OffsetToCopy(B_ORIGIN);
		}
		return read_old_archive(archive, data);
	}
	status = archive.FindMessage("content", &data->content);
	if (status != B_OK || !data->content.HasString("text"))
		return B_BAD_TYPE;
	data->color = archive.GetColor("color", data->color);
	data->color.alpha = 255;
	return B_OK;
}


// #pragma mark - writing


status_t
write_marks(BNode& node, const NoteMarks& marks)
{
	status_t result = B_OK;
	for (int32 i = 0; i < kTagCount; i++) {
		status_t status = B_OK;
		if (marks.tags[i].Length() > 0)
			status = node.WriteAttrString(kTagAttributes[i], &marks.tags[i]);
		else
			node.RemoveAttr(kTagAttributes[i]);
		if (status != B_OK)
			result = status;
	}
	if (marks.alarm > 0) {
		const ssize_t written = node.WriteAttr(kAlarmAttribute, B_INT64_TYPE,
			0, &marks.alarm, sizeof(marks.alarm));
		if (written < 0)
			result = (status_t)written;
	} else
		node.RemoveAttr(kAlarmAttribute);
	// Where the window is does not matter enough to report.
	if (marks.frame.IsValid()) {
		node.WriteAttr(kFrameAttribute, B_RECT_TYPE, 0, &marks.frame,
			sizeof(marks.frame));
	}
	return result;
}


namespace {


struct Attribute {
	std::string			name;
	type_code			type;
	std::vector<char>	data;
};


// The attributes that are not TakeNotes' own, such as the place of the icon
// in its folder or a comment.
void
read_attributes(const char* path, std::vector<Attribute>& attributes)
{
	BNode node(path);
	if (node.InitCheck() != B_OK)
		return;
	char name[B_ATTR_NAME_LENGTH];
	while (node.GetNextAttrName(name) == B_OK) {
		if (strncmp(name, "TAKENOTES:", 10) == 0
			|| strcmp(name, kTypeAttribute) == 0) {
			continue;
		}
		attr_info info;
		if (node.GetAttrInfo(name, &info) != B_OK || info.size < 0
			|| info.size > kLargestAttribute) {
			continue;
		}
		Attribute attribute;
		attribute.name = name;
		attribute.type = info.type;
		attribute.data.resize(info.size);
		if (node.ReadAttr(name, info.type, 0, attribute.data.data(),
				info.size) == (ssize_t)info.size) {
			attributes.push_back(attribute);
		}
	}
}


}	// namespace


status_t
write_note(const char* path, const NoteData& data, const NoteMarks& marks)
{
	BMessage note(kNoteWhat);
	status_t status = note.AddInt32("version", kNoteVersion);
	if (status == B_OK)
		status = note.AddMessage("content", &data.content);
	if (status == B_OK)
		status = note.AddColor("color", data.color);
	if (status != B_OK)
		return status;
	const ssize_t size = note.FlattenedSize();
	if (size < 0)
		return (status_t)size;
	if (size > kLargestNote)
		return B_FILE_TOO_LARGE;
			// read_note() would refuse it
	std::vector<char> buffer(size);
	status = note.Flatten(buffer.data(), size);
	if (status != B_OK)
		return status;

	std::vector<Attribute> attributes;
	read_attributes(path, attributes);
	status = r5_replace_file_typed(path, buffer.data(), size, kNoteType);
	if (status != B_OK)
		return status;

	BNode node(path);
	status = node.InitCheck();
	if (status != B_OK)
		return status;
	for (size_t i = 0; i < attributes.size(); i++) {
		node.WriteAttr(attributes[i].name.c_str(), attributes[i].type, 0,
			attributes[i].data.data(), attributes[i].data.size());
	}
	// A disk without attributes still has the text.
	write_marks(node, marks);
	return B_OK;
}


// #pragma mark - places


status_t
notes_folder(BPath* path, bool create)
{
	status_t status = r5_find_documents_directory(path, create);
	if (status == B_OK)
		status = path->Append("Notes");
	if (status == B_OK && create)
		status = create_directory(path->Path(), 0700);
	return status;
}


static status_t
trash_for(const BEntry& entry, BPath* trash)
{
	entry_ref ref;
	status_t status = entry.GetRef(&ref);
	if (status != B_OK)
		return status;
	BVolume volume(ref.device);
	return find_directory(B_TRASH_DIRECTORY, trash, true, &volume);
}


bool
is_in_trash(const char* path)
{
	BPath trash;
	if (trash_for(BEntry(path), &trash) != B_OK)
		return false;
	BString folder(trash.Path());
	folder << "/";
	return strncmp(path, folder.String(), folder.Length()) == 0;
}


status_t
move_to_trash(const char* path)
{
	BEntry entry(path);
	BPath trash;
	status_t status = trash_for(entry, &trash);
	if (status != B_OK)
		return status;
	BNode node(&entry);
	const BString original(path);
	if (node.InitCheck() == B_OK)
		node.WriteAttrString(kOriginalPathAttribute, &original);
	BDirectory folder(trash.Path());
	const std::string name(BPath(path).Leaf());
	status = B_FILE_EXISTS;
	for (int number = 1; status == B_FILE_EXISTS && number < 1000; number++)
		status = entry.MoveTo(&folder, numbered_name(name, number).c_str());
	if (status != B_OK && node.InitCheck() == B_OK)
		node.RemoveAttr(kOriginalPathAttribute);
	return status;
}
