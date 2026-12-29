/*
 * Copyright 2003-2014 Haiku, Inc.
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Screen saver page (issue #5662, mockup docs/design/mockup-screen-saver.html).
 * It reads and writes the person's ScreenSaver_settings through Haiku's
 * ScreenSaverSettings (libscreensaver.so); input_agent watches that file, so a
 * change works at once. The list, the preview (ScreenSaverRunner in a view),
 * the saver's own options (BScreenSaver::StartConfig()) and Test follow
 * Haiku's ModulesView in src/preferences/screensaver/ScreenSaverWindow.cpp.
 * The preview is drawn as the R5 screen picture (r5_screen_draw()) and is also
 * the picker for Haiku's two corners. "Lock the screen" uses the R5 lock
 * screen (screen_blanker asks Login); there is no screen saver password.
 * Turning the display off is on the Power page only: this page clears
 * Haiku's DPMS flags on every write.
 */


#include "NetworkPage.h"
#include "SettingsFont.h"
#include "SettingsMessages.h"
#include "SettingsModule.h"

#include <Box.h>
#include <Button.h>
#include <Catalog.h>
#include <CheckBox.h>
#include <Directory.h>
#include <DurationFormat.h>
#include <Entry.h>
#include <FindDirectory.h>
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <ListItem.h>
#include <ListView.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <MessageRunner.h>
#include <NodeMonitor.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <OverlayScrollView.h>
// SPDX-SnippetEnd
#include <Path.h>
#include <PopUpMenu.h>
#include <Roster.h>
#include <ScreenSaver.h>
#include <ScrollView.h>
#include <String.h>
#include <StringView.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <TextView.h>
// SPDX-SnippetEnd
#include <Window.h>

#include <DefaultSettingsView.h>
#include <ScreenSaverRunner.h>
#include <ScreenSaverSettings.h>
#include <ScreenSaverShared.h>

#include <R5Admin.h>
#include <R5UI.h>

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Settings: Screen saver"


static const uint32 kMsgSaverSelected = 'ssSl';
static const uint32 kMsgTestButton = 'ssTs';
static const uint32 kMsgVisibilityTick = 'ssVt';
static const uint32 kMsgStartAfter = 'ssSa';
static const uint32 kMsgLockChanged = 'ssLk';
static const uint32 kMsgOpenPower = 'ssPw';
static const uint32 kMsgCornersChanged = 'ssCr';
static const uint32 kMsgOpenSaver = 'ssOp';
static const uint32 kMsgPlacePreview = 'ssPl';

// "Start after", in seconds (lead, 17 Dec 2026). Haiku's default is 15 min.
static const int32 kStartAfter[] = { 60, 120, 300, 600, 900, 1200, 1800,
	3600 };


//! The page writes no display power flags: the Power page alone turns the
//! display off (lead, #5662 Q2). The screen saver password is gone too.
static void
apply_r5_rules(ScreenSaverSettings& settings)
{
	settings.SetTimeFlags(settings.TimeFlags() & ~ENABLE_DPMS_MASK);
	settings.SetPasswordTime(settings.BlankTime());
	settings.SetPassword("");
	if (settings.UseSystemPassword())
		settings.SetLockMethod("custom");
}


//! Haiku's defaults, the R5 lock choice (off, lead Q3) and no DPMS flags.
static void
r5_defaults(ScreenSaverSettings& settings)
{
	settings.Defaults();
	settings.SetLockEnable(false);
	apply_r5_rules(settings);
}


static bool
same_choices(ScreenSaverSettings& a, ScreenSaverSettings& b)
{
	return (a.TimeFlags() & ENABLE_SAVER) == (b.TimeFlags() & ENABLE_SAVER)
		&& a.BlankTime() == b.BlankTime()
		&& a.BlankCorner() == b.BlankCorner()
		&& a.NeverBlankCorner() == b.NeverBlankCorner()
		&& a.LockEnable() == b.LockEnable()
		&& strcmp(a.ModuleName(), b.ModuleName()) == 0;
}


// #pragma mark - SaverItem


enum saver_kind {
	SAVER_NONE,
	SAVER_BLACKNESS,
	SAVER_ADD_ON
};


class SaverItem : public BStringItem {
public:
								SaverItem(const char* label, saver_kind kind)
									:
									BStringItem(label),
									fKind(kind)
								{
								}

			saver_kind			Kind() const { return fKind; }

private:
			saver_kind			fKind;
};


static int
compare_saver_items(const void* left, const void* right)
{
	const SaverItem* a = *static_cast<const SaverItem* const*>(left);
	const SaverItem* b = *static_cast<const SaverItem* const*>(right);
	if (a->Kind() != b->Kind())
		return (int)a->Kind() - (int)b->Kind();
	return strcasecmp(a->Text(), b->Text());
}


// #pragma mark - SaverScreen


// The R5 screen picture with the running preview inside it. The margin
// between the frame and the preview holds the four corners: a click turns a
// corner to "start now", then "never start", then off (Haiku's two corners:
// one of each at most).
class SaverScreen : public BView {
public:
								SaverScreen();

