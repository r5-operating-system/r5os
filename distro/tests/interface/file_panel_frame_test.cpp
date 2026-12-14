/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * file_panel_frame_test: a Save panel whose saved frame is larger than the
 * screen, for scripts/file-panel-frame-guest.sh (GitHub #4012, Haiku
 * #20412).
 *
 *   file_panel_frame_test SECONDS
 *
 * Writes a frame one and a half times the screen, starting in the middle
 * of the screen, into the file panels' saved state (the "_trk/windframe"
 * attribute of ~/config/settings/Tracker/FilePanelSettings, which every
 * BFilePanel reads when it opens), opens a Save panel, and prints:
 *   "screen L T R B"       the screen frame
 *   "planted L T R B"      the frame it wrote
 *   "panel L T R B"        the panel's frame, title bar and border
 *                          included (DecoratorFrame())
 *   "inside yes|no"        whether that frame is on the screen
 * The panel stays open SECONDS seconds for a picture, then the program
 * quits.
 */


#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <Application.h>
#include <File.h>
#include <FilePanel.h>
#include <FindDirectory.h>
#include <Path.h>
#include <Screen.h>
#include <Window.h>

#include <sys/stat.h>


static void
print_rect(const char* what, BRect rect)
{
	printf("%s %.0f %.0f %.0f %.0f\n", what, rect.left, rect.top, rect.right,
		rect.bottom);
	fflush(stdout);
}


class PanelApp : public BApplication {
public:
	PanelApp(bigtime_t seconds)
		:
		BApplication("application/x-vnd.R5-file-panel-frame-test"),
		fSeconds(seconds)
	{
	}

	virtual void ReadyToRun()
	{
		thread_id thread = spawn_thread(_Run, "panel test", B_NORMAL_PRIORITY,
			this);
		resume_thread(thread);
	}

private:
	static status_t _Run(void* data)
	{
		static_cast<PanelApp*>(data)->_Test();
		be_app->PostMessage(B_QUIT_REQUESTED);
		return B_OK;
	}

	void _Test()
	{
		BRect screen = BScreen().Frame();
		print_rect("screen", screen);

		BPath path;
		if (find_directory(B_USER_SETTINGS_DIRECTORY, &path, true) != B_OK
			|| path.Append("Tracker") != B_OK) {
			printf("error no settings folder\n");
			return;
		}
		mkdir(path.Path(), 0755);
		path.Append("FilePanelSettings");
		BFile file(path.Path(), B_READ_WRITE | B_CREATE_FILE);
		if (file.InitCheck() != B_OK) {
			printf("error %s: %s\n", path.Path(), strerror(file.InitCheck()));
			return;
		}
		BRect planted(screen.Width() / 2, screen.Height() / 2,
			screen.Width() * 2, screen.Height() * 2);
		if (file.WriteAttr("_trk/windframe", B_RECT_TYPE, 0, &planted,
				sizeof(planted)) != (ssize_t)sizeof(planted)) {
			printf("error could not write the saved frame\n");
			return;
		}
		file.Unset();
		print_rect("planted", planted);

		BFilePanel panel(B_SAVE_PANEL);
		panel.Show();
		snooze(2000000);

		BWindow* window = panel.Window();
		if (window == NULL || !window->Lock()) {
			printf("error no panel window\n");
			return;
		}
		BRect frame = window->DecoratorFrame();
		window->Unlock();
		print_rect("panel", frame);
		printf("inside %s\n", screen.Contains(frame) ? "yes" : "no");
		fflush(stdout);

		snooze(fSeconds * 1000000);
		panel.Hide();
	}

	bigtime_t fSeconds;
};


int
main(int argc, char** argv)
{
	PanelApp app(argc > 1 ? atoi(argv[1]) : 20);
	app.Run();
	return 0;
}
