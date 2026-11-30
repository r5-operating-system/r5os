/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "PrintersPage.h"

#include <math.h>
#include <pwd.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>

#include <Alert.h>
#include <Bitmap.h>
#include <Box.h>
#include <Button.h>
#include <Catalog.h>
#include <Directory.h>
#include <Entry.h>
#include <FindDirectory.h>
#include <GridLayout.h>
#include <GridView.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <MessageRunner.h>
#include <Messenger.h>
#include <NodeInfo.h>
#include <NodeMonitor.h>
#include <Path.h>
#include <PopUpMenu.h>
#include <R5Admin.h>
#include <R5Icons.h>
#include <RadioButton.h>
#include <Region.h>
#include <ScrollBar.h>
#include <ScrollView.h>
#include <SpaceLayoutItem.h>
#include <StringList.h>
#include <StringView.h>
#include <fs_attr.h>

#include <pr_server.h>
#include <R5PrintServer.h>

#include "NetworkPage.h"
#include "PrintersWindows.h"
#include "SettingsFont.h"
#include "SettingsMessages.h"
#include "SettingsModule.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Settings: Printers"


static const uint32 kMsgCardSelected = 'prCS';
static const uint32 kMsgAddCard = 'prAC';
static const uint32 kMsgDetails = 'prDt';
static const uint32 kMsgRename = 'prRn';
static const uint32 kMsgDriver = 'prDv';
static const uint32 kMsgRemove = 'prRm';
static const uint32 kMsgRemoveConfirmed = 'prRc';
static const uint32 kMsgTestPage = 'prTp';
static const uint32 kMsgCancelJob = 'prCj';
static const uint32 kMsgAlwaysUse = 'prAU';
static const uint32 kMsgLastUsed = 'prLU';
static const uint32 kMsgFixedPrinter = 'prFP';
static const uint32 kMsgWatchTick = 'prWT';
static const uint32 kMsgReload = 'prRL';

static const char* kPdfDriver = "PDF Writer";


static BString
printers_folder()
{
	BPath path;
	if (find_directory(B_USER_PRINTERS_DIRECTORY, &path) != B_OK)
		return BString();
	return BString(path.Path());
}


static bool
has_reason(const BString& reasons, const char* reason)
{
	BString padded(",");
	padded << reasons << ",";
	BString wanted(",");
	wanted << reason << ",";
	return padded.FindFirst(wanted) >= 0;
}


static rgb_color
parse_color(const char* text, rgb_color fallback)
{
	unsigned int r, g, b;
	if (text != NULL && sscanf(text, "#%02x%02x%02x", &r, &g, &b) == 3)
		return make_color(r, g, b);
	return fallback;
}


/*!	A five-pointed star, filled: Manrope and Noto Sans have no U+2605. */
static void
fill_star(BView* view, BPoint center, float radius)
{
	BPoint points[10];
	for (int i = 0; i < 10; i++) {
		float r = i % 2 == 0 ? radius : radius * 0.45f;
		float angle = M_PI / 2 + i * M_PI / 5;
		points[i] = BPoint(center.x + r * cosf(angle),
			center.y - r * sinf(angle));
	}
	view->FillPolygon(points, 10);
}


/*!	"★ Default" in the accent colour, from \a where (left, baseline), in
	the view's current font. Returns the width.
*/
static float
draw_default_mark(BView* view, BPoint where)
{
	font_height height;
	view->GetFontHeight(&height);
	float radius = height.ascent * 0.48f;
	view->SetHighUIColor(B_CONTROL_HIGHLIGHT_COLOR);
	fill_star(view, BPoint(where.x + radius, where.y - height.ascent * 0.42f),
		radius);
	const char* text = B_TRANSLATE("Default");
	view->DrawString(text, BPoint(where.x + radius * 2.6f, where.y));
	return radius * 2.6f + view->StringWidth(text);
}


/*!	The "★ Default" next to the chosen printer's name. */
class DefaultMark : public BView {
public:
	DefaultMark()
		:
		BView("default mark", B_WILL_DRAW)
	{
		SetViewColor(B_TRANSPARENT_COLOR);
		BFont font(r5_settings_bold_font());
		font.SetSize(be_plain_font->Size() * 0.9f);
		SetFont(&font);
	}

	virtual BSize MinSize()
	{
		font_height height;
		GetFontHeight(&height);
		return BSize(height.ascent * 1.3f + StringWidth(B_TRANSLATE("Default"))
			+ 2, ceilf(height.ascent + height.descent) + 1);
	}

	virtual BSize MaxSize() { return MinSize(); }
	virtual BSize PreferredSize() { return MinSize(); }

	virtual void Draw(BRect)
	{
		if (Parent() != NULL) {
			SetLowColor(Parent()->ViewColor());
			FillRect(Bounds(), B_SOLID_LOW);
		}
		font_height height;
		GetFontHeight(&height);
		draw_default_mark(this, BPoint(0, ceilf(height.ascent)));
	}
};


/*!	The line under the cards while the lock is closed: a light rounded box
	with the closed lock (design: page-locked).
*/
class LockLine : public BView {
public:
	LockLine(const char* text)
		:
		BView("lock line", B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE),
		fText(text),
		fIcon(r5_icon_bitmap(R5_ICON_LOCKED, be_plain_font->Size() * 1.2f))
	{
		SetViewColor(B_TRANSPARENT_COLOR);
		BFont font(be_plain_font);
		font.SetSize(be_plain_font->Size() * 0.95f);
		SetFont(&font);
	}

	virtual ~LockLine()
	{
		delete fIcon;
	}

	virtual BSize MinSize()
	{
		font_height height;
		GetFontHeight(&height);
		return BSize(0, ceilf((height.ascent + height.descent) * 1.9f));
	}

	virtual BSize MaxSize()
	{
		return BSize(B_SIZE_UNLIMITED, MinSize().height);
	}