	virtual	void				Draw(BRect updateRect);
	virtual	void				MouseDown(BPoint where);
	virtual	void				MessageReceived(BMessage* message);
	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();

			BView*				AddPreview();
			BView*				RemovePreview();
			void				SetCorners(screen_corner now,
									screen_corner never);
			screen_corner		NowCorner() const { return fNow; }
			screen_corner		NeverCorner() const { return fNever; }
			void				SetEnabled(bool enabled);
			void				SetCaption(const char* caption);
			void				SetTarget(BHandler* target)
									{ fTarget = target; }
			bool				HasGeometry() const
									{ return fLastInner.IsValid(); }

private:
			BRect				_PreviewFrame(BRect inner) const;
			BRect				_CornerRect(BRect inner,
									screen_corner corner) const;
			void				_DrawCorner(BRect rect, screen_corner corner);
			float				_Unit() const;

			BView*				fPreview;
			screen_corner		fNow;
			screen_corner		fNever;
			bool				fEnabled;
			BString				fCaption;
			BRect				fLastInner;
			BHandler*			fTarget;
};


SaverScreen::SaverScreen()
	:
	BView("saver screen", B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE
		| B_FRAME_EVENTS),
	fPreview(NULL),
	fNow(NO_CORNER),
	fNever(NO_CORNER),
	fEnabled(true),
	fTarget(NULL)
{
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
}


float
SaverScreen::_Unit() const
{
	return be_plain_font->Size() / 12.0f;
}


BSize
SaverScreen::MinSize()
{
	float u = _Unit();
	return BSize(roundf(u * 280.0f), roundf(u * 210.0f));
}


BSize
SaverScreen::MaxSize()
{
	return MinSize();
}


BSize
SaverScreen::PreferredSize()
{
	return MinSize();
}


BRect
SaverScreen::_PreviewFrame(BRect inner) const
{
	float margin = roundf(_Unit() * 24.0f);
	BRect frame = inner.InsetByCopy(margin, margin);
	frame.left = roundf(frame.left);
	frame.top = roundf(frame.top);
	frame.right = roundf(frame.right);
	frame.bottom = roundf(frame.bottom);
	return frame;
}


BRect
SaverScreen::_CornerRect(BRect inner, screen_corner corner) const
{
	float side = roundf(_Unit() * 18.0f);
	float gap = roundf(_Unit() * 3.0f);
	BRect rect(0, 0, side - 1, side - 1);
	switch (corner) {
		case UP_LEFT_CORNER:
			rect.OffsetTo(inner.left + gap, inner.top + gap);
			break;
		case UP_RIGHT_CORNER:
			rect.OffsetTo(inner.right - gap - side + 1, inner.top + gap);
			break;
		case DOWN_RIGHT_CORNER:
			rect.OffsetTo(inner.right - gap - side + 1,
				inner.bottom - gap - side + 1);
			break;
		case DOWN_LEFT_CORNER:
			rect.OffsetTo(inner.left + gap, inner.bottom - gap - side + 1);
			break;
		default:
			break;
	}
	return rect;
}


void
SaverScreen::_DrawCorner(BRect rect, screen_corner corner)
{
	rgb_color fill;
	rgb_color mark = make_color(255, 255, 255);
	if (corner == fNow)
		fill = ui_color(B_SUCCESS_COLOR);
	else if (corner == fNever)
		fill = ui_color(B_FAILURE_COLOR);
	else {
		fill = make_color(60, 60, 60);
		mark = make_color(150, 150, 150);
	}
	if (!fEnabled) {
		fill = mix_color(fill, make_color(0, 0, 0), 128);
		mark = mix_color(mark, make_color(0, 0, 0), 128);
	}

	SetHighColor(fill);
	FillRoundRect(rect, 3, 3);

	BRect symbol = rect.InsetByCopy(roundf(rect.Width() * 0.28f),
		roundf(rect.Height() * 0.28f));
	SetHighColor(mark);
	SetPenSize(ceilf(_Unit() * 1.5f));
	if (corner == fNow) {
		BPoint triangle[3] = {
			BPoint(symbol.left, symbol.top),
			BPoint(symbol.right, (symbol.top + symbol.bottom) / 2.0f),
			BPoint(symbol.left, symbol.bottom)
		};
		FillPolygon(triangle, 3);
	} else if (corner == fNever) {
		StrokeLine(symbol.LeftTop(), symbol.RightBottom());
		StrokeLine(symbol.RightTop(), symbol.LeftBottom());
	} else {
		BRect dot = symbol.InsetByCopy(symbol.Width() * 0.3f,
			symbol.Height() * 0.3f);
		FillEllipse(dot);
	}
	SetPenSize(1.0f);
}


void
SaverScreen::Draw(BRect updateRect)
{
	(void)updateRect;
	BRect inner = r5_screen_draw(this, Bounds(), make_color(0, 0, 0));
	if (inner != fLastInner) {
		fLastInner = inner;
		// Draw() must not move a child; the looper does it next.
		BMessage place(kMsgPlacePreview);
		Looper()->PostMessage(&place, this);
	}

	for (int32 corner = UP_LEFT_CORNER; corner <= DOWN_LEFT_CORNER; corner++)
		_DrawCorner(_CornerRect(inner, (screen_corner)corner),
			(screen_corner)corner);

	if (fCaption.Length() > 0) {
		r5_screen_caption(this, _PreviewFrame(inner), fCaption.String(),
			make_color(200, 200, 200));
	}
}


