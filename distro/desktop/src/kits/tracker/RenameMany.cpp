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
#include <syslog.h>

#include <algorithm>
#include <map>
#include <set>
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
//
// A name that a file of this same rename has now is free: that file gets
// another name, and FSRenameMany() renames it first. So "2, 1" numbered
// again becomes "1, 2", not "2, 3". A file that `keep` marks is not renamed
// (Enter refused it), and its name stays taken.
static void
plan_names(const RenameManyState& state, const char* pattern,
	std::vector<BString>& names, const std::vector<bool>* keep = NULL)
{
	names.clear();

	std::set<node_ref> moving;
	std::vector<node_ref> nodes(state.refs.size());
	for (size_t i = 0; i < state.refs.size(); i++) {
		BEntry(&state.refs[i]).GetNodeRef(&nodes[i]);
		if (keep == NULL || !(*keep)[i])
			moving.insert(nodes[i]);
	}

	int32 number = 1;
	for (size_t i = 0; i < state.refs.size(); i++) {
		if (keep != NULL && (*keep)[i]) {
			names.push_back(BString());
			continue;
		}

		BEntry entry(&state.refs[i]);
		const node_ref& own = nodes[i];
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
					&& (existingNode == own
						|| moving.find(existingNode) != moving.end()))) {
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
	// not static: BStringFormat has no lock, and ICU sets up its
	// plural rules on first use; several threads share a static
	BStringFormat format(B_TRANSLATE("{0, plural,"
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

	// What Enter refuses is known before the names are chosen, so no other
	// file is given the name of one that stays (A5): the same checks as for
	// one file, and a well-known folder asks once.
	std::vector<bool> keep(state.refs.size(), false);
	int32 confirmed = 0;
	for (size_t i = 0; i < state.refs.size(); i++) {
		const entry_ref& ref = state.refs[i];
		Model model(&ref);
		BEntry entry(&ref);
		keep[i] = model.InitCheck() != B_OK || entry.InitCheck() != B_OK
			|| model.HasLocalizedName() || model.IsDesktop() || model.IsRoot()
			|| model.IsTrash() || model.IsVirtualDirectory() || model.IsVolume()
			|| BVolume(ref.device).IsReadOnly();
		if (!keep[i] && !ConfirmChangeIfWellKnownDirectory(&entry, kRename,
				false, &confirmed)) {
			keep[i] = true;
		}
	}

	std::vector<BString> names;
	plan_names(state, pattern, names, &keep);

	// a name that is too long stays empty (A6): that file fails
	std::vector<RenameManyItem> renames;
	BString failed;
	int32 failedCount = 0;
	for (size_t i = 0; i < state.refs.size(); i++) {
		const entry_ref& ref = state.refs[i];
		if (keep[i] || names[i] == ref.name)
			continue;
		if (names[i].IsEmpty()) {
			syslog(LOG_WARNING, "Tracker: could not rename \"%s\": %s",
				ref.name, strerror(B_NAME_TOO_LONG));
			if (failedCount < 10)
				failed << "\n" << ref.name;
			failedCount++;
			continue;
		}
		RenameManyItem item;
		item.from = ref;
		item.to = names[i];
		item.status = B_OK;
		renames.push_back(item);
	}

	// in an order in which a name is freed before it is taken
	FSRenameMany(renames);

	RenameManyUndo undo;
	int32 renamed = 0;
	for (size_t i = 0; i < renames.size(); i++) {
		const RenameManyItem& item = renames[i];
		if (item.status == B_OK) {
			// only what really was renamed goes into the undo step (A6)
			undo.Add(BEntry(&item.from), item.to.String());
			renamed++;
		} else {
			syslog(LOG_WARNING, "Tracker: could not rename \"%s\" to \"%s\": %s",
				item.from.name, item.to.String(), strerror(item.status));
			if (failedCount < 10)
				failed << "\n" << item.from.name;
			failedCount++;
		}
	}
	if (renamed == 0)
		undo.Remove();

	if (failedCount > 0) {
		// not static: BStringFormat has no lock, and ICU sets up its
		// plural rules on first use; several threads share a static
		BStringFormat format(B_TRANSLATE("{0, plural,"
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