	virtual void Draw(BRect)
	{
		if (Parent() != NULL) {
			SetLowColor(Parent()->ViewColor());
			FillRect(Bounds(), B_SOLID_LOW);
		}
		rgb_color base = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
		rgb_color accent = ui_color(B_CONTROL_HIGHLIGHT_COLOR);
		BRect frame = Bounds().InsetByCopy(0.5f, 0.5f);
		float radius = be_plain_font->Size() * 0.5f;
		SetHighColor(mix_color(base, accent, 18));
		FillRoundRect(frame, radius, radius);
		SetHighColor(tint_color(base, B_DARKEN_2_TINT));
		StrokeRoundRect(frame, radius, radius);

		float x = be_plain_font->Size() * 0.8f;
		if (fIcon != NULL) {
			SetDrawingMode(B_OP_ALPHA);
			DrawBitmap(fIcon, BPoint(x, (frame.Height()
				- fIcon->Bounds().Height()) / 2));
			SetDrawingMode(B_OP_COPY);
			x += fIcon->Bounds().Width() + be_plain_font->Size() * 0.6f;
		}
		font_height height;
		GetFontHeight(&height);
		SetHighUIColor(B_PANEL_TEXT_COLOR);
		BString text(fText);
		TruncateString(&text, B_TRUNCATE_END, frame.right - x - 4);
		DrawString(text.String(), BPoint(x, (frame.Height() + height.ascent
			- height.descent) / 2));
	}

private:
	BString		fText;
	BBitmap*	fIcon;
};


//	#pragma mark - PrinterInfo


PrinterInfo::PrinterInfo()
	:
	checked(false),
	isDefault(false),
	jobs(0),
	picture(NULL)
{
}


PrinterInfo::~PrinterInfo()
{
	delete picture;
}


bool
PrinterInfo::IsPdf() const
{
	return driver == kPdfDriver;
}


int32
PrinterInfo::StatusLevel() const
{
	if (IsPdf())
		return 0;
	if (transport != "IPP" || !checked)
		return 3;
	if (has_reason(reasons, "media-empty") || has_reason(reasons, "media-needed")
		|| has_reason(reasons, "media-jam") || has_reason(reasons, "offline")
		|| state == "stopped" || state == "offline") {
		return 2;
	}
	if (has_reason(reasons, "marker-supply-low")
		|| has_reason(reasons, "toner-low")) {
		return 1;
	}
	return 0;
}


BString
PrinterInfo::StatusText() const
{
	if (IsPdf())
		return B_TRANSLATE("Ready");
	if (transport != "IPP" || !checked)
		return B_TRANSLATE("Status unknown");
	if (has_reason(reasons, "offline") || state == "offline")
		return B_TRANSLATE("Offline");
	if (has_reason(reasons, "media-jam"))
		return B_TRANSLATE("Paper jam");
	if (has_reason(reasons, "media-empty") || has_reason(reasons, "media-needed"))
		return B_TRANSLATE("Out of paper");
	if (state == "stopped")
		return B_TRANSLATE("Stopped");
	if (state == "printing")
		return B_TRANSLATE("Printing");
	if (has_reason(reasons, "marker-supply-low")
		|| has_reason(reasons, "toner-low")) {
		return B_TRANSLATE("Low on ink");
	}
	return B_TRANSLATE("Ready");
}


BString
PrinterInfo::Connection() const
{
	if (transport == "USB Port")
		return B_TRANSLATE("USB");
	if (transport == "IPP" || transport == "LPR"
		|| transport == "HP JetDirect") {
		return B_TRANSLATE("Network");
	}
	return BString();
}


BString
PrinterInfo::Model() const
{
	BString model = ipp.GetString("printer-make-and-model", "");
	if (model.Length() == 0)
		model = driver;
	return model;
}


//	#pragma mark - PrinterCards


/*!	The row of printer cards (design: screen 1). All cards are as wide as
	each other; the last one, dashed, adds a printer. The arrow keys and a
	click choose; the wheel scrolls when they do not fit.
*/
class PrinterCards : public BView {
public:
	PrinterCards(BObjectList<PrinterInfo, true>* printers)
		:
		BView("printer cards", B_WILL_DRAW | B_NAVIGABLE | B_FRAME_EVENTS
			| B_FULL_UPDATE_ON_RESIZE),
		fPrinters(printers),
		fSelected(0),
		fOffset(0),
		fAddEnabled(true)
	{
		SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
	}

	void SetSelected(int32 index)
	{
		if (index < 0)
			index = 0;
		if (index >= fPrinters->CountItems())
			index = fPrinters->CountItems() - 1;
		fSelected = index;
		_KeepVisible();
		Invalidate();
	}

	int32 Selected() const { return fSelected; }

	void SetAddEnabled(bool enabled)
	{
		fAddEnabled = enabled;
		Invalidate();
	}

	void Changed()
	{
		if (fSelected >= fPrinters->CountItems())
			fSelected = fPrinters->CountItems() - 1;
		_KeepVisible();
		InvalidateLayout();
		Invalidate();
	}

	virtual BSize MinSize()
	{
		return BSize(_CardWidth() + 2 * _Gap(), _CardHeight() + 2 * _Gap());
	}

	virtual BSize MaxSize()
	{
		return BSize(B_SIZE_UNLIMITED, _CardHeight() + 2 * _Gap());
	}

	virtual BSize PreferredSize()
	{
		int32 count = fPrinters->CountItems() + 1;
		return BSize(count * (_CardWidth() + _Gap()) + _Gap(),
			_CardHeight() + 2 * _Gap());
	}

	virtual void Draw(BRect)
	{
		SetDrawingMode(B_OP_ALPHA);
		int32 count = fPrinters->CountItems();
		for (int32 i = 0; i <= count; i++) {
			BRect frame = _CardFrame(i);
			if (!frame.Intersects(Bounds()))
				continue;
			if (i == count)
				_DrawAddCard(frame);
			else
				_DrawCard(frame, fPrinters->ItemAt(i), i == fSelected);
		}
		if (IsFocus()) {
			SetHighUIColor(B_KEYBOARD_NAVIGATION_COLOR);
			StrokeRect(Bounds());
		}
	}

	virtual void MouseDown(BPoint where)
	{
		MakeFocus(true);
		int32 count = fPrinters->CountItems();
		for (int32 i = 0; i <= count; i++) {
			if (!_CardFrame(i).Contains(where))
				continue;
			if (i == count) {
				if (fAddEnabled)
					Window()->PostMessage(kMsgAddCard, Parent());
			} else {
				fSelected = i;
				Invalidate();
				_Notify();
			}
			return;
		}
	}

