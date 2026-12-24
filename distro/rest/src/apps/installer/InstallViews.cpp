/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "InstallViews.h"

#include <math.h>
#include <new>
#include <stdio.h>
#include <string.h>

#include <unistd.h>

#include <Bitmap.h>
#include <Button.h>
#include <Catalog.h>
#include <CheckBox.h>
#include <Control.h>
#include <ControlLook.h>
#include <Cursor.h>
#include <DurationFormat.h>
#include <GroupLayout.h>
#include <IconUtils.h>
#include <LayoutBuilder.h>
#include <InterfaceDefs.h>
#include <LayoutUtils.h>
#include <Message.h>
#include <MessageRunner.h>
#include <Messenger.h>
#include <Region.h>
#include <Roster.h>
#include <Screen.h>
#include <TranslationUtils.h>
#include <Window.h>
#include <WindowPrivate.h>

#include <R5Admin.h>
#include <R5Icons.h>
#include <R5Wallpaper.h>
#include <Themes.h>
#include <StatusBar.h>
#include <WindowEffects.h>

#include <AccentButton.h>

#include <R5Pebble.h>
#include "tracker_private.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "InstallerWindow"


using namespace BAppearanceKit;


static const uint32 kMsgPulse = 'r5PT';
static const bigtime_t kPulsePeriod = 1600000;
static const bigtime_t kPulseTick = 40000;



float
install_px(float mockupPixels)
{
	return floorf(mockupPixels * be_plain_font->Size() / 12.0f + 0.5f);
}


static rgb_color
panel_mix(uint8 amount)
{
	return mix_color(ui_color(B_PANEL_BACKGROUND_COLOR),
		ui_color(B_PANEL_TEXT_COLOR), amount);
}


rgb_color
install_soft_text()
{
	return panel_mix(160);
}


BFont
install_font(float mockupSize, bool bold)
{
	BFont font(bold ? be_bold_font : be_plain_font);
	font.SetSize(mockupSize * be_plain_font->Size() / 12.0f);
	return font;
}


BString
install_time_left(off_t done, off_t total, bigtime_t elapsed, int32 part,
	int32 parts)
{
	// Time left from the speed so far; nothing in the first seconds, when
	// the speed says little. Whole minutes, so the text does not jump every
	// second, through BDurationFormat as Tracker's copy window does, so
	// every language gets its own plural. A copy still to come is about as
	// large as this one.
	BString text;
	if (total <= 0 || done <= 0 || elapsed <= 5000000)
		return text;
	if (done > total)
		done = total;
	if (parts < 1)
		parts = 1;
	if (part < 0 || part >= parts)
		part = 0;
	double seconds = (double)elapsed * (total - done) / done / 1000000.0
		+ (double)elapsed * total / done / 1000000.0 * (parts - 1 - part);
	if (seconds < 60)
		text = B_TRANSLATE("Less than a minute left");
	else {
		bigtime_t minutes = (bigtime_t)ceil(seconds / 60.0);
		BString duration;
		BDurationFormat().Format(duration, 0, minutes * 60000000LL);
		text = B_TRANSLATE("About %time% left");
		text.ReplaceFirst("%time%", duration);
	}
	return text;
}


BBitmap*
install_pebble(float side)
{
	return r5_pebble_bitmap(side);
}


BBitmap*
install_system_icon(const char* name, float side)
{
	BBitmap* icon = new(std::nothrow) BBitmap(BRect(0, 0, side - 1, side - 1),
		0, B_RGBA32);
	if (icon == NULL)
		return NULL;
	if (icon->InitCheck() != B_OK
		|| BIconUtils::GetSystemIcon(name, icon) != B_OK) {
		delete icon;
		return NULL;
	}
	return icon;
}


void
install_footer_button(BButton* button)
{
	bool accent = dynamic_cast<BAppearanceKit::BAccentButton*>(button)
		!= NULL;
	BFont font = install_font(13, accent);
	button->SetFont(&font);
	button->SetExplicitMinSize(BSize(B_SIZE_UNSET, install_px(32)));
	button->SetExplicitMaxSize(BSize(B_SIZE_UNSET, install_px(32)));
}


uint32
install_window_flags(uint32 flags)
{
	if (install_full_screen()) {
		flags |= B_NOT_CLOSABLE | B_NOT_ZOOMABLE | B_NOT_MINIMIZABLE
			| B_NOT_MOVABLE | B_NOT_RESIZABLE;
	}
	return flags;
}


void
install_place_panel(BWindow* window)
{
	// BWindow::CenterOnScreen() centres the content only; here the tab and
	// the border count too (BWindow::DecoratorFrame()).
	BRect screen = BScreen(window).Frame();
	BRect frame = window->Frame();
	BRect whole = window->DecoratorFrame();
	if (!whole.IsValid() || !whole.Contains(frame)) {
		window->CenterOnScreen();
		return;
	}
	float left = screen.left + floorf((screen.Width() - whole.Width()) / 2)
		+ (frame.left - whole.left);
	float top = screen.top + floorf((screen.Height() - whole.Height()) / 2)
		+ (frame.top - whole.top);
	window->MoveTo(left, top);
}


