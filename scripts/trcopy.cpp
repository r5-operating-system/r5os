/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A test helper for scripts/tracker-conflict-guest.sh: drives Tracker's copy
 * without a mouse drag, through the same messages a person causes.
 *
 *   trcopy select WINDOW PATH...   select these files in that Tracker window
 *   trcopy copy WINDOW DESTDIR     File > Copy to DESTDIR (kCopySelectionTo)
 *   trcopy move WINDOW DESTDIR     File > Move to DESTDIR (kMoveSelectionTo)
 *   trcopy link WINDOW DESTDIR     File > Create link in DESTDIR (kCreateLink)
 *   trcopy asking                  prints 1 while the conflict window is open
 *   trcopy answer N [all]          presses a button of the conflict window:
 *                                  0 Stop, 1 Skip, 2 Keep both, 3 Replace;
 *                                  "all" ticks "Do the same...", without it
 *                                  the box is cleared first
 *   trcopy trash WINDOW            File > Move to Trash on the selection
 *   trcopy undo WINDOW             Edit > Undo in that window
 *   trcopy aligntime WINDOW        turns Align to grid on and prints how long
 *                                  until that window has aligned its icons
 *   trcopy ping WINDOW             prints how long that window takes to
 *                                  answer (after a large drop, say)
 *   trcopy extract WINDOW          File > Extract all… in a window on an
 *                                  opened zip (kExtractAll)
 *   trcopy readref DEV DIR NAME    opens and reads a file by its
 *                                  entry_ref, not by a path
 *   trcopy openref PATH            asks Tracker to open PATH, as a double-click
 *                                  does (B_REFS_RECEIVED to Tracker)
 *   trcopy as UID GID PROGRAM ARGS runs PROGRAM as another uid and gid
 *                                  (root only: someone else on the machine)
 *   trcopy thumb PATH blank|page   writes a 128 by 128 preview into
 *                                  Media:Thumbnail as Writan does: all
 *                                  transparent, or a white page with a frame
 *   trcopy thumbinfo PATH          prints the size, colour space and largest
 *                                  alpha of the preview in Media:Thumbnail
 *   trcopy arrange WINDOW          "Arrange automatically" in that window's
 *                                  menu (kToggleAutoArrange to its PoseView)
 *   trcopy refsto SIGNATURE PATH   B_REFS_RECEIVED with PATH to that
 *                                  application: a Deskbar menu item sends
 *                                  this to Deskbar when Tracker is not running
 *   trcopy launch APP PATH         starts APP (a signature, or the path of
 *                                  the program) with PATH, as Tracker starts
 *                                  an add-on such as ZipOMatic, or hands PATH
 *                                  to it when it already runs
 *
 * Built on the host with the cross compiler:
 *   x86_64-unknown-haiku-g++ -O2 scripts/trcopy.cpp -o trcopy -lbe
 *       -ltranslation
 */


#include <Bitmap.h>
#include <BitmapStream.h>
#include <DataIO.h>
#include <Entry.h>
#include <File.h>
#include <TranslationUtils.h>
#include <TranslatorFormats.h>
#include <TranslatorRoster.h>
#include <View.h>
#include <Message.h>
#include <Messenger.h>
#include <Roster.h>

#include <OS.h>
#include <fs_attr.h>

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <grp.h>
#include <string.h>


static const char* kTracker = "application/x-vnd.Be-TRAK";
static const char* kConflictTitle = "File already there";
static const uint32 kCopySelectionTo = 'Tcsl';
static const uint32 kMoveSelectionTo = 'Tmsl';
static const uint32 kCreateLink = 'Tlnk';
static const uint32 kConflictAnswer = 'R5ca';
static const uint32 kMoveToTrash = 'Ttrs';
static const uint32 kGridSettings = 'R5gs';
static const uint32 kExtractAll = 'r5xa';
static const uint32 kToggleAutoArrange = 'R5gR';


static BMessenger
window_messenger(const char* title)
{
	BMessage get(B_GET_PROPERTY);
	get.AddSpecifier("Messenger");
	get.AddSpecifier("Window", title);
	BMessage reply;
	BMessenger window;
	if (BMessenger(kTracker).SendMessage(&get, &reply, 5000000, 5000000)
			== B_OK) {
		reply.FindMessenger("result", &window);
	}
	return window;
}


