/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "OverviewView.h"

#include <math.h>
#include <string.h>
#include <strings.h>

#include <Application.h>
#include <Bitmap.h>
#include <Catalog.h>
#include <Clipboard.h>
#include <ColumnListView.h>
#include <ColumnTypes.h>
#include <DurationFormat.h>
#include <GridLayout.h>
#include <GroupLayout.h>
#include <NumberFormat.h>
#include <SpaceLayoutItem.h>
#include <StatusBar.h>
#include <StringForRate.h>
#include <StringForSize.h>
#include <StringView.h>
#include <Window.h>

#include <Card.h>
#include <OverlayScrollView.h>
#include <PowerRoster.h>
#include <R5Icons.h>
#include <R5UI.h>
#include <WindowEffects.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Overview"


using BAppearanceKit::BCard;


static const rgb_color kCardColor = { 47, 168, 79, 255 };
static const rgb_color kProcessorColor = { 232, 137, 43, 255 };
static const rgb_color kNoColor = { 140, 148, 160, 255 };

enum {
	kNameColumn,
	kLoadColumn,
	kMemoryColumn,
	kCardColumn,
	kVideoColumn
};

enum {
	kLoadRow,
	kBarRow,
	kFirstRow
		// a card's own rows follow
};


static float
px(float pixels)
{
	return roundf(pixels * be_plain_font->Size() / 12.0f);
}


// #pragma mark - texts


static BString
number_text(double value, int precision)
{
	BNumberFormat format;
	format.SetPrecision(precision);
	BString text;
	if (format.Format(text, value) != B_OK)
		text.SetToFormat("%.*f", precision, value);
	return text;
}


static BString
percent_text(float share)
{
	if (share < 0)
		return BString();
	BString text;
	text.SetToFormat("%d %%", (int)roundf(share * 100));
	return text;
}


static BString
size_text(uint64 bytes)
{
	char text[64];
	return BString(BPrivate::string_for_size((double)bytes, text,
		sizeof(text)));
}


static BString
used_of_text(uint64 used, uint64 total)
{
	BString text(B_TRANSLATE_COMMENT("%used% of %total%",
		"memory: 1.40 GB of 8.00 GB"));
	text.ReplaceFirst("%used%", size_text(used));
	text.ReplaceFirst("%total%", size_text(total));
	return text;
}


static BString
temperature_text(int32 degrees)
{
	BString text;
	if (degrees > 0)
		text.SetToFormat("%" B_PRId32 " °C", degrees);
	return text;
}


static BString
size_in_pixels(int32 width, int32 height)
{
	BString text;
	text.SetToFormat("%" B_PRId32 " × %" B_PRId32, width, height);
	return text;
}


//! Two units at most: days and hours, or hours and minutes.
static BString
duration_text(int64 seconds)
{
	if (seconds < 60)
		return BString(B_TRANSLATE("Less than a minute"));
	int64 shown = seconds >= 86400 ? seconds / 3600 * 3600
		: seconds / 60 * 60;
	BString text;
	BDurationFormat format(" ", B_TIME_UNIT_ABBREVIATED);
	format.Format(text, 0, shown * 1000000);
	return text;
}


static const char*
answer_text(overview_answer answer)
{
	switch (answer) {
		case OVERVIEW_HARDWARE:
			return B_TRANSLATE_COMMENT("Hardware",
				"the graphics card does it");
		case OVERVIEW_SOFTWARE:
			return B_TRANSLATE_COMMENT("Software", "the processor does it");
		default:
			return "";
	}
}


static rgb_color
answer_color(overview_answer answer)
{
	switch (answer) {
		case OVERVIEW_HARDWARE:
			return kCardColor;
		case OVERVIEW_SOFTWARE:
			return kProcessorColor;
		default:
			return kNoColor;
	}
}


static void
add_copy_line(BString& text, const char* label, const BString& value)
{
	if (!value.IsEmpty())
		text << label << ": " << value << "\n";
}


// #pragma mark - views in a card


namespace {


//! Text that explains, a step quieter than what it explains.
class QuietLabel : public BStringView {
public:
	QuietLabel(const char* text)
		:
		BStringView(NULL, text)
	{
		SetTruncation(B_TRUNCATE_END);
		SetExplicitMinSize(BSize(0, B_SIZE_UNSET));
		SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	}