bool
install_full_screen()
{
	// Asked once: the installer does not move between the welcome screen
	// and a desktop while it runs. Only the installation medium: an
	// installed R5 also runs FirstBootPrompt as root before Sign in when
	// its Locale settings are missing, and must not offer to install
	// (independent review of #5023). The recovery partition is full screen
	// too: the Recovery app shares these views (INSTALLER.md, section 16).
	static int32 sFullScreen = -1;
	if (sFullScreen < 0) {
		sFullScreen = geteuid() == 0
			&& (r5_is_live_medium() || r5_is_recovery_system())
			&& !be_roster->IsRunning(kTrackerSignature) ? 1 : 0;
	}
	return sFullScreen == 1;
}


static bool
install_glass()
{
	return install_full_screen() && window_effects_active()
		&& (window_effects() & B_WINDOW_FROSTED_GLASS) != 0;
}


void
install_text_mode(BView* view)
{
	if (install_glass()) {
		view->SetDrawingMode(B_OP_ALPHA);
		view->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
	} else
		view->SetDrawingMode(B_OP_COPY);
}


// A view on the glass panel is transparent (install_glass_tree()). Taking
// the parent's colours again would give it the panel's opaque
// B_PANEL_BACKGROUND_COLOR, and app_server would fill it over the glass:
// the lighter band behind the title (lead's build 10, 8 Dec 2026), after a
// B_COLORS_UPDATED that BWindow passes to every view (_ColorsUpdated()).
// Off the glass the view follows its parent, as before.
static void
install_adopt_parent_colors(BView* view)
{
	if ((view->Flags() & B_TRANSPARENT_BACKGROUND) == 0)
		view->AdoptParentColors();
	else
		view->Invalidate();
}


static float
line_height(const BFont& font)
{
	font_height height;
	font.GetHeight(&height);
	return ceilf(height.ascent + height.descent + height.leading);
}


static float
ascent_of(const BFont& font)
{
	font_height height;
	font.GetHeight(&height);
	return ceilf(height.ascent);
}


BCard*
install_card(const char* name, float padX, float padY)
{
	BCard* card = new BCard(name, B_CARD_DOCUMENT, B_VERTICAL);
	BGroupLayout* layout = dynamic_cast<BGroupLayout*>(card->GetLayout());
	if (layout != NULL) {
		layout->SetSpacing(install_px(6));
		layout->SetInsets(install_px(padX), install_px(padY),
			install_px(padX), install_px(padY));
	}
	return card;
}


// #pragma mark - InstallHeader


InstallHeader::InstallHeader()
	:
	BGroupView("header", B_HORIZONTAL),
	fPebble(new BIconView("pebble")),
	fSubtitle(new InstallLabel("subtitle",
		B_TRANSLATE("Install R5 Operating System"), 12, true, 160)),
	fTitle(new InstallLabel("title", "", 22, true, 255)),
	fText(NULL)
{
	fTitle->SetTruncation(B_TRUNCATE_END);
	BLayoutBuilder::Group<>(this)
		.Add(fPebble)
		.AddGroup(B_VERTICAL, 0)
			.GetLayout(&fText)
			.AddGlue()
			.Add(fSubtitle)
			.Add(fTitle)
			.AddGlue()
		.End()
		.AddGlue();
	_UpdateSizes();
}


void
InstallHeader::SetTitle(const char* title)
{
	fTitle->SetText(title);
}


void
InstallHeader::SetSubtitle(const char* subtitle)
{
	fSubtitle->SetText(subtitle);
}


void
InstallHeader::SetSubtitleColor(rgb_color color)
{
	fSubtitle->SetFixedColor(color);
}


void
InstallHeader::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	install_adopt_parent_colors(this);
}


void
InstallHeader::MessageReceived(BMessage* message)
{
	if (message->what == B_COLORS_UPDATED)
		install_adopt_parent_colors(this);
	else if (message->what == B_FONTS_UPDATED)
		_UpdateSizes();
	BGroupView::MessageReceived(message);
}


void
InstallHeader::_UpdateSizes()
{
	// The mockup draws the 52.4 pixel symbol 4.2 pixels outside a 44 pixel
	// box, so the circle fills the box. The whole pebble is shown, 1:1: the
	// margin around its circle stands where the box's insets were, instead
	// of being cut off (a cut took the circle's own edge with it).
	float box = install_px(44);
	BBitmap* pebble = install_pebble(install_px(52.4f));
	float margin = 0;
	if (pebble != NULL)
		margin = floorf((pebble->Bounds().Width() + 1 - box) / 2);
	fPebble->SetIcon(pebble);
	delete pebble;

	GroupLayout()->SetInsets(install_px(28) - margin, install_px(22) - margin,
		install_px(28), install_px(10) - margin);
	GroupLayout()->SetSpacing(install_px(14) - margin);
	if (fText != NULL)
		fText->SetSpacing(install_px(2));
}


