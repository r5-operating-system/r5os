/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "InstallViews.h"

#include <math.h>
#include <new>
#include <stdio.h>

#include <Bitmap.h>
#include <Catalog.h>
#include <ControlLook.h>
#include <Cursor.h>
#include <GroupLayout.h>
#include <IconUtils.h>
#include <InterfaceDefs.h>
#include <LayoutUtils.h>
#include <Message.h>
#include <MessageRunner.h>
#include <Messenger.h>
#include <Window.h>

#include <R5Icons.h>
#include <Themes.h>
#include <WindowEffects.h>

#include "DiskList.h"
#include "r5_pebble.inc"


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


rgb_color
install_mid_text()
{
	return panel_mix(196);
}


BFont
install_font(float mockupSize, bool bold)
{
	BFont font(bold ? be_bold_font : be_plain_font);
	font.SetSize(mockupSize * be_plain_font->Size() / 12.0f);
	return font;
}


BBitmap*
install_pebble(float side)
{
	return r5_vector_icon_bitmap(kR5Pebble, sizeof(kR5Pebble), side);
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


static rgb_color
card_base()
{
	rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
	if (!panel.IsLight())
		return mix_color(panel, make_color(255, 255, 255), 14);
	return ui_color(B_DOCUMENT_BACKGROUND_COLOR);
}


// #pragma mark - InstallCard


InstallCard::InstallCard(const char* name, float padX, float padY)
	:
	BView(name, B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE)
{
	BGroupLayout* layout = new BGroupLayout(B_VERTICAL, install_px(6));
	SetLayout(layout);
	layout->SetInsets(install_px(padX), install_px(padY), install_px(padX),
		install_px(padY));
}


void
InstallCard::AttachedToWindow()
{
	BView::AttachedToWindow();
	SetViewColor(card_base());
	SetLowColor(card_base());
}


void
InstallCard::Draw(BRect updateRect)
{
	(void)updateRect;
	BRect bounds = Bounds();
	float radius = theme_corner_radius(B_THEME_CORNER_CARD);
	if (radius > 0) {
		SetHighColor(Parent() != NULL ? Parent()->ViewColor()
			: ui_color(B_PANEL_BACKGROUND_COLOR));
		FillRect(bounds);
		SetHighColor(card_base());
		FillRoundRect(bounds, radius, radius);
	}
	SetHighColor(tint_color(ui_color(B_PANEL_BACKGROUND_COLOR),
		B_DARKEN_2_TINT));
	StrokeRoundRect(bounds, radius, radius);
}


void
InstallCard::FrameResized(float width, float height)
{
	BView::FrameResized(width, height);
	Invalidate();
}


// #pragma mark - InstallHeader


InstallHeader::InstallHeader()
	:
	BView("header", B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE),
	fPebble(NULL)
{
}


InstallHeader::~InstallHeader()
{
	delete fPebble;
}


void
InstallHeader::SetTitle(const char* title)
{
	if (fTitle == title)
		return;
	fTitle = title;
	Invalidate();
}


void
InstallHeader::AttachedToWindow()
{
	BView::AttachedToWindow();
	AdoptParentColors();
	_UpdatePebble();
}


void
InstallHeader::MessageReceived(BMessage* message)
{
	if (message->what == B_COLORS_UPDATED)
		Invalidate();
	BView::MessageReceived(message);
}


void
InstallHeader::_UpdatePebble()
{
	delete fPebble;
	// The mockup draws the 52.4 pixel symbol 4.2 pixels outside a 44
	// pixel box, so the pebble fills the box.
	fPebble = install_pebble(install_px(52.4f));
}


void
InstallHeader::Draw(BRect updateRect)
{
	(void)updateRect;
	float left = install_px(28);
	float top = install_px(22);
	float box = install_px(44);

	if (fPebble != NULL) {
		BRect clip(left, top, left + box - 1, top + box - 1);
		PushState();
		ClipToRect(clip);
		SetDrawingMode(B_OP_ALPHA);
		SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
		float inset = install_px(4.2f);
		DrawBitmap(fPebble, BPoint(left - inset, top - inset));
		PopState();
	}

	BFont subtitleFont = install_font(12, true);
	BFont titleFont = install_font(22, true);
	float subtitleHeight = line_height(subtitleFont);
	float titleHeight = floorf(22 * be_plain_font->Size() / 12.0f * 1.15f);
	float gap = install_px(2);
	float blockTop = top + floorf((box - subtitleHeight - gap - titleHeight)
		/ 2);
	float x = left + box + install_px(14);

	SetDrawingMode(B_OP_ALPHA);
	SetFont(&subtitleFont);
	SetHighColor(install_soft_text());
	DrawString(B_TRANSLATE("Install R5 Operating System"),
		BPoint(x, blockTop + ascent_of(subtitleFont)));

	SetFont(&titleFont);
	SetHighColor(ui_color(B_PANEL_TEXT_COLOR));
	font_height height;
	titleFont.GetHeight(&height);
	float titleTop = blockTop + subtitleHeight + gap;
	float baseline = titleTop + floorf((titleHeight - height.ascent
		- height.descent) / 2 + height.ascent);
	DrawString(fTitle.String(), BPoint(x, baseline));
	SetDrawingMode(B_OP_COPY);
}


BSize
InstallHeader::MinSize()
{
	return BLayoutUtils::ComposeSize(ExplicitMinSize(), PreferredSize());
}


BSize
InstallHeader::MaxSize()
{
	return BLayoutUtils::ComposeSize(ExplicitMaxSize(),
		BSize(B_SIZE_UNLIMITED, PreferredSize().height));
}


BSize
InstallHeader::PreferredSize()
{
	return BLayoutUtils::ComposeSize(ExplicitPreferredSize(),
		BSize(install_px(400), install_px(22 + 44 + 10) - 1));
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
InstallStepLine::Draw(BRect updateRect)
{
	(void)updateRect;
	const char* names[] = {
		B_TRANSLATE_COMMENT("How", "Step line"),
		B_TRANSLATE_COMMENT("Disk", "Step line"),
		B_TRANSLATE_COMMENT("Account", "Step line"),
		B_TRANSLATE_COMMENT("Check", "Step line"),
		B_TRANSLATE_COMMENT("Install", "Step line")
	};
	const int32 count = 5;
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
}


void
InstallPulse::AttachedToWindow()
{
	BView::AttachedToWindow();
	AdoptParentColors();
	delete fPebble;
	fPebble = install_pebble(install_px(132));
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
InstallPulse::_Restart()
{
	delete fRunner;
	fRunner = NULL;
	fAlpha = 255;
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
			Invalidate();
			break;
		}
		case B_WINDOW_EFFECTS_CHANGED:
			_Restart();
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
	if (fAlpha == 255)
		SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
	else {
		SetBlendingMode(B_CONSTANT_ALPHA, B_ALPHA_OVERLAY);
		SetHighColor(0, 0, 0, fAlpha);
	}
	DrawBitmap(fPebble, where);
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


// #pragma mark - InstallProgress


InstallProgress::InstallProgress()
	:
	BView("progress", B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE),
	fFraction(0)
{
}


void
InstallProgress::SetText(const char* left, const char* right)
{
	fLeft = left;
	fRight = right;
	Invalidate();
}


void
InstallProgress::SetProgress(off_t done, off_t total, bigtime_t elapsed)
{
	if (total <= 0) {
		fFraction = 0;
		Invalidate();
		return;
	}
	if (done > total)
		done = total;
	fFraction = (float)((double)done / total);
	fLeft.SetToFormat(B_TRANSLATE("%s of %s copied"),
		install_size_string(done).String(),
		install_size_string(total).String());

	// Time left from the speed so far; nothing in the first seconds,
	// when the speed says little.
	fRight = "";
	if (done > 0 && elapsed > 5000000) {
		double left = (double)elapsed * (total - done) / done / 1000000.0;
		int32 minutes = (int32)ceil(left / 60.0);
		if (left < 60)
			fRight = B_TRANSLATE("Less than a minute left");
		else if (minutes == 1)
			fRight = B_TRANSLATE("About 1 minute left");
		else {
			fRight.SetToFormat(B_TRANSLATE("About %" B_PRId32
				" minutes left"), minutes);
		}
	}
	Invalidate();
}


void
InstallProgress::Draw(BRect updateRect)
{
	(void)updateRect;
	BRect bounds = Bounds();
	float barHeight = install_px(10);
	BRect bar(bounds.left, bounds.top, bounds.right,
		bounds.top + barHeight - 1);
	float radius = theme_corner_radius(B_THEME_CORNER_CARD) > 0
		? barHeight / 2 : 0.0f;

	rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
	SetHighColor(tint_color(panel, B_DARKEN_1_TINT));
	FillRoundRect(bar, radius, radius);
	if (fFraction > 0) {
		BRect done = bar;
		done.right = bar.left + floorf(bar.Width() * fFraction);
		SetHighColor(ui_color(B_STATUS_BAR_COLOR));
		FillRoundRect(done, radius, radius);
	}

	BFont font = install_font(11.5f, false);
	SetFont(&font);
	SetDrawingMode(B_OP_ALPHA);
	SetHighColor(install_mid_text());
	float baseline = bar.bottom + 1 + install_px(6) + ascent_of(font);
	DrawString(fLeft.String(), BPoint(bounds.left, baseline));
	DrawString(fRight.String(),
		BPoint(bounds.right + 1 - StringWidth(fRight.String()), baseline));
	SetDrawingMode(B_OP_COPY);
}


BSize
InstallProgress::MinSize()
{
	return BLayoutUtils::ComposeSize(ExplicitMinSize(),
		BSize(install_px(200), PreferredSize().height));
}


BSize
InstallProgress::MaxSize()
{
	return BLayoutUtils::ComposeSize(ExplicitMaxSize(),
		BSize(B_SIZE_UNLIMITED, PreferredSize().height));
}


BSize
InstallProgress::PreferredSize()
{
	BFont font = install_font(11.5f, false);
	return BLayoutUtils::ComposeSize(ExplicitPreferredSize(),
		BSize(install_px(400), install_px(10) + install_px(6)
			+ line_height(font) - 1));
}


// #pragma mark - InstallOverviewList


struct InstallOverviewList::Row {
	BString		key;
	BString		value;
	BMessage*	change;

	~Row()
	{
		delete change;
	}
};


InstallOverviewList::InstallOverviewList()
	:
	BView("overview", B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE)
{
}


InstallOverviewList::~InstallOverviewList()
{
}


void
InstallOverviewList::MakeEmpty()
{
	fRows.MakeEmpty();
	InvalidateLayout();
	Invalidate();
}


void
InstallOverviewList::AddRow(const char* key, const char* value,
	BMessage* change)
{
	Row* row = new Row;
	row->key = key;
	row->value = value;
	row->change = change;
	fRows.AddItem(row);
	InvalidateLayout();
	Invalidate();
}


void
InstallOverviewList::AttachedToWindow()
{
	BView::AttachedToWindow();
	AdoptParentColors();
}


float
InstallOverviewList::_RowHeight() const
{
	BFont font = install_font(13, false);
	return line_height(font) + 2 * install_px(9) + 1;
}


BRect
InstallOverviewList::_ChangeRect(int32 index) const
{
	Row* row = fRows.ItemAt(index);
	if (row == NULL || row->change == NULL)
		return BRect();
	BFont font = install_font(12, true);
	float width = font.StringWidth(B_TRANSLATE("Change"));
	float height = _RowHeight();
	BRect bounds = Bounds();
	float right = bounds.right - install_px(2);
	return BRect(right - width, index * height, right,
		(index + 1) * height - 1);
}


void
InstallOverviewList::Draw(BRect updateRect)
{
	(void)updateRect;
	BRect bounds = Bounds();
	float height = _RowHeight();
	BFont keyFont = install_font(12, true);
	BFont valueFont = install_font(13, false);
	BFont changeFont = install_font(12, true);
	float left = bounds.left + install_px(2);
	float valueX = left + install_px(110) + install_px(12);
	rgb_color base = ViewColor();
	rgb_color line = mix_color(base, ui_color(B_DOCUMENT_TEXT_COLOR), 22);
	rgb_color link = ui_color(B_LINK_TEXT_COLOR);

	font_height valueHeight;
	valueFont.GetHeight(&valueHeight);
	SetDrawingMode(B_OP_ALPHA);
	for (int32 i = 0; i < fRows.CountItems(); i++) {
		Row* row = fRows.ItemAt(i);
		float top = i * height;
		float baseline = top + install_px(9) + ceilf(valueHeight.ascent);

		SetFont(&keyFont);
		SetHighColor(install_soft_text());
		DrawString(row->key.String(), BPoint(left, baseline));

		SetFont(&valueFont);
		SetHighColor(ui_color(B_DOCUMENT_TEXT_COLOR));
		BString value = row->value;
		float room = bounds.right - valueX - install_px(80);
		TruncateString(&value, B_TRUNCATE_END, room);
		DrawString(value.String(), BPoint(valueX, baseline));

		if (row->change != NULL) {
			SetFont(&changeFont);
			SetHighColor(link);
			BRect change = _ChangeRect(i);
			DrawString(B_TRANSLATE("Change"), BPoint(change.left, baseline));
		}

		if (i < fRows.CountItems() - 1) {
			SetHighColor(line);
			StrokeLine(BPoint(bounds.left, top + height - 1),
				BPoint(bounds.right, top + height - 1));
		}
	}
	SetDrawingMode(B_OP_COPY);
}


void
InstallOverviewList::MouseDown(BPoint where)
{
	for (int32 i = 0; i < fRows.CountItems(); i++) {
		Row* row = fRows.ItemAt(i);
		if (row->change != NULL && _ChangeRect(i).Contains(where)) {
			if (Window() != NULL)
				Window()->PostMessage(row->change);
			return;
		}
	}
}


void
InstallOverviewList::MouseMoved(BPoint where, uint32 transit,
	const BMessage* dragMessage)
{
	(void)dragMessage;
	bool overLink = false;
	if (transit != B_EXITED_VIEW && transit != B_OUTSIDE_VIEW) {
		for (int32 i = 0; i < fRows.CountItems(); i++) {
			if (_ChangeRect(i).Contains(where)) {
				overLink = true;
				break;
			}
		}
	}
	BCursor cursor(overLink ? B_CURSOR_ID_FOLLOW_LINK
		: B_CURSOR_ID_SYSTEM_DEFAULT);
	SetViewCursor(&cursor);
}


BSize
InstallOverviewList::MinSize()
{
	return BLayoutUtils::ComposeSize(ExplicitMinSize(),
		BSize(install_px(300), PreferredSize().height));
}


BSize
InstallOverviewList::MaxSize()
{
	return BLayoutUtils::ComposeSize(ExplicitMaxSize(),
		BSize(B_SIZE_UNLIMITED, PreferredSize().height));
}


BSize
InstallOverviewList::PreferredSize()
{
	float height = fRows.CountItems() * _RowHeight() - 1;
	return BLayoutUtils::ComposeSize(ExplicitPreferredSize(),
		BSize(install_px(500), height > 0 ? height : 0));
}


// #pragma mark - InstallParagraphs


InstallParagraphs::InstallParagraphs(const char* name)
	:
	BView(name, B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE)
{
}


void
InstallParagraphs::AddParagraph(const char* text)
{
	fParagraphs.AddItem(new BString(text));
	Invalidate();
}


void
InstallParagraphs::AttachedToWindow()
{
	BView::AttachedToWindow();
	AdoptParentColors();
}


void
InstallParagraphs::FrameResized(float width, float height)
{
	BView::FrameResized(width, height);
	Invalidate();
}


void
InstallParagraphs::Draw(BRect updateRect)
{
	(void)updateRect;
	BFont font = install_font(13, false);
	SetFont(&font);
	SetDrawingMode(B_OP_ALPHA);
	SetHighColor(mix_color(ViewColor(), ui_color(B_DOCUMENT_TEXT_COLOR),
		219));
	font_height height;
	font.GetHeight(&height);
	float lineHeight = floorf(13 * be_plain_font->Size() / 12.0f * 1.55f);
	float glyphs = ceilf(height.ascent + height.descent);
	float width = Bounds().Width();
	float y = 0;

	for (int32 i = 0; i < fParagraphs.CountItems(); i++) {
		// Word wrap: words are added to a line while it fits.
		BString rest(*fParagraphs.ItemAt(i));
		while (rest.Length() > 0) {
			BString line;
			int32 used = 0;
			while (used < rest.Length()) {
				int32 space = rest.FindFirst(' ', used);
				int32 end = space < 0 ? rest.Length() : space;
				BString candidate;
				rest.CopyInto(candidate, 0, end);
				if (line.Length() > 0 && StringWidth(candidate.String())
						> width) {
					break;
				}
				line = candidate;
				used = space < 0 ? rest.Length() : space + 1;
			}
			float baseline = y + floorf((lineHeight - glyphs) / 2
				+ height.ascent);
			DrawString(line.String(), BPoint(0, baseline));
			y += lineHeight;
			rest.Remove(0, used);
		}
		y += install_px(10);
	}
	SetDrawingMode(B_OP_COPY);
}


BSize
InstallParagraphs::MinSize()
{
	return BLayoutUtils::ComposeSize(ExplicitMinSize(),
		BSize(install_px(200), install_px(60)));
}


BSize
InstallParagraphs::MaxSize()
{
	return BLayoutUtils::ComposeSize(ExplicitMaxSize(),
		BSize(B_SIZE_UNLIMITED, B_SIZE_UNLIMITED));
}