void
SaverScreen::MessageReceived(BMessage* message)
{
	if (message->what == kMsgPlacePreview) {
		if (fPreview != NULL && fLastInner.IsValid()) {
			BRect frame = _PreviewFrame(fLastInner);
			if (fPreview->Frame() != frame) {
				fPreview->MoveTo(frame.LeftTop());
				fPreview->ResizeTo(frame.Width(), frame.Height());
			}
		}
		return;
	}
	BView::MessageReceived(message);
}


void
SaverScreen::MouseDown(BPoint where)
{
	if (!fEnabled || !fLastInner.IsValid() || !fLastInner.Contains(where))
		return;

	// The quarter of the screen that was clicked is the corner, as Haiku's
	// ScreenCornerSelector; the preview in the middle takes its own clicks.
	BRect inner = fLastInner;
	bool left = where.x < inner.left + inner.Width() / 2.0f;
	bool top = where.y < inner.top + inner.Height() / 2.0f;
	screen_corner corner = top
		? (left ? UP_LEFT_CORNER : UP_RIGHT_CORNER)
		: (left ? DOWN_LEFT_CORNER : DOWN_RIGHT_CORNER);

	if (corner == fNow) {
		fNow = NO_CORNER;
		fNever = corner;
	} else if (corner == fNever)
		fNever = NO_CORNER;
	else
		fNow = corner;
	Invalidate();

	BMessage changed(kMsgCornersChanged);
	if (fTarget != NULL)
		Looper()->PostMessage(&changed, fTarget);
}


BView*
SaverScreen::AddPreview()
{
	fPreview = new BView("preview", B_WILL_DRAW);
	fPreview->SetViewColor(0, 0, 0);
	fPreview->SetLowColor(0, 0, 0);
	BRect frame(0, 0, 3, 3);
	if (fLastInner.IsValid())
		frame = _PreviewFrame(fLastInner);
	fPreview->MoveTo(frame.LeftTop());
	fPreview->ResizeTo(frame.Width(), frame.Height());
	AddChild(fPreview);
	return fPreview;
}


BView*
SaverScreen::RemovePreview()
{
	BView* preview = fPreview;
	if (preview != NULL)
		RemoveChild(preview);
	fPreview = NULL;
	return preview;
}


void
SaverScreen::SetCorners(screen_corner now, screen_corner never)
{
	fNow = now;
	fNever = never;
	if (fNow == fNever)
		fNever = NO_CORNER;
	Invalidate();
}


void
SaverScreen::SetEnabled(bool enabled)
{
	if (fEnabled == enabled)
		return;
	fEnabled = enabled;
	Invalidate();
}


void
SaverScreen::SetCaption(const char* caption)
{
	fCaption = caption != NULL ? caption : "";
	Invalidate();
}


// #pragma mark - ScreenSaverView


class ScreenSaverModule;


class ScreenSaverView : public BGroupView {
public:
								ScreenSaverView(ScreenSaverModule* module,
									ScreenSaverSettings& settings);
	virtual						~ScreenSaverView();

	virtual	void				AttachedToWindow();
	virtual	void				DetachedFromWindow();
	virtual	void				MessageReceived(BMessage* message);

			void				SaveModuleState();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			bool				IsTesting() const
									{ return fTestTeam >= 0; }
// SPDX-SnippetEnd
			void				Refresh();

private:
			void				_Populate();
			void				_WatchFolders(bool watch);
			void				_SelectFromSettings();
			void				_UpdateControls();
			void				_MarkStartAfter();
			void				_OpenSaver();
			void				_CloseSaver();
			void				_Changed();
			BScreenSaver*		_Saver() const;

			ScreenSaverModule*	fModule;
			ScreenSaverSettings& fSettings;

			BListView*			fList;
			BScrollView*		fListScroll;
			SaverScreen*		fScreen;
			BBox*				fOptionsBox;
			BStringView*		fOptionsTitle;
			BView*				fOptionsView;
			BButton*			fTestButton;
			BPopUpMenu*			fStartAfterMenu;
			BMenuField*			fStartAfter;
			BCheckBox*			fLock;
			LinkControl*		fPowerLink;

