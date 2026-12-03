/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _R5_CHART_BLOCK_H
#define _R5_CHART_BLOCK_H


#include <document/Block.h>


namespace BDocumentKit {


enum chart_kind {
	B_CHART_BAR		= 0,	// a group of bars per row
	B_CHART_LINE	= 1,	// a line per series
	B_CHART_PIE		= 2		// the first series as slices
};


enum {
	B_CHART_LEGEND		= 0x0001,	// the series names (pie: the rows)
	B_CHART_VALUES		= 0x0002	// each value written at its bar,
									// point or slice
};


struct chart_format {
	float			width;			// points on the page
	float			height;
	int32			kind;			// chart_kind
	int32			alignment;		// paragraph_alignment on its line
	uint32			flags;			// B_CHART_LEGEND, ...
	uint32			_reserved[6];
};


void	default_chart_format(chart_format* format);


// A chart (format version 3, round 3b). It keeps its own numbers: rows
// (the categories, each with a label) and series (each with a name), a
// value per row and series. The program that shows the page draws it.
class BChartBlock : public BBlock {
public:
	static	const int32			kMaxRows = 100;
	static	const int32			kMaxSeries = 12;

								// Three rows and two series of example
								// numbers.
								BChartBlock();
								BChartBlock(const BChartBlock& other);
	virtual						~BChartBlock();

			status_t			InitCheck() const;

			const chart_format&	Format() const;
			void				SetFormat(const chart_format& format);
			const char*			Title() const;
			void				SetTitle(const char* title);

			int32				CountRows() const;
			int32				CountSeries() const;
			// 1 to kMaxRows and 1 to kMaxSeries; new values are 0.
			status_t			SetSize(int32 rows, int32 series);
			const char*			RowLabel(int32 row) const;
			void				SetRowLabel(int32 row, const char* label);
			const char*			SeriesName(int32 series) const;
			void				SetSeriesName(int32 series,
									const char* name);
			double				Value(int32 row, int32 series) const;
			void				SetValue(int32 row, int32 series,
									double value);

			const char*			AltText() const;
			void				SetAltText(const char* text);

	virtual	BBlock*				Clone() const;
	virtual	status_t			Archive(BMessage* archive) const;
			status_t			SetTo(const BMessage* archive);

private:
			BChartBlock&		operator=(const BChartBlock&);

			struct Private;

			Private*			fData;
			uint32				_reserved[4];
};


}	// namespace BDocumentKit


#endif	// _R5_CHART_BLOCK_H