static int
select_files(const char* title, int count, char** paths)
{
	BMessage set(B_SET_PROPERTY);
	for (int i = 0; i < count; i++) {
		entry_ref ref;
		if (get_ref_for_path(paths[i], &ref) != B_OK) {
			fprintf(stderr, "trcopy: no file %s\n", paths[i]);
			return 1;
		}
		set.AddRef("data", &ref);
	}
	set.AddSpecifier("Selection");
	set.AddSpecifier("Poses");
	set.AddSpecifier("Window", title);
	BMessage reply;
	status_t status = BMessenger(kTracker).SendMessage(&set, &reply,
		5000000, 5000000);
	int32 error = B_OK;
	reply.FindInt32("error", &error);
	printf("select: %s\n", strerror(status != B_OK ? status : error));
	return status == B_OK && error == B_OK ? 0 : 1;
}


static int
copy_into(const char* title, const char* folder, uint32 what)
{
	entry_ref ref;
	if (get_ref_for_path(folder, &ref) != B_OK) {
		fprintf(stderr, "trcopy: no folder %s\n", folder);
		return 1;
	}
	BMessenger window = window_messenger(title);
	if (!window.IsValid()) {
		fprintf(stderr, "trcopy: no window %s\n", title);
		return 1;
	}
	BMessage message(what);
	message.AddRef("refs", &ref);
	status_t status = window.SendMessage(&message);
	printf("%s: %s\n", what == kMoveSelectionTo ? "move"
		: what == kCreateLink ? "link" : "copy", strerror(status));
	return status == B_OK ? 0 : 1;
}


static int
answer(int32 button, bool forAll)
{
	BMessenger window = window_messenger(kConflictTitle);
	if (!window.IsValid()) {
		fprintf(stderr, "trcopy: no conflict window\n");
		return 1;
	}
	{
		// the check box "Do the same for the other files", if there is one
		BMessage set(B_SET_PROPERTY);
		set.AddInt32("data", forAll ? 1 : 0);
		set.AddSpecifier("Value");
		// the window hands "View" to its top view, which finds it by name
		set.AddSpecifier("View", "forAll");
		BMessage reply;
		window.SendMessage(&set, &reply, 5000000, 5000000);
	}
	BMessage message(kConflictAnswer);
	message.AddInt32("answer", button);
	status_t status = window.SendMessage(&message);
	printf("answer %d: %s\n", (int)button, strerror(status));
	return status == B_OK ? 0 : 1;
}


static int
to_window(const char* title, uint32 what, const char* label,
	const char* view = NULL)
{
	BMessenger window = window_messenger(title);
	if (!window.IsValid()) {
		fprintf(stderr, "trcopy: no window %s\n", title);
		return 1;
	}
	BMessage message(what);
	// a message the pose view handles (Move to Trash): the window hands
	// "View" to its top view, which finds the pose view by name
	if (view != NULL)
		message.AddSpecifier("View", view);
	status_t status = window.SendMessage(&message);
	printf("%s: %s\n", label, strerror(status));
	return status == B_OK ? 0 : 1;
}


// Tracker sends "Align to grid on" to every window, which aligns its icons
// when it handles it; a question to the window afterwards is answered only
// once that is done. Align to grid must be off before.
static int
align_time(const char* title)
{
	BMessenger window = window_messenger(title);
	if (!window.IsValid()) {
		fprintf(stderr, "trcopy: no window %s\n", title);
		return 1;
	}
	BMessage on(kGridSettings);
	on.AddBool("AlignToGrid", true);
	BMessage get(B_GET_PROPERTY);
	get.AddSpecifier("Frame");
	BMessage reply;
	bigtime_t start = system_time();
	status_t status = BMessenger(kTracker).SendMessage(&on, &reply, 5000000,
		5000000);
	if (status == B_OK)
		status = window.SendMessage(&get, &reply, 60000000, 60000000);
	bigtime_t took = system_time() - start;
	printf("aligntime %s: %.1f ms (%s)\n", title, took / 1000.0,
		strerror(status));
	return status == B_OK ? 0 : 1;
}


static int
ping(const char* title)
{
	BMessenger window = window_messenger(title);
	if (!window.IsValid()) {
		fprintf(stderr, "trcopy: no window %s\n", title);
		return 1;
	}
	BMessage get(B_GET_PROPERTY);
	get.AddSpecifier("Frame");
	BMessage reply;
	bigtime_t start = system_time();
	status_t status = window.SendMessage(&get, &reply, 60000000, 60000000);
	printf("ping %s: %.1f ms (%s)\n", title, (system_time() - start) / 1000.0,
		strerror(status));
	return status == B_OK ? 0 : 1;
}


