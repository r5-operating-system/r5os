/*
 * Copyright 2026, R5 Operating System Contributors.
 * SPDX-License-Identifier: MIT
 */


#include "StoreViews.h"

#include <Bitmap.h>
#include <Catalog.h>
#include <ControlLook.h>
#include <GroupView.h>
#include <InterfaceDefs.h>
#include <LayoutBuilder.h>
#include <LayoutUtils.h>
#include <MessageRunner.h>
#include <Messenger.h>
#include <Picture.h>
#include <Region.h>
#include <StringView.h>
#include <Window.h>
#include <WindowEffects.h>

#include <algorithm>
#include <math.h>
#include <new>

#include "StoreMessages.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "StoreViews"


static const uint32 kMsgTurn = 'BTrn';
static const uint32 kMsgFade = 'BFad';
static const bigtime_t kTurnInterval = 6000000;
static const bigtime_t kFadeInterval = 30000;

// The faint "Made for R5": a gold dot (the mockup's #e8c440) and gray text.
const rgb_color kStoreR5Gold = { 232, 196, 64, 255 };


static float
unit()
{
	return be_plain_font->Size() / 12.0f;
}


static BBitmap*
copy_bitmap(const BBitmap* bitmap)
{
	if (bitmap == NULL)
		return NULL;
	BBitmap* copy = new(std::nothrow) BBitmap(bitmap);
	if (copy != NULL && copy->InitCheck() != B_OK) {
		delete copy;
		return NULL;
	}
	return copy;
}


/*!	\a picture scaled into \a area, keeping its shape, centred. */
static BRect
fit_rect(const BBitmap* picture, BRect area)
{
	BRect bounds = picture->Bounds();
	float scale = std::min((area.Width() + 1) / (bounds.Width() + 1),
		(area.Height() + 1) / (bounds.Height() + 1));
	float width = roundf((bounds.Width() + 1) * scale);
	float height = roundf((bounds.Height() + 1) * scale);
	float left = roundf(area.left + (area.Width() + 1 - width) / 2);
	float top = roundf(area.top + (area.Height() + 1 - height) / 2);
	return BRect(left, top, left + width - 1, top + height - 1);
}


/*!	Breaks \a text into at most \a maxLines lines no wider than \a width;
	the last one is cut with an ellipsis when text is left.
*/
static void
wrap_lines(const BFont& font, const char* text, float width, int32 maxLines,
	std::vector<BString>& lines)
{
	lines.clear();
	BString rest(text);
	rest.Trim();
	while (!rest.IsEmpty() && static_cast<int32>(lines.size()) < maxLines) {
		int32 fit = rest.Length();
		while (fit > 0 && font.StringWidth(rest.String(), fit) > width) {
			int32 space = rest.FindLast(' ', fit - 1);
			fit = space > 0 ? space : fit - 1;
		}
		if (fit <= 0)
			fit = rest.Length();
		BString line;
		rest.CopyInto(line, 0, fit);
		rest.Remove(0, fit);
		rest.Trim();
		if (static_cast<int32>(lines.size()) == maxLines - 1 && !rest.IsEmpty()) {
			line << " " << rest;
			font.TruncateString(&line, B_TRUNCATE_END, width);
		}
		lines.push_back(line);
	}
}


float
store_unit()
{
	return unit();
}


BFont
store_font(float pixels, bool bold)
{
	BFont font(bold ? be_bold_font : be_plain_font);
	font.SetSize(roundf(pixels * unit() * 2) / 2);
	return font;
}


float
store_corner(BAppearanceKit::theme_corner_kind kind)
{
	return BAppearanceKit::theme_corner_radius(kind);
}


float
store_pill_radius(float height)
{
	// R5 Modern rounds what is round in the mockup; R5 and Classic are
	// square (owner, docs/LIBR5.md "Following the controls").
	if (BAppearanceKit::theme_corner_radius(BAppearanceKit::B_THEME_CORNER_CONTROL) <= 0)
		return 0;
	return floorf(height / 2);
}


