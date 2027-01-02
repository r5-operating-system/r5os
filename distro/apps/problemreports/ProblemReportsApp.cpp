/*
 * SPDX-FileCopyrightText: 2026-2027 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Problem Reports (docs/design/problem-reports-mockup/README.md): what an app
 * or R5 left behind when it stopped, in one place. debug_server starts this
 * program too, to save a report (SaveReport.cpp).
 */


#include "ProblemReports.h"

#include <AboutPanel.h>
#include <Alert.h>
#include <Application.h>
#include <Catalog.h>
#include <Clipboard.h>
#include <Url.h>

#include <string.h>

#include "MainWindow.h"
#include "PrivateNames.h"
#include "ReportStore.h"
#include "ReportWindow.h"
#include "SaveReport.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Problem Reports"


static const char* const kNewIssue
	= "https://github.com/r5-operating-system/r5os/issues/new";
// GitHub takes 65536 characters, and the person writes something as well.
static const int32 kMaxIssueChars = 60000;


void
show_error(const char* text, status_t status)
{
	BString message(text);
	message << "\n" << strerror(status);
	BAlert* alert = new BAlert(B_TRANSLATE_SYSTEM_NAME("Problem Reports"),
		message, B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL, B_STOP_ALERT);
	alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
	alert->Go(NULL);
}


BString
text_without_names(const BString& text)
{
	PrivateNames names;
	names.AddThisComputer();
	BString result;
	names.Replace(text, result);
	return result;
}


// The memory map and the semaphores are most of a large report and seldom
// needed, so they go first when it is too long for an issue.
static BString
shorten(const BString& text)
{
	BString result(text);
	static const char* const kParts[] = { "\nAreas:\n", "\nSemaphores:\n" };
	for (size_t i = 0; i < B_COUNT_OF(kParts)
			&& result.CountChars() > kMaxIssueChars; i++) {
		const int32 start = result.FindFirst(kParts[i]);
		if (start < 0)
			continue;
		const int32 from = start + strlen(kParts[i]);
		int32 end = result.Length();
		static const char* const kNext[] = { "\nSemaphores:\n",
			"\nSystem log:\n" };
		for (size_t j = 0; j < B_COUNT_OF(kNext); j++) {
			const int32 next = result.FindFirst(kNext[j], from);
			if (next >= 0)
				end = std::min(end, next);
		}
		result.Remove(from, end - from);
		result.Insert("\t(left out)\n", from);
	}
	if (result.CountChars() > kMaxIssueChars)
		result.TruncateChars(kMaxIssueChars);
	return result;
}


void
report_a_problem(const Report& report, const BString& text)
{
	BString clip("```\n");
	clip << shorten(text);
	if (!clip.EndsWith("\n"))
		clip << "\n";
	clip << "```\n";
	if (be_clipboard->Lock()) {
		be_clipboard->Clear();
		be_clipboard->Data()->AddData("text/plain", B_MIME_TYPE, clip.String(),
			clip.Length());
		be_clipboard->Commit();
		be_clipboard->Unlock();
	}

	// The page gets the title and two questions, not the report itself.
	BString body("What were you doing when it stopped?\n\n\n"
		"Report (click below this line and paste it):\n\n");
	BString address(kNewIssue);
	address << "?title=" << BUrl::UrlEncode(text_without_names(report.Title()),
			true, false)
		<< "&body=" << BUrl::UrlEncode(body, true, false);
	BUrl url(address.String(), false);
	const status_t status = url.OpenWithPreferredApplication(false);
	if (status != B_OK) {
		show_error(B_TRANSLATE("The browser can't be opened. The report is on "
			"the clipboard."), status);
	}
}


// #pragma mark -


class ProblemReportsApp : public BApplication {
public:
	ProblemReportsApp()
		:
		BApplication(REPORT_APP_SIGNATURE),
		fWindow(NULL)
	{
	}

	virtual void ArgvReceived(int32 argc, char** argv)
	{
		for (int32 i = 1; i < argc; i++) {
			if (argv[i][0] == '/')
				_Open(argv[i], BRect());
		}
	}

	virtual void MessageReceived(BMessage* message)
	{
		BString path;
		if (message->what == B_REFS_RECEIVED
			&& message->FindString("report", &path) == B_OK) {
			_Open(path, message->GetRect("parent", BRect()));
			return;
		}
		if (message->what == B_SILENT_RELAUNCH && fWindow != NULL) {
			fWindow->Activate();
			return;
		}
		BApplication::MessageReceived(message);
	}

	virtual void ReadyToRun()
	{
		fWindow = new MainWindow();
		fWindow->Show();
		// The report that was asked for comes before the window with the list.
		for (int32 i = 0; i < CountWindows(); i++) {
			ReportWindow* window = dynamic_cast<ReportWindow*>(WindowAt(i));
			if (window != NULL)
				window->Activate();
		}
	}

	virtual void AboutRequested()
	{
		BAppearanceKit::BAboutPanel* about = new BAppearanceKit::BAboutPanel(
			B_TRANSLATE_SYSTEM_NAME("Problem Reports"), REPORT_APP_SIGNATURE);
		about->AddInfo(B_TRANSLATE("License"),
			B_TRANSLATE("MIT. Other systems may use and change it."));
		about->AddInfo(B_TRANSLATE("Copyright"),
			B_TRANSLATE("\xC2\xA9 2026 R5 Operating System Contributors"));
		about->Show();
	}

private:
	void _Open(const char* path, BRect parent)
	{
		for (int32 i = 0; i < CountWindows(); i++) {
			ReportWindow* window = dynamic_cast<ReportWindow*>(WindowAt(i));
			if (window != NULL && window->Path() == path) {
				window->Activate();
				return;
			}
		}
		Report report;
		if (!ReportStore::ReadHeader(path, report)) {
			show_error(B_TRANSLATE("The report can't be read."), B_BAD_DATA);
			return;
		}
		(new ReportWindow(report, parent))->Show();
	}

			MainWindow*			fWindow;
};


int
main(int argc, char** argv)
{
	if (argc > 1 && strcmp(argv[1], "--save") == 0)
		return save_report_of_team(argc, argv);

	ProblemReportsApp app;
	app.Run();
	return 0;
}
