/*
 * Copyright 2026, R5 Operating System Contributors.
 * SPDX-License-Identifier: MIT
 */


#include "StoreViews.h"

#include <Bitmap.h>
#include <Catalog.h>
#include <ControlLook.h>
#include <InterfaceDefs.h>
#include <LayoutUtils.h>
#include <MessageRunner.h>
#include <Region.h>
#include <Messenger.h>
#include <Window.h>
#include <WindowEffects.h>

#include <algorithm>
#include <math.h>

#include "StoreMessages.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "StoreViews"


static const uint32 kMsgTurn = 'BTrn';
static const uint32 kMsgFade = 'BFad';
static const bigtime_t kTurnInterval = 6000000;
static const bigtime_t kFadeInterval = 30000;

// Made for R5: pale yellow with dark gold text (L19), the dot of the faint
// label (L23).
static const rgb_color kR5Gold = { 201, 162, 39, 255 };
static const rgb_color kR5LabelFill = { 255, 243, 196, 255 };
static const rgb_color kR5LabelText = { 122, 90, 0, 255 };


static float
unit()
{
	return be_plain_font->Size() / 12.0f;
}


static bool
modern_look()
{
	// The public test of docs/LIBR5.md, "Following the controls".
	if (be_control_look == NULL)
		return false;
	float left = 0, top = 0, right = 0, bottom = 0;
	be_control_look->GetBackgroundInsets(BControlLook::B_MENU_BAR_BACKGROUND, 0,
		left, top, right, bottom);
	return left > 6;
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


static void
draw_wrapped(BView* view, const char* text, BRect area, int32 maxLines)
{
	BFont font;
	view->GetFont(&font);
	font_height height;
	font.GetHeight(&height);
	float lineHeight = ceilf(height.ascent + height.descent + height.leading);
	float y = area.top + ceilf(height.ascent);

	BString rest(text);
	int32 lines = 0;
	while (!rest.IsEmpty() && lines < maxLines && y <= area.bottom) {
		int32 fit = rest.Length();
		while (fit > 0 && font.StringWidth(rest.String(), fit) > area.Width()) {
			int32 space = rest.FindLast(' ', fit - 1);
			fit = space > 0 ? space : fit - 1;
		}
		if (fit <= 0)
			fit = rest.Length();
		BString line;
		rest.CopyInto(line, 0, fit);
		rest.Remove(0, fit);
		rest.Trim();
		if (lines == maxLines - 1 && !rest.IsEmpty())
			view->TruncateString(&(line << " " << rest), B_TRUNCATE_END, area.Width());
		view->DrawString(line.String(), BPoint(area.left, y));
		y += lineHeight;
		lines++;
	}
}


float
store_card_min_width()
{
	return roundf(200 * unit());
}


int32
store_card_columns(float pageWidth)
{
	// The page's insets (18 at each side) and the gap between cards (12),
	// as the pages lay them out.
	float u = unit();
	float gap = roundf(12 * u);
	float room = pageWidth - 2 * roundf(18 * u);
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
	fCurrent(0),
	fFade(1.0f),
	fTurnRunner(NULL),
	fFadeRunner(NULL)
{
	SetFlags(Flags() | B_WILL_DRAW | B_FRAME_EVENTS | B_FULL_UPDATE_ON_RESIZE);
	// BCard comes with a group layout, and a view with a layout is placed
	// by that layout's sizes, not by MinSize() below: the banner was only
	// as tall as its empty layout. It draws everything itself.
	SetLayout(NULL);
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
	for (size_t i = 0; i < fApps.size(); i++) {
		delete fApps[i].icon;
		delete fApps[i].picture;
	}
	fApps.clear();
	fCurrent = 0;
	Invalidate();
}


void
StoreBanner::AddApp(const char* packageName, const char* title, const char* summary,
	bool madeForR5, BBitmap* icon)
{
	App app;
	app.name = packageName;
	app.title = title;
	app.summary = summary;
	app.madeForR5 = madeForR5;
	app.icon = icon;
	app.picture = NULL;
	fApps.push_back(app);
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
	float u = unit();
	float side = roundf(8 * u);
	float gap = roundf(8 * u);
	int32 count = fApps.size();
	float total = count * side + (count - 1) * gap;
	BRect bounds = Bounds();
	float left = roundf(bounds.left + (bounds.Width() - total) / 2) + index * (side + gap);
	float top = bounds.bottom - roundf(16 * u) - side;
	return BRect(left, top, left + side - 1, top + side - 1);
}


BRect
StoreBanner::_PictureFrame(const App& app) const
{
	float u = unit();
	BRect bounds = Bounds();
	float inset = roundf(18 * u);
	BRect area(roundf(bounds.left + bounds.Width() * 0.45f), bounds.top + inset,
		bounds.right - inset, bounds.bottom - roundf(36 * u));
	if (app.picture == NULL)
		return area;
	return fit_rect(app.picture, area);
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
	float inset = roundf(18 * u);
	rgb_color face = LowColor();
	rgb_color text = ui_color(B_DOCUMENT_TEXT_COLOR);
	rgb_color gray = mix_color(face, text, 150);

	PushState();
	SetDrawingMode(B_OP_ALPHA);
	SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);

	// the screenshot at the right, the app's own content (L10)
	BRect pictureFrame = _PictureFrame(app);
	if (app.picture != NULL)
		DrawBitmap(app.picture, app.picture->Bounds(), pictureFrame, B_FILTER_BITMAP_BILINEAR);

	// the icon, the name, the label and the line at the left
	float left = bounds.left + inset;
	float top = bounds.top + inset;
	float iconSide = roundf(64 * u);
	if (app.icon != NULL)
		DrawBitmap(app.icon, BRect(left, top, left + iconSide - 1, top + iconSide - 1));
	top += iconSide + roundf(12 * u);

	float textRight = pictureFrame.left - inset;
	if (app.picture == NULL)
		textRight = bounds.right - inset;

	BFont title(be_bold_font);
	title.SetSize(roundf(be_plain_font->Size() * 1.6f));
	SetFont(&title);
	SetHighColor(text);
	font_height titleHeight;
	title.GetHeight(&titleHeight);
	BString name(app.title);
	TruncateString(&name, B_TRUNCATE_END, textRight - left);
	DrawString(name.String(), BPoint(left, top + ceilf(titleHeight.ascent)));
	top += ceilf(titleHeight.ascent + titleHeight.descent) + roundf(8 * u);

	if (app.madeForR5) {
		BFont small(be_plain_font);
		small.SetSize(roundf(be_plain_font->Size() * 0.9f));
		SetFont(&small);
		font_height smallHeight;
		small.GetHeight(&smallHeight);
		BString label(B_TRANSLATE("Made for R5"));
		float width = small.StringWidth(label.String()) + roundf(16 * u);
		float height = ceilf(smallHeight.ascent + smallHeight.descent) + roundf(6 * u);
		BRect pill(left, top, left + width, top + height);
		float radius = modern_look() ? roundf(height / 2) : 0;
		SetHighColor(kR5LabelFill);
		FillRoundRect(pill, radius, radius);
		SetHighColor(kR5LabelText);
		DrawString(label.String(), BPoint(left + roundf(8 * u),
			top + roundf(3 * u) + ceilf(smallHeight.ascent)));
		top += height + roundf(10 * u);
	}

	BFont plain(be_plain_font);
	SetFont(&plain);
	SetHighColor(gray);
	draw_wrapped(this, app.summary.String(),
		BRect(left, top, textRight, bounds.bottom - roundf(36 * u)), 3);

	// a new app fades in over the old face
	if (fFade < 1.0f) {
		rgb_color cover = face;
		cover.alpha = static_cast<uint8>((1.0f - fFade) * 255);
		SetHighColor(cover);
		FillRect(bounds.InsetByCopy(1, 1));
	}

	// the dots to pick one
	if (fApps.size() > 1) {
		for (int32 i = 0; i < static_cast<int32>(fApps.size()); i++) {
			BRect dot = _DotFrame(i);
			SetHighColor(i == fCurrent ? ui_color(B_CONTROL_HIGHLIGHT_COLOR)
				: mix_color(face, text, 70));
			FillEllipse(dot);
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
		BSize(roundf(400 * u), roundf(230 * u)));
}


BSize
StoreBanner::MaxSize()
{
	float u = unit();
	return BLayoutUtils::ComposeSize(ExplicitMaxSize(),
		BSize(B_SIZE_UNLIMITED, roundf(230 * u)));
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
	float radius = modern_look() ? roundf(4 * u) : 0;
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
	fTarget(NULL)
{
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
