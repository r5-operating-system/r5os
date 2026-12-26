/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A person as a file, the way Haiku's People and Sendan know it.
 */


#include "PersonFile.h"

#include <Bitmap.h>
#include <BitmapStream.h>
#include <Directory.h>
#include <File.h>
#include <FindDirectory.h>
#include <NodeInfo.h>
#include <Path.h>
#include <TranslationUtils.h>
#include <TranslatorFormats.h>
#include <TranslatorRoster.h>
#include <View.h>
#include <Volume.h>

#include <fs_attr.h>
#include <math.h>
#include <string.h>

#include <algorithm>
#include <memory>


static const char* const kPersonType = "application/x-person";
static const char* const kOriginalPathAttribute = "_trk/original_path";
	// of Tracker, to put a file back

static const int kMostNames = 1000;
static const off_t kLargestPicture = 32 * 1024 * 1024;
static const float kPictureSide = 512;
	// pixels; a photo of a camera is a hundred times what is shown


static BString
numbered(const BString& name, int number)
{
	BString result(name);
	if (number > 1)
		result << " " << number;
	return result;
}


// Moves a file. When the name is taken, it gets a number.
static status_t
move_numbered(BEntry& entry, BDirectory& folder, const char* name)
{
	status_t status = B_FILE_EXISTS;
	for (int number = 1; status == B_FILE_EXISTS && number < kMostNames;
			number++) {
		status = entry.MoveTo(&folder, numbered(name, number));
	}
	return status;
}


Person::Person()
	:
	node(-1),
	modified(0),
	values(kPersonFieldCount)
{
}


status_t
Person::Load(const entry_ref& from)
{
	BNode file(&from);
	status_t status = file.InitCheck();
	if (status != B_OK)
		return status;
	char type[B_MIME_TYPE_LENGTH];
	if (BNodeInfo(&file).GetType(type) != B_OK
		|| strcasecmp(type, kPersonType) != 0) {
		return B_BAD_TYPE;
	}
	struct stat info;
	status = file.GetStat(&info);
	if (status != B_OK)
		return status;
	ref = from;
	node = info.st_ino;
	modified = info.st_mtime;
	for (int i = 0; i < kPersonFieldCount; i++) {
		BString text;
		file.ReadAttrString(kPersonFields[i].attribute, &text);
		if (text.IsEmpty() && kPersonFields[i].other != NULL)
			file.ReadAttrString(kPersonFields[i].other, &text);
		values[i] = text.String();
	}
	return B_OK;
}


static status_t
write_value(BNode& file, const char* attribute, const std::string& value)
{
	if (value.empty()) {
		const status_t status = file.RemoveAttr(attribute);
		return status == B_ENTRY_NOT_FOUND ? B_OK : status;
	}
	const BString text(value.c_str());
	return file.WriteAttrString(attribute, &text);
}


static status_t
create_file(const char* path, const std::string& name, entry_ref* ref)
{
	BDirectory folder(path);
	status_t status = folder.InitCheck();
	if (status != B_OK)
		return status;
	const BString wanted(file_name_for(name).c_str());
	BFile file;
	status = B_FILE_EXISTS;
	BString used;
	for (int number = 1; status == B_FILE_EXISTS && number < kMostNames;
			number++) {
		used = numbered(wanted, number);
		status = folder.CreateFile(used, &file, true);
	}
	if (status == B_OK)
		status = BNodeInfo(&file).SetType(kPersonType);
	BEntry entry(&folder, used);
	return status == B_OK ? entry.GetRef(ref) : status;
}


status_t
Person::Save(const PersonValues& changed, const char* folder)
{
	const std::string before = file_name_for(Name());
	const std::string after = file_name_for(shown_name(changed));
	status_t status = B_OK;
	if (IsNew()) {
		status = create_file(folder, shown_name(changed), &ref);
		if (status != B_OK)
			return status;
	}
	BNode file(&ref);
	status = file.InitCheck();
	for (int i = 0; status == B_OK && i < kPersonFieldCount; i++) {
		if (changed[i] == values[i])
			continue;
		const PersonField& field = kPersonFields[i];
		status = write_value(file, field.attribute, changed[i]);
		// Another program reads the other name, so that one follows.
		attr_info info;
		if (status == B_OK && field.other != NULL
			&& file.GetAttrInfo(field.other, &info) == B_OK) {
			status = write_value(file, field.other, changed[i]);
		}
		if (status == B_OK)
			values[i] = changed[i];
	}
	struct stat info;
	if (status == B_OK)
		status = file.GetStat(&info);
	if (status != B_OK)
		return status;
	node = info.st_ino;
	modified = info.st_mtime;

	bool ours = false;
	for (int number = 1; !ours && number < kMostNames; number++)
		ours = numbered(before.c_str(), number) == ref.name;
	if (ours && before != after) {
		BEntry entry(&ref);
		BDirectory parent;
		if (entry.GetParent(&parent) == B_OK
			&& move_numbered(entry, parent, after.c_str()) == B_OK) {
			entry.GetRef(&ref);
		}
		// Without the new name everything is still saved.
	}
	return B_OK;
}