void
store_draw_cover(BView* view, const BBitmap* picture, BRect frame)
{
	if (view == NULL || picture == NULL || !frame.IsValid())
		return;
	BRect bounds = picture->Bounds();
	float width = bounds.Width() + 1;
	float height = bounds.Height() + 1;
	float scale = std::max((frame.Width() + 1) / width, (frame.Height() + 1) / height);
	float sourceWidth = std::min(width, (frame.Width() + 1) / scale);
	float sourceHeight = std::min(height, (frame.Height() + 1) / scale);
	float left = bounds.left + floorf((width - sourceWidth) / 2);
	BRect source(left, bounds.top, left + sourceWidth - 1, bounds.top + sourceHeight - 1);
	view->PushState();
	view->SetDrawingMode(B_OP_ALPHA);
	view->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
	view->DrawBitmap(picture, source, frame, B_FILTER_BITMAP_BILINEAR);
	view->PopState();
}


static BFont
faint_label_font()
{
	BFont font = store_font(10.5f, true);
	return font;
}


float
store_faint_label_width(const char* text)
{
	float u = unit();
	return roundf(5 * u) + roundf(4 * u) + ceilf(faint_label_font().StringWidth(text));
}


void
store_draw_faint_label(BView* view, const char* text, BPoint where, rgb_color face)
{
	float u = unit();
	BFont font = faint_label_font();
	font_height height;
	font.GetHeight(&height);
	float dot = roundf(5 * u);
	float middle = roundf(where.y - (height.ascent - height.descent) / 2);
	BRect dotFrame(where.x, middle - floorf(dot / 2), where.x + dot - 1,
		middle - floorf(dot / 2) + dot - 1);
	view->PushState();
	view->SetDrawingMode(B_OP_ALPHA);
	view->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
	view->SetHighColor(kStoreR5Gold);
	float radius = store_pill_radius(dot);
	view->FillRoundRect(dotFrame, radius, radius);
	view->SetDrawingMode(B_OP_OVER);
	view->SetFont(&font);
	view->SetHighColor(mix_color(face, ui_color(B_DOCUMENT_TEXT_COLOR), 150));
	view->DrawString(text, BPoint(where.x + dot + roundf(4 * u), where.y));
	view->PopState();
}


BView*
store_section_title(const char* text, BMessage* seeAll)
{
	// h2: 14, heavy, 16 above and 8 below (the page's spacing gives those)
	BStringView* title = new BStringView(NULL, text);
	BFont font = store_font(14, true);
	title->SetFont(&font);
	// A string view is at most as wide as its text, and a vertical group
	// is at most as wide as its narrowest child (Haiku's OneElementLayouter).
	title->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	BGroupView* group = new BGroupView(B_HORIZONTAL, 0);
	group->GroupLayout()->AddView(title, 1.0f);
	if (seeAll != NULL) {
		LinkLabel* link = new LinkLabel("see all", B_TRANSLATE("See all"), seeAll);
		group->GroupLayout()->AddView(link, 0.0f);
		link->SetExplicitMaxSize(link->MinSize());
		link->SetExplicitAlignment(BAlignment(B_ALIGN_RIGHT, B_ALIGN_BOTTOM));
	}
	return group;
}


BAppearanceKit::BCard*
store_page_header(const char* kicker, BStringView** _title, BStringView** _line,
	BView* right)
{
	float u = unit();
	BAppearanceKit::BCard* card = new BAppearanceKit::BCard("page header",
		BAppearanceKit::B_CARD_DOCUMENT);
	BGroupView* text = new BGroupView(B_VERTICAL, 0);
	if (kicker != NULL && kicker[0] != '\0') {
		BStringView* kick = new BStringView("kicker", kicker);
		BFont font = store_font(10.5f, true);
		kick->SetFont(&font);
		kick->SetHighUIColor(B_DOCUMENT_TEXT_COLOR, B_LIGHTEN_1_TINT);
		text->AddChild(kick);
	}
	BStringView* title = new BStringView("title", "");
	BFont titleFont = store_font(22, true);
	title->SetFont(&titleFont);
	title->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	text->AddChild(title);
	BStringView* line = new BStringView("line", "");
	line->SetHighUIColor(B_DOCUMENT_TEXT_COLOR, B_LIGHTEN_1_TINT);
	line->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	text->AddChild(line);

	BLayoutBuilder::Group<>(card, B_HORIZONTAL, roundf(14 * u))
		.SetInsets(roundf(18 * u), roundf(14 * u), roundf(18 * u), roundf(14 * u))
		.Add(text, 1.0f)
		.End();
	if (right != NULL)
		static_cast<BGroupLayout*>(card->GetLayout())->AddView(right, 0.0f);
	if (_title != NULL)
		*_title = title;
	if (_line != NULL)
		*_line = line;
	return card;
}