			ScreenSaverRunner*	fRunner;
			BString				fRunningName;
			team_id				fTestTeam;
			bool				fUpdating;
			bool				fWatching;
			bool				fSaverOpen;
			BMessageRunner*		fVisibilityRunner;
};


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
class ScreenSaverModule : public SettingsModule,
	public SettingsRemadePage {
public:
								ScreenSaverModule();

	virtual	const char*			Identifier() const { return "screensaver"; }
	virtual	const char*			Name() const
									{ return B_TRANSLATE("Screen saver"); }
	virtual	const char*			Category() const
									{ return "personalization"; }
	virtual	const char*			Description() const;
	virtual	const char*			Keywords() const;
	virtual	BView*				CreateView(SettingsContext* context,
									BRect frame);
	virtual	status_t			LoadSettings(SettingsContext* context);
	virtual	status_t			SaveSettings(SettingsContext* context);
	virtual	status_t			RevertSettings(SettingsContext* context);
	virtual	bool				IsModified() const;
	virtual	bool				CanApplyDefaults() const;
	virtual	status_t			ApplyDefaults(SettingsContext* context);

	virtual	bool				CanRemakePage(BView* page) const;

			void				ClearView(ScreenSaverView* view);
			void				Changed();
			void				OpenPower();
			void				WriteNow() { _Write(); }

private:
			void				_Write();

			ScreenSaverView*	fView;
			SettingsContext*	fContext;
			ScreenSaverSettings	fSettings;
			ScreenSaverSettings	fOpened;
			bool				fLoaded;
};
// SPDX-SnippetEnd


ScreenSaverView::ScreenSaverView(ScreenSaverModule* module,
	ScreenSaverSettings& settings)
	:
	BGroupView(B_HORIZONTAL, B_USE_DEFAULT_SPACING),
	fModule(module),
	fSettings(settings),
	fOptionsView(NULL),
	fRunner(NULL),
	fTestTeam(-1),
	fUpdating(false),
	fWatching(false),
	fSaverOpen(false),
	fVisibilityRunner(NULL)
{
	float u = be_plain_font->Size() / 12.0f;

	fList = new BListView("savers", B_SINGLE_SELECTION_LIST);
	fList->SetSelectionMessage(new BMessage(kMsgSaverSelected));
	fList->SetInvocationMessage(new BMessage(kMsgTestButton));
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	fListScroll = new BAppearanceKit::BOverlayScrollView("savers scroll",
		fList);
// SPDX-SnippetEnd
	float listWidth = roundf(u * 200.0f);
	fListScroll->SetExplicitMinSize(BSize(listWidth, roundf(u * 160.0f)));
	fListScroll->SetExplicitMaxSize(BSize(listWidth, B_SIZE_UNLIMITED));

	fScreen = new SaverScreen();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The line wraps under the preview instead of widening its column: a
	// read-only BTextView, as network_hint() (NetworkPage.cpp), centred.
	BTextView* legend = new BTextView("corners");
	legend->MakeEditable(false);
	legend->MakeSelectable(false);
	legend->SetStylable(false);
	legend->SetInsets(0, 0, 0, 0);
	legend->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	legend->SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
	legend->SetAlignment(B_ALIGN_CENTER);
	rgb_color legendColor = mix_color(ui_color(B_PANEL_BACKGROUND_COLOR),
		ui_color(B_PANEL_TEXT_COLOR), 160);
	legend->SetFontAndColor(be_plain_font, B_FONT_ALL, &legendColor);
	legend->SetText(B_TRANSLATE("Move the pointer to a corner to start the "
		"screen saver (▶) or keep it off (✕). Click a corner to choose."));
	legend->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
// SPDX-SnippetEnd

	fOptionsBox = new BBox("options box");
	fOptionsTitle = r5_settings_box_title("");
	fOptionsBox->SetLabel(fOptionsTitle);
	fOptionsBox->SetExplicitMinSize(BSize(roundf(u * 250.0f),
		roundf(u * 200.0f)));
	fOptionsBox->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNLIMITED));

	fTestButton = new BButton("test", B_TRANSLATE("Test"),
		new BMessage(kMsgTestButton));

	fStartAfterMenu = new BPopUpMenu("start after");
	BDurationFormat duration;
	for (size_t i = 0; i < sizeof(kStartAfter) / sizeof(kStartAfter[0]);
			i++) {
		BString label;
		if (duration.Format(label, 0, kStartAfter[i] * 1000000LL) != B_OK)
			label.SetToFormat("%" B_PRId32 " s", kStartAfter[i]);
		BMessage* message = new BMessage(kMsgStartAfter);
		message->AddInt32("seconds", kStartAfter[i]);
		fStartAfterMenu->AddItem(new BMenuItem(label.String(), message));
	}
	fStartAfter = new BMenuField("start after field",
		B_TRANSLATE("Start after:"), fStartAfterMenu);

	fLock = new BCheckBox("lock",
		B_TRANSLATE("Lock the screen when the screen saver starts"),
		new BMessage(kMsgLockChanged));

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	BStringView* powerLine = new BStringView("power line",
		B_TRANSLATE("To turn off the display, go to"));