	virtual void KeyDown(const char* bytes, int32 numBytes)
	{
		if (numBytes == 1 && (bytes[0] == B_LEFT_ARROW
				|| bytes[0] == B_RIGHT_ARROW)) {
			int32 next = fSelected + (bytes[0] == B_LEFT_ARROW ? -1 : 1);
			if (next >= 0 && next < fPrinters->CountItems()) {
				SetSelected(next);
				_Notify();
			}
			return;
		}
		BView::KeyDown(bytes, numBytes);
	}

	virtual void MessageReceived(BMessage* message)
	{
		if (message->what == B_MOUSE_WHEEL_CHANGED) {
			float dx = 0, dy = 0;
			message->FindFloat("be:wheel_delta_x", &dx);
			message->FindFloat("be:wheel_delta_y", &dy);
			_Scroll((dx != 0 ? dx : dy) * _CardWidth() / 3);
			return;
		}
		BView::MessageReceived(message);
	}

	virtual void FrameResized(float, float)
	{
		_Scroll(0);
	}

	virtual void MakeFocus(bool focus)
	{
		BView::MakeFocus(focus);
		Invalidate();
	}

private:
	float _Unit() const { return be_plain_font->Size(); }
	float _CardWidth() const { return ceilf(_Unit() * 15); }
	float _CardHeight() const { return ceilf(_Unit() * 6.0f); }
	float _Gap() const { return ceilf(_Unit() * 0.7f); }

	BRect _CardFrame(int32 index) const
	{
		float x = _Gap() + index * (_CardWidth() + _Gap()) - fOffset;
		return BRect(x, _Gap(), x + _CardWidth(), _Gap() + _CardHeight());
	}

	void _Notify()
	{
		BMessage message(kMsgCardSelected);
		message.AddInt32("index", fSelected);
		Window()->PostMessage(&message, Parent());
	}

	void _Scroll(float delta)
	{
		int32 count = fPrinters->CountItems() + 1;
		float total = count * (_CardWidth() + _Gap()) + _Gap();
		float maximum = total - Bounds().Width();
		if (maximum < 0)
			maximum = 0;
		fOffset += delta;
		if (fOffset > maximum)
			fOffset = maximum;
		if (fOffset < 0)
			fOffset = 0;
		Invalidate();
	}

	void _KeepVisible()
	{
		BRect frame = _CardFrame(fSelected);
		if (frame.left < 0)
			fOffset += frame.left - _Gap();
		else if (frame.right > Bounds().right)
			fOffset += frame.right - Bounds().right + _Gap();
		_Scroll(0);
	}

	void _DrawCard(BRect frame, PrinterInfo* info, bool selected)
	{
		rgb_color base = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
		rgb_color text = ui_color(B_DOCUMENT_TEXT_COLOR);
		rgb_color accent = ui_color(B_CONTROL_HIGHLIGHT_COLOR);
		rgb_color line = tint_color(base, B_DARKEN_2_TINT);
		float radius = _Unit() * 0.6f;

		if (selected) {
			SetHighColor(mix_color(base, accent, 30));
			FillRoundRect(frame, radius, radius);
			SetHighColor(accent);
			SetPenSize(2);
			StrokeRoundRect(frame.InsetByCopy(1, 1), radius, radius);
			SetPenSize(1);
		} else {
			SetHighColor(line);
			StrokeRoundRect(frame, radius, radius);
		}

		float pad = _Unit() * 0.8f;
		float side = _Unit() * 2.4f;
		BRect pictureFrame(frame.left + pad, frame.top + pad,
			frame.left + pad + side - 1, frame.top + pad + side - 1);
		if (info->picture != NULL) {
			SetDrawingMode(B_OP_ALPHA);
			DrawBitmap(info->picture, info->picture->Bounds(), pictureFrame);
		}

		font_height plain;
		be_plain_font->GetHeight(&plain);
		float textLeft = pictureFrame.right + pad * 0.8f;
		float textRight = frame.right - pad;

		// The name, and "★ Default" under it.
		BFont bold(r5_settings_bold_font());
		SetFont(&bold);
		SetHighColor(text);
		BString name(info->name);
		bold.TruncateString(&name, B_TRUNCATE_END, textRight - textLeft);
		float nameY = pictureFrame.top + plain.ascent;
		if (!info->isDefault)
			nameY = pictureFrame.top + (side + plain.ascent - plain.descent) / 2;
		DrawString(name.String(), BPoint(textLeft, nameY));
		if (info->isDefault) {
			BFont mark(r5_settings_bold_font());
			mark.SetSize(be_plain_font->Size() * 0.8f);
			SetFont(&mark);
			draw_default_mark(this, BPoint(textLeft,
				nameY + ceilf(plain.ascent + plain.descent) * 0.95f));
		}

		// The ink at the bottom, the status line just above it, on one
		// line, cut with "…" so every card keeps its height.
		float barHeight = ceilf(_Unit() * 0.45f);
		BRect bars(frame.left + pad, frame.bottom - pad - barHeight,
			frame.right - pad, frame.bottom - pad);
		BFont small(be_plain_font);
		small.SetSize(be_plain_font->Size() * 0.9f);
		SetFont(&small);
		font_height smallHeight;
		small.GetHeight(&smallHeight);
		float statusY = bars.top - smallHeight.descent - _Unit() * 0.35f;
		rgb_color dot;
		switch (info->StatusLevel()) {
			case 0: dot = make_color(22, 163, 74); break;
			case 1: dot = make_color(217, 119, 6); break;
			case 2: dot = make_color(220, 38, 38); break;
			default: dot = make_color(148, 163, 184); break;
		}
		float dotSize = ceilf(_Unit() * 0.55f);
		SetHighColor(dot);
		FillEllipse(BRect(frame.left + pad,
			statusY - smallHeight.ascent * 0.5f - dotSize / 2,
			frame.left + pad + dotSize,
			statusY - smallHeight.ascent * 0.5f + dotSize / 2));
		BString status(info->StatusText());
		BString connection(info->Connection());
		if (connection.Length() > 0)
			status << " · " << connection;
		float statusLeft = frame.left + pad + dotSize + _Unit() * 0.4f;
		small.TruncateString(&status, B_TRUNCATE_END,
			frame.right - pad - statusLeft);
		SetHighColor(mix_color(text, base, 70));
		DrawString(status.String(), BPoint(statusLeft, statusY));

		_DrawInkBars(bars, info->ipp);
		SetFont(be_plain_font);
	}

