/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A-Book in the Deskbar, which looks at the clock.
 */


#include <Catalog.h>
#include <Deskbar.h>
#include <MenuItem.h>
#include <MessageRunner.h>
#include <PopUpMenu.h>
#include <Roster.h>
#include <View.h>
#include <Window.h>

#include <R5UI.h>

#include <time.h>

#include <algorithm>

#include "DeskbarItem.h"
#include "ABook.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "DeskbarItem"


static const uint32 kMsgTick = 'abtk';
static const uint32 kMsgOpen = 'abop';
static const bigtime_t kTick = 60000000;


// Lives in Deskbar, which starts it again after every sign in. It only
// starts A-Book when there is a reminder to show.
class ABookDeskbarItem : public BView {
public:
								ABookDeskbarItem(BRect frame);
								ABookDeskbarItem(BMessage* archive);
	virtual						~ABookDeskbarItem();

	static	_EXPORT BArchivable* Instantiate(BMessage* archive);
	virtual	status_t			Archive(BMessage* archive,
									bool deep = true) const;

	virtual	void				AttachedToWindow();
	virtual	void				DetachedFromWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				MouseDown(BPoint where);
	virtual	void				MessageReceived(BMessage* message);

private:
								ABookDeskbarItem(const ABookDeskbarItem&);
			ABookDeskbarItem&	operator=(const ABookDeskbarItem&);

			void				_Tick();
			void				_ShowMenu(BPoint where);

			r5_tray_look		fLook;
			BMessageRunner*		fRunner;
};


// What Deskbar looks up in this file.
extern "C" _EXPORT BView* instantiate_deskbar_item(float maxWidth,
	float maxHeight);


ABookDeskbarItem::ABookDeskbarItem(BRect frame)
	:
	BView(frame, kItemName, B_FOLLOW_LEFT | B_FOLLOW_TOP, B_WILL_DRAW),
	fLook(r5_deskbar_tray_look()),
	fRunner(NULL)
{
}


ABookDeskbarItem::ABookDeskbarItem(BMessage* archive)
	:
	BView(archive),
	fLook(r5_deskbar_tray_look()),
	fRunner(NULL)
{
}


ABookDeskbarItem::~ABookDeskbarItem()
{
	delete fRunner;
}


BArchivable*
ABookDeskbarItem::Instantiate(BMessage* archive)
{
	if (!validate_instantiation(archive, "ABookDeskbarItem"))
		return NULL;
	return new ABookDeskbarItem(archive);
}


status_t
ABookDeskbarItem::Archive(BMessage* archive, bool deep) const
{
	status_t status = BView::Archive(archive, deep);
	archive->RemoveName("class");
	if (status == B_OK)
		status = archive->AddString("class", "ABookDeskbarItem");
	if (status == B_OK)
		status = archive->AddString("add_on", kDeskbarSignature);
	return status;
}


void
ABookDeskbarItem::AttachedToWindow()
{
	BView::AttachedToWindow();
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	fLook = r5_deskbar_tray_look();
	SetToolTip("A-Book");
	const BMessage tick(kMsgTick);
	fRunner = new BMessageRunner(BMessenger(this), &tick, kTick);
}


void
ABookDeskbarItem::DetachedFromWindow()
{
	delete fRunner;
	fRunner = NULL;
	BView::DetachedFromWindow();
}


void
ABookDeskbarItem::Draw(BRect updateRect)
{
	// A sheet of a calendar, in the pen of the other line symbols (24 by 24,
	// 2 wide).
	const BRect bounds = Bounds();
	const float side = std::min(bounds.Width(), bounds.Height()) + 1;
	const float unit = side / 24;
	SetDrawingMode(B_OP_ALPHA);
	SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
	SetHighColor(fLook.style == R5_TRAY_STYLE_SYMBOLS
		? fLook.color : ui_color(B_PANEL_TEXT_COLOR));
	SetPenSize(2 * unit);
	SetLineMode(B_ROUND_CAP, B_ROUND_JOIN);
	const BPoint corner = bounds.LeftTop();
	const auto at = [corner, unit](float x, float y) {
		return BPoint(corner.x + x * unit, corner.y + y * unit);
	};
	StrokeRoundRect(BRect(at(4, 5.5f), at(20, 20)), 2.5f * unit, 2.5f * unit);
	StrokeLine(at(4, 10), at(20, 10));
	StrokeLine(at(8.5f, 3), at(8.5f, 6.5f));
	StrokeLine(at(15.5f, 3), at(15.5f, 6.5f));
}


void
ABookDeskbarItem::MouseDown(BPoint where)
{
	_ShowMenu(ConvertToScreen(where));
}


void
ABookDeskbarItem::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgTick:
			_Tick();
			break;
		case R5_DESKBAR_TRAY_STYLE_CHANGED:
			if (r5_tray_look_update(&fLook, message))
				Invalidate();
			break;
		case kMsgOpen:
			be_roster->Launch(kSignature);
			break;
		case kMsgRemindersOff:
		{
			// Without this item nothing looks at the clock.
			Settings settings;
			settings.Load();
			settings.remind = false;
			settings.Save();
			if (be_roster->IsRunning(kSignature)) {
				BMessenger(kSignature).SendMessage(kMsgRemindersOff);
			}
			BDeskbar().RemoveItem(kItemName);
			break;
		}
		default:
			BView::MessageReceived(message);
			break;
	}
}


void
ABookDeskbarItem::_Tick()
{
	Appointments appointments;
	if (load_appointments(&appointments) != B_OK
		|| due_reminders(appointments, last_reminded(), time(NULL)).empty()) {
		return;
	}
	const char* arguments[] = { kRemindArgument, NULL };
	be_roster->Launch(kSignature, 1, arguments);
}


void
ABookDeskbarItem::_ShowMenu(BPoint where)
{
	BPopUpMenu* menu = new BPopUpMenu("A-Book", false, false);
	menu->SetAsyncAutoDestruct(true);
	menu->AddItem(new BMenuItem(B_TRANSLATE("Open A-Book"),
		new BMessage(kMsgOpen)));
	menu->AddSeparatorItem();
	menu->AddItem(new BMenuItem(B_TRANSLATE("Stop showing reminders"),
		new BMessage(kMsgRemindersOff)));
	menu->SetTargetForItems(this);
	menu->Go(where, true, true, true);
}


BView*
instantiate_deskbar_item(float maxWidth, float maxHeight)
{
	(void)&ABookDeskbarItem::Instantiate;
	return new ABookDeskbarItem(BRect(0, 0, maxHeight - 1, maxHeight - 1));
}


// The file is a program, as Deskbar wants it. It does nothing by itself.
int
main()
{
	return 0;
}
