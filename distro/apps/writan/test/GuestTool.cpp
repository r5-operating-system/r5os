/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Helps the scripted QEMU run of Writan (scripts/writan-review-drag-guest.sh)
 * do what a person does with a second program:
 *
 *   WritanGuestTool source <file>
 *       A small window at the right of the screen. A drag that starts in
 *       its upper half carries text (B_SIMPLE_DATA with "text/plain"), one
 *       in its lower half the file (B_SIMPLE_DATA with a ref), as Tracker
 *       and StyledEdit drag them.
 *   WritanGuestTool ime <title part> start|change|confirm|stop [text]
 *       Sends a B_INPUT_METHOD_EVENT to the focus view of the Writan
 *       window whose title holds <title part>, the way the input server
 *       sends one: to the window's preferred handler.
 */


#include <Application.h>
#include <Entry.h>
#include <Input.h>
#include <Message.h>
#include <Messenger.h>
#include <String.h>
#include <View.h>
#include <Window.h>

#include <MessengerPrivate.h>
#include <TokenSpace.h>

#include <stdio.h>
#include <string.h>


static const char* kSignature = "application/x-vnd.R5-WritanGuestTool";
static const char* kWritan = "application/x-vnd.R5-Writan";
static const char* kDraggedText = "dropped words";


class SourceView : public BView {
public:
	SourceView(BRect frame, const entry_ref& ref)
		:
		BView(frame, "source", B_FOLLOW_ALL, B_WILL_DRAW),
		fRef(ref)
	{
		SetViewColor(240, 220, 120);
	}

	virtual void Draw(BRect)
	{
		BRect bounds = Bounds();
		StrokeLine(BPoint(0, bounds.Height() / 2),
			BPoint(bounds.right, bounds.Height() / 2));
		DrawString("text", BPoint(6, 20));
		DrawString("file", BPoint(6, bounds.Height() / 2 + 20));
	}

	virtual void MouseDown(BPoint where)
	{
		BMessage drag(B_SIMPLE_DATA);
		BRect frame(where.x - 10, where.y - 10, where.x + 10, where.y + 10);
		if (where.y < Bounds().Height() / 2) {
			drag.AddData("text/plain", B_MIME_TYPE, kDraggedText,
				strlen(kDraggedText));
			printf("writan-tool: drag text\n");
		} else {
			drag.AddRef("refs", &fRef);
			printf("writan-tool: drag file\n");
		}
		DragMessage(&drag, frame, this);
	}

private:
	entry_ref	fRef;
};


static int
run_source(const char* path)
{
	entry_ref ref;
	if (get_ref_for_path(path, &ref) != B_OK) {
		printf("writan-tool: no file %s\n", path);
		return 1;
	}
	BWindow* window = new BWindow(BRect(1192, 250, 1272, 450), "Source",
		B_TITLED_WINDOW, B_NOT_RESIZABLE | B_NOT_ZOOMABLE
			| B_WILL_ACCEPT_FIRST_CLICK | B_ASYNCHRONOUS_CONTROLS);
	window->AddChild(new SourceView(window->Bounds(), ref));
	window->Show();
	be_app->Run();
	return 0;
}


// The messenger of the Writan window whose title holds `titlePart`, aimed
// at its preferred handler (the focus view).
static status_t
find_window(const char* titlePart, BMessenger* _window)
{
	BMessenger writan(kWritan);
	if (!writan.IsValid())
		return B_NAME_NOT_FOUND;
	for (int32 i = 0; i < 20; i++) {
		BMessage request(B_GET_PROPERTY);
		request.AddSpecifier("Title");
		request.AddSpecifier("Window", i);
		BMessage reply;
		if (writan.SendMessage(&request, &reply) != B_OK)
			break;
		BString title;
		if (reply.FindString("result", &title) != B_OK)
			break;
		if (title.FindFirst(titlePart) < 0)
			continue;
		BMessage get(B_GET_PROPERTY);
		get.AddSpecifier("Messenger");
		get.AddSpecifier("Window", i);
		BMessage answer;
		BMessenger window;
		if (writan.SendMessage(&get, &answer) != B_OK
			|| answer.FindMessenger("result", &window) != B_OK)
			return B_ERROR;
		BMessenger::Private target(window);
		BMessenger preferred;
		BMessenger::Private(preferred).SetTo(target.Team(), target.Port(),
			B_PREFERRED_TOKEN);
		*_window = preferred;
		return B_OK;
	}
	return B_NAME_NOT_FOUND;
}


static int
run_ime(int argc, char** argv)
{
	if (argc < 4)
		return 2;
	BMessenger window;
	status_t status = find_window(argv[2], &window);
	if (status != B_OK) {
		printf("writan-tool: no window %s (0x%lx)\n", argv[2],
			(unsigned long)status);
		return 1;
	}
	const char* step = argv[3];
	const char* text = argc > 4 ? argv[4] : "";
	BMessage event(B_INPUT_METHOD_EVENT);
	if (strcmp(step, "start") == 0) {
		event.AddInt32("be:opcode", B_INPUT_METHOD_STARTED);
		event.AddMessenger("be:reply_to", BMessenger(be_app));
	} else if (strcmp(step, "change") == 0 || strcmp(step, "confirm") == 0) {
		event.AddInt32("be:opcode", B_INPUT_METHOD_CHANGED);
		event.AddString("be:string", text);
		event.AddInt32("be:clause_start", 0);
		event.AddInt32("be:clause_end", strlen(text));
		event.AddInt32("be:selection", strlen(text));
		event.AddInt32("be:selection", strlen(text));
		event.AddBool("be:confirmed", strcmp(step, "confirm") == 0);
	} else if (strcmp(step, "stop") == 0)
		event.AddInt32("be:opcode", B_INPUT_METHOD_STOPPED);
	else
		return 2;
	status = window.SendMessage(&event);
	printf("writan-tool: ime %s 0x%lx\n", step, (unsigned long)status);
	return status == B_OK ? 0 : 1;
}


int
main(int argc, char** argv)
{
	BApplication application(kSignature);
	if (argc > 2 && strcmp(argv[1], "source") == 0)
		return run_source(argv[2]);
	if (argc > 1 && strcmp(argv[1], "ime") == 0)
		return run_ime(argc, argv);
	printf("usage: WritanGuestTool source <file> | ime <title> <step> [text]\n");
	return 2;
}