// #pragma mark - InstallStepLine


InstallStepLine::InstallStepLine()
	:
	BView("steps", B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE),
	fCurrent(0)
{
}


void
InstallStepLine::SetCurrent(int32 index)
{
	if (fCurrent == index)
		return;
	fCurrent = index;
	Invalidate();
}


void
InstallStepLine::AttachedToWindow()
{
	BView::AttachedToWindow();
	install_adopt_parent_colors(this);
}


void
InstallStepLine::MessageReceived(BMessage* message)
{
	if (message->what == B_COLORS_UPDATED)
		Invalidate();
	else if (message->what == B_FONTS_UPDATED) {
		InvalidateLayout();
		Invalidate();
	}
	BView::MessageReceived(message);
}


void
InstallStepLine::Draw(BRect updateRect)
{
	(void)updateRect;
	const char* names[] = {
		B_TRANSLATE_COMMENT("How", "Step line"),
		B_TRANSLATE_COMMENT("Disk", "Step line"),
		B_TRANSLATE_COMMENT("Location", "Step line"),
		B_TRANSLATE_COMMENT("Account", "Step line"),
		B_TRANSLATE_COMMENT("Check", "Step line"),
		B_TRANSLATE_COMMENT("Install", "Step line")
	};
	const int32 count = 6;
	if (fCurrent < 0) {
		// "Before you install" has no step line; the steps start at 1.
		return;
	}

	BFont plain = install_font(11.5f, false);
	BFont bold = install_font(11.5f, true);
	float baseline = ascent_of(plain);
	float x = install_px(28);
	float gap = install_px(6);
	const char* separator = "\xe2\x80\xba";

	SetDrawingMode(B_OP_ALPHA);
	if (install_glass())
		SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
	for (int32 i = 0; i < count; i++) {
		BString text;
		text.SetToFormat("%" B_PRId32 " %s", i + 1, names[i]);
		bool current = i == fCurrent;
		SetFont(current ? &bold : &plain);
		if (current)
			SetHighColor(ui_color(B_PANEL_TEXT_COLOR));
		else if (i < fCurrent)
			SetHighColor(panel_mix(219));
		else
			SetHighColor(install_soft_text());
		DrawString(text.String(), BPoint(x, baseline));
		x += StringWidth(text.String());
		if (i == count - 1)
			break;
		SetFont(&plain);
		x += gap;
		SetHighColor(panel_mix(105));
		DrawString(separator, BPoint(x, baseline));
		x += StringWidth(separator) + gap;
	}
	SetDrawingMode(B_OP_COPY);
}


BSize
InstallStepLine::MinSize()
{
	return BLayoutUtils::ComposeSize(ExplicitMinSize(), PreferredSize());
}


BSize
InstallStepLine::MaxSize()
{
	return BLayoutUtils::ComposeSize(ExplicitMaxSize(),
		BSize(B_SIZE_UNLIMITED, PreferredSize().height));
}


BSize
InstallStepLine::PreferredSize()
{
	BFont font = install_font(11.5f, false);
	return BLayoutUtils::ComposeSize(ExplicitPreferredSize(),
		BSize(install_px(400), line_height(font) + install_px(14) - 1));
}


// #pragma mark - InstallPulse


InstallPulse::InstallPulse()
	:
	BView("pulse", B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE),
	fPebble(NULL),
	fFaded(NULL),
	fRunner(NULL),
	fStart(0),
	fRunning(false),
	fAlpha(255)
{
}


InstallPulse::~InstallPulse()
{
	delete fRunner;
	delete fPebble;
	delete fFaded;
}


void
InstallPulse::AttachedToWindow()
{
	BView::AttachedToWindow();
	install_adopt_parent_colors(this);
	_UpdatePebble();
	_Restart();
}


void
InstallPulse::DetachedFromWindow()
{
	delete fRunner;
	fRunner = NULL;
	BView::DetachedFromWindow();
}


void
InstallPulse::SetRunning(bool running)
{
	fRunning = running;
	_Restart();
}


void
InstallPulse::_UpdatePebble()
{
	delete fPebble;
	delete fFaded;
	fFaded = NULL;
	fPebble = install_pebble(install_px(132));
	if (fPebble != NULL) {
		fFaded = new(std::nothrow) BBitmap(fPebble->Bounds(), 0, B_RGBA32);
		if (fFaded != NULL && (fFaded->InitCheck() != B_OK
				|| fFaded->BytesPerRow() != fPebble->BytesPerRow())) {
			delete fFaded;
			fFaded = NULL;
		}
	}
	_Fade();
}


