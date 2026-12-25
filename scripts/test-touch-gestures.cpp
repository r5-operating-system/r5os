/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5 Operating System Contributors
 *
 * Host test of what a finger on a touch screen becomes (docs/design/TOUCH.md,
 * 1.2 and 2): the real TouchGestures.cpp, R5TouchReporter and
 * r5_find_touch_screen().
 */


#define private public
#include "TouchGestures.cpp"
#undef private
#include "R5TouchScreenPlace.h"


bigtime_t gNow = 1000000;
static int sFailures;

#define CHECK(condition) \
	do { \
		if (!(condition)) { \
			printf("FAIL line %d: %s\n", __LINE__, #condition); \
			sFailures++; \
		} \
	} while (0)


/*!	The filter without its messages: time passes, and what comes out is kept
	as a line of text.
*/
struct Finger {
	Finger(int32 target = R5_TOUCH_CONTENT, bigtime_t answerAfter = 2000)
		:
		target(target),
		answerAfter(answerAfter),
		answerTime(B_INFINITE_TIMEOUT),
		units(0),
		scrolled(0, 0),
		ticks(0)
	{
	}

	void Pass(bigtime_t time)
	{
		bigtime_t end = gNow + time;
		while (true) {
			bigtime_t next = min_c(gestures.NextDeadline(), answerTime);
			if (next > end)
				break;
			gNow = max_c(gNow, next);
			TouchActions actions;
			if (next == answerTime) {
				answerTime = B_INFINITE_TIMEOUT;
				gestures.SetTarget(serial, target, gNow, actions);
			} else {
				gestures.Tick(gNow, actions);
				if (++ticks > 10000) {
					printf("FAIL: the clock does not stop\n");
					exit(1);
				}
			}
			Take(actions);
		}
		gNow = end;
	}

	void Down(float x, float y)
	{
		TouchActions actions;
		gestures.Down(BPoint(x, y), gNow, units, actions);
		Take(actions);
	}

	void Move(float x, float y)
	{
		TouchActions actions;
		gestures.Moved(BPoint(x, y), gNow, actions);
		Take(actions);
	}

	void Up(bool canceled = false)
	{
		TouchActions actions;
		gestures.Up(gNow, canceled, actions);
		Take(actions);
	}

	void Take(const TouchActions& actions)
	{
		for (const TouchAction& a : actions) {
			char line[64];
			switch (a.kind) {
				case TouchAction::POINTER:
					if (a.state == R5_TOUCH_DOWN) {
						serial = a.serial;
						if (answerAfter >= 0)
							answerTime = gNow + answerAfter;
					}
					if (a.state == R5_TOUCH_HELD)
						log += "held ";
					continue;
				case TouchAction::MOVE:
					snprintf(line, sizeof(line), "move%d(%g,%g) ", a.buttons,
						a.where.x, a.where.y);
					break;
				case TouchAction::PRESS:
					snprintf(line, sizeof(line), "press%d*%d(%g,%g) ",
						a.buttons, a.clicks, a.where.x, a.where.y);
					break;
				case TouchAction::RELEASE:
					snprintf(line, sizeof(line), "release(%g,%g) ", a.where.x,
						a.where.y);
					break;
				case TouchAction::WHEEL:
					scrolled = scrolled + a.distance;
					if (a.state == B_WHEEL_PHASE_CHANGED)
						continue;
					strcpy(line, a.state == B_WHEEL_PHASE_BEGAN
						? "scroll( " : ") ");
					break;
			}
			log += line;
		}
	}

	std::string Log()
	{
		std::string result = log;
		log.clear();
		return result;
	}

	TouchGestures	gestures;
	int32			target;
	bigtime_t		answerAfter;
	bigtime_t		answerTime;
	float			units;
	int32			serial;
	BPoint			scrolled;
	std::string		log;
	int				ticks;
};


#define EXPECT(finger, text) \
	do { \
		std::string log = (finger).Log(); \
		if (log != text) { \
			printf("FAIL line %d: \"%s\"\n     instead of \"%s\"\n", \
				__LINE__, log.c_str(), text); \
			sFailures++; \
		} \
	} while (0)


static void
test_tap()
{
	Finger f;
	f.Down(100, 100);
	f.Pass(60000);
	f.Move(103, 98);
	EXPECT(f, "");
	f.Up();
	EXPECT(f, "move0(100,100) press1*1(100,100) ");
	f.Pass(99000);
	EXPECT(f, "");
	f.Pass(2000);
	EXPECT(f, "release(100,100) ");
	CHECK(f.gestures.NextDeadline() == B_INFINITE_TIMEOUT);

	// a second tap is at the place of the first, a third one too
	f.Pass(50000);
	f.Down(110, 95);
	f.Pass(50000);
	f.Up();
	EXPECT(f, "move0(100,100) press1*2(100,100) ");
	// so soon that the release is still to come
	f.Pass(40000);
	f.Down(104, 104);
	EXPECT(f, "release(100,100) ");
	f.Pass(40000);
	f.Up();
	f.Pass(200000);
	EXPECT(f, "move0(100,100) press1*3(100,100) release(100,100) ");

	// too late, and too far
	f.Pass(600000);
	f.Down(100, 100);
	f.Pass(40000);
	f.Up();
	f.Pass(200000);
	EXPECT(f, "move0(100,100) press1*1(100,100) release(100,100) ");
	f.Down(300, 100);
	f.Up();
	f.Pass(200000);
	EXPECT(f, "move0(300,100) press1*1(300,100) release(300,100) ");
}


static void
test_hold()
{
	Finger f;
	f.Down(100, 100);
	f.Pass(499000);
	EXPECT(f, "");
	f.Pass(2000);
	EXPECT(f, "held ");
	f.Pass(2000000);
	EXPECT(f, "");
	f.Up();
	EXPECT(f, "move0(100,100) press2*1(100,100) ");
	f.Pass(200000);
	EXPECT(f, "release(100,100) ");

	// held and then moved is a drag from where it was held
	f.Down(100, 100);
	f.Pass(600000);
	f.Move(110, 100);
	EXPECT(f, "held ");
	f.Move(150, 100);
	EXPECT(f, "move0(100,100) press1*1(100,100) move1(150,100) ");
	f.Pass(100000);
	f.Move(200, 120);
	f.Up();
	EXPECT(f, "move1(200,120) release(200,120) ");
	CHECK(f.gestures.NextDeadline() == B_INFINITE_TIMEOUT);
	CHECK(f.scrolled == BPoint(0, 0));
}


static void
test_scroll()
{
	Finger f;
	f.Down(100, 500);
	f.Pass(20000);
	f.Move(100, 490);
	EXPECT(f, "");
	f.Pass(20000);
	f.Move(101, 470);
	EXPECT(f, "move0(100,500) scroll( ");
	for (int i = 1; i <= 10; i++) {
		f.Pass(10000);
		f.Move(101 + i, 470 - i * 10);
	}
	// the page followed the finger, and only up and down
	CHECK(f.scrolled == BPoint(0, 100));
	// a finger that stands still before it is lifted does not push
	f.Pass(60000);
	f.Up();
	EXPECT(f, ") ");
	f.Pass(1000000);
	CHECK(f.scrolled == BPoint(0, 100));
	EXPECT(f, "");

	// sideways, and both ways at once
	f.Down(100, 100);
	f.Pass(20000);
	f.Move(60, 105);
	f.Move(50, 125);
	CHECK(f.scrolled == BPoint(10, 100));
	f.Up();
	f.Pass(100000);
	f.scrolled = BPoint(0, 0);
	f.Down(100, 100);
	f.Pass(20000);
	f.Move(70, 75);
	f.Move(60, 65);
	CHECK(f.scrolled == BPoint(10, 10));
}


static void
test_glide()
{
	Finger f;
	f.Down(100, 500);
	f.Pass(10000);
	for (int i = 1; i <= 10; i++) {
		f.Move(100, 500 - i * 10);
		f.Pass(10000);
	}
	f.Up();
	EXPECT(f, "move0(100,500) scroll( ");
	float before = f.scrolled.y;
	f.Pass(100000);
	CHECK(f.scrolled.y > before);
	f.Pass(5000000);
	EXPECT(f, ") ");
	// 1000 units a second falls off to 350 units further on
	CHECK(f.scrolled.y - before > 320 && f.scrolled.y - before < 360);
	CHECK(f.gestures.NextDeadline() == B_INFINITE_TIMEOUT);

	// a finger on a gliding page stops it and clicks nothing, held or not
	for (int held = 0; held < 2; held++) {
		f.Down(100, 500);
		f.Pass(10000);
		for (int i = 1; i <= 5; i++) {
			f.Move(100, 500 - i * 10);
			f.Pass(10000);
		}
		f.Up();
		f.Pass(100000);
		f.Log();
		f.Down(100, 300);
		EXPECT(f, ") ");
		before = f.scrolled.y;
		f.Pass(held ? 900000 : 50000);
		f.Up();
		f.Pass(500000);
		EXPECT(f, "");
		CHECK(f.scrolled.y == before);
	}

	// the mouse stops it too
	f.Down(100, 500);
	f.Pass(10000);
	for (int i = 1; i <= 5; i++) {
		f.Move(100, 500 - i * 10);
		f.Pass(10000);
	}
	f.Up();
	f.Log();
	TouchActions actions;
	f.gestures.StopGliding(actions);
	f.Take(actions);
	EXPECT(f, ") ");
	CHECK(f.gestures.NextDeadline() == B_INFINITE_TIMEOUT);
}


static void
test_drag_target()
{
	Finger f(R5_TOUCH_DRAGS);
	f.Down(100, 100);
	EXPECT(f, "");
	f.Pass(3000);
	EXPECT(f, "move0(100,100) press1*1(100,100) ");
	f.Move(101, 100);
	EXPECT(f, "move1(101,100) ");
	f.Pass(900000);
	EXPECT(f, "");
	f.Up();
	EXPECT(f, "release(101,100) ");

	// two taps on a tab are a double click
	f.Pass(700000);
	f.Down(100, 100);
	f.Pass(50000);
	f.Up();
	f.Pass(50000);
	f.Down(106, 100);
	f.Pass(50000);
	f.Up();
	EXPECT(f, "move0(100,100) press1*1(100,100) release(100,100) "
		"move0(100,100) press1*2(100,100) release(100,100) ");

	// a late answer: the finger scrolls already
	Finger late(R5_TOUCH_DRAGS, 150000);
	late.Down(100, 100);
	late.Pass(10000);
	late.Move(100, 150);
	EXPECT(late, "");
	late.Pass(200000);
	EXPECT(late, "move0(100,100) scroll( ");

	// no answer at all: a tap is still a tap, a flick still scrolls
	Finger none(R5_TOUCH_DRAGS, -1);
	none.Down(100, 100);
	none.Up();
	EXPECT(none, "move0(100,100) press1*1(100,100) ");
	none.Pass(200000);
	none.Log();
	none.Down(100, 100);
	none.Pass(20000);
	none.Move(100, 160);
	none.Up();
	CHECK(none.Log().substr(0, 23) == "move0(100,100) scroll( ");
	CHECK(none.gestures.fState == TouchGestures::IDLE);

	// an answer for the touch before
	Finger old(R5_TOUCH_DRAGS, 30000);
	old.Down(100, 100);
	old.Up();
	int32 serial = old.serial;
	old.Down(100, 100);
	old.Log();
	TouchActions actions;
	old.gestures.SetTarget(serial, R5_TOUCH_DRAGS, gNow, actions);
	CHECK(actions.empty());
}


static void
test_canceled()
{
	Finger f;
	f.Down(100, 100);
	f.Up(true);
	f.Pass(200000);
	EXPECT(f, "");
	f.Down(100, 100);
	f.Pass(600000);
	f.Log();
	f.Up(true);
	f.Pass(200000);
	EXPECT(f, "");

	// what is pressed is released
	Finger drag(R5_TOUCH_DRAGS);
	drag.Down(100, 100);
	drag.Pass(10000);
	drag.Up(true);
	EXPECT(drag, "move0(100,100) press1*1(100,100) release(100,100) ");
}


static void
test_millimeters()
{
	// 10 units a millimeter: a dense screen has the same play on the glass
	Finger f;
	f.units = 10;
	f.Down(100, 100);
	f.Pass(10000);
	f.Move(128, 100);
	EXPECT(f, "");
	f.Move(132, 100);
	EXPECT(f, "move0(100,100) scroll( ");
}


static void
test_reporter()
{
	BInputServerDevice device;
	R5TouchReporter touch(device);
	r5_digitizer_info info = { true, true, 344, 194 };
	touch.SetTo(info);
	touch.Report(false, 0, 0, 1);
	CHECK(device.sent.empty());
	touch.Report(true, 0.5f, 0.25f, 2);
	CHECK(device.sent.size() == 2);
	// the move first, or the press lands where the pointer was
	CHECK(device.sent[0].what == B_MOUSE_MOVED
		&& device.sent[0].numbers["buttons"] == 0
		&& device.sent[0].numbers["x"] == 0.5);
	CHECK(device.sent[1].what == B_MOUSE_DOWN
		&& device.sent[1].numbers["buttons"] == 1
		&& device.sent[1].numbers["clicks"] == 1
		&& device.sent[1].numbers["y"] == 0.25);
	CHECK(device.sent[1].numbers.count(R5_DIGITIZER_BUILT_IN_FIELD) == 1);
	CHECK(device.sent[1].points[R5_DIGITIZER_SIZE_FIELD] == BPoint(344, 194));
	touch.Report(true, 0.5f, 0.25f, 3);
	CHECK(device.sent.size() == 2);
	touch.Report(true, 0.6f, 0.25f, 4);
	CHECK(device.sent.size() == 3 && device.sent[2].what == B_MOUSE_MOVED
		&& device.sent[2].numbers["buttons"] == 1);
	touch.Report(false, 0, 0, 5);
	CHECK(device.sent.size() == 4 && device.sent[3].what == B_MOUSE_UP
		&& device.sent[3].numbers["x"] > 0.5);
	touch.Report(false, 0, 0, 6);
	touch.Cancel();
	CHECK(device.sent.size() == 4);
	touch.Report(true, 0.1f, 0.1f, 7);
	touch.Cancel();
	CHECK(device.sent.back().what == B_MOUSE_UP
		&& device.sent.back().numbers.count(R5_TOUCH_CANCELED_FIELD) == 1);
}


static void
test_screen()
{
	const BPoint glass(344, 194);
	const BRect left(0, 0, 1919, 1079);
	const BRect right(1920, 0, 4479, 1439);
	r5_touch_screen_info panel = { left, R5_BUILT_IN_YES, BPoint(340, 190) };
	r5_touch_screen_info hdmi = { right, R5_BUILT_IN_NO, BPoint(600, 340) };
	r5_touch_screen_info unknown = { left, R5_BUILT_IN_UNKNOWN, BPoint(0, 0) };

	// the panel, whichever screen is the main one and in whatever order
	r5_touch_screen_info both[2] = { hdmi, panel };
	CHECK(r5_find_touch_screen(both, 2, right, true, glass) == 1);
	CHECK(r5_find_touch_screen(both, 2, left, true, BPoint(0, 0)) == 1);
	// the panel is off
	CHECK(r5_find_touch_screen(both, 1, right, true, glass)
		== R5_TOUCH_NO_SCREEN);
	// a driver that does not say (QEMU, VESA): the only screen
	CHECK(r5_find_touch_screen(&unknown, 1, left, true, glass) == 0);
	r5_touch_screen_info mixed[2] = { hdmi, unknown };
	CHECK(r5_find_touch_screen(mixed, 2, left, true, glass) == 1);
	CHECK(r5_find_touch_screen(NULL, 0, left, true, glass) == -1);
	// a touch monitor on USB: the screen of its size, else the main one
	CHECK(r5_find_touch_screen(both, 2, left, false, BPoint(598, 336)) == 0);
	CHECK(r5_find_touch_screen(both, 2, left, false, BPoint(480, 270)) == 1);
	CHECK(r5_find_touch_screen(both, 2, right, false, BPoint(0, 0)) == 0);
	// two of the same size: the main one
	r5_touch_screen_info twins[2] = { hdmi, hdmi };
	twins[0].frame = left;
	CHECK(r5_find_touch_screen(twins, 2, right, false, BPoint(600, 340)) == 1);
	CHECK(r5_find_touch_screen(twins, 2, left, false, BPoint(600, 340)) == 0);
}


int
main()
{
	test_tap();
	test_hold();
	test_scroll();
	test_glide();
	test_drag_target();
	test_canceled();
	test_millimeters();
	test_reporter();
	test_screen();
	printf(sFailures == 0 ? "touch gestures: all passed\n"
		: "touch gestures: %d failed\n", sFailures);
	return sFailures == 0 ? 0 : 1;
}