	virtual void Draw(BRect updateRect)
	{
		// worked out here, so that it follows a change to dark
		SetHighColor(mix_color(ui_color(B_PANEL_TEXT_COLOR),
			ui_color(B_PANEL_BACKGROUND_COLOR), 90));
		BStringView::Draw(updateRect);
	}
};


//! Green, amber or gray. The words next to it say the same.
class DotView : public BView {
public:
	DotView()
		:
		BView("dot", B_WILL_DRAW),
		fColor(kNoColor)
	{
		SetExplicitSize(BSize(px(8), px(8)));
	}

	virtual void AttachedToWindow()
	{
		AdoptParentColors();
	}

	virtual void Draw(BRect updateRect)
	{
		SetHighColor(fColor);
		r5_fill_ellipse(this, Bounds());
	}

	void SetColor(rgb_color color)
	{
		if (color == fColor)
			return;
		fColor = color;
		Invalidate();
	}

private:
	rgb_color	fColor;
};


static void
set_text(BStringView* view, const char* text)
{
	if (strcmp(view->Text(), text) != 0)
		view->SetText(text);
}


static BStringView*
make_title(const char* text)
{
	BStringView* title = new BStringView("title", text);
	title->SetFont(be_bold_font);
	title->SetTruncation(B_TRUNCATE_END);
	title->SetExplicitMinSize(BSize(0, B_SIZE_UNSET));
	title->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	return title;
}


/*!	All cards in a row have the same smallest size, so that they get the same
	width. What does not fit is cut off with an ellipsis.
*/
static BGroupLayout*
init_card(BCard* card, const char* title)
{
	card->SetExplicitMinSize(BSize(px(150), B_SIZE_UNSET));
	card->SetExplicitPreferredSize(BSize(px(150), B_SIZE_UNSET));
	card->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNLIMITED));
	BGroupLayout* layout = dynamic_cast<BGroupLayout*>(card->GetLayout());
	layout->SetInsets(px(11), px(8), px(11), px(9));
	layout->SetSpacing(px(2));
	layout->AddView(make_title(title));
	return layout;
}


//! A label at the left and its value at the right.
class ValueRow : public BView {
public:
	ValueRow(const char* label)
		:
		BView(label, 0),
		fLabel(label)
	{
		BGroupLayout* layout = new BGroupLayout(B_HORIZONTAL, px(8));
		SetLayout(layout);
		BStringView* text = new QuietLabel(label);
		text->SetExplicitMinSize(BSize(ceilf(text->StringWidth(label)),
			B_SIZE_UNSET));
		layout->AddView(text, 0);
		fValue = new BStringView("value", "", B_WILL_DRAW);
		fValue->SetAlignment(B_ALIGN_RIGHT);
		fValue->SetTruncation(B_TRUNCATE_END);
		fValue->SetExplicitMinSize(BSize(0, B_SIZE_UNSET));
		fValue->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
		layout->AddView(fValue, 1);
	}

	virtual void AttachedToWindow()
	{
		AdoptParentColors();
	}

	void SetValue(const BString& value) { set_text(fValue, value.String()); }
	BString Value() const { return BString(fValue->Text()); }
	const BString& Label() const { return fLabel; }

private:
	BString			fLabel;
	BStringView*	fValue;
};


// #pragma mark - the list


/*!	The second order: by name, then the oldest first. Without it programs with
	the same load change places at every reading.
*/
static int
compare_programs(const char* firstName, team_id first, const char* secondName,
	team_id second)
{
	int order = strcasecmp(firstName, secondName);
	if (order != 0)
		return order;
	return first < second ? -1 : first > second ? 1 : 0;
}


class IconField : public BStringField {
public:
	IconField(const char* text, BBitmap* icon, team_id team)
		:
		BStringField(text),
		fIcon(icon),
		fTeam(team)
	{
	}

	virtual ~IconField()
	{
		delete fIcon;
	}

	const BBitmap* Icon() const { return fIcon; }
	team_id Team() const { return fTeam; }

private:
	BBitmap*	fIcon;
	team_id		fTeam;
};