float
store_card_min_width()
{
	return roundf(200 * unit());
}


int32
store_card_columns(float pageWidth)
{
	// The page's insets (12 at each side, the mockup's main) and the gap
	// between cards (10), as the pages lay them out.
	float u = unit();
	float gap = roundf(10 * u);
	float room = pageWidth - 2 * roundf(12 * u);
	int32 columns = static_cast<int32>(floorf((room + gap) / (store_card_min_width() + gap)));
	return std::max(static_cast<int32>(1), std::min(static_cast<int32>(4), columns));
}


void
set_view_shown(BView* view, bool shown)
{
	if (view == NULL)
		return;
	// asked of the view itself, IsHidden() looks at its own count only
	bool hidden = view->IsHidden(view);
	if (shown && hidden)
		view->Show();
	else if (!shown && !hidden)
		view->Hide();
}


// #pragma mark - StoreBanner


StoreBanner::StoreBanner(const char* name)
	:
	BCard(name, BAppearanceKit::B_CARD_DOCUMENT),
	fGetButton(NULL),
	fCurrent(0),
	fFade(1.0f),
	fTurnRunner(NULL),
	fFadeRunner(NULL)
{
	SetFlags(Flags() | B_WILL_DRAW | B_FRAME_EVENTS | B_FULL_UPDATE_ON_RESIZE);
	// BCard comes with a group layout, and a view with a layout is placed
	// by that layout's sizes, not by MinSize() below: the banner was only
	// as tall as its empty layout. It draws everything itself and places
	// the one button by hand.
	SetLayout(NULL);
	fGetButton = new BAppearanceKit::BAccentButton("get", B_TRANSLATE("Get"), NULL);
	AddChild(fGetButton);
	fGetButton->Hide();
}


StoreBanner::~StoreBanner()
{
	delete fTurnRunner;
	delete fFadeRunner;
	MakeEmpty();
}


void
StoreBanner::MakeEmpty()
{
	for (size_t i = 0; i < fApps.size(); i++)
		delete fApps[i].picture;
	fApps.clear();
	fCurrent = 0;
	_PlaceButton();
	Invalidate();
}


void
StoreBanner::AddApp(const char* packageName, const char* kicker, const char* title,
	const char* summary, bool madeForR5, bool installed, bool canInstall)
{
	App app;
	app.name = packageName;
	app.kicker = kicker;
	app.kicker.ToUpper();
	app.title = title;
	app.summary = summary;
	app.madeForR5 = madeForR5;
	app.installed = installed;
	app.canInstall = canInstall;
	app.picture = NULL;
	fApps.push_back(app);
	if (fApps.size() == 1)
		_PlaceButton();
	Invalidate();
}


void
StoreBanner::SetPicture(const char* packageName, const BBitmap* picture)
{
	for (size_t i = 0; i < fApps.size(); i++) {
		if (fApps[i].name != packageName)
			continue;
		delete fApps[i].picture;
		fApps[i].picture = copy_bitmap(picture);
		if (static_cast<int32>(i) == fCurrent)
			Invalidate();
	}
}


int32
StoreBanner::CountApps() const
{
	return fApps.size();
}


const char*
StoreBanner::PackageNameAt(int32 index) const
{
	if (index < 0 || index >= static_cast<int32>(fApps.size()))
		return NULL;
	return fApps[index].name.String();
}


void
StoreBanner::AttachedToWindow()
{
	BCard::AttachedToWindow();
	_PlaceButton();
	_StartTurning();
}


void
StoreBanner::DetachedFromWindow()
{
	delete fTurnRunner;
	fTurnRunner = NULL;
	delete fFadeRunner;
	fFadeRunner = NULL;
	BCard::DetachedFromWindow();
}


void
StoreBanner::FrameResized(float width, float height)
{
	BCard::FrameResized(width, height);
	_PlaceButton();
}


void
StoreBanner::_StartTurning()
{
	delete fTurnRunner;
	BMessage turn(kMsgTurn);
	fTurnRunner = new BMessageRunner(BMessenger(this), &turn, kTurnInterval);
}


void
StoreBanner::_Show(int32 index)
{
	if (fApps.empty())
		return;
	fCurrent = (index + fApps.size()) % fApps.size();

	delete fFadeRunner;
	fFadeRunner = NULL;
	if (BAppearanceKit::window_effects_active()) {
		fFade = 0.0f;
		BMessage fade(kMsgFade);
		fFadeRunner = new BMessageRunner(BMessenger(this), &fade, kFadeInterval);
	} else
		fFade = 1.0f;
	_PlaceButton();
	Invalidate();
}


