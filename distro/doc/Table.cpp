/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include <document/Table.h>

#include <Message.h>

#include <document/DocumentLimits.h>
#include <document/Flow.h>
#include <document/Paragraph.h>

#include <algorithm>
#include <new>
#include <vector>


namespace BDocumentKit {


static const int32 kMaxRows = kMaxTableRows;
static const int32 kMaxColumns = kMaxTableColumns;


void
default_table_format(table_format* format)
{
	*format = table_format();
	format->header_rows = 0;
	format->borders = B_TABLE_ALL_BORDERS;
	format->flags = 0;
	format->border_color = make_color(0x99, 0x99, 0x99, 255);
	format->header_color = make_color(0xe8, 0xee, 0xf6, 255);
	format->band_color = make_color(0xf4, 0xf6, 0xf9, 255);
	format->border_width = 0.5f;
	format->cell_padding = 4;
}


void
default_table_cell_format(table_cell_format* format)
{
	*format = table_cell_format();
	format->flags = 0;
	format->shading = make_color(255, 255, 255, 255);
	format->vertical_alignment = B_CELL_ALIGN_TOP;
	format->column_span = 1;
	format->row_span = 1;
}


struct BTable::Data {
	int32							rows;
	int32							columns;
	std::vector<float>				widths;
	table_format					format;
	std::vector<BFlow*>				cells;
	std::vector<table_cell_format>	cellFormats;
	std::vector<float>				rowHeight;
	std::vector<bool>				rowMayBreak;

	Data()
		:
		rows(0),
		columns(0)
	{
		default_table_format(&format);
	}

	~Data()
	{
		Clear();
	}

	void Clear()
	{
		for (size_t i = 0; i < cells.size(); i++)
			delete cells[i];
		cells.clear();
		cellFormats.clear();
	}
};


static BFlow*
new_cell(const character_attributes& text)
{
	BFlow* flow = new(std::nothrow) BFlow;
	if (flow == NULL)
		return NULL;
	BParagraph* paragraph = new(std::nothrow) BParagraph(text);
	if (paragraph == NULL || flow->AddBlock(paragraph) != B_OK) {
		delete paragraph;
		delete flow;
		return NULL;
	}
	return flow;
}


BTable::BTable(int32 rows, int32 columns, float width,
	const character_attributes& text)
	:
	BBlock(B_TABLE_BLOCK),
	fData(new(std::nothrow) Data)
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		for (int32 i = 0; i < 4; i++)
			_reserved[i] = 0;
		if (fData == NULL)
			return;
		rows = std::max<int32>(1, std::min(rows, kMaxRows));
		columns = std::max<int32>(1, std::min(columns, kMaxColumns));
		if (!table_fits(rows, columns))
			rows = std::max<int32>(1, (int32)((int64)kMaxTableCells / columns));
		fData->rows = rows;
		fData->columns = columns;
		fData->widths.assign(columns, width > 0 ? width / columns : 72);
		table_cell_format cellFormat;
		default_table_cell_format(&cellFormat);
		for (int32 i = 0; i < rows * columns; i++) {
			BFlow* cell = new_cell(text);
			if (cell == NULL) {
				delete fData;
				fData = NULL;
				return;
			}
			fData->cells.push_back(cell);
			fData->cellFormats.push_back(cellFormat);
		}
	} catch (const std::bad_alloc&) {
		delete fData;
		fData = NULL;
	}
}


BTable::BTable(const BTable& other)
	:
	BBlock(B_TABLE_BLOCK),
	fData(new(std::nothrow) Data)
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		for (int32 i = 0; i < 4; i++)
			_reserved[i] = 0;
		if (fData == NULL || other.fData == NULL)
			return;
		fData->rows = other.fData->rows;
		fData->columns = other.fData->columns;
		fData->widths = other.fData->widths;
		fData->format = other.fData->format;
		fData->cellFormats = other.fData->cellFormats;
		fData->rowHeight = other.fData->rowHeight;
		fData->rowMayBreak = other.fData->rowMayBreak;
		for (size_t i = 0; i < other.fData->cells.size(); i++) {
			BFlow* cell = new(std::nothrow) BFlow(*other.fData->cells[i]);
			if (cell == NULL) {
				delete fData;
				fData = NULL;
				return;
			}
			fData->cells.push_back(cell);
		}
	} catch (const std::bad_alloc&) {
		delete fData;
		fData = NULL;
	}
}


