/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Renaming many files at once (docs/design/TRACKER-2027.md, section 3b).
 */


#include "RenameMany.h"

#include <Catalog.h>
#include <Directory.h>
#include <Entry.h>
#include <Locale.h>
#include <StringFormat.h>

#include <stdio.h>
#include <string.h>

#include <vector>

#include "CountView.h"
#include "FSUndoRedo.h"
#include "Model.h"
#include "Pose.h"
#include "PoseList.h"
#include "PoseView.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "RenameMany"


namespace BPrivate {


static BPoseView* sView = NULL;
static std::vector<entry_ref> sRefs;
static std::vector<bool> sIsFolder;


// "Lake.jpg" -> ".jpg"; a folder or ".profile" has none
static BString
extension_of(const char* name, bool folder)
{
	if (folder || name == NULL)
		return BString();
	const char* dot = strrchr(name, '.');
	if (dot == NULL || dot == name)
		return BString();
	return BString(dot);
}


// The pattern with number `number` in it: at the "#" run, with as many
// digits, or after a space at the end.
static BString
name_for(const char* pattern, int32 number)
{
	BString base(pattern);
	int32 start = base.FindFirst('#');
	if (start < 0) {
		BString name(base);
		name << " " << number;
		return name;
	}
	int32 end = start;
	while (end < base.Length() && base[end] == '#')
		end++;
	char digits[32];
	snprintf(digits, sizeof(digits), "%0*" B_PRId32, (int)(end - start),
		number);
	BString name;
	base.CopyInto(name, 0, start);
	name << digits;
	BString rest;
	base.CopyInto(rest, end, base.Length() - end);
	name << rest;
	return name;
}


void
rename_many_begin(BPoseView* view)
{
	sView = view;
	sRefs.clear();
	sIsFolder.clear();

	// the selected files in the window's order
	PoseList* poses = view->CurrentPoseList();
	for (int32 i = 0; i < poses->CountItems(); i++) {
		BPose* pose = poses->ItemAt(i);
		if (!pose->IsSelected())
			continue;
		Model* model = pose->TargetModel();
		if (model == NULL || model->IsVolume() || model->IsRoot()
			|| model->IsTrash()) {
			continue;
		}
		sRefs.push_back(*model->EntryRef());
		sIsFolder.push_back(model->IsDirectory());
	}
	if (sRefs.size() < 2)
		sView = NULL;
}


bool
rename_many_active(const BPoseView* view)
{
	return view != NULL && sView == view;
}


void
rename_many_end(BPoseView* view)
{
	if (sView != view)
		return;
	sView = NULL;
	sRefs.clear();
	sIsFolder.clear();
	if (view->CountView() != NULL)
		view->CountView()->SetTypeAhead("");
}


BString
rename_many_first_base()
{
	if (sRefs.empty())
		return BString();
	BString name(sRefs[0].name);
	BString extension = extension_of(sRefs[0].name, sIsFolder[0]);
	name.Truncate(name.Length() - extension.Length());
	return name;
}


void
rename_many_update_hint(BPoseView* view, const char* pattern)
{
	if (!rename_many_active(view) || view->CountView() == NULL)
		return;

	size_t count = sRefs.size();
	BString first = name_for(pattern, 1);
	first << extension_of(sRefs[0].name, sIsFolder[0]);
	BString last = name_for(pattern, count);
	last << extension_of(sRefs[count - 1].name, sIsFolder[count - 1]);

	static BStringFormat format(B_TRANSLATE("{0, plural,"
		"other{# files: %first \xE2\x80\xA6 %last \xC2\xB7 Enter renames, "
		"Esc cancels}}"));
	BString hint;
	format.Format(hint, (int32)count);
	hint.ReplaceFirst("%first", first);
	hint.ReplaceFirst("%last", last);
	view->CountView()->SetTypeAhead(hint.String());
}


status_t
rename_many_commit(BPoseView* view, const char* pattern)
{
	if (!rename_many_active(view) || pattern == NULL || pattern[0] == '\0')
		return B_BAD_VALUE;

	RenameManyUndo undo;
	int32 renamed = 0;
	int32 number = 1;
	for (size_t i = 0; i < sRefs.size(); i++) {
		BEntry entry(&sRefs[i]);
		BDirectory folder;
		if (entry.InitCheck() != B_OK || entry.GetParent(&folder) != B_OK)
			continue;
		BString extension = extension_of(sRefs[i].name, sIsFolder[i]);

		// a name that is taken skips that number: nothing is overwritten
		BString name;
		while (true) {
			name = name_for(pattern, number++);
			name << extension;
			if (name == sRefs[i].name || !folder.Contains(name.String()))
				break;
			if (number > 100000)
				break;
		}
		if (name == sRefs[i].name || folder.Contains(name.String()))
			continue;

		undo.Add(entry, name.String());
		if (entry.Rename(name.String()) == B_OK)
			renamed++;
	}
	if (renamed == 0)
		undo.Remove();
	return renamed > 0 ? B_OK : B_ERROR;
}


} // namespace BPrivate