void
StoreBanner::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgTurn:
			if (fApps.size() > 1)
				_Show(fCurrent + 1);
			break;

		case kMsgFade:
			fFade = std::min(1.0f, fFade + 0.1f);
			if (fFade >= 1.0f) {
				delete fFadeRunner;
				fFadeRunner = NULL;
			}
			Invalidate();
			break;

		default:
			BCard::MessageReceived(message);
			break;
	}
}


BRect
StoreBanner::_DotFrame(int32 index) const
{
	// 6 by 6, 5 apart, 20 from the left and 12 from the bottom; the shown
	// one 18 wide
	float u = unit();
	float side = roundf(6 * u);
	float wide = roundf(18 * u);
	float gap = roundf(5 * u);
	BRect bounds = Bounds();
	float left = bounds.left + roundf(20 * u);
	for (int32 i = 0; i < index; i++)
		left += (i == fCurrent ? wide : side) + gap;
	float top = bounds.bottom - roundf(12 * u) - side + 1;
	float width = index == fCurrent ? wide : side;
	return BRect(left, top, left + width - 1, top + side - 1);
}


BRect
StoreBanner::_PictureFrame() const
{
	// grid-template-columns 1fr 1.25fr: the picture at the right, inside
	// the border, with a line at its left
	BRect bounds = Bounds();
	float left = roundf(bounds.left + (bounds.Width() + 1) / 2.25f);
	return BRect(left + 1, bounds.top + 1, bounds.right - 1, bounds.bottom - 1);
}


BRect
StoreBanner::_TextFrame() const
{
	// padding 18 by 20
	float u = unit();
	BRect bounds = Bounds();
	return BRect(bounds.left + roundf(20 * u), bounds.top + roundf(18 * u),
		_PictureFrame().left - 1 - roundf(20 * u), bounds.bottom - roundf(18 * u));
}


/*!	The top of the text block, centred in the text column: the kicker,
	the name, up to three lines and the row with Get under them.
*/
float
StoreBanner::_TextTop(const App& app, std::vector<BString>& lines) const
{
	float u = unit();
	BRect frame = _TextFrame();
	BFont kick = store_font(10.5f, true);
	BFont title = store_font(24, true);
	BFont plain = store_font(12.5f, false);
	font_height kickHeight, titleHeight, plainHeight;
	kick.GetHeight(&kickHeight);
	title.GetHeight(&titleHeight);
	plain.GetHeight(&plainHeight);
	wrap_lines(plain, app.summary.String(), std::max(0.0f, frame.Width()), 3, lines);
	float lineHeight = ceilf(plainHeight.ascent + plainHeight.descent + plainHeight.leading);
	float buttonHeight = fGetButton != NULL ? fGetButton->PreferredSize().height : 0;
	float block = ceilf(kickHeight.ascent + kickHeight.descent) + roundf(2 * u)
		+ ceilf(titleHeight.ascent + titleHeight.descent) + roundf(4 * u)
		+ lines.size() * lineHeight + roundf(14 * u) + buttonHeight;
	return std::max(frame.top, roundf(frame.top + (frame.Height() + 1 - block) / 2));
}