BTable::~BTable()
{
	delete fData;
}


status_t
BTable::InitCheck() const
{
	return fData != NULL ? B_OK : B_NO_MEMORY;
}


int32
BTable::CountRows() const
{
	return fData != NULL ? fData->rows : 0;
}


int32
BTable::CountColumns() const
{
	return fData != NULL ? fData->columns : 0;
}


int32
BTable::CountCells() const
{
	return fData != NULL ? (int32)fData->cells.size() : 0;
}


float
BTable::ColumnWidth(int32 column) const
{
	if (fData == NULL || column < 0 || column >= fData->columns)
		return 0;
	return fData->widths[column];
}


void
BTable::SetColumnWidth(int32 column, float width)
{
	// Review 2.16: no width that is not a number or out of a page.
	if (fData == NULL || column < 0 || column >= fData->columns
		|| !finite_in(width, 0, 14400))
		return;
	fData->widths[column] = std::max(9.0f, width);
}


float
BTable::Width() const
{
	float width = 0;
	for (int32 i = 0; fData != NULL && i < fData->columns; i++)
		width += fData->widths[i];
	return width;
}


const table_format&
BTable::Format() const
{
	return fData->format;
}


void
BTable::SetFormat(const table_format& format)
{
	fData->format = format;
	if (fData->format.header_rows < 0)
		fData->format.header_rows = 0;
	if (fData->format.header_rows > fData->rows)
		fData->format.header_rows = fData->rows;
}


BFlow*
BTable::CellAt(int32 row, int32 column) const
{
	if (fData == NULL || row < 0 || row >= fData->rows || column < 0
		|| column >= fData->columns)
		return NULL;
	return fData->cells[row * fData->columns + column];
}


BFlow*
BTable::CellAt(int32 index) const
{
	if (fData == NULL || index < 0 || index >= (int32)fData->cells.size())
		return NULL;
	return fData->cells[index];
}


const table_cell_format&
BTable::CellFormat(int32 row, int32 column) const
{
	// Review 3.11: set once, and read by any thread.
	static const table_cell_format sDefault = []() {
		table_cell_format c;
		default_table_cell_format(&c);
		return c;
	}();
	if (fData == NULL || row < 0 || row >= fData->rows || column < 0
		|| column >= fData->columns
		|| row * fData->columns + column >= (int32)fData->cellFormats.size())
		return sDefault;
	return fData->cellFormats[row * fData->columns + column];
}


void
BTable::SetCellFormat(int32 row, int32 column,
	const table_cell_format& format)
{
	if (fData == NULL || row < 0 || row >= fData->rows || column < 0
		|| column >= fData->columns
		|| row * fData->columns + column >= (int32)fData->cellFormats.size())
		return;
	table_cell_format& cell = fData->cellFormats[row * fData->columns
		+ column];
	cell = format;
	cell.column_span = std::max<int32>(1,
		std::min(cell.column_span, fData->columns - column));
	cell.row_span = std::max<int32>(1,
		std::min(cell.row_span, fData->rows - row));
}


status_t
BTable::InsertRow(int32 index, const character_attributes& text)
{
	if (fData == NULL || !table_fits(fData->rows + 1, fData->columns))
		return B_BAD_VALUE;
	if (index < 0 || index > fData->rows)
		index = fData->rows;
	// Review 3.11: the new row is built apart and swapped in at once, so a
	// table without memory keeps its rows and cells in step.
	std::vector<BFlow*> cells;
	try {
		for (int32 c = 0; c < fData->columns; c++) {
			BFlow* cell = new_cell(text);
			if (cell == NULL)
				throw std::bad_alloc();
			cells.push_back(cell);
		}
		int32 at = index * fData->columns;
		std::vector<BFlow*> newCells(fData->cells);
		newCells.insert(newCells.begin() + at, cells.begin(), cells.end());
		// The new row looks like the one it was added next to.
		std::vector<table_cell_format> formats;
		int32 like = index > 0 ? index - 1 : (fData->rows > 0 ? 0 : -1);
		for (int32 c = 0; c < fData->columns; c++) {
			table_cell_format format;
			default_table_cell_format(&format);
			if (like >= 0) {
				format = fData->cellFormats[like * fData->columns + c];
				format.column_span = 1;
				format.row_span = 1;
			}
			formats.push_back(format);
		}
		std::vector<table_cell_format> newFormats(fData->cellFormats);
		newFormats.insert(newFormats.begin() + at, formats.begin(),
			formats.end());
		std::vector<float> heights(fData->rowHeight);
		if ((int32)heights.size() < fData->rows)
			heights.resize(fData->rows, 0);
		heights.insert(heights.begin() + index, 0);
		std::vector<bool> mayBreak(fData->rowMayBreak);
		if ((int32)mayBreak.size() < fData->rows)
			mayBreak.resize(fData->rows, true);
		mayBreak.insert(mayBreak.begin() + index, true);

		fData->cells.swap(newCells);
		fData->cellFormats.swap(newFormats);
		fData->rowHeight.swap(heights);
		fData->rowMayBreak.swap(mayBreak);
	} catch (...) {
		for (size_t i = 0; i < cells.size(); i++)
			delete cells[i];
		return B_NO_MEMORY;
	}
	fData->rows++;
	return B_OK;
}


