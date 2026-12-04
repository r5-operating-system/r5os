/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _R5_TABLE_H
#define _R5_TABLE_H


#include <GraphicsDefs.h>

#include <document/Block.h>
#include <document/DocumentDefs.h>


namespace BDocumentKit {


class BFlow;


enum table_borders {
	B_TABLE_NO_BORDERS		= 0,
	B_TABLE_ROW_BORDERS		= 1,	// a line between the rows
	B_TABLE_ALL_BORDERS		= 2		// a grid round every cell
};


enum cell_vertical_alignment {
	B_CELL_ALIGN_TOP		= 0,
	B_CELL_ALIGN_MIDDLE		= 1,
	B_CELL_ALIGN_BOTTOM		= 2
};


enum {
	B_TABLE_BANDED			= 0x0001,	// every second row shaded
	B_CELL_SHADED			= 0x0001	// the cell has its own shading
};


// The look of a whole table.
struct table_format {
	int32			header_rows;	// the first rows, drawn as a header.
									// Repeating them on the next page is
									// up to the layout. Writan does not yet.
	int32			borders;		// table_borders
	uint32			flags;			// B_TABLE_BANDED
	rgb_color		border_color;
	rgb_color		header_color;	// shading of the header rows
	rgb_color		band_color;		// shading of every second row
	float			border_width;	// points
	float			cell_padding;	// points on every side of a cell
	uint32			_reserved[6];
};


// The look of one cell. A cell that another cell spans over is covered:
// it keeps its text, but is not shown.
struct table_cell_format {
	uint32			flags;			// B_CELL_SHADED
	rgb_color		shading;
	int32			vertical_alignment;	// cell_vertical_alignment
	int32			column_span;	// 1: the cell alone
	int32			row_span;
	uint32			_reserved[4];
};


void	default_table_format(table_format* format);
void	default_table_cell_format(table_cell_format* format);


// A table: rows of cells, each cell a flow of paragraphs. Cells are counted
// row by row from 0; document_location::cell is that index plus 1.
class BTable : public BBlock {
public:
								// `rows` by `columns` cells, each with one
								// empty paragraph in `text`, the columns
								// sharing `width` points.
								BTable(int32 rows, int32 columns,
									float width,
									const character_attributes& text);
								BTable(const BTable& other);
	virtual						~BTable();

			status_t			InitCheck() const;

			int32				CountRows() const;
			int32				CountColumns() const;
			int32				CountCells() const;

			float				ColumnWidth(int32 column) const;
			void				SetColumnWidth(int32 column, float width);
			float				Width() const;

			const table_format&	Format() const;
			void				SetFormat(const table_format& format);

			BFlow*				CellAt(int32 row, int32 column) const;
			BFlow*				CellAt(int32 index) const;
			const table_cell_format& CellFormat(int32 row,
									int32 column) const;
			void				SetCellFormat(int32 row, int32 column,
									const table_cell_format& format);

			// Every row has a cell in every column; new cells get one
			// empty paragraph in `text`. A table keeps at least one row
			// and one column.
			status_t			InsertRow(int32 index,
									const character_attributes& text);
			status_t			RemoveRow(int32 index);
			status_t			InsertColumn(int32 index, float width,
									const character_attributes& text);
			status_t			RemoveColumn(int32 index);

	virtual	BBlock*				Clone() const;
	virtual	status_t			Archive(BMessage* archive) const;
			status_t			SetTo(const BMessage* archive);

			// Format version 5. A height of 0 is automatic. A row that
			// may not break stays on one page; Writan already keeps a row
			// together, and the flag is kept for Word.
			float				RowHeight(int32 row) const;
			void				SetRowHeight(int32 row, float height);
			bool				RowMayBreak(int32 row) const;
			void				SetRowMayBreak(int32 row, bool may);

private:
			BTable&				operator=(const BTable&);

			struct Data;

			Data*				fData;
			uint32				_reserved[4];
};


}	// namespace BDocumentKit


#endif	// _R5_TABLE_H
