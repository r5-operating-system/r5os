/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Renaming many files at once (docs/design/TRACKER-2027.md, section 3b).
 */


#include "RenameMany.h"

#include <Alert.h>
#include <Autolock.h>
#include <Catalog.h>
#include <Directory.h>
#include <Entry.h>
#include <Locale.h>
#include <StringFormat.h>
#include <Volume.h>

#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <map>
#include <vector>

#include "CountView.h"
#include "FSUndoRedo.h"
#include "FSUtils.h"
#include "Model.h"
#include "Pose.h"
#include "PoseList.h"
#include "PoseView.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "RenameMany"


namespace BPrivate {


// One state per window: every Tracker window has its own thread, so two
// windows can rename at the same time (#4931, A9).
struct RenameManyState {
	std::vector<entry_ref>	refs;
	std::vector<bool>		isFolder;
	BString					base;
	bool					confirmed = false;
		// Enter was pressed; leaving the field changes nothing (A4)
};

static BLocker sLock("rename many");
static std::map<const BPoseView*, RenameManyState> sStates;


static bool
get_state(const BPoseView* view, RenameManyState& state)
{
	BAutolock locker(sLock);
	auto found = sStates.find(view);
	if (found == sStates.end())
		return false;
	state = found->second;
	return true;
}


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
	// at most 16 digits, so the number always fits (#4935, O2)
	char digits[32];
	snprintf(digits, sizeof(digits), "%0*" B_PRId32,
		(int)std::min(end - start, (int32)16), number);
	BString name;
	base.CopyInto(name, 0, start);
	name << digits;
	BString rest;
	base.CopyInto(rest, end, base.Length() - end);
	name << rest;
	return name;
}


// The real new names, once, for the hint and for Enter alike (A8). A name
// taken by another file skips that number; the file's own name, also when
// only the case differs on FAT, is not taken (A7). A name that is too long
// stays empty, and that file is not renamed (A6).
static void
plan_names(const RenameManyState& state, const char* pattern,
	std::vector<BString>& names)
{
	names.clear();
	int32 number = 1;
	for (size_t i = 0; i < state.refs.size(); i++) {
		BEntry entry(&state.refs[i]);
		node_ref own;
		entry.GetNodeRef(&own);
		BDirectory folder;
		entry.GetParent(&folder);
		BString extension = extension_of(state.refs[i].name,
			state.isFolder[i]);

		BString name;
		while (number <= 100000) {
			name = name_for(pattern, number++);
			name << extension;
			BEntry existing;
			node_ref existingNode;
			if (folder.FindEntry(name.String(), &existing) != B_OK
				|| (existing.GetNodeRef(&existingNode) == B_OK
					&& existingNode == own)) {
				break;
			}
			name = "";
		}
		if (name.Length() >= B_FILE_NAME_LENGTH)
			name = "";
		names.push_back(name);
	}
}


void
rename_many_begin(BPoseView* view)
{
	RenameManyState state;

	// the selected files in the window's order
	int32 count = view->CountItems();
	for (int32 i = 0; i < count; i++) {
		BPose* pose = view->PoseAtIndex(i);
		if (pose == NULL || !pose->IsSelected())
			continue;
		Model* model = pose->TargetModel();
		if (model == NULL || model->IsVolume() || model->IsRoot()
			|| model->IsTrash()) {
			continue;
		}
		state.refs.push_back(*model->EntryRef());
		state.isFolder.push_back(model->IsDirectory());
	}

	BAutolock locker(sLock);
	if (state.refs.size() < 2) {
		sStates.erase(view);
		return;
	}
	BString name(state.refs[0].name);
	BString extension = extension_of(state.refs[0].name, state.isFolder[0]);
	name.Truncate(name.Length() - extension.Length());
	state.base = name;
	sStates[view] = state;
}


bool
rename_many_active(const BPoseView* view)
{
	BAutolock locker(sLock);
	return view != NULL && sStates.find(view) != sStates.end();
}


void
rename_many_confirm(const BPoseView* view)
{
	BAutolock locker(sLock);
	auto found = sStates.find(view);
	if (found != sStates.end())
		found->second.confirmed = true;
}


void
rename_many_end(BPoseView* view)
{
	{
		BAutolock locker(sLock);
		if (sStates.erase(view) == 0)
			return;
	}
	if (view->CountView() != NULL)
		view->CountView()->SetTypeAhead("");
}


BString
rename_many_first_base(const BPoseView* view)
{
	RenameManyState state;
	if (!get_state(view, state))
		return BString();
	return state.base;
}