void
StoreBanner::_PlaceButton()
{
	if (fGetButton == NULL)
		return;
	if (fApps.empty()) {
		set_view_shown(fGetButton, false);
		return;
	}
	const App& app = fApps[fCurrent];
	BMessage* message;
	if (app.installed) {
		fGetButton->SetLabel(B_TRANSLATE("Open"));
		message = new BMessage(MSG_STORE_OPEN);
	} else if (app.canInstall) {
		fGetButton->SetLabel(B_TRANSLATE("Get"));
		message = new BMessage(MSG_STORE_INSTALL);
	} else {
		// a source that cannot install yet: Get shows the app's page
		fGetButton->SetLabel(B_TRANSLATE("Get"));
		message = new BMessage(MSG_STORE_SHOW_APP);
	}
	message->AddString(STORE_KEY_NAME, app.name);
	fGetButton->SetMessage(message);
	if (Window() != NULL)
		fGetButton->SetTarget(Window());

	float u = unit();
	std::vector<BString> lines;
	float top = _TextTop(app, lines);
	BFont kick = store_font(10.5f, true);
	BFont title = store_font(24, true);
	BFont plain = store_font(12.5f, false);
	font_height kickHeight, titleHeight, plainHeight;
	kick.GetHeight(&kickHeight);
	title.GetHeight(&titleHeight);
	plain.GetHeight(&plainHeight);
	float lineHeight = ceilf(plainHeight.ascent + plainHeight.descent + plainHeight.leading);
	top += ceilf(kickHeight.ascent + kickHeight.descent) + roundf(2 * u)
		+ ceilf(titleHeight.ascent + titleHeight.descent) + roundf(4 * u)
		+ lines.size() * lineHeight + roundf(14 * u);
	BSize size = fGetButton->PreferredSize();
	size.width = std::max(size.width, roundf(70 * u));
	fGetButton->ResizeTo(size.width, size.height);
	fGetButton->MoveTo(_TextFrame().left, top);
	set_view_shown(fGetButton, true);
}


void
StoreBanner::Draw(BRect updateRect)
{
	BCard::Draw(updateRect);
	if (fApps.empty())
		return;

	float u = unit();
	const App& app = fApps[fCurrent];
	BRect bounds = Bounds();
	rgb_color face = LowColor();
	rgb_color text = ui_color(B_DOCUMENT_TEXT_COLOR);
	rgb_color sub = mix_color(face, text, 150);
	rgb_color line = tint_color(ui_color(B_PANEL_BACKGROUND_COLOR), B_DARKEN_2_TINT);

	PushState();
	SetDrawingMode(B_OP_ALPHA);
	SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);

	// the screenshot at the right, the app's own content (L10), cut to fit
	// from its top; under R5 Modern its right corners follow the card's
	BRect pictureFrame = _PictureFrame();
	PushState();
	float radius = store_corner(BAppearanceKit::B_THEME_CORNER_CARD);
	if (radius > 1) {
		BPicture clip;
		BeginPicture(&clip);
		SetHighColor(0, 0, 0, 255);
		FillRoundRect(BRect(pictureFrame.left - radius, pictureFrame.top,
			pictureFrame.right, pictureFrame.bottom), radius - 1, radius - 1);
		EndPicture();
		ClipToPicture(&clip);
	}
	SetHighColor(mix_color(face, ui_color(B_STATUS_BAR_COLOR), 45));
	FillRect(pictureFrame);
	if (app.picture != NULL)
		store_draw_cover(this, app.picture, pictureFrame);
	PopState();
	SetHighColor(line);
	StrokeLine(BPoint(pictureFrame.left - 1, pictureFrame.top),
		BPoint(pictureFrame.left - 1, pictureFrame.bottom));

	// the kicker, the name, the line; Get is a child (_PlaceButton())
	std::vector<BString> lines;
	float top = _TextTop(app, lines);
	BRect textFrame = _TextFrame();
	float left = textFrame.left;
	float room = std::max(0.0f, textFrame.Width());

	BFont kick = store_font(10.5f, true);
	font_height kickHeight;
	kick.GetHeight(&kickHeight);
	SetFont(&kick);
	SetHighColor(sub);
	BString kicker(app.kicker);
	kick.TruncateString(&kicker, B_TRUNCATE_END, room);
	DrawString(kicker.String(), BPoint(left, top + ceilf(kickHeight.ascent)));
	top += ceilf(kickHeight.ascent + kickHeight.descent) + roundf(2 * u);

	BFont title = store_font(24, true);
	font_height titleHeight;
	title.GetHeight(&titleHeight);
	SetFont(&title);
	SetHighColor(text);
	BString name(app.title);
	title.TruncateString(&name, B_TRUNCATE_END, room);
	DrawString(name.String(), BPoint(left, top + ceilf(titleHeight.ascent)));
	top += ceilf(titleHeight.ascent + titleHeight.descent) + roundf(4 * u);

	BFont plain = store_font(12.5f, false);
	font_height plainHeight;
	plain.GetHeight(&plainHeight);
	float lineHeight = ceilf(plainHeight.ascent + plainHeight.descent + plainHeight.leading);
	SetFont(&plain);
	SetHighColor(sub);
	for (size_t i = 0; i < lines.size(); i++) {
		DrawString(lines[i].String(), BPoint(left, top + ceilf(plainHeight.ascent)));
		top += lineHeight;
	}
	top += roundf(14 * u);

	// the faint "Made for R5" beside Get
	if (app.madeForR5 && fGetButton != NULL) {
		BRect button = fGetButton->Frame();
		BFont labelFont = store_font(10.5f, true);
		font_height labelHeight;
		labelFont.GetHeight(&labelHeight);
		store_draw_faint_label(this, B_TRANSLATE("Made for R5"),
			BPoint(button.right + roundf(8 * u), roundf((button.top + button.bottom
				+ labelHeight.ascent - labelHeight.descent) / 2)), face);
	}

	// a new app fades in over the old face
	if (fFade < 1.0f) {
		rgb_color cover = face;
		cover.alpha = static_cast<uint8>((1.0f - fFade) * 255);
		SetHighColor(cover);
		FillRect(bounds.InsetByCopy(1, 1));
	}

	// the dots to pick one, at the lower left
	if (fApps.size() > 1) {
		for (int32 i = 0; i < static_cast<int32>(fApps.size()); i++) {
			BRect dot = _DotFrame(i);
			SetHighColor(i == fCurrent ? ui_color(B_STATUS_BAR_COLOR)
				: mix_color(face, text, 60));
			float dotRadius = store_pill_radius(dot.Height() + 1);
			FillRoundRect(dot, dotRadius, dotRadius);
		}
	}

	PopState();
}


