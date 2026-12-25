/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * TakeNotes in the Deskbar: new notes, and the alarms.
 */


#include "DeskbarItem.h"

#include <Alert.h>
#include <Bitmap.h>
#include <Catalog.h>
#include <Deskbar.h>
#include <Entry.h>
#include <MenuItem.h>
#include <MessageRunner.h>
#include <Path.h>
#include <PopUpMenu.h>
#include <Roster.h>
#include <Window.h>

#include <R5Icons.h>

#include <image.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include <algorithm>

#include "TakeNotes.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "DeskbarItem"


static const char* const kItemName = "TakeNotes";
	// the name that 1.5 had, so there is never more than one

static const uint32 kMsgTick = 'tntk';
static const uint32 kMsgRemove = 'tnrm';
static const uint32 kMsgRemoveAnswer = 'tnra';

static const bigtime_t kTick = 10000000;
static const bigtime_t kRingAgain = 60000000;
	// when TakeNotes did not answer


static status_t
own_file(entry_ref* ref)
{
	image_info info;
	int32 cookie = 0;
	while (get_next_image_info(B_CURRENT_TEAM, &cookie, &info) == B_OK) {
		const char* const text = (const char*)info.text;
		const char* const here = (const char*)&own_file;
		if (here >= text && here < text + info.text_size)
			return get_ref_for_path(info.name, ref);
	}
	return B_ENTRY_NOT_FOUND;
}


static void
launch(const BMessage& message)
{
	BMessage copy(message);
	be_roster->Launch(kSignature, &copy);
}


bool
is_in_deskbar()
{
	return BDeskbar().HasItem(kItemName);
}


status_t
put_in_deskbar()
{
	BDeskbar deskbar;
	if (deskbar.HasItem(kItemName))
		return B_OK;
	entry_ref ref;
	status_t status = own_file(&ref);
	if (status == B_OK)
		status = deskbar.AddItem(&ref);
	return status;
}


status_t
take_out_of_deskbar()
{
	return BDeskbar().RemoveItem(kItemName);
}


DeskbarItem::DeskbarItem(BRect frame)
	:
	BView(frame, kItemName, B_FOLLOW_LEFT | B_FOLLOW_TOP, B_WILL_DRAW),
	fLook(r5_deskbar_tray_look()),
	fIcon(NULL),
	fRunner(NULL),
	fIndexTime(),
	fIndexNode(-1)
{
}


DeskbarItem::DeskbarItem(BMessage* archive)
	:
	BView(archive),
	fLook(r5_deskbar_tray_look()),
	fIcon(NULL),
	fRunner(NULL),
	fIndexTime(),
	fIndexNode(-1)
{
}


DeskbarItem::~DeskbarItem()
{
	delete fRunner;
	delete fIcon;
}


BArchivable*
DeskbarItem::Instantiate(BMessage* archive)
{
	if (!validate_instantiation(archive, "DeskbarItem"))
		return NULL;
	return new DeskbarItem(archive);
}


status_t
DeskbarItem::Archive(BMessage* archive, bool deep) const
{
	status_t status = BView::Archive(archive, deep);
	archive->RemoveName("class");
	if (status == B_OK)
		status = archive->AddString("class", "DeskbarItem");
	if (status == B_OK)
		status = archive->AddString("add_on", kSignature);
	return status;
}


void
DeskbarItem::AttachedToWindow()
{
	BView::AttachedToWindow();
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	fLook = r5_deskbar_tray_look();
	SetToolTip("TakeNotes");
	const BMessage tick(kMsgTick);
	fRunner = new BMessageRunner(BMessenger(this), &tick, kTick);
	// At once as well: an alarm can be from when the computer was off.
	Looper()->PostMessage(kMsgTick, this);
}


void
DeskbarItem::DetachedFromWindow()
{
	delete fRunner;
	fRunner = NULL;
	BView::DetachedFromWindow();
}


void
DeskbarItem::Draw(BRect updateRect)
{
	if (fLook.style == R5_TRAY_STYLE_SYMBOLS) {
		r5_glyph_draw(this, R5_GLYPH_PENCIL, Bounds(), fLook.color);
		return;
	}
	if (fIcon == NULL) {
		entry_ref ref;
		if (own_file(&ref) == B_OK) {
			fIcon = r5_file_icon_bitmap(BPath(&ref).Path(),
				std::min(Bounds().Width(), Bounds().Height()) + 1);
		}
	}
	if (fIcon == NULL)
		return;
	SetDrawingMode(B_OP_ALPHA);
	SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
	DrawBitmap(fIcon, B_ORIGIN);
}


void
DeskbarItem::MouseDown(BPoint where)
{
	_ShowMenu(ConvertToScreen(where));
}