// SPDX-SnippetEnd
	fPowerLink = new LinkControl("power link", B_TRANSLATE("Power"),
		new BMessage(kMsgOpenPower));
	// LinkControl paints for the filled network boxes; this box is plain.
	fPowerLink->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	fPowerLink->SetLowUIColor(B_PANEL_BACKGROUND_COLOR);

	BBox* whenBox = new BBox("when box");
	whenBox->SetLabel(r5_settings_box_title(B_TRANSLATE("When")));
	BGroupView* whenGroup = new BGroupView(B_VERTICAL, B_USE_SMALL_SPACING);
	BLayoutBuilder::Group<>(whenGroup)
		.SetInsets(B_USE_DEFAULT_SPACING, B_USE_DEFAULT_SPACING,
			B_USE_DEFAULT_SPACING, B_USE_DEFAULT_SPACING)
		.AddGroup(B_HORIZONTAL)
			.Add(fStartAfter)
			.AddGlue()
			.End()
		.Add(fLock)
		.AddGroup(B_HORIZONTAL, roundf(u * 4.0f))
			.Add(powerLine)
			.Add(fPowerLink)
			.AddGlue()
			.End();
	whenBox->AddChild(whenGroup);
	whenBox->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));

	BLayoutBuilder::Group<>(this)
		.Add(fListScroll, 0)
		.AddGroup(B_VERTICAL, B_USE_DEFAULT_SPACING, 1)
			.AddGroup(B_HORIZONTAL, B_USE_DEFAULT_SPACING)
				.AddGroup(B_VERTICAL, B_USE_SMALL_SPACING, 0)
					.Add(fScreen)
					.Add(legend)
					.AddGlue()
					.End()
				.AddGroup(B_VERTICAL, B_USE_SMALL_SPACING, 1)
					.Add(fOptionsBox, 1)
					.AddGroup(B_HORIZONTAL)
						.AddGlue()
						.Add(fTestButton)
						.End()
					.End()
				.End()
			.Add(whenBox)
			.AddGlue()
			.End();

	if (r5_admin_is_system_guest(getuid())) {
		// Login cannot lock the guest account (Deskbar's Lock item knows).
		fLock->SetEnabled(false);
	}

	_Populate();
	_SelectFromSettings();
}


ScreenSaverView::~ScreenSaverView()
{
	_CloseSaver();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The list does not delete its items: take them all out without a
	// selection message, then delete them.
	BList items;
	for (int32 i = 0; i < fList->CountItems(); i++)
		items.AddItem(fList->ItemAt(i));
	fList->MakeEmpty();
	for (int32 i = 0; i < items.CountItems(); i++)
		delete static_cast<BListItem*>(items.ItemAt(i));
// SPDX-SnippetEnd
	if (fModule != NULL)
		fModule->ClearView(this);
}


void
ScreenSaverView::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	fList->SetTarget(this);
	fTestButton->SetTarget(this);
	fStartAfterMenu->SetTargetForItems(this);
	fLock->SetTarget(this);
	fPowerLink->SetTarget(this);
	fScreen->SetTarget(this);
	_WatchFolders(true);
	// The Settings window hides a page by its card; the page is not told.
	// A page that is not shown runs no preview: look twice a second.
	BMessage tick(kMsgVisibilityTick);
	delete fVisibilityRunner;
	fVisibilityRunner = new BMessageRunner(BMessenger(this), &tick, 500000);
	BMessage open(kMsgOpenSaver);
	Looper()->PostMessage(&open, this);
}


void
ScreenSaverView::DetachedFromWindow()
{
	delete fVisibilityRunner;
	fVisibilityRunner = NULL;
	SaveModuleState();
	if (fModule != NULL)
		fModule->WriteNow();
	_CloseSaver();
	_WatchFolders(false);
	if (fTestTeam >= 0) {
		be_roster->StopWatching(BMessenger(this));
		fTestTeam = -1;
	}
	BGroupView::DetachedFromWindow();
}


void
ScreenSaverView::_WatchFolders(bool watch)
{
	if (watch == fWatching)
		return;
	fWatching = watch;
	if (!watch) {
		stop_watching(this);
		return;
	}

	directory_which which[] = {
		B_USER_NONPACKAGED_ADDONS_DIRECTORY,
		B_USER_ADDONS_DIRECTORY,
		B_SYSTEM_NONPACKAGED_ADDONS_DIRECTORY,
		B_SYSTEM_ADDONS_DIRECTORY,
	};
	for (size_t i = 0; i < sizeof(which) / sizeof(which[0]); i++) {
		BPath path;
		if (find_directory(which[i], &path) != B_OK
			|| path.Append("Screen Savers") != B_OK)
			continue;
		BDirectory dir(path.Path());
		node_ref nodeRef;
		if (dir.GetNodeRef(&nodeRef) == B_OK)
			watch_node(&nodeRef, B_WATCH_DIRECTORY, this);
	}
}