static int
read_ref(const char* device, const char* directory, const char* name)
{
	entry_ref ref(atoi(device), atoll(directory), name);
	BFile file(&ref, B_READ_ONLY);
	char buffer[64];
	ssize_t done = file.InitCheck() == B_OK ? file.Read(buffer, sizeof(buffer)) : 0;
	printf("readref: %s, %d bytes\n", strerror(file.InitCheck()), (int)done);
	return file.InitCheck() == B_OK ? 0 : 1;
}


// Writan's write_preview(), with the drawing optional.
static int
write_thumb(const char* path, bool page)
{
	BBitmap bitmap(BRect(0, 0, 127, 127), B_RGBA32, true);
	if (bitmap.InitCheck() != B_OK)
		return 1;
	memset(bitmap.Bits(), 0, bitmap.BitsLength());
	if (page) {
		BView* view = new BView(bitmap.Bounds(), "page", B_FOLLOW_NONE,
			B_WILL_DRAW);
		bitmap.Lock();
		bitmap.AddChild(view);
		view->SetHighColor(255, 255, 255);
		view->FillRect(BRect(28, 10, 99, 117));
		view->SetHighColor(160, 160, 160);
		view->StrokeRect(BRect(28, 10, 99, 117));
		view->SetHighColor(0, 0, 0);
		view->FillRect(BRect(36, 20, 90, 24));
		view->Sync();
		bitmap.RemoveChild(view);
		bitmap.Unlock();
		delete view;
	}
	BBitmap* pointer = &bitmap;
	BBitmapStream stream(pointer);
	BMallocIO webp;
	status_t status = BTranslatorRoster::Default()->Translate(&stream, NULL,
		NULL, &webp, B_WEBP_FORMAT);
	stream.DetachBitmap(&pointer);
	BFile file(path, B_READ_WRITE);
	if (status == B_OK)
		status = file.InitCheck();
	if (status == B_OK && file.WriteAttr("Media:Thumbnail", B_RAW_TYPE, 0,
			webp.Buffer(), webp.BufferLength())
			!= (ssize_t)webp.BufferLength()) {
		status = B_IO_ERROR;
	}
	time_t modified;
	if (status == B_OK)
		status = file.GetModificationTime(&modified);
	if (status == B_OK) {
		int64 created = (int64)modified + 1;
		file.WriteAttr("Media:Thumbnail:CreationTime", B_TIME_TYPE, 0,
			&created, sizeof(created));
	}
	printf("thumb %s: %s\n", page ? "page" : "blank", strerror(status));
	return status == B_OK ? 0 : 1;
}


static int
thumb_info(const char* path)
{
	BFile file(path, B_READ_ONLY);
	attr_info info;
	if (file.GetAttrInfo("Media:Thumbnail", &info) != B_OK) {
		printf("thumbinfo: none\n");
		return 1;
	}
	BMallocIO data;
	data.SetSize(info.size);
	file.ReadAttr("Media:Thumbnail", info.type, 0, (void*)data.Buffer(),
		info.size);
	BBitmap* bitmap = BTranslationUtils::GetBitmap(&data);
	if (bitmap == NULL) {
		printf("thumbinfo: %d bytes, not a picture\n", (int)info.size);
		return 1;
	}
	int maxAlpha = -1;
	if (bitmap->ColorSpace() == B_RGBA32) {
		const uint8* row = (const uint8*)bitmap->Bits();
		for (int32 y = 0; y <= bitmap->Bounds().IntegerHeight(); y++) {
			for (int32 x = 0; x <= bitmap->Bounds().IntegerWidth(); x++) {
				if (row[x * 4 + 3] > maxAlpha)
					maxAlpha = row[x * 4 + 3];
			}
			row += bitmap->BytesPerRow();
		}
	}
	printf("thumbinfo: %dx%d, color space 0x%x, largest alpha %d\n",
		(int)bitmap->Bounds().IntegerWidth() + 1,
		(int)bitmap->Bounds().IntegerHeight() + 1,
		(unsigned)bitmap->ColorSpace(), maxAlpha);
	delete bitmap;
	return 0;
}