status_t
BTable::RemoveRow(int32 index)
{
	if (fData == NULL || fData->rows <= 1 || index < 0
		|| index >= fData->rows)
		return B_BAD_VALUE;
	int32 at = index * fData->columns;
	// A merged cell that starts in this row goes on from the row below,
	// with its look.
	if (index + 1 < fData->rows) {
		for (int32 c = 0; c < fData->columns; c++) {
			table_cell_format format = fData->cellFormats[at + c];
			if (format.row_span <= 1)
				continue;
			format.row_span--;
			fData->cellFormats[at + fData->columns + c] = format;
		}
	}
	for (int32 c = 0; c < fData->columns; c++)
		delete fData->cells[at + c];
	fData->cells.erase(fData->cells.begin() + at,
		fData->cells.begin() + at + fData->columns);
	fData->cellFormats.erase(fData->cellFormats.begin() + at,
		fData->cellFormats.begin() + at + fData->columns);
	if (index < (int32)fData->rowHeight.size())
		fData->rowHeight.erase(fData->rowHeight.begin() + index);
	if (index < (int32)fData->rowMayBreak.size())
		fData->rowMayBreak.erase(fData->rowMayBreak.begin() + index);
	fData->rows--;
	if (fData->format.header_rows > fData->rows)
		fData->format.header_rows = fData->rows;
	// Spans that ran over the row are one row shorter.
	for (int32 r = 0; r < fData->rows; r++) {
		for (int32 c = 0; c < fData->columns; c++) {
			table_cell_format& format
				= fData->cellFormats[r * fData->columns + c];
			if (r < index && r + format.row_span > index)
				format.row_span--;
			format.row_span = std::max<int32>(1,
				std::min(format.row_span, fData->rows - r));
		}
	}
	return B_OK;
}


status_t
BTable::InsertColumn(int32 index, float width,
	const character_attributes& text)
{
	if (fData == NULL || !table_fits(fData->rows, fData->columns + 1))
		return B_BAD_VALUE;
	if (index < 0 || index > fData->columns)
		index = fData->columns;
	// Review 3.11: as InsertRow().
	std::vector<BFlow*> cells;
	int32 columns = fData->columns + 1;
	std::vector<BFlow*> newCells;
	std::vector<table_cell_format> newFormats;
	std::vector<float> widths;
	try {
		for (int32 r = 0; r < fData->rows; r++) {
			BFlow* cell = new_cell(text);
			if (cell == NULL)
				throw std::bad_alloc();
			cells.push_back(cell);
		}
		for (int32 r = 0; r < fData->rows; r++) {
			for (int32 c = 0; c < columns; c++) {
				if (c == index) {
					newCells.push_back(cells[r]);
					table_cell_format format;
					default_table_cell_format(&format);
					int32 like = index > 0 ? index - 1 : 0;
					if (like < fData->columns) {
						format = fData->cellFormats[r * fData->columns + like];
						format.column_span = 1;
						format.row_span = 1;
					}
					newFormats.push_back(format);
					continue;
				}
				int32 old = c < index ? c : c - 1;
				newCells.push_back(fData->cells[r * fData->columns + old]);
				newFormats.push_back(fData->cellFormats[r * fData->columns
					+ old]);
			}
		}
		widths = fData->widths;
		widths.insert(widths.begin() + std::min<size_t>(index, widths.size()),
			width > 0 ? width : 72);
	} catch (...) {
		for (size_t i = 0; i < cells.size(); i++)
			delete cells[i];
		return B_NO_MEMORY;
	}
	fData->cells.swap(newCells);
	fData->cellFormats.swap(newFormats);
	fData->widths.swap(widths);
	fData->columns = columns;
	return B_OK;
}