	void _DrawInkBars(BRect area, const BMessage& ipp)
	{
		int32 count = 0;
		type_code type;
		if (ipp.GetInfo("marker-levels", &type, &count) != B_OK || count == 0)
			return;
		float gap = 3;
		float width = (area.Width() - gap * (count - 1)) / count;
		rgb_color base = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
		for (int32 i = 0; i < count; i++) {
			int32 level = ipp.GetInt32("marker-levels", i, 0);
			if (level < 0)
				level = 0;
			if (level > 100)
				level = 100;
			BRect bar(area.left + i * (width + gap), area.top,
				area.left + i * (width + gap) + width, area.bottom);
			SetHighColor(tint_color(base, B_DARKEN_1_TINT));
			FillRoundRect(bar, 2, 2);
			BRect filled = bar;
			filled.right = bar.left + bar.Width() * level / 100;
			SetHighColor(parse_color(ipp.GetString("marker-colors", i, ""),
				make_color(60, 60, 60)));
			FillRoundRect(filled, 2, 2);
			SetHighColor(tint_color(base, B_DARKEN_3_TINT));
			StrokeRoundRect(bar, 2, 2);
		}
	}

	void _DrawAddCard(BRect frame)
	{
		rgb_color base = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
		rgb_color text = ui_color(B_DOCUMENT_TEXT_COLOR);
		rgb_color accent = ui_color(B_CONTROL_HIGHLIGHT_COLOR);
		float radius = _Unit() * 0.6f;
		SetHighColor(tint_color(base, B_DARKEN_3_TINT));
		pattern dashed = { { 0xf0, 0xf0, 0xf0, 0xf0, 0x0f, 0x0f, 0x0f, 0x0f } };
		StrokeRoundRect(frame, radius, radius, dashed);

		float alpha = fAddEnabled ? 1.0f : 0.45f;
		BFont big(r5_settings_bold_font());
		big.SetSize(be_plain_font->Size() * 1.8f);
		SetFont(&big);
		rgb_color plus = mix_color(base, accent, (uint8)(255 * alpha));
		SetHighColor(plus);
		float plusWidth = big.StringWidth("+");
		DrawString("+", BPoint(frame.left + (frame.Width() - plusWidth) / 2,
			frame.top + frame.Height() * 0.48f));

		BFont bold(r5_settings_bold_font());
		SetFont(&bold);
		SetHighColor(mix_color(base, text, (uint8)(255 * alpha * 0.85f)));
		const char* label = B_TRANSLATE("Add a printer");
		float labelWidth = bold.StringWidth(label);
		DrawString(label, BPoint(frame.left + (frame.Width() - labelWidth) / 2,
			frame.top + frame.Height() * 0.75f));
		SetFont(be_plain_font);
	}

	BObjectList<PrinterInfo, true>*	fPrinters;
	int32							fSelected;
	float							fOffset;
	bool							fAddEnabled;
};


//	#pragma mark - InkView


/*!	The ink of the chosen printer on one line: a bar and "Black 70 %" per
	colour; a low one in bold with "low".
*/
class InkView : public BView {
public:
	InkView()
		:
		BView("ink", B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE)
	{
		SetViewColor(B_TRANSPARENT_COLOR);
	}

	void SetTo(const BMessage& ipp)
	{
		fIpp = ipp;
		InvalidateLayout();
		Invalidate();
	}

	bool IsEmpty() const
	{
		return !fIpp.HasInt32("marker-levels");
	}

	virtual BSize MinSize()
	{
		font_height height;
		be_plain_font->GetHeight(&height);
		return BSize(0, IsEmpty() ? 0
			: ceilf(height.ascent + height.descent) + 2);
	}

	virtual BSize MaxSize()
	{
		return BSize(B_SIZE_UNLIMITED, MinSize().height);
	}

	virtual void Draw(BRect)
	{
		if (Parent() != NULL)
			SetLowColor(Parent()->LowColor());
		FillRect(Bounds(), B_SOLID_LOW);
		font_height height;
		be_plain_font->GetHeight(&height);
		float unit = be_plain_font->Size();
		float x = 0;
		float baseline = height.ascent;
		rgb_color base = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
		rgb_color text = ui_color(B_PANEL_TEXT_COLOR);

		const char* name;
		for (int32 i = 0; fIpp.FindString("marker-names", i, &name) == B_OK;
				i++) {
			int32 level = fIpp.GetInt32("marker-levels", i, -1);
			int32 low = fIpp.GetInt32("marker-low-levels", i, -1);
			if (level < 0)
				continue;
			BRect bar(x, baseline - unit * 0.6f, x + unit * 4.2f, baseline);
			SetHighColor(base);
			FillRoundRect(bar, 3, 3);
			BRect filled = bar;
			filled.right = bar.left + bar.Width() * (level > 100 ? 100 : level)
				/ 100;
			SetHighColor(parse_color(fIpp.GetString("marker-colors", i, ""),
				make_color(60, 60, 60)));
			FillRoundRect(filled, 3, 3);
			SetHighColor(tint_color(base, B_DARKEN_3_TINT));
			StrokeRoundRect(bar, 3, 3);
			x = bar.right + unit * 0.5f;

			BString label;
			bool isLow = low >= 0 && level <= low;
			if (isLow) {
				label.SetToFormat(B_TRANSLATE("%s %d %% · low"), name,
					(int)level);
				SetFont(r5_settings_bold_font());
			} else {
				label.SetToFormat("%s %d %%", name, (int)level);
				SetFont(be_plain_font);
			}
			SetHighColor(text);
			DrawString(label.String(), BPoint(x, baseline));
			x += StringWidth(label.String()) + unit * 1.5f;
		}
		SetFont(be_plain_font);
	}

private:
	BMessage	fIpp;
};


//	#pragma mark - PrintersPage