// B_CONSTANT_ALPHA would draw the transparent corners of the RGBA pebble
// as a gray square. The pebble is drawn with its own alpha instead, from
// a copy whose alpha is scaled by fAlpha.
void
InstallPulse::_Fade()
{
	if (fPebble == NULL || fFaded == NULL)
		return;
	const uint8* source = (const uint8*)fPebble->Bits();
	uint8* target = (uint8*)fFaded->Bits();
	int32 length = fPebble->BitsLength();
	for (int32 i = 0; i + 3 < length; i += 4) {
		target[i] = source[i];
		target[i + 1] = source[i + 1];
		target[i + 2] = source[i + 2];
		target[i + 3] = (uint8)((source[i + 3] * fAlpha + 127) / 255);
	}
}


void
InstallPulse::_Restart()
{
	delete fRunner;
	fRunner = NULL;
	fAlpha = 255;
	_Fade();
	// Only where the compositor runs and "Animations" is on; in Safe mode
	// the pebble stands still.
	bool animate = fRunning && window_effects_active()
		&& (window_effects() & B_WINDOW_ANIMATIONS) != 0;
	if (animate && Window() != NULL) {
		fStart = system_time();
		BMessage tick(kMsgPulse);
		fRunner = new BMessageRunner(BMessenger(this), &tick, kPulseTick);
	}
	Invalidate();
}


void
InstallPulse::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgPulse:
		{
			// The start splash: fully visible to 55 % and back, a cosine
			// of 1.6 s (CompositorAnimations.cpp).
			double phase = (double)((system_time() - fStart) % kPulsePeriod)
				/ kPulsePeriod;
			double opacity = 0.775 + 0.225 * cos(2 * M_PI * phase);
			fAlpha = (uint8)floor(opacity * 255 + 0.5);
			_Fade();
			Invalidate();
			break;
		}
		case B_WINDOW_EFFECTS_CHANGED:
			_Restart();
			break;
		case B_FONTS_UPDATED:
			_UpdatePebble();
			InvalidateLayout();
			Invalidate();
			BView::MessageReceived(message);
			break;
		default:
			BView::MessageReceived(message);
	}
}


void
InstallPulse::Draw(BRect updateRect)
{
	(void)updateRect;
	if (fPebble == NULL)
		return;
	BRect bounds = Bounds();
	BRect frame = fPebble->Bounds();
	BPoint where(floorf((bounds.Width() - frame.Width()) / 2),
		floorf((bounds.Height() - frame.Height()) / 2));
	SetDrawingMode(B_OP_ALPHA);
	SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
	DrawBitmap(fAlpha == 255 || fFaded == NULL ? fPebble : fFaded, where);
	SetDrawingMode(B_OP_COPY);
}


BSize
InstallPulse::MinSize()
{
	return BLayoutUtils::ComposeSize(ExplicitMinSize(),
		BSize(install_px(132), install_px(132)));
}


BSize
InstallPulse::MaxSize()
{
	return BLayoutUtils::ComposeSize(ExplicitMaxSize(),
		BSize(B_SIZE_UNLIMITED, B_SIZE_UNLIMITED));
}


// #pragma mark - InstallLabel


InstallLabel::InstallLabel(const char* name, const char* text,
	float mockupSize, bool bold, uint8 amount)
	:
	BStringView(name, text),
	fSize(mockupSize),
	fBold(bold),
	fAmount(amount),
	fHasFixedColor(false)
{
	BFont font = install_font(fSize, fBold);
	SetFont(&font);
}


void
InstallLabel::SetAmount(uint8 amount)
{
	if (fAmount == amount)
		return;
	fAmount = amount;
	_Apply();
}


void
InstallLabel::SetFixedColor(rgb_color color)
{
	fHasFixedColor = true;
	fFixedColor = color;
	_Apply();
}


void
InstallLabel::AttachedToWindow()
{
	BStringView::AttachedToWindow();
	_Apply();
}


void
InstallLabel::MessageReceived(BMessage* message)
{
	BStringView::MessageReceived(message);
	if (message->what == B_COLORS_UPDATED || message->what == B_FONTS_UPDATED)
		_Apply();
}


void
InstallLabel::_Apply()
{
	// The parent's colours are new by now: Haiku passes B_COLORS_UPDATED
	// to a parent before its children (BView::_ColorsUpdated()).
	BFont font = install_font(fSize, fBold);
	SetFont(&font);
	if (fHasFixedColor)
		SetHighColor(fFixedColor);
	else {
		SetHighColor(mix_color(ViewColor(), ui_color(B_PANEL_TEXT_COLOR),
			fAmount));
	}
	install_text_mode(this);
	InvalidateLayout();
	Invalidate();
}


// #pragma mark - InstallBackdrop


InstallBackdrop::InstallBackdrop(install_backdrop_view_func viewFunc)
	:
	BWindow(BScreen().Frame(), "backdrop", kDesktopWindowLook,
		kDesktopWindowFeel, B_NOT_MOVABLE | B_NOT_RESIZABLE
			| B_NOT_CLOSABLE | B_NOT_ZOOMABLE | B_NOT_MINIMIZABLE
			| B_AVOID_FRONT | B_AVOID_FOCUS),
	fViewFunc(viewFunc)
{
	// A desktop window, as Tracker's BDeskWindow: B_AVOID_FRONT alone does
	// not keep a normal window at the back, a click on it brings it in
	// front of the welcome screen and the installer (Window::MouseDown()
	// activates it). app_server never puts a desktop window in front.
	_Layout();
}