void
StoreBanner::MouseDown(BPoint where)
{
	if (fApps.empty())
		return;

	for (int32 i = 0; i < static_cast<int32>(fApps.size()); i++) {
		if (_DotFrame(i).InsetByCopy(-4, -4).Contains(where)) {
			_Show(i);
			_StartTurning();
			return;
		}
	}

	BMessage message(MSG_STORE_SHOW_APP);
	message.AddString(STORE_KEY_NAME, fApps[fCurrent].name);
	Window()->PostMessage(&message);
}


BSize
StoreBanner::MinSize()
{
	float u = unit();
	return BLayoutUtils::ComposeSize(ExplicitMinSize(),
		BSize(roundf(400 * u), roundf(250 * u)));
}


BSize
StoreBanner::MaxSize()
{
	float u = unit();
	return BLayoutUtils::ComposeSize(ExplicitMaxSize(),
		BSize(B_SIZE_UNLIMITED, roundf(250 * u)));
}


BSize
StoreBanner::PreferredSize()
{
	return MinSize();
}


// #pragma mark - InstallButton


InstallButton::InstallButton(const char* name, const char* label, BMessage* message)
	:
	BAccentButton(name, label, message),
	fProgress(-1.0f)
{
}


void
InstallButton::SetProgress(float progress)
{
	if (progress >= 0)
		progress = std::min(progress, 1.0f);
	if (progress == fProgress)
		return;
	fProgress = progress;
	Invalidate();
}


float
InstallButton::Progress() const
{
	return fProgress;
}


void
InstallButton::Draw(BRect updateRect)
{
	if (fProgress < 0) {
		BAccentButton::Draw(updateRect);
		return;
	}

	// The button itself is the bar: a pale track, the accent part done,
	// the percentage in the middle (L16).
	float u = unit();
	BRect frame = Bounds().InsetByCopy(roundf(2 * u), roundf(2 * u));
	float radius = store_corner(BAppearanceKit::B_THEME_CORNER_CONTROL);
	rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
	rgb_color accent = ui_color(B_STATUS_BAR_COLOR);

	PushState();
	SetDrawingMode(B_OP_ALPHA);
	SetHighColor(mix_color(panel, accent, 60));
	FillRoundRect(frame, radius, radius);

	BRect done(frame);
	done.right = roundf(frame.left + frame.Width() * fProgress);
	if (done.right > done.left) {
		BRegion clip(done);
		ConstrainClippingRegion(&clip);
		SetHighColor(accent);
		FillRoundRect(frame, radius, radius);
		ConstrainClippingRegion(NULL);
	}

	BString label;
	label.SetToFormat("%d %%", static_cast<int>(roundf(fProgress * 100)));
	BFont font;
	GetFont(&font);
	font_height height;
	font.GetHeight(&height);
	float width = font.StringWidth(label.String());
	SetHighColor(fProgress >= 0.5f ? make_color(255, 255, 255)
		: ui_color(B_PANEL_TEXT_COLOR));
	SetDrawingMode(B_OP_OVER);
	DrawString(label.String(), BPoint(roundf(frame.left + (frame.Width() - width) / 2),
		roundf(frame.top + (frame.Height() - height.ascent - height.descent) / 2
			+ height.ascent)));
	PopState();
}


