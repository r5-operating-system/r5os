/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Doubles: the application and About Doubles.
 */


#include "DoublesApp.h"

#include <AboutWindow.h>
#include <Bitmap.h>
#include <Button.h>
#include <Catalog.h>
#include <ControlLook.h>
#include <GroupLayout.h>
#include <LayoutItem.h>
#include <R5Pebble.h>
#include <R5UI.h>
#include <SpaceLayoutItem.h>
#include <View.h>

#include <r5_os_version.h>

#include <math.h>

#include "DoublesWindow.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "DoublesApp"


const char* kDoublesSignature = "application/x-vnd.R5-Doubles";

static const uint32 kMsgAboutR5 = 'abr5';


namespace {


// The R5 pebble in About Doubles, at the size it is shown, 1:1
// (docs/ICONS.md, "The pebble").
class PebbleView : public BView {
public:
	PebbleView(float side)
		:
		BView("pebble", B_WILL_DRAW),
		fBitmap(r5_pebble_bitmap(side))
	{
		SetExplicitSize(BSize(side - 1, side - 1));
	}

	~PebbleView()
	{
		delete fBitmap;
	}

	virtual void AttachedToWindow()
	{
		BView::AttachedToWindow();
		AdoptParentColors();
	}

	virtual void Draw(BRect updateRect)
	{
		if (fBitmap == NULL)
			return;
		SetDrawingMode(B_OP_ALPHA);
		SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
		DrawBitmap(fBitmap, B_ORIGIN);
	}

private:
	BBitmap*	fBitmap;
};


// The layout that holds `view` as a direct item, under `layout`.
BLayout*
find_layout_of(BLayout* layout, BView* view)
{
	if (layout == NULL)
		return NULL;
	for (int32 i = 0; i < layout->CountItems(); i++) {
		BLayoutItem* item = layout->ItemAt(i);
		if (item->View() == view)
			return layout;
		BLayout* inner = dynamic_cast<BLayout*>(item);
		if (inner == NULL && item->View() != NULL)
			inner = item->View()->GetLayout();
		BLayout* found = find_layout_of(inner, view);
		if (found != NULL)
			return found;
	}
	return NULL;
}


}	// namespace


DoublesApp::DoublesApp()
	:
	BApplication(kDoublesSignature)
{
}


void
DoublesApp::ReadyToRun()
{
	DoublesWindow* window = new DoublesWindow();
	window->Show();
}


void
DoublesApp::AboutRequested()
{
	// Haiku's standard About window for a program, with R5's credits
	// (docs/design/DOUBLES.md, "From R5"; owner, 15 Dec 2026).
	BAboutWindow* about = new BAboutWindow(B_TRANSLATE_SYSTEM_NAME("Doubles"),
		kDoublesSignature);
	BString version;
	version.SetToFormat("%s, build %d", R5_OS_VERSION, (int)R5_OS_BUILD);
	about->SetVersion(version.String());
	about->AddDescription(B_TRANSLATE("A sliding number game: tiles with "
		"the same number become one when they meet. Reach 2048.\n\n"
		"Part of R5 Operating System."));
	about->AddCopyright(2026, "R5 Operating System Contributors");
	about->AddExtraInfo(B_TRANSLATE("Doubles is free software under the "
		"MIT license."));

	// The pebble and an "About R5" button beside OK. BAboutWindow has no
	// call for that; its OK button is the view "ok".
	if (about->Lock()) {
		BView* ok = about->FindView("ok");
		BLayout* row = ok != NULL && ok->Parent() != NULL
			? find_layout_of(ok->Parent()->GetLayout(), ok) : NULL;
		BGroupLayout* group = dynamic_cast<BGroupLayout*>(row);
		if (group != NULL) {
			float side = roundf(be_plain_font->Size() * 2);
			BButton* aboutR5 = new BButton("about r5",
				B_TRANSLATE("About R5"), new BMessage(kMsgAboutR5));
			aboutR5->SetTarget(be_app);
			group->AddView(0, new PebbleView(side));
			group->AddItem(1, BSpaceLayoutItem::CreateHorizontalStrut(
				be_control_look->DefaultItemSpacing()));
			group->AddView(2, aboutR5);
		}
		about->Unlock();
	}
	about->Show();
}


void
DoublesApp::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgAboutR5:
			r5_settings_open_page("about");
			break;
		default:
			BApplication::MessageReceived(message);
			break;
	}
}


int
main()
{
	DoublesApp app;
	app.Run();
	return 0;
}
