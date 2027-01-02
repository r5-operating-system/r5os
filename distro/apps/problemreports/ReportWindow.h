/*
 * SPDX-FileCopyrightText: 2026-2027 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef REPORT_WINDOW_H
#define REPORT_WINDOW_H


#include <Window.h>

#include "ReportStore.h"

class BCheckBox;
class BFilePanel;

namespace BAppearanceKit {
	class BRichTextView;
}


// The text of one report.
class ReportWindow : public BWindow {
public:
								ReportWindow(const Report& report,
									BRect parent);
	virtual						~ReportWindow();

	virtual	void				MessageReceived(BMessage* message);

			const BString&		Path() const { return fReport.path; }

private:
			void				_ShowText();
			void				_Save(const BMessage& message);

			Report				fReport;
			BString				fText;
			BString				fShown;
			BAppearanceKit::BRichTextView* fView;
			BCheckBox*			fWithoutNames;
			BFilePanel*			fPanel;
};


#endif	// REPORT_WINDOW_H