class ProgramColumn : public BStringColumn {
public:
	ProgramColumn(const char* title, float width)
		:
		BStringColumn(title, width, px(80), px(4000), B_TRUNCATE_END)
	{
	}

	virtual void DrawField(BField* field, BRect rect, BView* parent)
	{
		const BBitmap* icon = static_cast<IconField*>(field)->Icon();
		float side = px(16);
		if (icon != NULL) {
			BRect frame(0, 0, side - 1, side - 1);
			frame.OffsetTo(rect.left + px(6),
				floorf((rect.top + rect.bottom + 1 - side) / 2));
			r5_draw_bitmap_1to1(parent, icon, frame);
		}
		rect.left += px(6) + side;
		BStringColumn::DrawField(field, rect, parent);
	}

	virtual float GetPreferredWidth(BField* field, BView* parent) const
	{
		return BStringColumn::GetPreferredWidth(field, parent) + px(22);
	}

	virtual int CompareFields(BField* first, BField* second)
	{
		IconField* a = static_cast<IconField*>(first);
		IconField* b = static_cast<IconField*>(second);
		return compare_programs(a->String(), a->Team(), b->String(),
			b->Team());
	}
};


//! A text that sorts by the number behind it.
class NumberField : public BStringField {
public:
	NumberField(const char* text, double number, const char* program,
		team_id team)
		:
		BStringField(text),
		fNumber(number),
		fProgram(program),
		fTeam(team)
	{
	}

	double Number() const { return fNumber; }
	const char* Program() const { return fProgram.String(); }
	team_id Team() const { return fTeam; }

private:
	double	fNumber;
	BString	fProgram;
	team_id	fTeam;
};


class NumberColumn : public BStringColumn {
public:
	NumberColumn(const char* title, float width)
		:
		BStringColumn(title, width, px(40), px(400), B_TRUNCATE_END,
			B_ALIGN_RIGHT)
	{
	}

	virtual int CompareFields(BField* first, BField* second)
	{
		NumberField* a = static_cast<NumberField*>(first);
		NumberField* b = static_cast<NumberField*>(second);
		if (a->Number() != b->Number())
			return a->Number() < b->Number() ? -1 : 1;
		// The other way around: the list turns it over when the highest
		// number is first, and then the names go from A to Z.
		return compare_programs(b->Program(), b->Team(), a->Program(),
			a->Team());
	}
};


}	// namespace


// #pragma mark - StatusCard


//! What does the work: a dot with the answer, and two lines about it.
class OverviewView::StatusCard : public BCard {
public:
	StatusCard(const char* title)
		:
		BCard(title, BAppearanceKit::B_CARD_DOCUMENT)
	{
		BGroupLayout* layout = init_card(this, title);
		BGroupLayout* answer = new BGroupLayout(B_HORIZONTAL, px(7));
		layout->AddItem(answer);
		fDot = new DotView();
		answer->AddView(fDot, 0);
		fAnswer = new BStringView("answer", "");
		fAnswer->SetTruncation(B_TRUNCATE_END);
		fAnswer->SetExplicitMinSize(BSize(0, B_SIZE_UNSET));
		fAnswer->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
		answer->AddView(fAnswer, 1);
		for (int32 i = 0; i < 2; i++) {
			fLines[i] = new QuietLabel("");
			layout->AddView(fLines[i]);
		}
		layout->AddItem(BSpaceLayoutItem::CreateGlue());
	}

	void Set(rgb_color color, const char* answer, const BString& first,
		const BString& second)
	{
		static_cast<DotView*>(fDot)->SetColor(color);
		set_text(fAnswer, answer);
		// no empty line above a filled one
		set_text(fLines[0], first.IsEmpty() ? second : first);
		set_text(fLines[1], first.IsEmpty() ? "" : second.String());
	}

	void AddText(BString& text) const
	{
		BString value(fAnswer->Text());
		for (int32 i = 0; i < 2; i++) {
			if (fLines[i]->Text()[0] != '\0')
				value << ", " << fLines[i]->Text();
		}
		add_copy_line(text, Name(), value);
	}

private:
	BView*			fDot;
	BStringView*	fAnswer;
	BStringView*	fLines[2];
};


// #pragma mark - ValueCard