void
InstallButton::MouseDown(BPoint where)
{
	// While it is a bar, the stop button beside it stops the install.
	if (fProgress >= 0)
		return;
	BAccentButton::MouseDown(where);
}


BSize
InstallButton::MinSize()
{
	BSize size = BAccentButton::MinSize();
	size.width = std::max(size.width, roundf(120 * unit()));
	return size;
}


// #pragma mark - LinkLabel


LinkLabel::LinkLabel(const char* name, const char* label, BMessage* message)
	:
	BView(name, B_WILL_DRAW),
	fLabel(label),
	fMessage(message),
	fTarget(NULL),
	fHover(false)
{
	SetFlags(Flags() | B_TRANSPARENT_BACKGROUND);
}


LinkLabel::~LinkLabel()
{
	delete fMessage;
}


void
LinkLabel::SetLabel(const char* label)
{
	fLabel = label;
	InvalidateLayout();
	Invalidate();
}


void
LinkLabel::SetMessage(BMessage* message)
{
	delete fMessage;
	fMessage = message;
}


void
LinkLabel::SetTarget(BHandler* target)
{
	fTarget = target;
}


void
LinkLabel::AttachedToWindow()
{
	BView::AttachedToWindow();
	SetViewColor(B_TRANSPARENT_COLOR);
	BFont font(be_plain_font);
	font.SetSize(roundf(be_plain_font->Size() * 0.9f));
	SetFont(&font);
	if (fTarget == NULL)
		fTarget = Window();
}


void
LinkLabel::Draw(BRect updateRect)
{
	BFont font;
	GetFont(&font);
	font_height height;
	font.GetHeight(&height);
	rgb_color link = ui_color(B_LINK_TEXT_COLOR);
	if (fHover)
		link = ui_color(B_LINK_HOVER_COLOR);
	SetHighColor(link);
	SetDrawingMode(B_OP_OVER);
	float width = font.StringWidth(fLabel.String());
	float x = roundf((Bounds().Width() - width) / 2);
	float y = ceilf(height.ascent);
	DrawString(fLabel.String(), BPoint(x, y));
	if (fHover)
		StrokeLine(BPoint(x, y + 1), BPoint(x + width, y + 1));
}


void
LinkLabel::MouseDown(BPoint where)
{
	if (fMessage == NULL || fTarget == NULL)
		return;
	BMessage copy(*fMessage);
	BMessenger(fTarget).SendMessage(&copy, static_cast<BHandler*>(NULL), 0);
}


void
LinkLabel::MouseMoved(BPoint where, uint32 transit, const BMessage* dragMessage)
{
	bool hover = transit == B_ENTERED_VIEW || transit == B_INSIDE_VIEW;
	if (hover != fHover) {
		fHover = hover;
		Invalidate();
	}
}


BSize
LinkLabel::MinSize()
{
	BFont font;
	GetFont(&font);
	font_height height;
	font.GetHeight(&height);
	return BLayoutUtils::ComposeSize(ExplicitMinSize(),
		BSize(ceilf(font.StringWidth(fLabel.String())) + 2,
			ceilf(height.ascent + height.descent) + 2));
}


BSize
LinkLabel::MaxSize()
{
	BSize size = MinSize();
	size.width = B_SIZE_UNLIMITED;
	return BLayoutUtils::ComposeSize(ExplicitMaxSize(), size);
}


BSize
LinkLabel::PreferredSize()
{
	return MinSize();
}


// #pragma mark - PictureView


PictureView::PictureView(const char* name)
	:
	BView(name, B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE),
	fPicture(NULL),
	fMessage(NULL),
	fTarget(NULL),
	fCover(false),
	fMarked(false)
{
}


void
PictureView::SetCover(bool cover)
{
	if (cover == fCover)
		return;
	fCover = cover;
	Invalidate();
}


void
PictureView::SetMarked(bool marked)
{
	if (marked == fMarked)
		return;
	fMarked = marked;
	Invalidate();
}


PictureView::~PictureView()
{
	delete fPicture;
	delete fMessage;
}


void
PictureView::SetPicture(const BBitmap* picture)
{
	delete fPicture;
	fPicture = copy_bitmap(picture);
	Invalidate();
}