void
DeskbarItem::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgTick:
			_ReadIndex();
			_Ring();
			break;
		case R5_DESKBAR_TRAY_STYLE_CHANGED:
			if (r5_tray_look_update(&fLook, message))
				Invalidate();
			break;
		case kMsgNewNote:
		case kMsgOpenPath:
		case kMsgOpenPanel:
		case kMsgAbout:
			launch(BMessage(*message));
			break;
		case kMsgRemove:
			_Remove();
			break;
		case kMsgRemoveAnswer:
			if (message->GetInt32("which", 0) == 1)
				take_out_of_deskbar();
			break;
		default:
			BView::MessageReceived(message);
			break;
	}
}


void
DeskbarItem::_ReadIndex()
{
	BPath path;
	struct stat info;
	if (index_path(&path) != B_OK || stat(path.Path(), &info) != 0) {
		fNotes.clear();
		fIndexNode = -1;
		return;
	}
	if (info.st_ino == fIndexNode
		&& info.st_mtim.tv_sec == fIndexTime.tv_sec
		&& info.st_mtim.tv_nsec == fIndexTime.tv_nsec) {
		return;
	}
	if (read_index(fNotes) == B_OK) {
		fIndexNode = info.st_ino;
		fIndexTime = info.st_mtim;
	}
}


void
DeskbarItem::_Ring()
{
	const time_t now = time(NULL);
	for (size_t i = 0; i < fNotes.size(); i++) {
		const IndexedNote& note = fNotes[i];
		if (note.alarm == 0 || note.alarm > now)
			continue;
		const std::map<BString, bigtime_t>::iterator rung
			= fRung.find(note.path);
		if (rung != fRung.end()
			&& system_time() - rung->second < kRingAgain) {
			continue;
		}
		fRung[note.path] = system_time();
		BMessage ring(kMsgRing);
		ring.AddString("path", note.path);
		ring.AddString("title", note.title);
		ring.AddInt64("alarm", note.alarm);
		launch(ring);
	}
}


void
DeskbarItem::_ShowMenu(BPoint where)
{
	_ReadIndex();
	BPopUpMenu* menu = new BPopUpMenu("TakeNotes", false, false);
	menu->SetAsyncAutoDestruct(true);
	menu->AddItem(new BMenuItem(B_TRANSLATE("New note"),
		new BMessage(kMsgNewNote)));
	BMenu* recent = new BMenu(B_TRANSLATE("Notes"));
	const int32 count = add_recent_notes(recent);
	recent->SetTargetForItems(this);
	menu->AddItem(recent);
	recent->Superitem()->SetEnabled(count > 0);
	menu->AddItem(new BMenuItem(B_TRANSLATE("Open" B_UTF8_ELLIPSIS),
		new BMessage(kMsgOpenPanel)));

	// The notes that belong to a program, while it runs.
	bool first = true;
	std::vector<BString> done;
	for (size_t i = 0; i < fNotes.size(); i++) {
		for (int32 j = 0; j < fNotes[i].programs.CountStrings(); j++) {
			const BString signature(fNotes[i].programs.StringAt(j));
			app_info info;
			if (std::find(done.begin(), done.end(), signature) != done.end()
				|| be_roster->GetAppInfo(signature, &info) != B_OK
				|| !be_roster->IsRunning(signature)) {
				continue;
			}
			done.push_back(signature);
			BMenu* notes = new BMenu(info.ref.name);
			for (size_t k = i; k < fNotes.size(); k++) {
				if (!fNotes[k].programs.HasString(signature))
					continue;
				BMessage* open = new BMessage(kMsgOpenPath);
				open->AddString("path", fNotes[k].path);
				notes->AddItem(new BMenuItem(fNotes[k].title, open));
			}
			notes->SetTargetForItems(this);
			if (first)
				menu->AddSeparatorItem();
			first = false;
			menu->AddItem(notes);
		}
	}

	menu->AddSeparatorItem();
	menu->AddItem(new BMenuItem(
		B_TRANSLATE("About TakeNotes" B_UTF8_ELLIPSIS),
		new BMessage(kMsgAbout)));
	menu->AddItem(new BMenuItem(B_TRANSLATE("Remove from the Deskbar"),
		new BMessage(kMsgRemove)));
	menu->SetTargetForItems(this);
	menu->Go(where, true, true, true);
}


void
DeskbarItem::_Remove()
{
	bool alarms = false;
	for (size_t i = 0; i < fNotes.size(); i++)
		alarms = alarms || fNotes[i].alarm > 0;
	if (!alarms) {
		take_out_of_deskbar();
		return;
	}
	BAlert* alert = new BAlert("TakeNotes",
		B_TRANSLATE("You still have alarms. They ring from here. Without "
			"this item, no alarm rings until you start TakeNotes again."),
		B_TRANSLATE("Cancel"), B_TRANSLATE("Remove"), NULL,
		B_WIDTH_AS_USUAL, B_WARNING_ALERT);
	alert->SetShortcut(0, B_ESCAPE);
	alert->Go(new BInvoker(new BMessage(kMsgRemoveAnswer), this));
}


extern "C" _EXPORT BView*
instantiate_deskbar_item(float maxWidth, float maxHeight)
{
	(void)&DeskbarItem::Instantiate;
	return new DeskbarItem(BRect(0, 0, maxHeight - 1, maxHeight - 1));
}
