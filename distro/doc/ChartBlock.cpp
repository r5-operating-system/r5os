/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include <document/ChartBlock.h>

#include <Message.h>
#include <String.h>

#include <document/DocumentDefs.h>

#include <algorithm>
#include <math.h>
#include <new>
#include <vector>


namespace BDocumentKit {


void
default_chart_format(chart_format* format)
{
	*format = chart_format();
	format->width = 288;
	format->height = 180;
	format->kind = B_CHART_BAR;
	format->alignment = B_PARAGRAPH_ALIGN_LEFT;
	format->flags = B_CHART_LEGEND;
}


struct BChartBlock::Private {
	chart_format			format;
	BString					title;
	std::vector<BString>	rows;
	std::vector<BString>	series;
	std::vector<double>		values;		// row by row
	BString					altText;
};


BChartBlock::BChartBlock()
	:
	BBlock(B_CHART_BLOCK),
	fData(NULL)
{
	for (int32 i = 0; i < 4; i++)
		_reserved[i] = 0;
	try {
		fData = new Private;
		default_chart_format(&fData->format);
		static const char* kRows[] = { "A", "B", "C" };
		static const double kValues[] = { 4, 3, 6, 5, 2, 4 };
		for (int32 r = 0; r < 3; r++)
			fData->rows.push_back(kRows[r]);
		fData->series.push_back("1");
		fData->series.push_back("2");
		fData->values.assign(kValues, kValues + 6);
	} catch (...) {
		delete fData;
		fData = NULL;
	}
}


BChartBlock::BChartBlock(const BChartBlock& other)
	:
	BBlock(B_CHART_BLOCK),
	fData(NULL)
{
	for (int32 i = 0; i < 4; i++)
		_reserved[i] = 0;
	if (other.fData == NULL)
		return;
	try {
		fData = new Private(*other.fData);
	} catch (...) {
		fData = NULL;
	}
}


BChartBlock::~BChartBlock()
{
	delete fData;
}


status_t
BChartBlock::InitCheck() const
{
	return fData != NULL ? B_OK : B_NO_MEMORY;
}


const chart_format&
BChartBlock::Format() const
{
	static chart_format sEmpty;
	return fData != NULL ? fData->format : sEmpty;
}


void
BChartBlock::SetFormat(const chart_format& format)
{
	if (fData == NULL)
		return;
	chart_format f = format;
	f.width = std::max(36.0f, std::min(14400.0f, f.width));
	f.height = std::max(36.0f, std::min(14400.0f, f.height));
	if (f.kind < B_CHART_BAR || f.kind > B_CHART_PIE)
		f.kind = B_CHART_BAR;
	if (f.alignment < B_PARAGRAPH_ALIGN_LEFT
		|| f.alignment > B_PARAGRAPH_ALIGN_JUSTIFY)
		f.alignment = B_PARAGRAPH_ALIGN_LEFT;
	f.flags &= B_CHART_LEGEND | B_CHART_VALUES;
	fData->format = f;
}


const char*
BChartBlock::Title() const
{
	return fData != NULL ? fData->title.String() : "";
}


void
BChartBlock::SetTitle(const char* title)
{
	if (fData != NULL)
		fData->title = title != NULL ? title : "";
}


int32
BChartBlock::CountRows() const
{
	return fData != NULL ? (int32)fData->rows.size() : 0;
}


int32
BChartBlock::CountSeries() const
{
	return fData != NULL ? (int32)fData->series.size() : 0;
}


status_t
BChartBlock::SetSize(int32 rows, int32 series)
{
	if (fData == NULL)
		return B_NO_MEMORY;
	if (rows < 1 || rows > kMaxRows || series < 1 || series > kMaxSeries)
		return B_BAD_VALUE;
	try {
		// Review 3.11: built apart and swapped in together, so a chart
		// without memory keeps its old size.
		std::vector<double> values(rows * series, 0);
		int32 oldSeries = CountSeries();
		for (int32 r = 0; r < std::min(rows, CountRows()); r++) {
			for (int32 s = 0; s < std::min(series, oldSeries); s++)
				values[r * series + s] = fData->values[r * oldSeries + s];
		}
		std::vector<BString> labels(fData->rows);
		while ((int32)labels.size() < rows) {
			BString label;
			label << (int32)labels.size() + 1;
			labels.push_back(label);
		}
		labels.resize(rows);
		std::vector<BString> names(fData->series);
		while ((int32)names.size() < series) {
			BString name;
			name << (int32)names.size() + 1;
			names.push_back(name);
		}
		names.resize(series);
		fData->rows.swap(labels);
		fData->series.swap(names);
		fData->values.swap(values);
	} catch (...) {
		return B_NO_MEMORY;
	}
	return B_OK;
}


const char*
BChartBlock::RowLabel(int32 row) const
{
	if (fData == NULL || row < 0 || row >= CountRows())
		return NULL;
	return fData->rows[row].String();
}


void
BChartBlock::SetRowLabel(int32 row, const char* label)
{
	if (fData != NULL && row >= 0 && row < CountRows())
		fData->rows[row] = label != NULL ? label : "";
}


const char*
BChartBlock::SeriesName(int32 series) const
{
	if (fData == NULL || series < 0 || series >= CountSeries())
		return NULL;
	return fData->series[series].String();
}


void
BChartBlock::SetSeriesName(int32 series, const char* name)
{
	if (fData != NULL && series >= 0 && series < CountSeries())
		fData->series[series] = name != NULL ? name : "";
}


double
BChartBlock::Value(int32 row, int32 series) const
{
	if (fData == NULL || row < 0 || row >= CountRows() || series < 0
		|| series >= CountSeries())
		return 0;
	return fData->values[row * CountSeries() + series];
}


void
BChartBlock::SetValue(int32 row, int32 series, double value)
{
	if (fData == NULL || row < 0 || row >= CountRows() || series < 0
		|| series >= CountSeries())
		return;
	fData->values[row * CountSeries() + series] = isfinite(value) ? value : 0;
}


const char*
BChartBlock::AltText() const
{
	return fData != NULL ? fData->altText.String() : "";
}


void
BChartBlock::SetAltText(const char* text)
{
	if (fData != NULL)
		fData->altText = text != NULL ? text : "";
}


BBlock*
BChartBlock::Clone() const
{
	BChartBlock* copy = new(std::nothrow) BChartBlock(*this);
	if (copy != NULL && copy->InitCheck() != B_OK) {
		delete copy;
		return NULL;
	}
	return copy;
}


status_t
BChartBlock::Archive(BMessage* archive) const
{
	if (fData == NULL)
		return B_NO_MEMORY;
	const chart_format& f = fData->format;
	status_t status = archive->AddInt32("r5:kind", B_CHART_BLOCK);
	if (status == B_OK)
		status = archive->AddInt32("chart", f.kind);
	if (status == B_OK)
		status = archive->AddFloat("width", f.width);
	if (status == B_OK)
		status = archive->AddFloat("height", f.height);
	if (status == B_OK && f.alignment != B_PARAGRAPH_ALIGN_LEFT)
		status = archive->AddInt32("align", f.alignment);
	if (status == B_OK)
		status = archive->AddInt32("flags", (int32)f.flags);
	if (status == B_OK && !fData->title.IsEmpty())
		status = archive->AddString("title", fData->title);
	for (size_t r = 0; status == B_OK && r < fData->rows.size(); r++)
		status = archive->AddString("row", fData->rows[r]);
	for (size_t s = 0; status == B_OK && s < fData->series.size(); s++)
		status = archive->AddString("series", fData->series[s]);
	for (size_t v = 0; status == B_OK && v < fData->values.size(); v++)
		status = archive->AddDouble("value", fData->values[v]);
	if (status == B_OK && !fData->altText.IsEmpty())
		status = archive->AddString("alt", fData->altText);
	return status;
}


status_t
BChartBlock::SetTo(const BMessage* archive)
{
	if (fData == NULL)
		return B_NO_MEMORY;
	if (archive == NULL
		|| archive->GetInt32("r5:kind", 0) != B_CHART_BLOCK)
		return B_BAD_VALUE;
	chart_format f;
	default_chart_format(&f);
	f.kind = archive->GetInt32("chart", B_CHART_BAR);
	f.width = archive->GetFloat("width", f.width);
	f.height = archive->GetFloat("height", f.height);
	if (!(f.width >= 36 && f.width <= 14400))
		f.width = 288;
	if (!(f.height >= 36 && f.height <= 14400))
		f.height = 180;
	f.alignment = archive->GetInt32("align", B_PARAGRAPH_ALIGN_LEFT);
	f.flags = (uint32)archive->GetInt32("flags", (int32)f.flags);
	SetFormat(f);
	fData->title = archive->GetString("title", "");

	type_code type;
	int32 rows = 0;
	int32 series = 0;
	archive->GetInfo("row", &type, &rows);
	archive->GetInfo("series", &type, &series);
	if (rows < 1 || rows > kMaxRows || series < 1 || series > kMaxSeries)
		return B_BAD_DATA;
	status_t status = SetSize(rows, series);
	if (status != B_OK)
		return status;
	for (int32 r = 0; r < rows; r++)
		fData->rows[r] = archive->GetString("row", r, "");
	for (int32 s = 0; s < series; s++)
		fData->series[s] = archive->GetString("series", s, "");
	for (int32 v = 0; v < rows * series; v++) {
		double value = 0;
		archive->FindDouble("value", v, &value);
		fData->values[v] = isfinite(value) ? value : 0;
	}
	fData->altText = archive->GetString("alt", "");
	return B_OK;
}


}	// namespace BDocumentKit