status_t
BTable::RemoveColumn(int32 index)
{
	if (fData == NULL || fData->columns <= 1 || index < 0
		|| index >= fData->columns)
		return B_BAD_VALUE;
	std::vector<BFlow*> newCells;
	std::vector<table_cell_format> newFormats;
	int32 columns = fData->columns - 1;
	// Review 3.11: the room first; after that nothing fails.
	try {
		newCells.reserve((size_t)fData->rows * columns);
		newFormats.reserve((size_t)fData->rows * columns);
	} catch (...) {
		return B_NO_MEMORY;
	}
	// A merged cell that starts in this column goes on from the column
	// to its right, with its look.
	if (index + 1 < fData->columns) {
		for (int32 r = 0; r < fData->rows; r++) {
			int32 at = r * fData->columns + index;
			table_cell_format format = fData->cellFormats[at];
			if (format.column_span <= 1)
				continue;
			format.column_span--;
			fData->cellFormats[at + 1] = format;
		}
	}
	for (int32 r = 0; r < fData->rows; r++) {
		for (int32 c = 0; c < fData->columns; c++) {
			int32 at = r * fData->columns + c;
			if (c == index) {
				delete fData->cells[at];
				continue;
			}
			table_cell_format format = fData->cellFormats[at];
			int32 newColumn = c < index ? c : c - 1;
			// Spans that ran over the column are one column shorter.
			if (c < index && c + format.column_span > index)
				format.column_span--;
			format.column_span = std::max<int32>(1,
				std::min(format.column_span, columns - newColumn));
			newCells.push_back(fData->cells[at]);
			newFormats.push_back(format);
		}
	}
	fData->cells.swap(newCells);
	fData->cellFormats.swap(newFormats);
	if (index < (int32)fData->widths.size())
		fData->widths.erase(fData->widths.begin() + index);
	fData->columns = columns;
	return B_OK;
}


BBlock*
BTable::Clone() const
{
	BTable* copy = new(std::nothrow) BTable(*this);
	if (copy != NULL && copy->InitCheck() != B_OK) {
		delete copy;
		return NULL;
	}
	return copy;
}


status_t
BTable::Archive(BMessage* archive) const
{
	if (fData == NULL)
		return B_NO_MEMORY;
	const table_format& f = fData->format;
	status_t status = archive->AddInt32("r5:kind", B_TABLE_BLOCK);
	if (status == B_OK)
		status = archive->AddInt32("rows", fData->rows);
	if (status == B_OK)
		status = archive->AddInt32("columns", fData->columns);
	for (int32 i = 0; status == B_OK && i < fData->columns; i++)
		status = archive->AddFloat("width", fData->widths[i]);
	if (status == B_OK && f.header_rows != 0)
		status = archive->AddInt32("header rows", f.header_rows);
	if (status == B_OK)
		status = archive->AddInt32("borders", f.borders);
	if (status == B_OK && f.flags != 0)
		status = archive->AddInt32("flags", (int32)f.flags);
	if (status == B_OK)
		status = archive->AddColor("border color", f.border_color);
	if (status == B_OK)
		status = archive->AddColor("header color", f.header_color);
	if (status == B_OK)
		status = archive->AddColor("band color", f.band_color);
	if (status == B_OK)
		status = archive->AddFloat("border width", f.border_width);
	if (status == B_OK)
		status = archive->AddFloat("padding", f.cell_padding);
	bool anyHeight = false;
	for (int32 i = 0; i < fData->rows && i < (int32)fData->rowHeight.size();
			i++) {
		if (fData->rowHeight[i] > 0)
			anyHeight = true;
	}
	if (anyHeight) {
		for (int32 i = 0; status == B_OK && i < fData->rows; i++) {
			float height = i < (int32)fData->rowHeight.size()
				? fData->rowHeight[i] : 0;
			status = archive->AddFloat("row height", height);
		}
	}
	for (int32 i = 0; status == B_OK && i < fData->rows; i++) {
		bool may = i >= (int32)fData->rowMayBreak.size()
			|| fData->rowMayBreak[i];
		if (!may)
			status = archive->AddInt32("row no break", i);
	}
	for (size_t i = 0; status == B_OK && i < fData->cells.size(); i++) {
		const table_cell_format& c = fData->cellFormats[i];
		BMessage cell;
		status = fData->cells[i]->Archive(&cell);
		if (status == B_OK && c.flags != 0)
			status = cell.AddInt32("flags", (int32)c.flags);
		if (status == B_OK && (c.flags & B_CELL_SHADED) != 0)
			status = cell.AddColor("shading", c.shading);
		if (status == B_OK && c.vertical_alignment != B_CELL_ALIGN_TOP)
			status = cell.AddInt32("valign", c.vertical_alignment);
		if (status == B_OK && c.column_span > 1)
			status = cell.AddInt32("column span", c.column_span);
		if (status == B_OK && c.row_span > 1)
			status = cell.AddInt32("row span", c.row_span);
		if (status == B_OK)
			status = archive->AddMessage("cell", &cell);
	}
	return status;
}