int
main(int argc, char** argv)
{
	if (argc >= 5 && strcmp(argv[1], "as") == 0) {
		gid_t group = atoi(argv[3]);
		if (setgroups(1, &group) != 0 || setgid(group) != 0
			|| setuid(atoi(argv[2])) != 0) {
			perror("trcopy as");
			return 1;
		}
		execv(argv[4], argv + 4);
		perror("trcopy as");
		return 1;
	}
	if (argc == 3 && strcmp(argv[1], "openref") == 0) {
		entry_ref ref;
		if (get_ref_for_path(argv[2], &ref) != B_OK)
			return 1;
		BMessage open(B_REFS_RECEIVED);
		open.AddRef("refs", &ref);
		status_t status = BMessenger(kTracker).SendMessage(&open);
		printf("openref: %s\n", strerror(status));
		return status == B_OK ? 0 : 1;
	}
	if (argc == 4 && strcmp(argv[1], "refsto") == 0) {
		// B_REFS_RECEIVED to an application by signature: what a Deskbar
		// menu item sends to Deskbar itself when Tracker is not running
		entry_ref ref;
		if (get_ref_for_path(argv[3], &ref) != B_OK)
			return 1;
		BMessage open(B_REFS_RECEIVED);
		open.AddRef("refs", &ref);
		status_t status = BMessenger(argv[2]).SendMessage(&open);
		printf("refsto: %s\n", strerror(status));
		return status == B_OK ? 0 : 1;
	}
	if (argc == 4 && strcmp(argv[1], "launch") == 0) {
		entry_ref ref;
		if (get_ref_for_path(argv[3], &ref) != B_OK)
			return 1;
		BMessage open(B_REFS_RECEIVED);
		open.AddRef("refs", &ref);
		status_t status;
		if (argv[2][0] == '/') {
			entry_ref app;
			if (get_ref_for_path(argv[2], &app) != B_OK)
				return 1;
			status = be_roster->Launch(&app, &open);
		} else
			status = be_roster->Launch(argv[2], &open);
		if (status == B_ALREADY_RUNNING)
			status = B_OK;
		printf("launch: %s\n", strerror(status));
		return status == B_OK ? 0 : 1;
	}
	if (argc == 5 && strcmp(argv[1], "readref") == 0)
		return read_ref(argv[2], argv[3], argv[4]);
	if (argc >= 4 && strcmp(argv[1], "select") == 0)
		return select_files(argv[2], argc - 3, argv + 3);
	if (argc == 4 && strcmp(argv[1], "copy") == 0)
		return copy_into(argv[2], argv[3], kCopySelectionTo);
	if (argc == 4 && strcmp(argv[1], "move") == 0)
		return copy_into(argv[2], argv[3], kMoveSelectionTo);
	if (argc == 4 && strcmp(argv[1], "link") == 0)
		return copy_into(argv[2], argv[3], kCreateLink);
	if (argc == 3 && strcmp(argv[1], "ping") == 0)
		return ping(argv[2]);
	if (argc == 2 && strcmp(argv[1], "asking") == 0) {
		printf("%d\n", window_messenger(kConflictTitle).IsValid() ? 1 : 0);
		return 0;
	}
	if (argc == 3 && strcmp(argv[1], "trash") == 0)
		return to_window(argv[2], kMoveToTrash, "trash", "PoseView");
	if (argc == 3 && strcmp(argv[1], "undo") == 0)
		return to_window(argv[2], B_UNDO, "undo");
	if (argc == 3 && strcmp(argv[1], "extract") == 0)
		return to_window(argv[2], kExtractAll, "extract");
	if (argc == 4 && strcmp(argv[1], "thumb") == 0)
		return write_thumb(argv[2], strcmp(argv[3], "page") == 0);
	if (argc == 3 && strcmp(argv[1], "thumbinfo") == 0)
		return thumb_info(argv[2]);
	if (argc == 3 && strcmp(argv[1], "arrange") == 0)
		return to_window(argv[2], kToggleAutoArrange, "arrange", "PoseView");
	if (argc == 3 && strcmp(argv[1], "aligntime") == 0)
		return align_time(argv[2]);
	if (argc >= 3 && strcmp(argv[1], "answer") == 0)
		return answer(atoi(argv[2]), argc > 3 && strcmp(argv[3], "all") == 0);

	fprintf(stderr, "usage: see the top of scripts/trcopy.cpp\n");
	return 2;
}