PrintersPage::PrintersPage(SettingsContext* context)
	:
	BGroupView("printers page", B_VERTICAL, 0),
	fContext(context),
	fHaveRevert(false),
	fWatchRunner(NULL)
{
	float unit = network_unit();

	fCards = new PrinterCards(&fPrinters);
	BBox* cardsBox = new BBox("cards box", B_WILL_DRAW | B_FRAME_EVENTS,
		B_FANCY_BORDER, fCards);
	cardsBox->SetLabel((BView*)NULL);

	fLockLine = new LockLine(B_TRANSLATE(
		"Only an administrator can add or remove printers. You can choose "
		"your own default and manage your own print jobs."));

	// The chosen printer.
	fName = new BStringView("printer name", "");
	fName->SetFont(r5_settings_bold_font());
	fStar = new DefaultMark();
	fModel = new BStringView("printer model", "");
	fModel->SetHighColor(network_quiet_color(130));
	fDetailsButton = new BButton("details", B_TRANSLATE("Details…"),
		new BMessage(kMsgDetails));
	fInk = new InkView();
	fJobs = new BGroupView("jobs", B_VERTICAL, 0);
	fJobs->SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
	fJobsScroll = new BScrollView("jobs scroll", fJobs, 0, false, true,
		B_FANCY_BORDER);
	fTestPage = new BButton("test page", B_TRANSLATE("Print test page"),
		new BMessage(kMsgTestPage));
	fRename = new BButton("rename", B_TRANSLATE("Rename…"),
		new BMessage(kMsgRename));
	fDriver = new BButton("driver", B_TRANSLATE("Change driver…"),
		new BMessage(kMsgDriver));
	fRemove = new BButton("remove", B_TRANSLATE("Remove…"),
		new BMessage(kMsgRemove));

	FilledBox* details = new FilledBox("printer box");
	fDetails = details;
	BGroupView* detailsGroup = new BGroupView(B_VERTICAL, unit * 7);
	detailsGroup->SetViewColor(network_box_fill());
	BLayoutBuilder::Group<>(detailsGroup)
		.SetInsets(unit * 12, unit * 8, unit * 12, unit * 10)
		.AddGroup(B_HORIZONTAL, unit * 8)
			.Add(fName)
			.Add(fStar)
			.Add(fModel)
			.AddGlue()
			.Add(fDetailsButton)
			.End()
		.Add(fInk)
		.Add(fJobsScroll)
		.AddGroup(B_HORIZONTAL, unit * 6)
			.Add(fTestPage)
			.Add(fRename)
			.Add(fDriver)
			.Add(fRemove)
			.AddGlue()
			.End();
	details->AddChild(detailsGroup);

	// Default printer, on one line.
	BStringView* defaultTitle = new BStringView("default title",
		B_TRANSLATE("Default printer"));
	defaultTitle->SetFont(r5_settings_bold_font());
	fAlwaysUse = new BRadioButton("always use", B_TRANSLATE("Always use"),
		new BMessage(kMsgAlwaysUse));
	fLastUsed = new BRadioButton("last used",
		B_TRANSLATE("The printer I used last"), new BMessage(kMsgLastUsed));
	fDefaultMenu = new BPopUpMenu("printer");
	fDefaultField = new BMenuField("fixed printer", NULL, fDefaultMenu);
	// The radio buttons and the title sit on the box fill.
	rgb_color fill = network_box_fill();
	defaultTitle->SetViewColor(fill);
	defaultTitle->SetLowColor(fill);
	fAlwaysUse->SetViewColor(fill);
	fAlwaysUse->SetLowColor(fill);
	fLastUsed->SetViewColor(fill);
	fLastUsed->SetLowColor(fill);
	fDefaultField->SetViewColor(fill);
	fDefaultField->SetLowColor(fill);
	FilledBox* defaultBox = new FilledBox("default box");
	BGroupView* defaultGroup = new BGroupView(B_HORIZONTAL, unit * 14);
	defaultGroup->SetViewColor(network_box_fill());
	BLayoutBuilder::Group<>(defaultGroup)
		.SetInsets(unit * 12, unit * 6, unit * 12, unit * 6)
		.Add(defaultTitle)
		.AddGroup(B_HORIZONTAL, unit * 4)
			.Add(fAlwaysUse)
			.Add(fDefaultField)
			.End()
		.Add(fLastUsed)
		.AddGlue();
	defaultBox->AddChild(defaultGroup);

	BLayoutBuilder::Group<>(this, B_VERTICAL, unit * 8)
		.Add(cardsBox)
		.Add(fLockLine)
		.Add(details)
		.Add(defaultBox)
		.AddGlue();

	_Reload();
}


PrintersPage::~PrintersPage()
{
	delete fWatchRunner;
}


void
PrintersPage::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	fDetailsButton->SetTarget(this);
	fTestPage->SetTarget(this);
	fRename->SetTarget(this);
	fDriver->SetTarget(this);
	fRemove->SetTarget(this);
	fAlwaysUse->SetTarget(this);
	fLastUsed->SetTarget(this);
	fDefaultMenu->SetTargetForItems(this);
	_Watch();

	// While the page is open, print_server asks network printers how they
	// are (docs/PRINTERS.md, "Status"): once now and every 30 seconds.
	BMessage tick(kMsgWatchTick);
	fWatchRunner = new BMessageRunner(BMessenger(this), &tick, 30000000);
	MessageReceived(&tick);
	_SyncLock();
}


void
PrintersPage::DetachedFromWindow()
{
	stop_watching(BMessenger(this));
	delete fWatchRunner;
	fWatchRunner = NULL;
	BGroupView::DetachedFromWindow();
}


bool
PrintersPage::_Admin() const
{
	return fContext != NULL && fContext->AdminChangeAllowed();
}


PrinterInfo*
PrintersPage::_Selected() const
{
	return fPrinters.ItemAt(fCards->Selected());
}


status_t
PrintersPage::_Send(BMessage& request, BMessage* reply)
{
	BMessage answer;
	if (reply == NULL)
		reply = &answer;
	status_t status = r5_admin_send(BMessenger(PSRV_SIGNATURE_TYPE), &request,
		reply);
	if (status == B_OK)
		status = reply->GetInt32("status", B_ERROR);
	return status;
}