//! None, Blackness, then the add-ons of the four Screen Savers folders, as
//! Haiku's ModulesView::PopulateScreenSaverList(); a name found twice is
//! listed once (the runner loads the first one in the same order).
void
ScreenSaverView::_Populate()
{
	fUpdating = true;
	fList->DeselectAll();
	while (BListItem* item = fList->RemoveItem((int32)0))
		delete item;

	fList->AddItem(new SaverItem(B_TRANSLATE("None"), SAVER_NONE));
	fList->AddItem(new SaverItem(B_TRANSLATE("Blackness"), SAVER_BLACKNESS));

	directory_which which[] = {
		B_USER_NONPACKAGED_ADDONS_DIRECTORY,
		B_USER_ADDONS_DIRECTORY,
		B_SYSTEM_NONPACKAGED_ADDONS_DIRECTORY,
		B_SYSTEM_ADDONS_DIRECTORY,
	};
	for (size_t i = 0; i < sizeof(which) / sizeof(which[0]); i++) {
		BPath path;
		if (find_directory(which[i], &path) != B_OK
			|| path.Append("Screen Savers") != B_OK)
			continue;
		BDirectory dir(path.Path());
		BEntry entry;
		while (dir.GetNextEntry(&entry, true) == B_OK) {
			char name[B_FILE_NAME_LENGTH];
			if (entry.GetName(name) != B_OK || entry.IsDirectory())
				continue;
			bool known = false;
			for (int32 j = 0; j < fList->CountItems(); j++) {
				SaverItem* item = static_cast<SaverItem*>(fList->ItemAt(j));
				if (item->Kind() == SAVER_ADD_ON
					&& strcmp(item->Text(), name) == 0) {
					known = true;
					break;
				}
			}
			if (!known)
				fList->AddItem(new SaverItem(name, SAVER_ADD_ON));
		}
	}

	fList->SortItems(&compare_saver_items);
	fUpdating = false;
}


void
ScreenSaverView::_SelectFromSettings()
{
	saver_kind kind = SAVER_ADD_ON;
	if ((fSettings.TimeFlags() & ENABLE_SAVER) == 0)
		kind = SAVER_NONE;
	else if (fSettings.ModuleName()[0] == '\0')
		kind = SAVER_BLACKNESS;

	int32 index = -1;
	int32 blackness = -1;
	for (int32 i = 0; i < fList->CountItems(); i++) {
		SaverItem* item = static_cast<SaverItem*>(fList->ItemAt(i));
		if (item->Kind() == SAVER_BLACKNESS)
			blackness = i;
		if (item->Kind() != kind)
			continue;
		if (kind != SAVER_ADD_ON
			|| strcmp(item->Text(), fSettings.ModuleName()) == 0) {
			index = i;
			break;
		}
	}
	// A saver that is no longer installed: Blackness is what runs then.
	if (index < 0)
		index = blackness;

	fUpdating = true;
	fList->Select(index);
	fList->ScrollToSelection();
	fUpdating = false;

	_UpdateControls();
}


void
ScreenSaverView::_MarkStartAfter()
{
	int32 seconds = (int32)(fSettings.BlankTime() / 1000000LL);
	BMenuItem* closest = NULL;
	int32 closestDistance = 0;
	for (int32 i = 0; i < fStartAfterMenu->CountItems(); i++) {
		BMenuItem* item = fStartAfterMenu->ItemAt(i);
		int32 value = item->Message()->GetInt32("seconds", 0);
		int32 distance = abs(value - seconds);
		if (closest == NULL || distance < closestDistance) {
			closest = item;
			closestDistance = distance;
		}
	}
	// A time from Haiku's slider that is not in the menu stays as it is
	// until another one is picked; the menu shows the nearest.
	if (closest != NULL)
		closest->SetMarked(true);
}


void
ScreenSaverView::_UpdateControls()
{
	bool enabled = (fSettings.TimeFlags() & ENABLE_SAVER) != 0;
	fScreen->SetCorners(fSettings.BlankCorner(),
		fSettings.NeverBlankCorner());
	fScreen->SetEnabled(enabled);
	fStartAfter->SetEnabled(enabled);
	fLock->SetValue(fSettings.LockEnable() ? B_CONTROL_ON : B_CONTROL_OFF);
	fLock->SetEnabled(enabled && !r5_admin_is_system_guest(getuid()));
	fTestButton->SetEnabled(enabled);
	_MarkStartAfter();
}


BScreenSaver*
ScreenSaverView::_Saver() const
{
	return fRunner != NULL ? fRunner->ScreenSaver() : NULL;
}


void
ScreenSaverView::SaveModuleState()
{
	BScreenSaver* saver = _Saver();
	if (saver == NULL || fRunningName.Length() == 0)
		return;

	BMessage state;
	if (saver->SaveState(&state) == B_OK)
		fSettings.SetModuleState(fRunningName.String(), &state);
}


//! Haiku's ModulesView::_CloseSaver(): the runner goes last, because it
//! unloads the add-on.
void
ScreenSaverView::_CloseSaver()
{
	if (!fSaverOpen)
		return;
	fSaverOpen = false;

	BScreenSaver* saver = _Saver();
	BView* preview = fScreen->RemovePreview();
	if (fOptionsView != NULL)
		fOptionsBox->RemoveChild(fOptionsView);
	if (fRunner != NULL)
		fRunner->Quit();
	if (saver != NULL)
		saver->StopConfig();

	delete preview;
	delete fOptionsView;
	delete fRunner;
	fOptionsView = NULL;
	fRunner = NULL;
	fRunningName = "";
}


