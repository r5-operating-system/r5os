/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Two views next to each other for scripts/touch-guest.sh: the left one asks
 * for B_PINCH_EVENTS, the right one for B_TOUCH_EVENTS. Every message that
 * comes of a finger is one line on the standard output:
 *
 *	left  pinch PHASE SCALE X Y
 *	left  wheel PHASE DX DY		(what the page has to move, in units)
 *	right touch COUNT ID:PHASE:X:Y ...
 *	left|right down|up BUTTONS
 *
 * The window is at 700,100, each view 250 wide and 400 high.
 */


#include <Application.h>
#include <Input.h>
#include <Message.h>
#include <View.h>
#include <Window.h>

#include <stdio.h>


static const float kWidth = 250;
static const float kHeight = 400;


class TouchView : public BView {
public:
	TouchView(BRect frame, const char* name, uint32 events)
		:
		BView(frame, name, B_FOLLOW_NONE, B_WILL_DRAW),
		fEvents(events)
	{
		SetViewColor(events == B_PINCH_EVENTS
			? make_color(200, 220, 255) : make_color(220, 255, 200));
	}

	virtual void AttachedToWindow()
	{
		BView::AttachedToWindow();
		SetEventMask(fEvents);
	}

	virtual void MouseDown(BPoint where)
	{
		_PrintButtons("down");
	}

	virtual void MouseUp(BPoint where)
	{
		_PrintButtons("up");
	}

	virtual void MessageReceived(BMessage* message)
	{
		switch (message->what) {
			case B_PINCH_CHANGED:
			{
				BPoint where = message->GetPoint("be:view_where",
					BPoint(-1, -1));
				printf("%s pinch %d %.2f %.0f %.0f\n", Name(),
					(int)message->GetInt32("be:pinch_phase", 0),
					message->GetFloat("be:pinch_scale", 0), where.x,
					where.y);
				return;
			}
			case B_MOUSE_WHEEL_CHANGED:
				printf("%s wheel %d %.0f %.0f\n", Name(),
					(int)message->GetInt32("be:wheel_phase", 0),
					message->GetFloat("be:wheel_pixel_delta_x", 0),
					message->GetFloat("be:wheel_pixel_delta_y", 0));
				return;
			case B_TOUCH_CHANGED:
				_PrintTouch(message);
				return;
		}
		BView::MessageReceived(message);
	}

private:
	void _PrintButtons(const char* what)
	{
		printf("%s %s %d\n", Name(), what,
			(int)Window()->CurrentMessage()->GetInt32("buttons", 0));
	}

	void _PrintTouch(const BMessage* message)
	{
		type_code type;
		int32 count = 0;
		message->GetInfo("be:touch_id", &type, &count);
		printf("%s touch %d", Name(), (int)count);
		for (int32 i = 0; i < count; i++) {
			BPoint where;
			message->FindPoint("be:touch_where", i, &where);
			printf(" %d:%d:%.0f:%.0f",
				(int)message->GetInt32("be:touch_id", i, -1),
				(int)message->GetInt32("be:touch_phase", i, 0), where.x,
				where.y);
		}
		printf("\n");
	}

private:
	uint32		fEvents;
};


int
main()
{
	// Every line is there at once for the script that reads the file.
	setvbuf(stdout, NULL, _IOLBF, 0);

	BApplication app("application/x-vnd.R5OS-touch_view_test");
	BWindow* window = new BWindow(
		BRect(700, 100, 700 + 2 * kWidth - 1, 100 + kHeight - 1),
		"touch_view_test", B_TITLED_WINDOW,
		B_NOT_RESIZABLE | B_QUIT_ON_WINDOW_CLOSE);
	BRect frame(0, 0, kWidth - 1, kHeight - 1);
	window->AddChild(new TouchView(frame, "left", B_PINCH_EVENTS));
	window->AddChild(new TouchView(frame.OffsetByCopy(kWidth, 0), "right",
		B_TOUCH_EVENTS));
	window->Show();
	app.Run();
	return 0;
}