void
PrintersPage::_Error(const char* what, status_t status)
{
	BString text(what);
	text << "\n" << strerror(status);
	BAlert* alert = new BAlert("Printers", text.String(), B_TRANSLATE("OK"),
		NULL, NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT);
	alert->Go(NULL);
}


void
PrintersPage::_ReadMyDefault()
{
	BMessage request(R5_PSRV_GET_MY_DEFAULT);
	BMessage reply;
	if (_Send(request, &reply) != B_OK)
		return;
	fMode = reply.GetString("mode", R5_PSRV_DEFAULT_FIXED);
	fFixed = reply.GetString("printer", "");
	fEffective = reply.GetString("effective", "");
	if (!fHaveRevert) {
		fRevertMode = fMode;
		fRevertFixed = fFixed;
		fHaveRevert = true;
	}
}


static int
compare_printers(const PrinterInfo* a, const PrinterInfo* b)
{
	// The account's default first, Save as PDF last, the others by name.
	if (a->isDefault != b->isDefault)
		return a->isDefault ? -1 : 1;
	if (a->IsPdf() != b->IsPdf())
		return a->IsPdf() ? 1 : -1;
	return a->name.ICompare(b->name);
}


void
PrintersPage::_ReadPrinters()
{
	fPrinters.MakeEmpty();
	BDirectory folder(printers_folder().String());
	BEntry entry;
	while (folder.GetNextEntry(&entry) == B_OK) {
		BNode node(&entry);
		char type[B_MIME_TYPE_LENGTH];
		if (BNodeInfo(&node).GetType(type) != B_OK
			|| strcmp(type, PSRV_PRINTER_FILETYPE) != 0) {
			continue;
		}
		PrinterInfo* info = new PrinterInfo;
		char name[B_FILE_NAME_LENGTH];
		entry.GetName(name);
		info->name = name;
		node.ReadAttrString(PSRV_PRINTER_ATTR_DRV_NAME, &info->driver);
		node.ReadAttrString(PSRV_PRINTER_ATTR_TRANSPORT, &info->transport);
		node.ReadAttrString(PSRV_PRINTER_ATTR_TRANSPORT_ADDR, &info->address);
		info->checked = node.ReadAttrString(R5_PSRV_PRINTER_ATTR_STATE,
			&info->state) == B_OK;
		node.ReadAttrString(R5_PSRV_PRINTER_ATTR_REASONS, &info->reasons);
		attr_info attrInfo;
		if (node.GetAttrInfo(R5_PSRV_PRINTER_ATTR_IPP, &attrInfo) == B_OK
			&& attrInfo.size > 0 && attrInfo.size < 1024 * 1024) {
			char* buffer = new char[attrInfo.size];
			if (node.ReadAttr(R5_PSRV_PRINTER_ATTR_IPP, B_MESSAGE_TYPE, 0,
					buffer, attrInfo.size) == attrInfo.size) {
				info->ipp.Unflatten(buffer);
			}
			delete[] buffer;
		}
		node.GetNodeRef(&info->node);
		info->jobs = BDirectory(&entry).CountEntries();
		info->isDefault = info->name == fEffective;
		float side = be_plain_font->Size() * 2.6f;
		info->picture = r5_mime_icon_bitmap(info->IsPdf()
			? "application/pdf" : PSRV_PRINTER_FILETYPE, side);
		fPrinters.AddItem(info);
	}
	fPrinters.SortItems(&compare_printers);
}


void
PrintersPage::_Reload()
{
	_ReadMyDefault();
	_ReadPrinters();

	int32 select = 0;
	for (int32 i = 0; i < fPrinters.CountItems(); i++) {
		if (fPrinters.ItemAt(i)->name == fSelectedName)
			select = i;
	}
	fCards->Changed();
	fCards->SetSelected(select);
	if (_Selected() != NULL)
		fSelectedName = _Selected()->name;
	_ShowSelected();
	_UpdateDefaultRow();
	if (Window() != NULL)
		_Watch();
}


void
PrintersPage::_Watch()
{
	stop_watching(BMessenger(this));
	BEntry folder(printers_folder().String());
	node_ref ref;
	if (folder.GetNodeRef(&ref) == B_OK)
		watch_node(&ref, B_WATCH_DIRECTORY, BMessenger(this));
	for (int32 i = 0; i < fPrinters.CountItems(); i++) {
		watch_node(&fPrinters.ItemAt(i)->node,
			B_WATCH_DIRECTORY | B_WATCH_ATTR, BMessenger(this));
	}
}


void
PrintersPage::_ShowSelected()
{
	PrinterInfo* info = _Selected();
	bool have = info != NULL;
	if (have) {
		fName->SetText(info->name.String());
		fModel->SetText(info->Model().String());
		fInk->SetTo(info->ipp);
	} else {
		fName->SetText(B_TRANSLATE("No printer"));
		fModel->SetText("");
		fInk->SetTo(BMessage());
	}
	if (have && info->isDefault) {
		if (fStar->IsHidden())
			fStar->Show();
	} else if (!fStar->IsHidden())
		fStar->Hide();
	if (fInk->IsEmpty() != fInk->IsHidden()) {
		if (fInk->IsEmpty())
			fInk->Hide();
		else
			fInk->Show();
	}
	fDetailsButton->SetEnabled(have);
	fTestPage->SetEnabled(have);
	_UpdateJobs();
	_SyncLock();
}