//! Haiku's ModulesView::_OpenSaver(), with the R5 screen picture.
void
ScreenSaverView::_OpenSaver()
{
	_CloseSaver();
	// The preview goes where the screen picture was drawn; before its first
	// Draw() the next visibility tick opens it.
	if (Window() == NULL || IsHidden() || !fScreen->HasGeometry())
		return;
	fSaverOpen = true;

	int32 index = fList->CurrentSelection();
	SaverItem* item = index >= 0
		? static_cast<SaverItem*>(fList->ItemAt(index)) : NULL;
	saver_kind kind = item != NULL ? item->Kind() : SAVER_BLACKNESS;

	fOptionsTitle->SetText(item != NULL ? item->Text() : "");
	fOptionsTitle->ResizeToPreferred();
	fOptionsBox->Invalidate();

	BRect rect = fOptionsBox->InnerFrame().InsetByCopy(4, 4);
	fOptionsView = new BView(rect, "options", B_FOLLOW_ALL, B_WILL_DRAW);
	fOptionsView->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	fOptionsBox->AddChild(fOptionsView);

	if (kind == SAVER_NONE) {
		fScreen->SetCaption(B_TRANSLATE("Off"));
		BPrivate::BuildDefaultSettingsView(fOptionsView, B_TRANSLATE("None"),
			B_TRANSLATE("The screen saver does not start."));
		return;
	}

	BView* preview = fScreen->AddPreview();
	fRunningName = fSettings.ModuleName();
	fRunner = new ScreenSaverRunner(Window(), preview, fSettings);
	BScreenSaver* saver = _Saver();
	fScreen->SetCaption(NULL);
	if (saver != NULL) {
		saver->StartConfig(fOptionsView);
		if (saver->StartSaver(preview, true) == B_OK)
			fRunner->Run();
		else
			fScreen->SetCaption(B_TRANSLATE("No preview available"));
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (fOptionsView->ChildAt(0) == NULL) {
		BPrivate::BuildDefaultSettingsView(fOptionsView,
			kind == SAVER_BLACKNESS ? B_TRANSLATE("Blackness")
				: fSettings.ModuleName(),
			saver != NULL || kind == SAVER_BLACKNESS
				? B_TRANSLATE("No options available")
				: B_TRANSLATE("Couldn't load the screen saver"));
	}
// SPDX-SnippetEnd
}


void
ScreenSaverView::_Changed()
{
	if (fModule != NULL)
		fModule->Changed();
}


void
ScreenSaverView::Refresh()
{
	_CloseSaver();
	_Populate();
	_SelectFromSettings();
	if (Window() != NULL && !IsHidden())
		_OpenSaver();
}


void
ScreenSaverView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgOpenSaver:
			if (!fSaverOpen && fTestTeam < 0)
				_OpenSaver();
			break;

		case kMsgVisibilityTick:
			if (IsHidden() && fSaverOpen) {
				SaveModuleState();
				_CloseSaver();
				if (fModule != NULL)
					fModule->WriteNow();
			} else if (!IsHidden() && !fSaverOpen && fTestTeam < 0)
				_OpenSaver();
			break;

		case kMsgRefreshPage:
			_UpdateControls();
			break;

		case kMsgSaverSelected:
		{
			if (fUpdating)
				break;
			int32 index = fList->CurrentSelection();
			if (index < 0)
				break;
			SaverItem* item = static_cast<SaverItem*>(fList->ItemAt(index));
			SaveModuleState();
			int32 flags = fSettings.TimeFlags();
			if (item->Kind() == SAVER_NONE)
				fSettings.SetTimeFlags(flags & ~ENABLE_SAVER);
			else {
				fSettings.SetTimeFlags(flags | ENABLE_SAVER);
				fSettings.SetModuleName(item->Kind() == SAVER_ADD_ON
					? item->Text() : "");
			}
			_UpdateControls();
			_OpenSaver();
			_Changed();
			break;
		}

		case kMsgTestButton:
		{
			if ((fSettings.TimeFlags() & ENABLE_SAVER) == 0)
				break;
			SaveModuleState();
			_Changed();
			_CloseSaver();

			// As Haiku's ModulesView: screen_blanker in test mode, and the
			// preview again when it quits. It runs as this person.
			be_roster->StartWatching(BMessenger(this), B_REQUEST_QUIT);
			BMessage test(kMsgTestSaver);
			if (be_roster->Launch(SCREEN_BLANKER_SIG, &test, &fTestTeam)
					== B_OK)
				break;

			BPath path;
			if (find_directory(B_SYSTEM_BIN_DIRECTORY, &path) != B_OK
				|| path.Append("screen_blanker") != B_OK)
				path.SetTo("/bin/screen_blanker");
			BEntry entry(path.Path());
			entry_ref ref;
			if (entry.GetRef(&ref) != B_OK
				|| be_roster->Launch(&ref, &test, &fTestTeam) != B_OK) {
				be_roster->StopWatching(BMessenger(this));
				fTestTeam = -1;
				_OpenSaver();
			}
			break;
		}

		case B_SOME_APP_QUIT:
		{
			team_id team;
			if (message->FindInt32("be:team", &team) == B_OK
				&& team == fTestTeam) {
				be_roster->StopWatching(BMessenger(this));
				fTestTeam = -1;
				_OpenSaver();
			}
			break;
		}

		case kMsgStartAfter:
		{
			int32 seconds = message->GetInt32("seconds", 900);
			fSettings.SetBlankTime(seconds * 1000000LL);
			_MarkStartAfter();
			_Changed();
			break;
		}

		case kMsgLockChanged:
			fSettings.SetLockEnable(fLock->Value() == B_CONTROL_ON);
			_Changed();
			break;

		case kMsgCornersChanged:
			fSettings.SetBlankCorner(fScreen->NowCorner());
			fSettings.SetNeverBlankCorner(fScreen->NeverCorner());
			_Changed();
			break;

		case kMsgOpenPower:
			if (fModule != NULL)
				fModule->OpenPower();
			break;

		case B_NODE_MONITOR:
		{
			// A saver was added or removed: list again, keep the choice.
			int32 opcode = message->GetInt32("opcode", 0);
			if (opcode == B_ENTRY_CREATED || opcode == B_ENTRY_REMOVED
				|| opcode == B_ENTRY_MOVED) {
				bool open = fSaverOpen;
				SaveModuleState();
				_CloseSaver();
				_Populate();
				_SelectFromSettings();
				if (open)
					_OpenSaver();
			}
			break;
		}

		default:
			BGroupView::MessageReceived(message);
			break;
	}
}