//! A part of the computer: its name, how busy it is, and more numbers.
class OverviewView::ValueCard : public BCard {
public:
	ValueCard(const char* title, const char* loadLabel)
		:
		BCard(title, BAppearanceKit::B_CARD_DOCUMENT)
	{
		BGroupLayout* layout = init_card(this, title);
		fTitle = dynamic_cast<BStringView*>(ChildAt(0));
		fName = new QuietLabel("");
		layout->AddView(fName);
		fLoad = new ValueRow(loadLabel);
		layout->AddView(fLoad);
		fBar = new BStatusBar("load");
		fBar->SetBarHeight(px(8));
		fBar->SetExplicitMinSize(BSize(0, B_SIZE_UNSET));
		layout->AddView(fBar);
	}

	//! In the order in which they are shown.
	void AddRow(const char* label)
	{
		ValueRow* row = new ValueRow(label);
		row->Hide();
		GetLayout()->AddView(row);
		fRows.push_back(row);
	}

	void AddGlue()
	{
		GetLayout()->AddItem(BSpaceLayoutItem::CreateGlue());
	}

	void SetTitle(const char* title)
	{
		set_text(fTitle, title);
	}

	void SetName(const BString& name)
	{
		set_text(fName, name.String());
	}

	void SetLoad(const BString& text, float share)
	{
		fLoad->SetValue(text);
		fBar->SetTo(share < 0 ? 0 : share * 100);
	}

	/*!	A row that never had a value is not there. One that had stays, so that
		the cards do not jump when a resting card gives no clock.
	*/
	void SetRow(int32 index, const BString& value)
	{
		ValueRow* row = fRows[index];
		if (value.IsEmpty()) {
			if (!row->IsHidden(row))
				row->SetValue("–");
			return;
		}
		row->SetValue(value);
		if (row->IsHidden(row))
			row->Show();
	}

	void AddText(BString& text) const
	{
		BString name(fName->Text());
		text << fTitle->Text() << ": " << name << "\n";
		add_copy_line(text, fLoad->Label(), fLoad->Value());
		for (size_t i = 0; i < fRows.size(); i++)
			add_copy_line(text, fRows[i]->Label(), fRows[i]->Value());
	}

private:
	BStringView*			fTitle;
	BStringView*			fName;
	ValueRow*				fLoad;
	BStatusBar*				fBar;
	std::vector<ValueRow*>	fRows;
};


// #pragma mark - SystemCard


//! The rest of the computer in three columns. What is not there leaves no gap.
class OverviewView::SystemCard : public BCard {
public:
	SystemCard()
		:
		BCard(B_TRANSLATE("System"), BAppearanceKit::B_CARD_DOCUMENT)
	{
		BGroupLayout* layout = init_card(this, B_TRANSLATE("System"));
		fGrid = new BGridLayout(px(30), px(2));
		layout->AddItem(fGrid);
		for (int32 i = 0; i < 3; i++) {
			fGrid->SetColumnWeight(i, 1);
			fGrid->SetMinColumnWidth(i, px(150));
		}
	}

	virtual ~SystemCard()
	{
		for (size_t i = 0; i < fRows.size(); i++) {
			if (fRows[i]->Parent() == NULL)
				delete fRows[i];
		}
	}

	void AddRow(const char* label)
	{
		ValueRow* row = new ValueRow(label);
		row->SetExplicitMinSize(BSize(0, B_SIZE_UNSET));
		row->SetExplicitPreferredSize(BSize(0, B_SIZE_UNSET));
		fRows.push_back(row);
	}

	void SetRows(const std::vector<BString>& values)
	{
		bool changed = false;
		for (size_t i = 0; i < fRows.size(); i++) {
			fRows[i]->SetValue(values[i]);
			if ((fRows[i]->Parent() != NULL) == values[i].IsEmpty())
				changed = true;
		}
		if (!changed)
			return;

		for (size_t i = 0; i < fRows.size(); i++)
			fRows[i]->RemoveSelf();
		int32 place = 0;
		for (size_t i = 0; i < fRows.size(); i++) {
			if (values[i].IsEmpty())
				continue;
			fGrid->AddView(fRows[i], place % 3, place / 3);
			place++;
		}
	}

