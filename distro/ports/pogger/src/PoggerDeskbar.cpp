/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Pogger in the Deskbar, which looks at the clock.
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
#include "Pogger.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "DeskbarItem"


static const uint32 kMsgTick = 'pgtk';
static const uint32 kMsgStop = 'pgsp';
static const bigtime_t kTick = 60000000;


// Lives in Deskbar, which starts it again after every sign in. It only
// starts the updater when it is time: that needs the network, and Deskbar
// does not have to load that.
class PoggerDeskbarItem : public BView {
public:
								PoggerDeskbarItem(BRect frame);
								PoggerDeskbarItem(BMessage* archive);
	virtual						~PoggerDeskbarItem();

	static	_EXPORT BArchivable* Instantiate(BMessage* archive);
	virtual	status_t			Archive(BMessage* archive,
									bool deep = true) const;

	virtual	void				AttachedToWindow();
	virtual	void				DetachedFromWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				MouseDown(BPoint where);
	virtual	void				MessageReceived(BMessage* message);

private:
								PoggerDeskbarItem(const PoggerDeskbarItem&);
			PoggerDeskbarItem&	operator=(const PoggerDeskbarItem&);

			void				_Tick();
			void				_ShowMenu(BPoint where);

			r5_tray_look		fLook;
			BMessageRunner*		fRunner;
};


// What Deskbar looks up in this file.
extern "C" _EXPORT BView* instantiate_deskbar_item(float maxWidth,
	float maxHeight);


static void
launch(const char* signature, uint32 what)
{
	BMessage message(what);
	be_roster->Launch(signature, &message);
}


PoggerDeskbarItem::PoggerDeskbarItem(BRect frame)
	:
	BView(frame, kItemName, B_FOLLOW_LEFT | B_FOLLOW_TOP, B_WILL_DRAW),
	fLook(r5_deskbar_tray_look()),
	fRunner(NULL)
{
}


PoggerDeskbarItem::PoggerDeskbarItem(BMessage* archive)
	:
	BView(archive),
	fLook(r5_deskbar_tray_look()),
	fRunner(NULL)
{
}


PoggerDeskbarItem::~PoggerDeskbarItem()
{
	delete fRunner;
}


BArchivable*
PoggerDeskbarItem::Instantiate(BMessage* archive)
{
	if (!validate_instantiation(archive, "PoggerDeskbarItem"))
		return NULL;
	return new PoggerDeskbarItem(archive);
}


status_t
PoggerDeskbarItem::Archive(BMessage* archive, bool deep) const
{
	status_t status = BView::Archive(archive, deep);
	archive->RemoveName("class");
	if (status == B_OK)
		status = archive->AddString("class", "PoggerDeskbarItem");
	if (status == B_OK)
		status = archive->AddString("add_on", kDeskbarSignature);
	return status;
}


void
PoggerDeskbarItem::AttachedToWindow()
{
	BView::AttachedToWindow();
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	fLook = r5_deskbar_tray_look();
	SetToolTip("Pogger");
	const BMessage tick(kMsgTick);
	fRunner = new BMessageRunner(BMessenger(this), &tick, kTick);
}


void
PoggerDeskbarItem::DetachedFromWindow()
{
	delete fRunner;
	fRunner = NULL;
	BView::DetachedFromWindow();
}


void
PoggerDeskbarItem::Draw(BRect updateRect)
{
	// The mark of a feed: a dot and two waves, in the pen of the other line
	// symbols (24 by 24, 2 wide).
	const BRect bounds = Bounds();
	const float side = std::min(bounds.Width(), bounds.Height()) + 1;
	const float unit = side / 24;
	const BPoint corner(bounds.left + 5.5f * unit, bounds.top + 18.5f * unit);
	SetDrawingMode(B_OP_ALPHA);
	SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
	SetHighColor(fLook.style == R5_TRAY_STYLE_SYMBOLS
		? fLook.color : ui_color(B_PANEL_TEXT_COLOR));
	SetPenSize(2 * unit);
	SetLineMode(B_ROUND_CAP, B_ROUND_JOIN);
	FillEllipse(corner, 1.75f * unit, 1.75f * unit);
	StrokeArc(corner, 7 * unit, 7 * unit, 0, 90);
	StrokeArc(corner, 13 * unit, 13 * unit, 0, 90);
}


void
PoggerDeskbarItem::MouseDown(BPoint where)
{
	_ShowMenu(ConvertToScreen(where));
}


void
PoggerDeskbarItem::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgTick:
			_Tick();
			break;
		case R5_DESKBAR_TRAY_STYLE_CHANGED:
			if (r5_tray_look_update(&fLook, message))
				Invalidate();
			break;
		case kMsgShowWindow:
		case kMsgSettings:
			launch(kSignature, message->what);
			break;
		case kMsgUpdate:
			launch(kUpdaterSignature, kMsgUpdate);
			break;
		case kMsgStop:
		{
			// Without this item nothing looks at the clock.
			Settings settings;
			settings.Load();
			settings.interval = 0;
			settings.Save();
			BDeskbar().RemoveItem(kItemName);
			break;
		}
		default:
			BView::MessageReceived(message);
			break;
	}
}


void
PoggerDeskbarItem::_Tick()
{
	Settings settings;
	settings.Load();
	const int64 minutes = interval_minutes(settings.interval);
	if (minutes == 0)
		return;
	const int64 now = time(NULL);
	const int64 last = last_update();
	// A time that is still to come is from before the clock was set right.
	if (last > now || now - last >= minutes * 60)
		launch(kUpdaterSignature, kMsgUpdate);
}


void
PoggerDeskbarItem::_ShowMenu(BPoint where)
{
	BPopUpMenu* menu = new BPopUpMenu("Pogger", false, false);
	menu->SetAsyncAutoDestruct(true);
	menu->AddItem(new BMenuItem(B_TRANSLATE("Open Pogger"),
		new BMessage(kMsgShowWindow)));
	menu->AddItem(new BMenuItem(B_TRANSLATE("Update now"),
		new BMessage(kMsgUpdate)));
	menu->AddItem(new BMenuItem(B_TRANSLATE("Settings" B_UTF8_ELLIPSIS),
		new BMessage(kMsgSettings)));
	menu->AddSeparatorItem();
	menu->AddItem(new BMenuItem(
		B_TRANSLATE("Stop looking for new articles"),
		new BMessage(kMsgStop)));
	menu->SetTargetForItems(this);
	menu->Go(where, true, true, true);
}


BView*
instantiate_deskbar_item(float maxWidth, float maxHeight)
{
	(void)&PoggerDeskbarItem::Instantiate;
	return new PoggerDeskbarItem(BRect(0, 0, maxHeight - 1, maxHeight - 1));
}


// The file is a program, as Deskbar wants it. It does nothing by itself.
int
main()
{
	return 0;
}
