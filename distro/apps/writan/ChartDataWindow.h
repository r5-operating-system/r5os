/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef WRITAN_CHART_DATA_WINDOW_H
#define WRITAN_CHART_DATA_WINDOW_H


#include <Messenger.h>
#include <Window.h>

#include <document/ChartBlock.h>

#include <vector>


class BButton;
class BScrollView;
class BTextControl;


namespace Writan {


// The numbers of a chart in a small grid: the series across, the rows down,
// their names in the first row and column. OK sends MSG_CHART_DATA_SET with
// the chart's archive as message "chart" to the parent.
class ChartDataWindow : public BWindow {
public:
								ChartDataWindow(BWindow* parent,
									const BDocumentKit::BChartBlock& chart);

	virtual	void				MessageReceived(BMessage* message);

private:
			BTextControl*&		_Field(int32 row, int32 series);
			void				_Build();
			void				_Read();
			void				_UpdateButtons();

			BMessenger			fParent;
			BDocumentKit::BChartBlock fChart;
			BScrollView*		fScroll;
			std::vector<BTextControl*> fFields;
			BButton*			fAddRow;
			BButton*			fRemoveRow;
			BButton*			fAddSeries;
			BButton*			fRemoveSeries;
};


}	// namespace Writan


#endif	// WRITAN_CHART_DATA_WINDOW_H
