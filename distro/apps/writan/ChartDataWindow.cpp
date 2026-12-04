/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "ChartDataWindow.h"

#include <Button.h>
#include <Catalog.h>
#include <GridLayout.h>
#include <LayoutBuilder.h>
#include <NumberFormat.h>
#include <ScrollView.h>
#include <String.h>
#include <TextControl.h>

#include <algorithm>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "WritanDefs.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Chart data"


using namespace BDocumentKit;


namespace Writan {


enum {
	kMsgAddRow		= 'cdar',
	kMsgRemoveRow	= 'cdrr',
	kMsgAddSeries	= 'cdas',
	kMsgRemoveSeries = 'cdrs',
	kMsgDone		= 'cddn'
};


//! A number with the decimal separator of the person's language.
static BString
number_text(double value)
{
	char text[32];
	snprintf(text, sizeof(text), "%.10g", value);
	BString result(text);
	BString decimal = BNumberFormat().GetSeparator(B_DECIMAL_SEPARATOR);
	if (!decimal.IsEmpty() && decimal != ".")
		result.ReplaceFirst(".", decimal);
	return result;
}


/*!	A number as people type it in their language: its decimal separator,
	its digit grouping ("1,234.5" or "1.234,5"), spaces ignored. Returns
	false for text that is not a number; an empty field is 0.
*/
static bool
parse_number(const char* text, double* _value)
{
	BNumberFormat format;
	BString decimal = format.GetSeparator(B_DECIMAL_SEPARATOR);
	BString grouping = format.GetSeparator(B_GROUPING_SEPARATOR);
	if (decimal.IsEmpty())
		decimal = ".";

	BString clean(text);
	clean.RemoveAll(" ");
	clean.RemoveAll("\xc2\xa0");
		// no-break space
	clean.RemoveAll("\xe2\x80\xaf");
		// narrow no-break space, the grouping of some languages
	if (clean.IsEmpty()) {
		*_value = 0;
		return true;
	}
	if (!grouping.IsEmpty() && grouping != decimal)
		clean.RemoveAll(grouping);
	if (decimal != ".") {
		if (clean.FindFirst('.') >= 0)
			return false;
		clean.ReplaceAll(decimal, ".");
	}
	char* end = NULL;
	double value = strtod(clean.String(), &end);
	if (end == clean.String() || *end != '\0' || !isfinite(value))
		return false;
	*_value = value;
	return true;
}


ChartDataWindow::ChartDataWindow(BWindow* parent, const BChartBlock& chart)
	:
	BWindow(BRect(0, 0, 10, 10), B_TRANSLATE("Chart data"),
		B_TITLED_WINDOW_LOOK, B_MODAL_SUBSET_WINDOW_FEEL,
		B_NOT_ZOOMABLE | B_NOT_MINIMIZABLE | B_AUTO_UPDATE_SIZE_LIMITS
			| B_CLOSE_ON_ESCAPE),
	fParent(parent),
	fChart(chart)
{
	AddToSubset(parent);
	fScroll = new BScrollView("grid", NULL, 0, true, true, B_NO_BORDER);
	fAddRow = new BButton("add row", B_TRANSLATE("Add row"),
		new BMessage(kMsgAddRow));
	fRemoveRow = new BButton("remove row", B_TRANSLATE("Remove row"),
		new BMessage(kMsgRemoveRow));
	fAddSeries = new BButton("add series", B_TRANSLATE("Add series"),
		new BMessage(kMsgAddSeries));
	fRemoveSeries = new BButton("remove series",
		B_TRANSLATE("Remove series"), new BMessage(kMsgRemoveSeries));
	BButton* cancel = new BButton("cancel", B_TRANSLATE("Cancel"),
		new BMessage(B_QUIT_REQUESTED));
	BButton* done = new BButton("done", B_TRANSLATE("OK"),
		new BMessage(kMsgDone));
	SetDefaultButton(done);

	BLayoutBuilder::Group<>(this, B_VERTICAL)
		.SetInsets(B_USE_WINDOW_SPACING)
		.Add(fScroll)
		.AddGroup(B_HORIZONTAL)
			.Add(fAddRow)
			.Add(fRemoveRow)
			.AddStrut(B_USE_DEFAULT_SPACING)
			.Add(fAddSeries)
			.Add(fRemoveSeries)
			.AddGlue()
		.End()
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(cancel)
			.Add(done)
		.End();
	_Build();
	CenterIn(parent->Frame());
}


BTextControl*&
ChartDataWindow::_Field(int32 row, int32 series)
{
	// Row -1 holds the series names, series -1 the row labels.
	return fFields[(row + 1) * (fChart.CountSeries() + 1) + series + 1];
}


void
ChartDataWindow::_Build()
{
	int32 rows = fChart.CountRows();
	int32 series = fChart.CountSeries();
	float scale = be_plain_font->Size() / 12;
	fFields.assign((rows + 1) * (series + 1), NULL);

	BView* grid = new BView("cells", B_SUPPORTS_LAYOUT);
	BGridLayout* layout = new BGridLayout(roundf(4 * scale),
		roundf(4 * scale));
	grid->SetLayout(layout);
	layout->SetInsets(roundf(4 * scale));
	for (int32 r = -1; r < rows; r++) {
		for (int32 s = -1; s < series; s++) {
			if (r < 0 && s < 0)
				continue;
			const char* text = r < 0 ? fChart.SeriesName(s)
				: s < 0 ? fChart.RowLabel(r) : NULL;
			BString value = text != NULL ? BString(text)
				: number_text(fChart.Value(r, s));
			BTextControl* field = new BTextControl(NULL, NULL, value, NULL);
			if (r >= 0 && s >= 0)
				field->SetAlignment(B_ALIGN_LEFT, B_ALIGN_RIGHT);
			field->TextView()->SetExplicitMinSize(BSize(
				roundf((s < 0 ? 110 : 72) * scale), B_SIZE_UNSET));
			layout->AddView(field, s + 1, r + 1);
			_Field(r, s) = field;
		}
	}

	BView* old = fScroll->Target();
	fScroll->SetTarget(grid);
	if (old != NULL) {
		old->RemoveSelf();
		delete old;
	}
	// Room for about 8 series and 12 rows; more scroll.
	BSize preferred = grid->PreferredSize();
	fScroll->SetExplicitPreferredSize(BSize(
		std::min(preferred.Width() + B_V_SCROLL_BAR_WIDTH + 2, 760 * scale),
		std::min(preferred.Height() + B_H_SCROLL_BAR_HEIGHT + 2,
			400 * scale)));
	fScroll->SetExplicitMinSize(BSize(std::min(preferred.Width(),
		300 * scale) + B_V_SCROLL_BAR_WIDTH + 2,
		std::min(preferred.Height(), 400 * scale) + B_H_SCROLL_BAR_HEIGHT
			+ 2));
	_UpdateButtons();
	InvalidateLayout(true);
	BTextControl* first = rows > 0 && series > 0 ? _Field(0, 0) : NULL;
	if (first != NULL)
		first->MakeFocus(true);
}


/*!	Reads the fields into the chart. A field that is not a number is
	marked and keeps its text; then this returns false and the chart is
	not changed for that field.
*/
bool
ChartDataWindow::_Read()
{
	int32 rows = fChart.CountRows();
	int32 series = fChart.CountSeries();
	BTextControl* firstInvalid = NULL;
	for (int32 s = 0; s < series; s++)
		fChart.SetSeriesName(s, _Field(-1, s)->Text());
	for (int32 r = 0; r < rows; r++) {
		fChart.SetRowLabel(r, _Field(r, -1)->Text());
		for (int32 s = 0; s < series; s++) {
			BTextControl* field = _Field(r, s);
			double value;
			bool valid = parse_number(field->Text(), &value);
			field->MarkAsInvalid(!valid);
			if (valid)
				fChart.SetValue(r, s, value);
			else if (firstInvalid == NULL)
				firstInvalid = field;
		}
	}
	if (firstInvalid != NULL) {
		firstInvalid->MakeFocus(true);
		return false;
	}
	return true;
}


void
ChartDataWindow::_UpdateButtons()
{
	fAddRow->SetEnabled(fChart.CountRows() < BChartBlock::kMaxRows);
	fRemoveRow->SetEnabled(fChart.CountRows() > 1);
	fAddSeries->SetEnabled(fChart.CountSeries() < BChartBlock::kMaxSeries);
	fRemoveSeries->SetEnabled(fChart.CountSeries() > 1);
}


void
ChartDataWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgAddRow:
		case kMsgRemoveRow:
		case kMsgAddSeries:
		case kMsgRemoveSeries:
		{
			if (!_Read())
				break;
			int32 rows = fChart.CountRows();
			int32 series = fChart.CountSeries();
			if (message->what == kMsgAddRow)
				rows++;
			else if (message->what == kMsgRemoveRow)
				rows--;
			else if (message->what == kMsgAddSeries)
				series++;
			else
				series--;
			if (fChart.SetSize(rows, series) == B_OK)
				_Build();
			break;
		}
		case kMsgDone:
		{
			if (!_Read())
				break;
			BMessage archive;
			if (fChart.Archive(&archive) != B_OK)
				break;
			BMessage data(MSG_CHART_DATA_SET);
			data.AddMessage("chart", &archive);
			fParent.SendMessage(&data);
			Quit();
			break;
		}
		default:
			BWindow::MessageReceived(message);
			break;
	}
}


}	// namespace Writan
