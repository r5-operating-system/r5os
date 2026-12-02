/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * One page for the Save as PDF font test. It is a BTextView, which is what
 * StyledEdit prints (DrawView). The first half is Manrope, the second is
 * Noto Serif. It waits for /boot/home/pdf-font-go so the host can take a
 * screenshot, then prints through the normal print dialog.
 */

#include <Application.h>
#include <Font.h>
#include <Messenger.h>
#include <PrintJob.h>
#include <TextView.h>
#include <Window.h>

#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>


static void
say(const char* text)
{
	int fd = open("/dev/dprintf", O_WRONLY);
	if (fd < 0)
		return;
	write(fd, "pdffont: ", 9);
	write(fd, text, strlen(text));
	write(fd, "\n", 1);
	close(fd);
}


static const char* kFirst =
	"Manrope\n"
	"Latin: The quick brown fox jumps over the lazy dog.\n"
	"Greek: \xCE\xB1\xCE\xB2\xCE\xB3\xCE\xB4\xCE\xB5 \xCE\xA9\n"
	"Cyrillic: \xD0\xAF \xD0\xB6\xD1\x83\xD1\x80\xD0\xB0\xD0\xB2\xD0\xBB\xD1\x8C\n"
	"Arabic: \xD8\xA7\xD9\x84\xD8\xB9\xD8\xB1\xD8\xA8\xD9\x8A\xD8\xA9\n"
	"Japanese: \xE3\x81\x82\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E\n"
	"\n";

static const char* kSecond =
	"Noto Serif\n"
	"Latin: The quick brown fox jumps over the lazy dog.\n"
	"Greek: \xCE\xB1\xCE\xB2\xCE\xB3\xCE\xB4\xCE\xB5 \xCE\xA9\n"
	"Cyrillic: \xD0\xAF \xD0\xB6\xD1\x83\xD1\x80\xD0\xB0\xD0\xB2\xD0\xBB\xD1\x8C\n"
	"Arabic: \xD8\xA7\xD9\x84\xD8\xB9\xD8\xB1\xD8\xA8\xD9\x8A\xD8\xA9\n"
	"Japanese: \xE3\x81\x82\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E\n";


class App : public BApplication {
public:
	App()
		: BApplication("application/x-vnd.r5-pdf-font-page")
	{
	}

	void ReadyToRun()
	{
		BRect frame(30, 30, 1000, 720);
		BWindow* window = new BWindow(frame, "Save as PDF fonts",
			B_TITLED_WINDOW, B_NOT_RESIZABLE | B_NOT_ZOOMABLE);
		BRect text = window->Bounds();
		text.InsetBy(12, 12);
		BRect inset(4, 4, text.Width() - 8, text.Height() - 8);
		BTextView* view = new BTextView(text, "text", inset, B_FOLLOW_ALL);
		view->SetStylable(true);
		view->MakeEditable(false);
		window->AddChild(view);

		view->SetText(kFirst);
		int32 split = view->TextLength();
		view->Insert(split, kSecond, strlen(kSecond));

		BFont manrope(be_plain_font);
		manrope.SetSize(18);
		if (manrope.SetFamilyAndStyle("Manrope", "Regular") != B_OK)
			fprintf(stderr, "pdf-font-page: Manrope is missing\n");
		BFont serif(be_plain_font);
		serif.SetSize(18);
		if (serif.SetFamilyAndStyle("Noto Serif", "Regular") != B_OK)
			fprintf(stderr, "pdf-font-page: Noto Serif is missing\n");

		rgb_color black = {0, 0, 0, 255};
		view->SetFontAndColor(0, split, &manrope, B_FONT_ALL, &black);
		view->SetFontAndColor(split, view->TextLength(), &serif, B_FONT_ALL,
			&black);
		window->Show();

		FILE* ready = fopen("/boot/home/pdf-font-ready", "w");
		if (ready != NULL) {
			fputs("ready\n", ready);
			fclose(ready);
		}

		for (int i = 0; i < 300 && access("/boot/home/pdf-font-go", F_OK) != 0;
			i++)
			snooze(200000);

		BPrintJob job("Font page");
		say("configjob");
		status_t configured = job.ConfigJob();
		if (configured != B_OK) {
			fprintf(stderr, "pdf-font-page: ConfigJob failed\n");
			say("configjob-failed");
			PostMessage(B_QUIT_REQUESTED);
			return;
		}
		say("configjob-ok");
		job.BeginJob();
		// ConfigJob runs a nested loop on this thread and the text view's
		// window is not locked afterwards. Bounds() requires that lock.
		if (window->Lock()) {
			BRect page = view->Bounds();
			job.DrawView(view, page, B_ORIGIN);
			window->Unlock();
		}
		job.SpoolPage();
		job.CommitJob();

		FILE* done = fopen("/boot/home/pdf-font-done", "w");
		if (done != NULL) {
			fputs("done\n", done);
			fclose(done);
		}
		PostMessage(B_QUIT_REQUESTED);
	}
};


static status_t
confirm_print_dialog()
{
	// Print setup handles 'cwok' (OK). The window may be up but not the
	// focused one, so Enter never reaches it.
	BMessenger app("application/x-vnd.Be-PSRV");
	if (!app.IsValid())
		return B_ERROR;
	// Deliver 'cwok' to the window itself. A messenger taken from the
	// window's preferred handler hands the message to the focused view,
	// which does not press OK.
	BMessage ok('cwok');
	ok.AddSpecifier("Window", (int32)0);
	return app.SendMessage(&ok, (BHandler*)NULL, 2000000);
}


static status_t
print_stylededit()
{
	BMessenger app("application/x-vnd.Haiku-StyledEdit");
	if (!app.IsValid()) {
		fprintf(stderr, "pdf-font-page: StyledEdit is not running\n");
		return B_ERROR;
	}
	BMessage get(B_GET_PROPERTY);
	get.AddSpecifier("Messenger");
	get.AddSpecifier("Window", (int32)0);
	BMessage reply;
	status_t status = app.SendMessage(&get, &reply);
	if (status != B_OK)
		return status;
	BMessenger window;
	status = reply.FindMessenger("result", &window);
	if (status != B_OK)
		return status;
	// Deliver to the window itself. A messenger with no handler would
	// hand the message to the focused text view, which does not print.
	BMessage print('MFpr');
	return window.SendMessage(&print, (BHandler*)NULL, 1000000);
}


int
main(int argc, char** argv)
{
	if (argc > 1 && strcmp(argv[1], "confirm") == 0) {
		BApplication app("application/x-vnd.r5-pdf-font-confirm");
		status_t status = confirm_print_dialog();
		fprintf(stderr, "pdf-font-page: confirm %s\n", strerror(status));
		return status == B_OK ? 0 : 1;
	}
	if (argc > 1 && strcmp(argv[1], "print") == 0) {
		BApplication app("application/x-vnd.r5-pdf-font-page");
		status_t status = print_stylededit();
		fprintf(stderr, "pdf-font-page: print StyledEdit %s\n",
			strerror(status));
		return status == B_OK ? 0 : 1;
	}
	App app;
	app.Run();
	return 0;
}