void
PrintersPage::_UpdateJobs()
{
	// Rebuild the rows: Print job, Account, Pages, Status, Cancel.
	while (BView* child = fJobs->ChildAt(0)) {
		child->RemoveSelf();
		delete child;
	}

	PrinterInfo* info = _Selected();
	float unit = be_plain_font->Size();
	BGridView* grid = new BGridView("job rows", unit * 0.8f, unit * 0.2f);
	grid->SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
	BGridLayout* layout = grid->GridLayout();
	layout->SetInsets(unit * 0.6f, unit * 0.3f, unit * 0.6f, unit * 0.3f);

	const char* heads[] = { B_TRANSLATE("Print job"), B_TRANSLATE("Account"),
		B_TRANSLATE("Pages"), B_TRANSLATE("Status") };
	for (int32 c = 0; c < 4; c++) {
		BStringView* head = new BStringView(NULL, heads[c]);
		head->SetFont(r5_settings_bold_font());
		head->SetHighColor(network_quiet_color(130));
		layout->AddView(head, c, 0);
	}
	layout->SetColumnWeight(0, 3);
	layout->SetColumnWeight(1, 1.4f);
	layout->SetColumnWeight(2, 0.8f);
	layout->SetColumnWeight(3, 2);

	int32 row = 1;
	if (info != NULL) {
		BString path = printers_folder();
		path << "/" << info->name;
		BDirectory folder(path.String());
		BEntry entry;
		uid_t me = getuid();
		while (folder.GetNextEntry(&entry) == B_OK) {
			BNode node(&entry);
			BString job, status;
			int32 pages = 0;
			if (node.ReadAttrString(PSRV_SPOOL_ATTR_DESCRIPTION, &job) != B_OK)
				continue;
			node.ReadAttrString(PSRV_SPOOL_ATTR_STATUS, &status);
			node.ReadAttr(PSRV_SPOOL_ATTR_PAGECOUNT, B_INT32_TYPE, 0, &pages,
				sizeof(pages));
			int32 owner = -1;
			if (node.ReadAttr(R5_PSRV_SPOOL_ATTR_OWNER, B_INT32_TYPE, 0,
					&owner, sizeof(owner)) != sizeof(owner)) {
				struct stat st;
				if (entry.GetStat(&st) == B_OK)
					owner = st.st_uid;
			}
			struct passwd* account = getpwuid((uid_t)owner);
			BString pagesText;
			pagesText << pages;
			BString statusText = B_TRANSLATE("Waiting");
			if (status == PSRV_JOB_STATUS_PROCESSING)
				statusText = B_TRANSLATE("Printing");
			else if (status == PSRV_JOB_STATUS_FAILED)
				statusText = B_TRANSLATE("Failed");

			char fileName[B_FILE_NAME_LENGTH];
			entry.GetName(fileName);
			BMessage* cancel = new BMessage(kMsgCancelJob);
			cancel->AddString("job", fileName);
			BButton* button = new BButton(NULL, B_TRANSLATE("Cancel"), cancel);
			button->SetTarget(this);
			button->SetEnabled(status != PSRV_JOB_STATUS_PROCESSING
				&& ((uid_t)owner == me || _Admin()));

			layout->AddView(new BStringView(NULL, job.String()), 0, row);
			layout->AddView(new BStringView(NULL,
				account != NULL ? account->pw_name : "?"), 1, row);
			layout->AddView(new BStringView(NULL, pagesText.String()), 2, row);
			layout->AddView(new BStringView(NULL, statusText.String()), 3, row);
			layout->AddView(button, 4, row);
			row++;
		}
	}
	if (row == 1) {
		BStringView* none = new BStringView(NULL,
			B_TRANSLATE("No print jobs"));
		none->SetHighColor(network_quiet_color(130));
		layout->AddView(none, 0, 1, 4);
		row = 2;
	}
	fJobs->GetLayout()->AddView(grid);

	// Up to three jobs show at once; with more, only this list scrolls.
	font_height height;
	be_plain_font->GetHeight(&height);
	float rowHeight = ceilf((height.ascent + height.descent) * 2.1f);
	int32 shown = row > 4 ? 4 : row;
	float listHeight = shown * rowHeight + unit;
	fJobsScroll->SetExplicitMinSize(BSize(B_SIZE_UNSET, listHeight));
	fJobsScroll->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, listHeight));
	BScrollBar* bar = fJobsScroll->ScrollBar(B_VERTICAL);
	if (bar != NULL) {
		bool needed = row > 4;
		if (needed && bar->IsHidden())
			bar->Show();
		else if (!needed && !bar->IsHidden())
			bar->Hide();
	}
}


void
PrintersPage::_UpdateDefaultRow()
{
	while (BMenuItem* item = fDefaultMenu->RemoveItem((int32)0))
		delete item;
	for (int32 i = 0; i < fPrinters.CountItems(); i++) {
		PrinterInfo* info = fPrinters.ItemAt(i);
		BMessage* message = new BMessage(kMsgFixedPrinter);
		message->AddString("printer", info->name);
		BMenuItem* item = new BMenuItem(info->name.String(), message);
		item->SetTarget(this);
		item->SetMarked(info->name == (fFixed.Length() > 0 ? fFixed
			: fEffective));
		fDefaultMenu->AddItem(item);
	}
	bool lastUsed = fMode == R5_PSRV_DEFAULT_LAST_USED;
	fLastUsed->SetValue(lastUsed ? B_CONTROL_ON : B_CONTROL_OFF);
	fAlwaysUse->SetValue(lastUsed ? B_CONTROL_OFF : B_CONTROL_ON);
	fDefaultField->SetEnabled(!lastUsed && fPrinters.CountItems() > 0);
}


void
PrintersPage::_SyncLock()
{
	bool admin = _Admin();
	PrinterInfo* info = _Selected();
	fCards->SetAddEnabled(admin);
	fRename->SetEnabled(admin && info != NULL);
	fDriver->SetEnabled(admin && info != NULL && !info->IsPdf());
	fRemove->SetEnabled(admin && info != NULL && !info->IsPdf());
	if (admin && !fLockLine->IsHidden())
		fLockLine->Hide();
	else if (!admin && fLockLine->IsHidden())
		fLockLine->Show();
}


void
PrintersPage::_SetMyDefault(const char* mode, const char* printer)
{
	BMessage request(R5_PSRV_SET_MY_DEFAULT);
	request.AddString("mode", mode);
	if (printer != NULL)
		request.AddString("printer", printer);
	status_t status = _Send(request);
	if (status != B_OK)
		_Error(B_TRANSLATE("The default printer could not be set."), status);
	_Reload();
}


status_t
PrintersPage::Revert()
{
	if (!fHaveRevert)
		return B_OK;
	_SetMyDefault(fRevertMode.String(), fRevertFixed.String());
	return B_OK;
}


status_t
PrintersPage::ApplyDefaults()
{
	_SetMyDefault(R5_PSRV_DEFAULT_LAST_USED, NULL);
	return B_OK;
}