	void AddText(BString& text) const
	{
		for (size_t i = 0; i < fRows.size(); i++)
			add_copy_line(text, fRows[i]->Label(), fRows[i]->Value());
	}

private:
	BGridLayout*			fGrid;
	std::vector<ValueRow*>	fRows;
};


// #pragma mark - ProgramList


//! The names get the width that the numbers leave.
class OverviewView::ProgramList : public BColumnListView {
public:
	ProgramList()
		:
		BColumnListView("programs", B_NAVIGABLE, B_PLAIN_BORDER, false)
	{
	}

	virtual void DoLayout()
	{
		BColumnListView::DoLayout();
		FitColumns();
	}

	void FitColumns()
	{
		if (CountColumns() == 0)
			return;
		// The rows begin after the latch margin, and the list keeps 8 pixels
		// at the right (kRightMargin in ColumnListView.cpp).
		float width = ScrollView()->Bounds().Width() - LatchWidth() - 8;
		BColumn* name = NULL;
		for (int32 i = 0; i < CountColumns(); i++) {
			BColumn* column = ColumnAt(i);
			if (column->LogicalFieldNum() == kNameColumn)
				name = column;
			else if (column->IsVisible())
				width -= column->Width() + 1;
		}
		if (name == NULL)
			return;
		width = max_c(name->MinWidth(), floorf(width));
		if (width == name->Width())
			return;
		name->SetWidth(width);
		// Not Refresh(): that draws at once, and this can be in a layout.
		BView* title = FindView("title_view");
		if (title != NULL)
			title->Invalidate();
		ScrollView()->Invalidate();
	}
};


// #pragma mark - OverviewView


OverviewView::OverviewView()
	:
	BView("overview", 0),
	fReader(NULL),
	fActive(false),
	fHasCards(false)
{
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);

	// Layouts in layouts, without views between them: the glass of this
	// view shows between the cards.
	BGroupLayout* layout = new BGroupLayout(B_VERTICAL, px(10));
	SetLayout(layout);
	layout->SetInsets(B_USE_WINDOW_SPACING, 0, B_USE_WINDOW_SPACING,
		B_USE_WINDOW_SPACING);

	BGroupLayout* status = new BGroupLayout(B_HORIZONTAL, px(10));
	layout->AddItem(status, 0);
	fDesktop = new StatusCard(B_TRANSLATE("Desktop"));
	fVulkan = new StatusCard("Vulkan");
	fVideo = new StatusCard(B_TRANSLATE("Video"));
	status->AddView(fDesktop, 1);
	status->AddView(fVulkan, 1);
	status->AddView(fVideo, 1);

	fParts = new BGroupLayout(B_HORIZONTAL, px(10));
	layout->AddItem(fParts, 0);
	fProcessor = new ValueCard(B_TRANSLATE("Processor"),
		B_TRANSLATE("Load"));
	fProcessor->AddRow(B_TRANSLATE("Clock"));
	fProcessor->AddRow(B_TRANSLATE("Temperature"));
	fProcessor->AddRow(B_TRANSLATE("Cores"));
	fProcessor->AddGlue();
	fMemory = new ValueCard(B_TRANSLATE("Memory"), B_TRANSLATE("Used"));
	fMemory->AddRow(B_TRANSLATE("Cached"));
	fMemory->AddRow(B_TRANSLATE("Swap"));
	fMemory->AddGlue();
	fParts->AddView(fProcessor, 1);
	fParts->AddView(fMemory, 1);

	fSystem = new SystemCard();
	fSystem->AddRow(B_TRANSLATE("Network"));
	fSystem->AddRow(B_TRANSLATE("Screen"));
	fSystem->AddRow(B_TRANSLATE("Running for"));
	fSystem->AddRow(B_TRANSLATE("Disk"));
	fSystem->AddRow(B_TRANSLATE("Battery"));
	fSystem->AddRow(B_TRANSLATE("Power use"));
	layout->AddView(fSystem, 0);

	fPrograms = new ProgramList();
	fPrograms->SetExplicitMinSize(BSize(0, px(100)));
	fPrograms->SetExplicitPreferredSize(BSize(0, px(140)));
	fPrograms->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNLIMITED));
	fColumns.push_back(new ProgramColumn(B_TRANSLATE("Program"), px(240)));
	fColumns.push_back(new NumberColumn(B_TRANSLATE("Processor"), px(90)));
	fColumns.push_back(new NumberColumn(B_TRANSLATE("Memory"), px(90)));
	fColumns.push_back(new NumberColumn(B_TRANSLATE("Graphics card"),
		px(110)));
	fColumns.push_back(new NumberColumn(B_TRANSLATE("Video"), px(100)));
	for (size_t i = 0; i < fColumns.size(); i++)
		fPrograms->AddColumn(fColumns[i], i);
	fPrograms->SetColumnVisible(fColumns[kCardColumn], false);
	fPrograms->SetColumnVisible(fColumns[kVideoColumn], false);
	fPrograms->SetSortColumn(fColumns[kLoadColumn], false, false);
	// Its bar shows only when there is something to scroll.
	layout->AddView(new BAppearanceKit::BOverlayScrollView("programs scroll",
		fPrograms, 0, false, true, B_NO_BORDER), 1);
}