status_t
people_folder(BString* path)
{
	BPath folder;
	status_t status = find_directory(B_USER_DIRECTORY, &folder);
	if (status == B_OK)
		status = folder.Append("people");
	if (status == B_OK)
		status = create_directory(folder.Path(), 0755);
	if (status == B_OK)
		*path = folder.Path();
	return status;
}


void
load_people(const char* path, std::vector<Person>& people)
{
	BDirectory folder(path);
	entry_ref ref;
	while (folder.GetNextRef(&ref) == B_OK) {
		Person person;
		if (person.Load(ref) == B_OK)
			people.push_back(person);
	}
}


// #pragma mark - the picture


BBitmap*
read_picture(const entry_ref& ref)
{
	BFile file(&ref, B_READ_ONLY);
	off_t size = 0;
	if (file.GetSize(&size) != B_OK || size < 1 || size > kLargestPicture)
		return NULL;
	return BTranslationUtils::GetBitmap(&file);
}


// Not larger than is of use, on white: a JPEG has no transparency.
static BBitmap*
smaller_picture(const BBitmap* picture)
{
	const BRect from = picture->Bounds();
	const float width = from.Width() + 1;
	const float height = from.Height() + 1;
	const float scale = std::min(1.0f,
		kPictureSide / std::max(width, height));
	const BRect to(0, 0, std::max(1.0f, roundf(width * scale)) - 1,
		std::max(1.0f, roundf(height * scale)) - 1);
	BBitmap* const result = new BBitmap(to, B_BITMAP_ACCEPTS_VIEWS, B_RGB32);
	BView* const view = new BView(to, "", B_FOLLOW_NONE, 0);
	result->AddChild(view);
	if (result->InitCheck() != B_OK || !result->Lock()) {
		delete result;
		return NULL;
	}
	view->SetHighColor(255, 255, 255);
	view->FillRect(to);
	view->SetDrawingMode(B_OP_ALPHA);
	view->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
	view->DrawBitmap(picture, from, to, B_FILTER_BITMAP_BILINEAR);
	view->Sync();
	result->RemoveChild(view);
	delete view;
	result->Unlock();
	return result;
}


status_t
write_picture(const entry_ref& ref, BBitmap* picture)
{
	// First the whole picture, then the file: what fails before that leaves
	// the picture that was there.
	BMallocIO data;
	if (picture != NULL) {
		BBitmap* const smaller = smaller_picture(picture);
		if (smaller == NULL)
			return B_NO_MEMORY;
		BBitmapStream stream(smaller);
			// takes the bitmap
		const status_t status = BTranslatorRoster::Default()->Translate(
			&stream, NULL, NULL, &data, B_JPEG_FORMAT);
		if (status != B_OK)
			return status;
	}
	BFile file(&ref, B_READ_WRITE);
	status_t status = file.InitCheck();
	if (status == B_OK)
		status = file.SetSize(data.BufferLength());
	if (status != B_OK || data.BufferLength() == 0)
		return status;
	return file.WriteAtExactly(0, data.Buffer(), data.BufferLength());
}


// #pragma mark - Trash


status_t
move_to_trash(const entry_ref& ref)
{
	BVolume volume(ref.device);
	BPath trash;
	status_t status = find_directory(B_TRASH_DIRECTORY, &trash, true, &volume);
	if (status != B_OK)
		return status;
	BEntry entry(&ref);
	BNode node(&entry);
	BPath path;
	if (entry.GetPath(&path) == B_OK && node.InitCheck() == B_OK) {
		const BString original(path.Path());
		node.WriteAttrString(kOriginalPathAttribute, &original);
	}
	BDirectory folder(trash.Path());
	status = move_numbered(entry, folder, ref.name);
	if (status != B_OK && node.InitCheck() == B_OK)
		node.RemoveAttr(kOriginalPathAttribute);
	return status;
}