void
PrintersPage::_Details()
{
	PrinterInfo* info = _Selected();
	if (info == NULL)
		return;
	BString text;
	text << info->name << "\n\n"
		<< B_TRANSLATE("Model:") << " " << info->Model() << "\n"
		<< B_TRANSLATE("Driver:") << " " << info->driver << "\n";
	if (info->transport.Length() > 0) {
		text << B_TRANSLATE("Connection:") << " " << info->transport << "\n"
			<< B_TRANSLATE("Address:") << " " << info->address << "\n";
	}
	BString location = info->ipp.GetString("printer-location", "");
	if (location.Length() > 0)
		text << B_TRANSLATE("Location:") << " " << location << "\n";
	BAlert* alert = new BAlert(B_TRANSLATE("Details"), text.String(),
		B_TRANSLATE("OK"));
	alert->Go(NULL);
}


void
PrintersPage::_Remove(bool confirmed)
{
	PrinterInfo* info = _Selected();
	if (info == NULL || !_Admin())
		return;
	if (!confirmed) {
		BString text;
		if (info->jobs > 0) {
			text.SetToFormat(B_TRANSLATE("Remove %s? %d print jobs will be "
				"cancelled."), info->name.String(), (int)info->jobs);
		} else
			text.SetToFormat(B_TRANSLATE("Remove %s?"), info->name.String());
		BAlert* alert = new BAlert(B_TRANSLATE("Remove printer"),
			text.String(), B_TRANSLATE("Cancel"), B_TRANSLATE("Remove"), NULL,
			B_WIDTH_AS_USUAL, B_WARNING_ALERT);
		alert->SetShortcut(0, B_ESCAPE);
		BMessage* message = new BMessage(kMsgRemoveConfirmed);
		message->AddString("name", info->name);
		alert->Go(new BInvoker(message, this));
		return;
	}
}


void
PrintersPage::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgRefreshPage:
			_SyncLock();
			_UpdateJobs();
			return;

		case kMsgCardSelected:
		{
			PrinterInfo* info = _Selected();
			if (info != NULL)
				fSelectedName = info->name;
			_ShowSelected();
			return;
		}

		case kMsgAddCard:
		case kMsgPrintersOpenAdd:
		{
			BWindow* window = new AddPrinterWindow(Window(), BMessenger(this),
				&fPrinters, _Admin(), message->GetString("transport", ""),
				message->GetString("port", ""));
			window->Show();
			return;
		}

		case kMsgPageArguments:
		{
			// "--printer <name>", "--add <transport> <port>" (a
			// notification's click, docs/PRINTERS.md).
			BStringList args;
			message->FindStrings("args", &args);
			for (int32 i = 0; i < args.CountStrings(); i++) {
				if (args.StringAt(i) == "--printer"
					&& i + 1 < args.CountStrings()) {
					fSelectedName = args.StringAt(i + 1);
					_Reload();
				} else if (args.StringAt(i) == "--add") {
					BMessage open(kMsgPrintersOpenAdd);
					if (i + 2 < args.CountStrings()) {
						open.AddString("transport", args.StringAt(i + 1));
						open.AddString("port", args.StringAt(i + 2));
					}
					MessageReceived(&open);
				}
			}
			return;
		}

		case kMsgPrintersSelect:
		{
			fSelectedName = message->GetString("printer", "");
			_Reload();
			return;
		}

		case kMsgPrinterAdded:
			fSelectedName = message->GetString("name", "");
			_Reload();
			return;

		case kMsgDetails:
			_Details();
			return;

		case kMsgTestPage:
			if (_Selected() != NULL)
				print_test_page(_Selected()->name.String());
			return;

		case kMsgRename:
			if (_Selected() != NULL) {
				(new RenamePrinterWindow(Window(), BMessenger(this),
					_Selected()->name.String()))->Show();
			}
			return;

		case kMsgDriver:
			if (_Selected() != NULL) {
				(new DriverWindow(Window(), BMessenger(this),
					_Selected()->name.String(),
					_Selected()->driver.String()))->Show();
			}
			return;

		case kMsgRemove:
			_Remove(false);
			return;

		case kMsgRemoveConfirmed:
		{
			if (message->GetInt32("which", 0) != 1)
				return;
			BMessage request(R5_PSRV_REMOVE_PRINTER);
			request.AddString("name", message->GetString("name", ""));
			status_t status = _Send(request);
			if (status != B_OK)
				_Error(B_TRANSLATE("The printer could not be removed."), status);
			_Reload();
			return;
		}

		case kMsgPrinterRenamed:
			fSelectedName = message->GetString("name", "");
			_Reload();
			return;

		case kMsgCancelJob:
		{
			PrinterInfo* info = _Selected();
			if (info == NULL)
				return;
			BMessage request(R5_PSRV_CANCEL_JOB);
			request.AddString("printer", info->name);
			request.AddString("job", message->GetString("job", ""));
			status_t status = _Send(request);
			if (status == B_BUSY) {
				_Error(B_TRANSLATE("This job is already at the printer and "
					"cannot be cancelled here."), status);
			} else if (status != B_OK)
				_Error(B_TRANSLATE("The print job could not be cancelled."),
					status);
			_UpdateJobs();
			return;
		}

		case kMsgAlwaysUse:
		{
			BString printer = fFixed;
			if (printer.Length() == 0 && fPrinters.CountItems() > 0)
				printer = fEffective.Length() > 0 ? fEffective
					: fPrinters.ItemAt(0)->name;
			_SetMyDefault(R5_PSRV_DEFAULT_FIXED, printer.String());
			return;
		}

		case kMsgLastUsed:
			_SetMyDefault(R5_PSRV_DEFAULT_LAST_USED, fFixed.String());
			return;

		case kMsgFixedPrinter:
			_SetMyDefault(R5_PSRV_DEFAULT_FIXED,
				message->GetString("printer", ""));
			return;

		case kMsgWatchTick:
		{
			BMessenger server(PSRV_SIGNATURE_TYPE);
			server.SendMessage(R5_PSRV_WATCH_STATUS);
			return;
		}

		case B_NODE_MONITOR:
		case kMsgReload:
			_Reload();
			return;
	}
	BGroupView::MessageReceived(message);
}