OverviewView::~OverviewView()
{
	delete fReader;
}


void
OverviewView::AttachedToWindow()
{
	BView::AttachedToWindow();
	if (fReader == NULL)
		fReader = new OverviewReader(BMessenger(this));
	fReader->SetActive(fActive);
}


void
OverviewView::DetachedFromWindow()
{
	delete fReader;
	fReader = NULL;
	BView::DetachedFromWindow();
}


void
OverviewView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case OverviewReader::kMsgNewData:
			_Update();
			break;

		case BAppearanceKit::B_WINDOW_EFFECTS_CHANGED:
			// app_server went to the card or away from it
			if (fReader != NULL)
				fReader->AskVulkan();
			break;

		default:
			BView::MessageReceived(message);
			break;
	}
}


void
OverviewView::SetActive(bool active)
{
	fActive = active;
	if (fReader != NULL)
		fReader->SetActive(active);
}


void
OverviewView::CopyToClipboard() const
{
	BString text;
	fDesktop->AddText(text);
	fVulkan->AddText(text);
	fVideo->AddText(text);
	text << "\n";
	fProcessor->AddText(text);
	for (size_t i = 0; i < fCards.size(); i++) {
		text << "\n";
		fCards[i]->AddText(text);
	}
	text << "\n";
	fMemory->AddText(text);
	text << "\n";
	fSystem->AddText(text);
	text << "\n";

	// The programs as a table, in the order of the list.
	size_t columns = fHasCards ? fColumns.size() : (size_t)kCardColumn;
	for (size_t i = 0; i < columns; i++) {
		BString title;
		fColumns[i]->GetColumnName(&title);
		text << (i > 0 ? "\t" : "") << title;
	}
	text << "\n";
	for (int32 row = 0; row < fPrograms->CountRows(); row++) {
		for (size_t i = 0; i < columns; i++) {
			BStringField* field = static_cast<BStringField*>(
				fPrograms->RowAt(row)->GetField(i));
			text << (i > 0 ? "\t" : "") << field->String();
		}
		text << "\n";
	}

	if (!be_clipboard->Lock())
		return;
	be_clipboard->Clear();
	be_clipboard->Data()->AddData("text/plain", B_MIME_TYPE, text.String(),
		text.Length());
	be_clipboard->Commit();
	be_clipboard->Unlock();
}


void
OverviewView::_Update()
{
	if (fReader == NULL)
		return;

	OverviewData data;
	fReader->GetData(data);
	_UpdateStatus(data);
	if (data.memoryTotal == 0) {
		// only Vulkan answered so far
		return;
	}
	_UpdateParts(data);
	_UpdateSystem(data);
	_UpdatePrograms(data);
}