void
rename_many_update_hint(BPoseView* view, const char* pattern)
{
	RenameManyState state;
	if (view->CountView() == NULL || !get_state(view, state))
		return;

	std::vector<BString> names;
	plan_names(state, pattern, names);
	BString first;
	BString last;
	int32 count = 0;
	for (size_t i = 0; i < names.size(); i++) {
		if (names[i].IsEmpty())
			continue;
		if (count++ == 0)
			first = names[i];
		last = names[i];
	}

	// one file and no file have their own line (#4935, O6)
	static BStringFormat format(B_TRANSLATE("{0, plural,"
		"=0{No file can get this name \xC2\xB7 Esc cancels}"
		"one{# file: %first \xC2\xB7 Enter renames, Esc cancels}"
		"other{# files: %first \xE2\x80\xA6 %last \xC2\xB7 Enter renames, "
		"Esc cancels}}"));
	BString hint;
	format.Format(hint, count);
	hint.ReplaceFirst("%first", first);
	hint.ReplaceFirst("%last", last);
	view->CountView()->SetTypeAhead(hint.String());
}


// A name that only differs in case on FAT or exFAT is found as the file
// itself, and Rename() without clobber refuses it. That one goes through a
// free temporary name; if the last step fails, the old name comes back
// (#4935, O4).
static status_t
rename_one(BEntry& entry, const entry_ref& ref, const BString& name)
{
	BDirectory folder;
	BEntry existing;
	node_ref own;
	node_ref existingNode;
	if (entry.GetNodeRef(&own) != B_OK || entry.GetParent(&folder) != B_OK
		|| folder.FindEntry(name.String(), &existing) != B_OK
		|| existing.GetNodeRef(&existingNode) != B_OK
		|| existingNode != own) {
		return entry.Rename(name.String());
	}

	BString temp;
	for (int32 i = 0; i < 100; i++) {
		temp.SetToFormat(".r5-rename-%" B_PRId32 "-%" B_PRId32,
			find_thread(NULL), i);
		if (!folder.Contains(temp.String()))
			break;
		temp = "";
	}
	if (temp.IsEmpty())
		return B_FILE_EXISTS;

	status_t status = entry.Rename(temp.String());
	if (status != B_OK)
		return status;

	status = entry.Rename(name.String());
	if (status != B_OK)
		entry.Rename(ref.name);
	return status;
}


static void
show_alert(const char* text)
{
	BAlert* alert = new BAlert("", text, B_TRANSLATE("OK"), NULL, NULL,
		B_WIDTH_AS_USUAL, B_WARNING_ALERT);
	alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
	alert->Go();
}


status_t
rename_many_commit(BPoseView* view, const char* pattern)
{
	RenameManyState state;
	if (!get_state(view, state) || pattern == NULL || pattern[0] == '\0')
		return B_BAD_VALUE;

	// only Enter renames (A4); Enter on the unchanged name numbers the
	// files with it (#4935, O3)
	if (!state.confirmed)
		return B_CANCELED;

	// "a/b" would move the files into the folder "a" (A10)
	if (strchr(pattern, '/') != NULL) {
		show_alert(B_TRANSLATE("A name cannot contain \"/\"."));
		return B_BAD_VALUE;
	}

	std::vector<BString> names;
	plan_names(state, pattern, names);

	RenameManyUndo undo;
	int32 renamed = 0;
	int32 confirmed = 0;
	BString failed;
	int32 failedCount = 0;
	for (size_t i = 0; i < state.refs.size(); i++) {
		const entry_ref& ref = state.refs[i];
		const BString& name = names[i];
		if (name == ref.name)
			continue;

		// the same checks as for one file (A5): what that refuses is left
		// out, a well-known folder asks once
		Model model(&ref);
		BEntry entry(&ref);
		bool refused = model.InitCheck() != B_OK || entry.InitCheck() != B_OK
			|| model.HasLocalizedName() || model.IsDesktop() || model.IsRoot()
			|| model.IsTrash() || model.IsVirtualDirectory() || model.IsVolume()
			|| BVolume(ref.device).IsReadOnly();
		if (refused)
			continue;
		if (!ConfirmChangeIfWellKnownDirectory(&entry, kRename, false,
				&confirmed)) {
			continue;
		}

		status_t status = name.IsEmpty() ? B_NAME_TOO_LONG
			: rename_one(entry, ref, name);
		if (status == B_OK) {
			// only what really was renamed goes into the undo step (A6)
			undo.Add(BEntry(&ref), name.String());
			renamed++;
		} else {
			if (failedCount < 10)
				failed << "\n" << ref.name;
			failedCount++;
		}
	}
	if (renamed == 0)
		undo.Remove();

	if (failedCount > 0) {
		static BStringFormat format(B_TRANSLATE("{0, plural,"
			"one{This file could not be renamed:}"
			"other{These # files could not be renamed:}}"));
		BString text;
		format.Format(text, failedCount);
		text << failed;
		if (failedCount > 10)
			text << "\n\xE2\x80\xA6";
		show_alert(text.String());
	}
	return renamed > 0 ? B_OK : B_ERROR;
}


} // namespace BPrivate