// #pragma mark - ScreenSaverModule


ScreenSaverModule::ScreenSaverModule()
	:
	fView(NULL),
	fContext(NULL),
	fLoaded(false)
{
}


const char*
ScreenSaverModule::Description() const
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	return B_TRANSLATE_COMMENT(
		"Screen saver, start time and lock",
		"Fixed text (owner, 19 Dec 2026): translate the meaning, keep it short");
// SPDX-SnippetEnd
}


const char*
ScreenSaverModule::Keywords() const
{
	return B_TRANSLATE_COMMENT(
		"screensaver blank idle lock corner preview",
		"Search words, separated by spaces. Keep the English words and add "
		"words in your language.");
}


BView*
ScreenSaverModule::CreateView(SettingsContext* context, BRect frame)
{
	(void)frame;
	fContext = context;
	if (!fLoaded)
		LoadSettings(context);
	fView = new ScreenSaverView(this, fSettings);
	return fView;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
bool
ScreenSaverModule::CanRemakePage(BView* page) const
{
	(void)page;
	return fView == NULL || !fView->IsTesting();
}
// SPDX-SnippetEnd


void
ScreenSaverModule::ClearView(ScreenSaverView* view)
{
	if (fView == view)
		fView = NULL;
}


void
ScreenSaverModule::Changed()
{
	if (fContext != NULL)
		fContext->NotifyChanged(Identifier());
	else
		_Write();
}


void
ScreenSaverModule::OpenPower()
{
	if (fContext != NULL)
		fContext->OpenPage("power");
	else
		r5_settings_open_page("power");
}


void
ScreenSaverModule::_Write()
{
	apply_r5_rules(fSettings);
	fSettings.Save();
}


status_t
ScreenSaverModule::LoadSettings(SettingsContext* context)
{
	fContext = context;
	// A missing file keeps Haiku's defaults, as Haiku's preflet did.
	fSettings.Load();
	fOpened = fSettings;
	fLoaded = true;
	if (fView != NULL)
		fView->Refresh();
	return B_OK;
}


status_t
ScreenSaverModule::SaveSettings(SettingsContext* context)
{
	fContext = context;
	if (fView != NULL)
		fView->SaveModuleState();
	_Write();
	return B_OK;
}


status_t
ScreenSaverModule::RevertSettings(SettingsContext* context)
{
	fContext = context;
	fSettings = fOpened;
	_Write();
	if (fView != NULL)
		fView->Refresh();
	return B_OK;
}


bool
ScreenSaverModule::IsModified() const
{
	ScreenSaverSettings& now = const_cast<ScreenSaverSettings&>(fSettings);
	ScreenSaverSettings& opened = const_cast<ScreenSaverSettings&>(fOpened);
	return !same_choices(now, opened);
}


bool
ScreenSaverModule::CanApplyDefaults() const
{
	ScreenSaverSettings defaults;
	r5_defaults(defaults);
	return !same_choices(const_cast<ScreenSaverSettings&>(fSettings),
		defaults);
}


status_t
ScreenSaverModule::ApplyDefaults(SettingsContext* context)
{
	fContext = context;
	if (fView != NULL)
		fView->SaveModuleState();
	// Haiku's Defaults() keeps the saved options of every saver (they are in
	// the same message); only the choices on this page go back.
	ScreenSaverSettings defaults;
	r5_defaults(defaults);
	fSettings.SetTimeFlags(defaults.TimeFlags());
	fSettings.SetBlankTime(defaults.BlankTime());
	fSettings.SetBlankCorner(defaults.BlankCorner());
	fSettings.SetNeverBlankCorner(defaults.NeverBlankCorner());
	fSettings.SetLockEnable(defaults.LockEnable());
	fSettings.SetModuleName(defaults.ModuleName());
	_Write();
	if (fView != NULL)
		fView->Refresh();
	return B_OK;
}


extern "C" {


_EXPORT int32
settings_api_version()
{
	return kSettingsApiVersion;
}


_EXPORT SettingsModule*
instantiate_settings_module()
{
	return new ScreenSaverModule();
}


}