void
InstallBackdrop::ScreenChanged(BRect frame, color_space space)
{
	BWindow::ScreenChanged(frame, space);
	_Layout();
}


void
InstallBackdrop::_Layout()
{
	// Every screen, the main screen first (<R5Wallpaper.h>). app_server
	// keeps a desktop window at the top left of the desktop (Desktop.cpp),
	// so the window covers all screens from there, as BDeskWindow does,
	// with one wallpaper view per screen.
	const int32 kMaxScreens = 8;
		// As BDeskWindow's kR5MaxScreens.
	BPrivate::r5_wallpaper_screen screens[kMaxScreens];
	int32 count = BPrivate::r5_wallpaper_screens(screens, kMaxScreens);
	if (count <= 0) {
		screens[0].frame = BScreen(this).Frame();
		count = 1;
	}
	BRect all = screens[0].frame;
	for (int32 index = 1; index < count; index++)
		all = all | screens[index].frame;
	MoveTo(all.LeftTop());
	ResizeTo(all.Width(), all.Height());

	while (BView* child = ChildAt(0)) {
		child->RemoveSelf();
		delete child;
	}

	if (fViewFunc != NULL) {
		for (int32 index = 0; index < count; index++) {
			BRect frame = screens[index].frame;
			frame.OffsetBy(-all.left, -all.top);
			if (BView* view = fViewFunc(frame))
				AddChild(view);
		}
		return;
	}

	// The default wallpaper of the Wallpaper page (its Defaults), placed
	// with Fill the way Tracker places it (<R5Wallpaper.h>).
	BBitmap* picture = BTranslationUtils::GetBitmap(R5_WALLPAPER_DEFAULT_PATH);
	if (picture != NULL && !picture->IsValid()) {
		delete picture;
		picture = NULL;
	}
	rgb_color color = BScreen(this).DesktopColor();
	for (int32 index = 0; index < count; index++) {
		BRect frame = screens[index].frame;
		frame.OffsetBy(-all.left, -all.top);
		BView* view = new BView(frame, "wallpaper", B_FOLLOW_NONE, 0);
		view->SetViewColor(color);
		AddChild(view);
		if (picture == NULL)
			continue;
		BRect bounds = picture->Bounds();
		BRect destination = BPrivate::r5_wallpaper_destination(bounds,
			view->Bounds(), BPrivate::R5_WALLPAPER_FILL, B_ORIGIN);
		view->SetViewBitmap(picture, bounds, destination,
			B_FOLLOW_TOP | B_FOLLOW_LEFT, B_FILTER_BITMAP_BILINEAR);
	}
	delete picture;
}


// #pragma mark - InstallPanelView


InstallPanelView::InstallPanelView()
	:
	BGroupView("panel", B_VERTICAL, 0),
	fDimmed(false)
{
	if (install_full_screen()) {
		SetFlags(Flags() | B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE);
		GroupLayout()->SetInsets(1, 1, 1, 1);
	}
}


void
InstallPanelView::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
}


// The views on the glass panel: see InstallPanelView in InstallViews.h.
static void
install_glass_tree(BView* parent)
{
	for (int32 i = 0; BView* view = parent->ChildAt(i); i++) {
		if (dynamic_cast<BCheckBox*>(view) != NULL) {
			// Its label lies on the panel, so its background is glass too.
			// It keeps its view colour, which BCheckBox::Draw() uses for the
			// box (as the check box of the Wi-Fi window).
			set_view_glass(view, true);
			continue;
		}
		if (dynamic_cast<BControl*>(view) != NULL
			|| dynamic_cast<BStatusBar*>(view) != NULL
			|| (view->Flags() & B_TRANSPARENT_BACKGROUND) != 0) {
			continue;
		}
		if (dynamic_cast<InstallText*>(view) != NULL) {
			// It takes its colours from the panel (_AdoptColors()).
			BMessage colors(B_COLORS_UPDATED);
			view->Window()->PostMessage(&colors, view);
			continue;
		}
		if (dynamic_cast<BTextView*>(view) != NULL)
			continue;
		view->SetFlags(view->Flags() | B_TRANSPARENT_BACKGROUND);
		view->SetViewColor(B_TRANSPARENT_COLOR);
		install_glass_tree(view);
	}
}


void
InstallPanelView::AllAttached()
{
	BGroupView::AllAttached();
	if (!install_glass())
		return;
	set_view_glass(this, true);
	install_glass_tree(this);
}


void
InstallPanelView::Draw(BRect updateRect)
{
	if (!install_full_screen())
		return;
	PushState();
	if (install_glass()) {
		SetDrawingMode(B_OP_ALPHA);
		SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
		SetHighColor(make_color(255, 255, 255, 191));
	} else
		SetHighUIColor(B_CONTROL_BORDER_COLOR);
	StrokeRect(Bounds());
	PopState();
}