status_t
BTable::SetTo(const BMessage* archive)
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		if (fData == NULL)
			return B_NO_MEMORY;
		if (archive == NULL
			|| archive->GetInt32("r5:kind", 0) != B_TABLE_BLOCK)
			return B_BAD_VALUE;
		int32 fileRows = archive->GetInt32("rows", 0);
		int32 fileColumns = archive->GetInt32("columns", 0);
		if (fileRows < 1 || fileColumns < 1)
			return B_BAD_DATA;
		// An archive that names far more cells than it holds would fill the
		// rest with empty ones. That is the amplification case, and it is
		// refused. A real table that is only past the cell cap is clipped.
		// Review 5.13: counted, not copied out one by one.
		int32 present = 0;
		type_code type;
		if (archive->GetInfo("cell", &type, &present) != B_OK
			|| type != B_MESSAGE_TYPE)
			present = 0;
		const int64 kMaxClaim = 0x7fffffffffffffffLL;
		if ((int64)fileRows > kMaxClaim / fileColumns)
			return B_BAD_DATA;
		int64 claimed = (int64)fileRows * (int64)fileColumns;
		if (claimed > present && (int64)present * 8 < claimed)
			return B_BAD_DATA;

		int32 columns = std::min(fileColumns, kMaxTableColumns);
		int32 rows = std::min(fileRows, kMaxTableRows);
		// Review 2.16: a table has at least one column.
		if (columns < 1)
			return B_BAD_DATA;
		if ((int64)rows * columns > kMaxTableCells)
			rows = (int32)(kMaxTableCells / columns);
		if (rows < 1)
			return B_BAD_DATA;

		// Review 3.11: the table is read into fresh data; on a failure part
		// way, the table keeps what it was.
		struct Restore {
			Data*&	data;
			Data*	previous;
			bool	keep;

			~Restore()
			{
				if (keep) {
					delete previous;
				} else {
					delete data;
					data = previous;
				}
			}
		};
		Data* fresh = new(std::nothrow) Data;
		if (fresh == NULL)
			return B_NO_MEMORY;
		Restore restore = { fData, fData, false };
		fData = fresh;

		fData->rows = rows;
		fData->columns = columns;
		fData->widths.assign(columns, 72);
		for (int32 i = 0; i < columns; i++) {
			float width = archive->GetFloat("width", i, 72);
			fData->widths[i] = finite_in(width, 9, 14400) ? width : 72;
		}
		table_format& f = fData->format;
		default_table_format(&f);
		f.header_rows = std::max<int32>(0,
			std::min(archive->GetInt32("header rows", 0), rows));
		f.borders = archive->GetInt32("borders", f.borders);
		if (f.borders < B_TABLE_NO_BORDERS || f.borders > B_TABLE_ALL_BORDERS)
			f.borders = B_TABLE_ALL_BORDERS;
		f.flags = (uint32)archive->GetInt32("flags", 0) & B_TABLE_BANDED;
		f.border_color = archive->GetColor("border color", f.border_color);
		f.header_color = archive->GetColor("header color", f.header_color);
		f.band_color = archive->GetColor("band color", f.band_color);
		f.border_width = finite_or(archive->GetFloat("border width",
			f.border_width), 0, 12, 0.5f);
		f.cell_padding = finite_or(archive->GetFloat("padding", f.cell_padding),
			0, 72, 4);
		fData->rowHeight.assign(rows, 0);
		fData->rowMayBreak.assign(rows, true);
		for (int32 i = 0; i < rows; i++) {
			float height = archive->GetFloat("row height", i, 0);
			if (finite_in(height, 0, 14400))
				fData->rowHeight[i] = height;
		}
		int32 noBreak;
		for (int32 i = 0; archive->FindInt32("row no break", i, &noBreak) == B_OK;
				i++) {
			if (noBreak >= 0 && noBreak < rows)
				fData->rowMayBreak[noBreak] = false;
		}

		character_attributes text;
		default_character_attributes(&text);
		BMessage item;
		for (int32 r = 0; r < rows; r++) {
			for (int32 column = 0; column < columns; column++) {
				BFlow* cell = new(std::nothrow) BFlow;
				if (cell == NULL)
					return B_NO_MEMORY;
				table_cell_format c;
				default_table_cell_format(&c);
				int64 src = (int64)r * fileColumns + column;
				if (src >= 0 && src < present
					&& archive->FindMessage("cell", (int32)src, &item) == B_OK) {
					// Review 2.15: a cell that cannot be read (a table nested
					// too deep) makes the table fail.
					status_t status = cell->SetTo(&item);
					if (status != B_OK) {
						delete cell;
						return status;
					}
					c.flags = (uint32)item.GetInt32("flags", 0) & B_CELL_SHADED;
					c.shading = item.GetColor("shading", c.shading);
					c.vertical_alignment = item.GetInt32("valign",
						B_CELL_ALIGN_TOP);
					if (c.vertical_alignment < B_CELL_ALIGN_TOP
						|| c.vertical_alignment > B_CELL_ALIGN_BOTTOM)
						c.vertical_alignment = B_CELL_ALIGN_TOP;
					c.column_span = item.GetInt32("column span", 1);
					c.row_span = item.GetInt32("row span", 1);
				}
				// A cell has a paragraph, so the caret has a place in it.
				bool paragraph = false;
				for (int32 b = 0; b < cell->CountBlocks(); b++) {
					if (cell->BlockAt(b)->Kind() == B_PARAGRAPH_BLOCK)
						paragraph = true;
				}
				if (!paragraph) {
					BParagraph* empty = new(std::nothrow) BParagraph(text);
					if (empty == NULL || cell->AddBlock(empty) != B_OK) {
						delete empty;
						delete cell;
						return B_NO_MEMORY;
					}
				}
				fData->cells.push_back(cell);
				fData->cellFormats.push_back(c);
				SetCellFormat(r, column, c);
			}
		}
		restore.keep = true;
		return B_OK;
	} catch (const std::bad_alloc&) {
		return B_NO_MEMORY;
	}
}


float
BTable::RowHeight(int32 row) const
{
	if (fData == NULL || row < 0 || row >= (int32)fData->rowHeight.size())
		return 0;
	return fData->rowHeight[row];
}


void
BTable::SetRowHeight(int32 row, float height)
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		if (fData == NULL || row < 0 || row >= fData->rows)
			return;
		if ((int32)fData->rowHeight.size() < fData->rows)
			fData->rowHeight.resize(fData->rows, 0);
		if (!finite_in(height, 0, 14400))
			height = 0;
		fData->rowHeight[row] = height;
	} catch (const std::bad_alloc&) {
		return;
	}
}


bool
BTable::RowMayBreak(int32 row) const
{
	if (fData == NULL || row < 0 || row >= (int32)fData->rowMayBreak.size())
		return true;
	return fData->rowMayBreak[row];
}


void
BTable::SetRowMayBreak(int32 row, bool may)
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		if (fData == NULL || row < 0 || row >= fData->rows)
			return;
		if ((int32)fData->rowMayBreak.size() < fData->rows)
			fData->rowMayBreak.resize(fData->rows, true);
		fData->rowMayBreak[row] = may;
	} catch (const std::bad_alloc&) {
		return;
	}
}


}	// namespace BDocumentKit