void
PictureView::SetEmptyText(const char* text)
{
	fEmptyText = text;
	Invalidate();
}


void
PictureView::SetMessage(BMessage* message)
{
	delete fMessage;
	fMessage = message;
}


void
PictureView::SetTarget(BHandler* target)
{
	fTarget = target;
}


bool
PictureView::HasPicture() const
{
	return fPicture != NULL;
}


void
PictureView::AttachedToWindow()
{
	BView::AttachedToWindow();
	AdoptParentColors();
}


void
PictureView::Draw(BRect updateRect)
{
	BRect bounds = Bounds();
	if (fCover) {
		// .big2 and .strip img: cover from the top in a 1 pixel line; the
		// corners from the theme (square under R5, round under R5 Modern)
		rgb_color base = ViewColor();
		rgb_color text = ui_color(B_PANEL_TEXT_COLOR);
		float radius = store_corner(BAppearanceKit::B_THEME_CORNER_CARD);
		PushState();
		if (radius > 1) {
			BPicture shape;
			BeginPicture(&shape);
			FillRoundRect(bounds, radius, radius);
			EndPicture();
			ClipToPicture(&shape);
		}
		if (fPicture != NULL) {
			store_draw_cover(this, fPicture, bounds);
			if (fMessage != NULL && !fMarked) {
				// the strip's other pictures are faint (opacity .7)
				SetDrawingMode(B_OP_ALPHA);
				SetBlendingMode(B_CONSTANT_ALPHA, B_ALPHA_OVERLAY);
				rgb_color veil = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
				veil.alpha = 77;
				SetHighColor(veil);
				FillRect(bounds);
			}
		} else {
			SetHighColor(mix_color(base, text, 25));
			FillRect(bounds);
		}
		PopState();
		PushState();
		SetDrawingMode(B_OP_OVER);
		SetPenSize(1);
		if (fMarked) {
			SetHighUIColor(B_CONTROL_HIGHLIGHT_COLOR);
			SetPenSize(2);
			BRect line = bounds.InsetByCopy(1, 1);
			if (radius > 1)
				StrokeRoundRect(line, radius - 1, radius - 1);
			else
				StrokeRect(line);
		} else {
			SetHighColor(mix_color(base, text, 60));
			if (radius > 1)
				StrokeRoundRect(bounds, radius, radius);
			else
				StrokeRect(bounds);
		}
		PopState();
		if (fPicture != NULL || fEmptyText.IsEmpty())
			return;
		SetHighColor(mix_color(base, text, 150));
		BFont font;
		GetFont(&font);
		float width = font.StringWidth(fEmptyText.String());
		font_height height;
		font.GetHeight(&height);
		DrawString(fEmptyText.String(), BPoint(roundf((bounds.Width() - width) / 2),
			roundf(bounds.Height() / 2 + height.ascent / 2)));
		return;
	}
	if (fPicture != NULL) {
		SetDrawingMode(B_OP_ALPHA);
		DrawBitmap(fPicture, fPicture->Bounds(), fit_rect(fPicture, bounds),
			B_FILTER_BITMAP_BILINEAR);
		SetDrawingMode(B_OP_COPY);
		return;
	}

	rgb_color base = ViewColor();
	rgb_color text = ui_color(B_PANEL_TEXT_COLOR);
	SetHighColor(mix_color(base, text, 40));
	StrokeRect(bounds);
	if (fEmptyText.IsEmpty())
		return;
	SetHighColor(mix_color(base, text, 150));
	BFont font;
	GetFont(&font);
	float width = font.StringWidth(fEmptyText.String());
	font_height height;
	font.GetHeight(&height);
	DrawString(fEmptyText.String(), BPoint(roundf((bounds.Width() - width) / 2),
		roundf(bounds.Height() / 2 + height.ascent / 2)));
}


void
PictureView::MouseDown(BPoint where)
{
	if (fMessage == NULL || Window() == NULL)
		return;
	BMessage copy(*fMessage);
	if (fTarget != NULL)
		BMessenger(fTarget).SendMessage(&copy, static_cast<BHandler*>(NULL), 0);
	else
		Window()->PostMessage(&copy);
}


BSize
PictureView::MinSize()
{
	float u = unit();
	return BLayoutUtils::ComposeSize(ExplicitMinSize(),
		BSize(roundf(80 * u), roundf(50 * u)));
}