void
InstallPanelView::DrawAfterChildren(BRect updateRect)
{
	if (!fDimmed)
		return;
	PushState();
	SetDrawingMode(B_OP_ALPHA);
	SetBlendingMode(B_CONSTANT_ALPHA, B_ALPHA_OVERLAY);
	SetHighColor(make_color(15, 23, 42, 46));
	FillRect(updateRect);
	PopState();
}


void
InstallPanelView::SetDimmed(bool dimmed)
{
	if (dimmed == fDimmed)
		return;
	fDimmed = dimmed;
	// Over the children too: B_DRAW_ON_CHILDREN only while dimmed, so the
	// panel's clipping is the usual one otherwise.
	if (dimmed)
		SetFlags(Flags() | B_WILL_DRAW | B_DRAW_ON_CHILDREN);
	else
		SetFlags(Flags() & ~B_DRAW_ON_CHILDREN);
	Invalidate();
}


void
InstallPanelView::MessageReceived(BMessage* message)
{
	if (message->what == kMsgInstallPanelDim) {
		bool dimmed = message->GetBool("dimmed", false);
		SetDimmed(dimmed);
		// The alert is gone: the panel's window is active again, with the
		// yellow tab (lead's QEMU run of w25 kept it gray after the erase
		// alert, until the next click).
		if (!dimmed && Window() != NULL)
			Window()->Activate();
		return;
	}
	if (message->what == B_COLORS_UPDATED
		|| message->what == B_WINDOW_EFFECTS_CHANGED) {
		Invalidate();
	}
	BGroupView::MessageReceived(message);
}


// #pragma mark - InstallLink


InstallLink::InstallLink(const char* name, const char* label,
	BMessage* message, float mockupSize)
	:
	BControl(name, label, message, B_WILL_DRAW | B_NAVIGABLE
		| B_FULL_UPDATE_ON_RESIZE),
	fSize(mockupSize)
{
	BFont font = install_font(fSize, true);
	SetFont(&font);
}


void
InstallLink::AttachedToWindow()
{
	BControl::AttachedToWindow();
	// Only text on the panel: on glass the blur shows around it, as
	// around InstallLabel (install_glass_tree() leaves controls alone).
	if (install_glass()) {
		SetFlags(Flags() | B_TRANSPARENT_BACKGROUND);
		SetViewColor(B_TRANSPARENT_COLOR);
	} else
		AdoptParentColors();
	BFont font = install_font(fSize, true);
	SetFont(&font);
	install_text_mode(this);
}


void
InstallLink::MessageReceived(BMessage* message)
{
	BControl::MessageReceived(message);
	if (message->what == B_COLORS_UPDATED || message->what == B_FONTS_UPDATED) {
		if (message->what == B_COLORS_UPDATED)
			install_adopt_parent_colors(this);
		BFont font = install_font(fSize, true);
		SetFont(&font);
		install_text_mode(this);
		InvalidateLayout();
		Invalidate();
	}
}


void
InstallLink::Draw(BRect updateRect)
{
	(void)updateRect;
	font_height height;
	GetFontHeight(&height);
	float y = ceilf(height.ascent);
	// The accent of the default button (BAccentButton takes
	// B_STATUS_BAR_COLOR), as in the mockups: B_LINK_TEXT_COLOR is a dark
	// blue there (lead's review, 8 Dec 2026).
	rgb_color color = ui_color(B_STATUS_BAR_COLOR);
	if (!IsEnabled())
		color = mix_color(ui_color(B_PANEL_BACKGROUND_COLOR),
			ui_color(B_PANEL_TEXT_COLOR), 110);
	SetHighColor(color);
	DrawString(Label(), BPoint(0, y));
	if (IsFocus() && IsEnabled() && Window() != NULL
		&& Window()->IsActive()) {
		SetHighColor(ui_color(B_KEYBOARD_NAVIGATION_COLOR));
		StrokeLine(BPoint(0, y + 2), BPoint(StringWidth(Label()), y + 2));
	}
}


void
InstallLink::MouseDown(BPoint where)
{
	(void)where;
	if (IsEnabled())
		Invoke();
}


void
InstallLink::MouseMoved(BPoint where, uint32 transit,
	const BMessage* dragMessage)
{
	BControl::MouseMoved(where, transit, dragMessage);
	if (transit == B_ENTERED_VIEW && IsEnabled()) {
		BCursor cursor(B_CURSOR_ID_FOLLOW_LINK);
		SetViewCursor(&cursor);
	} else if (transit == B_EXITED_VIEW)
		SetViewCursor(B_CURSOR_SYSTEM_DEFAULT);
}


void
InstallLink::KeyDown(const char* bytes, int32 numBytes)
{
	if (numBytes == 1 && (bytes[0] == B_SPACE || bytes[0] == B_ENTER)
		&& IsEnabled()) {
		Invoke();
		return;
	}
	BControl::KeyDown(bytes, numBytes);
}