void
OverviewView::_UpdateStatus(const OverviewData& data)
{
	if (data.memoryTotal != 0) {
		BString driver;
		if (data.cardRendersDesktop) {
			r5_graphics_driver_name(data.driverMaker, data.driver, &driver);
			fDesktop->Set(kCardColor, B_TRANSLATE("Hardware accelerated"),
				data.desktopCard, driver);
		} else {
			fDesktop->Set(kProcessorColor,
				B_TRANSLATE("Rendered by the processor"), data.desktopCard,
				driver);
		}

		if (data.video == OVERVIEW_NONE) {
			fVideo->Set(kNoColor, B_TRANSLATE("No video playing"), "", "");
		} else {
			BString film(data.videoFormat);
			film << ", " << size_in_pixels(data.videoWidth, data.videoHeight);
			fVideo->Set(answer_color(data.video), answer_text(data.video),
				data.videoProgram, film);
		}
	}

	if (data.vulkan == OVERVIEW_ASKING) {
		fVulkan->Set(kNoColor, B_TRANSLATE("Checking" B_UTF8_ELLIPSIS), "",
			"");
	} else if (data.vulkan == OVERVIEW_NONE)
		fVulkan->Set(kNoColor, B_TRANSLATE("Not available"), "", "");
	else {
		BString version(B_TRANSLATE("Version %version%"));
		version.ReplaceFirst("%version%", data.vulkanVersion);
		if (!data.vulkanDriver.IsEmpty())
			version << ", " << data.vulkanDriver;
		BString card;
		if (data.vulkan == OVERVIEW_HARDWARE) {
			// With one card it is that one, by the same name as elsewhere.
			card = data.cards.size() == 1 ? data.cards[0].name
				: data.vulkanCard;
		}
		fVulkan->Set(answer_color(data.vulkan), answer_text(data.vulkan),
			card, version);
	}
}


void
OverviewView::_UpdateParts(const OverviewData& data)
{
	fProcessor->SetName(data.processor);
	fProcessor->SetLoad(percent_text(data.processorLoad), data.processorLoad);
	BString text;
	if (data.processorClock >= 100000000) {
		text = number_text(data.processorClock / 1000000000.0, 1);
		text << " GHz";
	}
	fProcessor->SetRow(0, text);
	fProcessor->SetRow(1, temperature_text(data.processorTemperature));
	fProcessor->SetRow(2, data.cores > 0 ? number_text(data.cores, 0)
		: BString());

	while (fCards.size() > data.cards.size()) {
		ValueCard* card = fCards.back();
		fCards.pop_back();
		card->RemoveSelf();
		delete card;
	}
	while (fCards.size() < data.cards.size()) {
		ValueCard* card = new ValueCard(B_TRANSLATE("Graphics card"),
			B_TRANSLATE("Load"));
		card->AddRow(B_TRANSLATE("Memory"));
		card->AddRow(B_TRANSLATE("Clock"));
		card->AddRow(B_TRANSLATE("Temperature"));
		card->AddGlue();
		fCards.push_back(card);
		fParts->AddView(fCards.size(), card, 1);
			// after the processor and the other cards
	}
	for (size_t i = 0; i < fCards.size(); i++) {
		const OverviewCard& info = data.cards[i];
		ValueCard* card = fCards[i];
		BString title(B_TRANSLATE("Graphics card"));
		if (fCards.size() > 1) {
			title = B_TRANSLATE("Graphics card %number%");
			title.ReplaceFirst("%number%", number_text(i + 1, 0));
		}
		card->SetTitle(title);
		card->SetName(info.name);
		card->SetLoad(percent_text(info.load), info.load);
		card->SetRow(0, info.memoryTotal > 0
			? used_of_text(info.memoryUsed, info.memoryTotal)
			: size_text(info.memoryUsed));
		text = "";
		if (info.clock > 0) {
			text = number_text(info.clock / 1000, 0);
			text << " MHz";
		}
		card->SetRow(1, text);
		card->SetRow(2, temperature_text(info.temperature));
	}

	fMemory->SetName(size_text(data.memoryTotal));
	fMemory->SetLoad(size_text(data.memoryUsed),
		float(double(data.memoryUsed) / data.memoryTotal));
	fMemory->SetRow(0, size_text(data.memoryCached));
	fMemory->SetRow(1, data.swapTotal > 0 ? size_text(data.swapUsed)
		: BString());
}