void
InstallLink::MakeFocus(bool focus)
{
	BControl::MakeFocus(focus);
	Invalidate();
}


void
InstallLink::GetPreferredSize(float* width, float* height)
{
	font_height fontHeight;
	GetFontHeight(&fontHeight);
	if (width != NULL)
		*width = ceilf(StringWidth(Label())) + 1;
	if (height != NULL)
		*height = ceilf(fontHeight.ascent + fontHeight.descent) + 3;
}


BSize
InstallLink::MinSize()
{
	float width;
	float height;
	GetPreferredSize(&width, &height);
	return BLayoutUtils::ComposeSize(ExplicitMinSize(), BSize(width, height));
}


BSize
InstallLink::MaxSize()
{
	return BLayoutUtils::ComposeSize(ExplicitMaxSize(), MinSize());
}


BSize
InstallLink::PreferredSize()
{
	return BLayoutUtils::ComposeSize(ExplicitPreferredSize(), MinSize());
}


// #pragma mark - InstallText


InstallText::InstallText(const char* name, const char* text,
	float mockupSize, bool bold, uint8 amount)
	:
	BTextView(name),
	fSize(mockupSize),
	fBold(bold),
	fAmount(amount),
	fToggle(NULL),
	fClearsGlass(false),
	fGlassColor(B_TRANSPARENT_COLOR)
{
	MakeEditable(false);
	MakeSelectable(false);
	SetWordWrap(true);
	SetStylable(true);
	SetInsets(0, 0, 0, 0);
	SetText(text);
	_Apply();
}


void
InstallText::SetToggle(BCheckBox* checkBox)
{
	fToggle = checkBox;
}


void
InstallText::SetLabelText(const char* text)
{
	SetText(text != NULL ? text : "");
	_Apply();
}


float
InstallText::LinesHeight(int32 lines) const
{
	BFont font = install_font(fSize, fBold);
	font_height height;
	font.GetHeight(&height);
	return ceilf(height.ascent + height.descent + height.leading) * lines;
}


void
InstallText::AttachedToWindow()
{
	BTextView::AttachedToWindow();
	_AdoptColors();
	_Apply();
}


void
InstallText::Draw(BRect updateRect)
{
	// On the glass panel the text view is transparent, and the glyphs of
	// an earlier draw stayed under the new ones: doubled letters on the
	// Recovery pages (lead's QEMU run w37, 9 Dec 2026). The area is first
	// made glass again, as app_server fills a glass view: the panel's
	// colour with alpha 0 (View::Draw(), M11 step 4).
	if (fClearsGlass) {
		PushState();
		SetDrawingMode(B_OP_COPY);
		SetHighColor(fGlassColor);
		FillRect(updateRect);
		PopState();
	}
	BTextView::Draw(updateRect);
}


void
InstallText::MessageReceived(BMessage* message)
{
	BTextView::MessageReceived(message);
	if (message->what == B_COLORS_UPDATED
		|| message->what == B_FONTS_UPDATED) {
		_AdoptColors();
		_Apply();
	}
}


void
InstallText::MouseDown(BPoint where)
{
	if (fToggle == NULL) {
		BTextView::MouseDown(where);
		return;
	}
	if (!fToggle->IsEnabled())
		return;
	fToggle->SetValue(fToggle->Value() == B_CONTROL_ON
		? B_CONTROL_OFF : B_CONTROL_ON);
	fToggle->Invoke();
}


void
InstallText::MouseMoved(BPoint where, uint32 transit,
	const BMessage* dragMessage)
{
	if (fToggle == NULL) {
		BTextView::MouseMoved(where, transit, dragMessage);
		return;
	}
	// A label, not text to select: the normal pointer.
	BCursor cursor(B_CURSOR_ID_SYSTEM_DEFAULT);
	SetViewCursor(&cursor);
}


void
InstallText::_AdoptColors()
{
	// The text lies on its parent: the view and the low color are the face
	// of the first parent that has a color of its own (a card's face, a
	// panel), the high color the panel text. Without such a parent it takes
	// the panel colors, as BAlert gives its text view. A BTextView paints
	// its background with these, so a low color of its own showed as a
	// white box on the gray erase alert (7 Dec 2026).
	BView* parent = Parent();
	while (parent != NULL && parent->ViewColor() == B_TRANSPARENT_COLOR)
		parent = parent->Parent();

	fClearsGlass = false;
	if (dynamic_cast<InstallPanelView*>(parent) != NULL && install_glass()) {
		// Straight on the glass panel (step 2): no face of its own, the
		// text keeps its alpha, as CPU Info's text on glass. Draw() puts
		// the glass back first, unless a view in between draws a face
		// (a card) that the clearing would cut through.
		fClearsGlass = true;
		for (BView* view = Parent(); view != NULL && view != parent;
				view = view->Parent()) {
			if ((view->Flags() & B_WILL_DRAW) != 0) {
				fClearsGlass = false;
				break;
			}
		}
		fGlassColor = parent->ViewColor();
		fGlassColor.alpha = 0;
		SetFlags(Flags() | B_TRANSPARENT_BACKGROUND);
		SetViewColor(B_TRANSPARENT_COLOR);
		SetLowColor(blend_color(B_TRANSPARENT_COLOR,
			ui_color(B_PANEL_TEXT_COLOR), 192));
		SetHighUIColor(B_PANEL_TEXT_COLOR);
		SetDrawingMode(B_OP_ALPHA);
		SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
		Invalidate();
		return;
	}
	float tint = B_NO_TINT;
	color_which which = parent != NULL
		? parent->ViewUIColor(&tint) : B_PANEL_BACKGROUND_COLOR;
	if (which != B_NO_COLOR) {
		SetViewUIColor(which, tint);
		SetLowUIColor(which, tint);
	} else {
		SetViewColor(parent->ViewColor());
		SetLowColor(parent->ViewColor());
	}
	SetHighUIColor(B_PANEL_TEXT_COLOR);
	Invalidate();
}


void
InstallText::_Apply()
{
	BFont font = install_font(fSize, fBold);
	rgb_color color = mix_color(ViewColor(), ui_color(B_PANEL_TEXT_COLOR),
		fAmount);
	SetFontAndColor(&font, B_FONT_ALL, &color);
	SetFontAndColor(0, TextLength(), &font, B_FONT_ALL, &color);
	InvalidateLayout();
	Invalidate();
}


// #pragma mark - InstallProgress


InstallProgress::InstallProgress(const char* name)
	:
	BStatusBar(name)
{
	// The step above the bar is bold, as the mockup (n5, n5r).
	BFont font = install_font(13, true);
	SetFont(&font);
}


void
InstallProgress::AttachedToWindow()
{
	BStatusBar::AttachedToWindow();
	// BStatusBar sets a transparent view colour, then AdoptParentColors()
	// takes the panel's opaque one: this runs before
	// InstallPanelView::AllAttached() makes the panel see-through, and
	// install_glass_tree() skips a BStatusBar. app_server then fills the
	// view, the band behind the text (lead's QEMU run of build 19). On glass
	// the view gets no colour, and the glass is drawn behind it.
	if (install_glass()) {
		SetFlags(Flags() | B_TRANSPARENT_BACKGROUND);
		SetViewColor(B_TRANSPARENT_COLOR);
	}
}


void
InstallProgress::Draw(BRect updateRect)
{
	if (!install_glass()) {
		BStatusBar::Draw(updateRect);
		return;
	}

	BString leftText;
	leftText << Label() << Text();
	BString rightText;
	rightText << TrailingText() << TrailingLabel();

	// The frame around the bar, as BStatusBar::_BarFrame() inset by -2.
	font_height fontHeight;
	GetFontHeight(&fontHeight);
	float top = 2;
	if (leftText.Length() > 0 || rightText.Length() > 0)
		top = ceilf(fontHeight.ascent + fontHeight.descent) + 6;
	BRect outerFrame(0, top - 2, Bounds().right, top + BarHeight() - 2);

	// Haiku draws the bar; its fill of the low colour stays outside the
	// clipping region.
	PushState();
	BRegion clipping(outerFrame);
	ConstrainClippingRegion(&clipping);
	BStatusBar::Draw(updateRect & outerFrame);
	PopState();

	BRect textRect(0, 0, Bounds().right, outerFrame.top - 1);
	if (!updateRect.Intersects(textRect))
		return;

	PushState();
	install_text_mode(this);
	SetHighUIColor(B_PANEL_TEXT_COLOR);
	BFont font;
	GetFont(&font);
	float baseLine = ceilf(fontHeight.ascent) + 1;
	float divider = textRect.right;
	if (rightText.Length() > 0) {
		font.TruncateString(&rightText, B_TRUNCATE_BEGINNING,
			textRect.Width());
		divider -= StringWidth(rightText.String());
		DrawString(rightText.String(), BPoint(divider, baseLine));
	}
	if (leftText.Length() > 0) {
		font.TruncateString(&leftText, B_TRUNCATE_END,
			max_c(0.0f, divider - textRect.left));
		DrawString(leftText.String(), BPoint(textRect.left, baseLine));
	}
	PopState();
}


// #pragma mark - Labels


// The gray small text (#64748b in the mockup).
BStringView*
install_small_text(const char* name, const char* text)
{
	return new InstallLabel(name, text, 11.5f, false, 160);
}


BStringView*
install_form_label(const char* text)
{
	// Regular weight, as the labels of Recovery's sign in (lead's review
	// of the mockups, 8 Dec 2026).
	BStringView* view = new InstallLabel(NULL, text, 13, false, 219);
	view->SetAlignment(B_ALIGN_RIGHT);
	view->SetExplicitMinSize(BSize(install_px(150), B_SIZE_UNSET));
	view->SetExplicitMaxSize(BSize(install_px(150), B_SIZE_UNSET));
	return view;
}