void
OverviewView::_UpdateSystem(const OverviewData& data)
{
	std::vector<BString> values;

	BString network;
	if (data.received >= 0) {
		char rate[64];
		network = B_TRANSLATE_COMMENT("%received% in, %sent% out",
			"network: 1.3 MB/s in, 84 KB/s out");
		network.ReplaceFirst("%received%", BPrivate::string_for_rate(
			data.received, rate, sizeof(rate)));
		network.ReplaceFirst("%sent%", BPrivate::string_for_rate(data.sent,
			rate, sizeof(rate)));
	} else {
		// the first reading: the row has its place already
		network = B_UTF8_ELLIPSIS;
	}
	values.push_back(network);

	BString screen;
	if (data.screenWidth > 0) {
		screen = size_in_pixels(data.screenWidth, data.screenHeight);
		if (data.screenRate > 0) {
			screen << ", " << number_text(roundf(data.screenRate), 0)
				<< " Hz";
		}
	}
	values.push_back(screen);

	values.push_back(duration_text(data.running / 1000000));

	BString disk;
	if (data.diskTotal > 0) {
		disk = B_TRANSLATE("%used% of %total% used");
		disk.ReplaceFirst("%used%", size_text(data.diskUsed));
		disk.ReplaceFirst("%total%", size_text(data.diskTotal));
	}
	values.push_back(disk);

	BString battery;
	if (data.batteryPercent >= 0) {
		battery.SetToFormat("%" B_PRId32 " %%", data.batteryPercent);
		if ((data.batteryState & B_POWER_BATTERY_CHARGING) != 0)
			battery << ", " << B_TRANSLATE("charging");
		else if ((data.batteryState & B_POWER_BATTERY_DISCHARGING) != 0
			&& data.batteryTimeLeft > 0) {
			BString left(B_TRANSLATE("%time% left"));
			left.ReplaceFirst("%time%", duration_text(data.batteryTimeLeft));
			battery << ", " << left;
		}
	}
	values.push_back(battery);

	BString power;
	if (data.powerUse > 0) {
		power = number_text(data.powerUse / 1000.0, 1);
		power << " W";
	}
	values.push_back(power);

	fSystem->SetRows(values);
}


void
OverviewView::_UpdatePrograms(const OverviewData& data)
{
	bool hasCards = !data.cards.empty();
	if (hasCards != fHasCards) {
		fHasCards = hasCards;
		fPrograms->SetColumnVisible(fColumns[kCardColumn], hasCards);
		fPrograms->SetColumnVisible(fColumns[kVideoColumn], hasCards);
		fPrograms->FitColumns();
	}

	std::map<team_id, BRow*> gone(fRows);
	for (size_t i = 0; i < data.programs.size(); i++) {
		const OverviewProgram& program = data.programs[i];
		gone.erase(program.team);
		const char* name = program.isDesktop ? B_TRANSLATE("Desktop")
			: program.name.String();

		struct {
			BString	text;
			double	number;
		} values[] = {
			{ percent_text(program.load), roundf(program.load * 100) },
			// nothing for a team of root: its areas are not for this user
			{ program.memory > 0 ? size_text(program.memory) : BString(),
				(double)program.memory },
			{ percent_text(program.cardLoad),
				roundf(program.cardLoad * 100) },
			{ answer_text(program.video), (double)program.video }
		};

		std::map<team_id, BRow*>::iterator found = fRows.find(program.team);
		BRow* row = found != fRows.end() ? found->second : NULL;
		bool isNew = row == NULL;
		if (isNew) {
			row = new BRow(px(22));
			row->SetField(new IconField(name, r5_file_icon_bitmap(
				program.path, px(16)), program.team), kNameColumn);
			fRows[program.team] = row;
		}

		bool changed = false;
		for (int32 column = kLoadColumn; column <= kVideoColumn; column++) {
			const BString& text = values[column - kLoadColumn].text;
			BStringField* field = isNew ? NULL
				: static_cast<BStringField*>(row->GetField(column));
			if (field != NULL && text == field->String())
				continue;
			row->SetField(new NumberField(text,
				values[column - kLoadColumn].number, name, program.team),
				column);
			changed = true;
		}
		if (isNew)
			fPrograms->AddRow(row);
		else if (changed)
			fPrograms->UpdateRow(row);
	}

	std::map<team_id, BRow*>::iterator old;
	for (old = gone.begin(); old != gone.end(); old++) {
		fPrograms->RemoveRow(old->second);
		delete old->second;
		fRows.erase(old->first);
	}
}
