/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5 Operating System Contributors
 *
 * Host test of what fingers on a touch screen become (docs/design/TOUCH.md,
 * 1.2 and 2): the real TouchGestures.cpp, R5TouchReporter,
 * r5_find_touch_screen() and touchscreen_settings.h.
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
		scale(0),
		circle(false),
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
		Put(1, x, y);
		Send();
	}

	void Move(float x, float y)
	{
		Down(x, y);
	}

	void Up(bool canceled = false)
	{
		Lift(1);
		Send(canceled);
	}

	// several fingers: what changes, and then the frame
	void Put(int32 id, float x, float y, bool palm = false)
	{
		Lift(id);
		TouchContact contact = { id, BPoint(x, y), palm };
		contacts.push_back(contact);
	}

	void Lift(int32 id)
	{
		for (size_t i = 0; i < contacts.size(); i++) {
			if (contacts[i].id == id) {
				contacts.erase(contacts.begin() + i);
				return;
			}
		}
	}

	void Send(bool canceled = false)
	{
		TouchActions actions;
		gestures.Frame(contacts, gNow, units, canceled, actions);
		Take(actions);
	}

	void Pen(bool isNear)
	{
		TouchActions actions;
		gestures.SetPenNear(isNear, gNow, actions);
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
					circle = a.state != R5_TOUCH_UP;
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
				case TouchAction::PINCH:
					scale = a.scale;
					middle = a.where;
					if (a.state == B_WHEEL_PHASE_CHANGED)
						continue;
					snprintf(line, sizeof(line), a.state
						== B_WHEEL_PHASE_BEGAN ? "pinch(%g " : "%g) ", scale);
					break;
				case TouchAction::FINGERS:
					line[0] = '\0';
					for (const TouchAction::Finger& finger : a.fingers) {
						char text[64];
						snprintf(text, sizeof(text), "%d%c(%g,%g) ",
							(int)finger.id, " bm-ec"[finger.phase],
							finger.where.x, finger.where.y);
						log += text;
					}
					log += "| ";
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
	TouchContacts	contacts;
	int32			target;
	bigtime_t		answerAfter;
	bigtime_t		answerTime;
	float			units;
	int32			serial;
	BPoint			scrolled;
	float			scale;
	BPoint			middle;
	bool			circle;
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
test_pinch()
{
	Finger f(R5_TOUCH_PINCHES);
	f.Put(1, 100, 100);
	f.Send();
	f.Pass(10000);
	f.Put(2, 200, 100);
	f.Send();
	f.Put(1, 95, 100);
	f.Put(2, 210, 100);
	f.Send();
	EXPECT(f, "");
	// from here on, so that nothing jumps
	f.Put(1, 90, 100);
	f.Put(2, 220, 100);
	f.Send();
	EXPECT(f, "pinch(1 ");
	CHECK(f.middle == BPoint(155, 100));
	f.Put(1, 25, 100);
	f.Put(2, 285, 100);
	f.Send();
	CHECK(f.scale == 2 && f.middle == BPoint(155, 100));
	// a third finger does not matter, and it stays a pinch when both move on
	f.Put(3, 500, 500);
	f.Put(1, 25, 300);
	f.Put(2, 285, 300);
	f.Send();
	CHECK(f.scale == 2 && f.middle == BPoint(155, 300) && f.circle);
	// the first one that is lifted ends it, and the rest does nothing
	f.Lift(2);
	f.Send();
	EXPECT(f, "2) ");
	CHECK(!f.circle && f.gestures.IsDown());
	f.Put(1, 25, 600);
	f.Send();
	f.Pass(900000);
	f.Lift(3);
	f.Send();
	CHECK(f.gestures.IsDown());
	f.Lift(1);
	f.Send();
	EXPECT(f, "");
	CHECK(!f.gestures.IsDown()
		&& f.gestures.NextDeadline() == B_INFINITE_TIMEOUT);
	f.Pass(900000);
	f.Down(10, 10);
	f.Up();
	EXPECT(f, "move0(10,10) press1*1(10,10) ");

	// one finger still, the other moves; and together until they meet
	Finger one(R5_TOUCH_PINCHES);
	one.Put(1, 100, 100);
	one.Put(2, 200, 100);
	one.Send();
	one.Pass(10000);
	one.Put(2, 170, 100);
	one.Send();
	EXPECT(one, "pinch(1 ");
	one.Put(2, 100, 100);
	one.Send();
	CHECK(one.scale > 0 && one.scale < 0.1f);

	// it scrolled first
	Finger late(R5_TOUCH_PINCHES);
	late.Down(100, 100);
	late.Pass(10000);
	late.Move(100, 150);
	late.Put(2, 200, 150);
	late.Send();
	EXPECT(late, "move0(100,100) scroll( ) ");
	late.Put(2, 250, 150);
	late.Send();
	EXPECT(late, "pinch(1 ");
	late.Send(true);
	EXPECT(late, "1) ");
}


static void
test_two_fingers_scroll()
{
	for (int pinches = 0; pinches < 2; pinches++) {
		Finger f(pinches ? R5_TOUCH_PINCHES : R5_TOUCH_CONTENT);
		f.Put(1, 100, 500);
		f.Put(2, 200, 500);
		f.Send();
		f.Pass(10000);
		for (int i = 1; i <= 10; i++) {
			f.Put(1, 100, 500 - i * 10);
			f.Put(2, 202, 500 - i * 10);
			f.Send();
			f.Pass(10000);
		}
		EXPECT(f, "move0(100,500) scroll( ");
		CHECK(f.scrolled == BPoint(0, 80));
		// what it is, it stays
		f.Put(2, 400, 400);
		f.Send();
		EXPECT(f, "");
		// it glides on, and the finger that is still there does nothing
		f.Lift(2);
		f.Send();
		f.Pass(5000000);
		EXPECT(f, ") ");
		CHECK(f.scrolled.y > 100);
		f.Up();
		EXPECT(f, "");
	}

	// a view that does not ask for it is not pinched, and two fingers that
	// rest or tap click nothing
	Finger f;
	f.Put(1, 100, 100);
	f.Put(2, 200, 100);
	f.Send();
	f.Pass(10000);
	f.Put(1, 50, 100);
	f.Put(2, 250, 100);
	f.Send();
	f.Pass(900000);
	f.Lift(1);
	f.Lift(2);
	f.Send();
	f.Pass(900000);
	EXPECT(f, "");

	// held, then a second finger: no menu
	f.Down(100, 100);
	f.Pass(600000);
	f.Put(2, 200, 100);
	f.Send();
	f.Lift(2);
	f.Up();
	f.Pass(300000);
	EXPECT(f, "held ");

	// no answer, or a late one, about two fingers
	for (int after = -1; after <= 150000; after += 150001) {
		Finger none(R5_TOUCH_PINCHES, after);
		none.Put(1, 100, 100);
		none.Put(2, 200, 100);
		none.Send();
		none.Pass(10000);
		none.Put(1, 100, 150);
		none.Put(2, 200, 150);
		none.Send();
		EXPECT(none, "");
		none.Pass(200000);
		EXPECT(none, "move0(100,100) scroll( ");
		none.Lift(1);
		none.Lift(2);
		none.Send();
		EXPECT(none, ") ");
	}

	// a flick with two fingers that was over before the answer
	Finger flick(R5_TOUCH_CONTENT, 60000);
	flick.Put(1, 100, 500);
	flick.Put(2, 200, 500);
	flick.Send();
	for (int i = 1; i <= 5; i++) {
		flick.Pass(8000);
		flick.Put(1, 100, 500 - i * 20);
		flick.Put(2, 200, 500 - i * 20);
		flick.Send();
	}
	flick.Lift(1);
	flick.Lift(2);
	flick.Send();
	EXPECT(flick, "move0(100,500) scroll( ");
	flick.Pass(5000000);
	EXPECT(flick, ") ");
	CHECK(flick.scrolled.y > 100);

	// the page keeps following the first finger when another one comes down,
	// and only a view that can pinch waits for what the two do
	Finger more;
	more.Down(100, 100);
	more.Pass(10000);
	more.Move(100, 150);
	more.Put(2, 200, 150);
	more.Send();
	more.Put(1, 100, 160);
	more.Send();
	EXPECT(more, "move0(100,100) scroll( ");
	CHECK(more.scrolled == BPoint(0, -10));

	// further apart on the way, but not as much as they scroll
	Finger wide(R5_TOUCH_PINCHES);
	wide.Put(1, 100, 500);
	wide.Put(2, 200, 500);
	wide.Send();
	wide.Pass(10000);
	wide.Put(1, 85, 400);
	wide.Put(2, 215, 400);
	wide.Send();
	EXPECT(wide, "move0(100,500) scroll( ");

	// what is dragged is not disturbed by a second finger
	Finger drag(R5_TOUCH_DRAGS);
	drag.Put(1, 100, 100);
	drag.Put(2, 200, 100);
	drag.Send();
	drag.Pass(5000);
	drag.Put(1, 110, 100);
	drag.Put(2, 300, 100);
	drag.Send();
	drag.Lift(2);
	drag.Send();
	drag.Put(1, 120, 100);
	drag.Send();
	drag.Up();
	EXPECT(drag, "move0(100,100) press1*1(100,100) move1(110,100) "
		"move1(120,100) release(120,100) ");
}


static void
test_raw()
{
	Finger f(R5_TOUCH_RAW);
	f.Put(1, 100, 100);
	f.Send();
	EXPECT(f, "");
	f.Pass(3000);
	EXPECT(f, "1b(100,100) | ");
	f.Put(2, 200, 100);
	f.Send();
	EXPECT(f, "1-(100,100) 2b(200,100) | ");
	f.Pass(900000);
	f.Put(2, 210, 100);
	f.Send();
	EXPECT(f, "1-(100,100) 2m(210,100) | ");
	f.Lift(1);
	f.Send();
	EXPECT(f, "1e(100,100) 2-(210,100) | ");
	CHECK(f.circle && f.gestures.fFinger == BPoint(210, 100));
	// a palm is not lifted
	f.Put(3, 50, 50);
	f.Send();
	f.Log();
	f.Put(3, 50, 50, true);
	f.Send();
	EXPECT(f, "2-(210,100) 3c(50,50) | ");
	f.Put(3, 50, 50);
	f.Send();
	EXPECT(f, "");
	f.Pen(true);
	EXPECT(f, "2c(210,100) | ");
	CHECK(!f.circle);
	f.Pen(false);
	f.Lift(2);
	f.Send();
	f.Lift(3);
	f.Send();
	CHECK(!f.gestures.IsDown());
	f.Pass(900000);
	EXPECT(f, "");

	// so short that the answer comes when it is over: a click then
	f.Down(100, 100);
	f.Up();
	EXPECT(f, "move0(100,100) press1*1(100,100) ");
}


static void
test_palm()
{
	// a palm from the start is not there
	Finger f;
	f.Put(5, 500, 500, true);
	f.Send();
	f.Pass(900000);
	CHECK(!f.gestures.IsDown());
	f.Down(100, 100);
	f.Pass(50000);
	f.Up();
	f.Pass(200000);
	EXPECT(f, "move0(100,100) press1*1(100,100) release(100,100) ");
	// it stays one, whatever the screen says, until it is off
	f.Put(5, 500, 500);
	f.Send();
	f.Lift(5);
	f.Send();
	f.Pass(200000);
	EXPECT(f, "");
	f.Put(5, 500, 500);
	f.Send();
	f.Lift(5);
	f.Send();
	f.Pass(200000);
	EXPECT(f, "move0(500,500) press1*1(500,500) release(500,500) ");

	// a finger that turns out to be one did nothing
	f.Pass(900000);
	f.Down(100, 100);
	f.Pass(50000);
	f.Put(1, 100, 100, true);
	f.Send();
	f.Up();
	f.Pass(900000);
	EXPECT(f, "");
}


static void
test_pen_near()
{
	Finger f;
	f.Down(100, 100);
	f.Pass(50000);
	f.Pen(true);
	f.Up();
	EXPECT(f, "");
	f.Down(100, 100);
	f.Pass(50000);
	f.Up();
	EXPECT(f, "");
	// the hand is still there when the pen goes
	f.Down(100, 100);
	f.Pen(false);
	f.Move(100, 200);
	f.Up();
	f.Pass(900000);
	EXPECT(f, "");
	f.Down(100, 100);
	f.Up();
	EXPECT(f, "move0(100,100) press1*1(100,100) ");
	f.Pass(900000);
	f.Log();

	// two pens, and one more that goes than came
	f.Pen(true);
	f.Pen(true);
	f.Pen(false);
	f.Down(100, 100);
	CHECK(f.gestures.fState == TouchGestures::IDLE);
	f.Up();
	f.Pen(false);
	f.Pen(false);
	f.Pen(true);
	f.Down(100, 100);
	CHECK(f.gestures.fState == TouchGestures::IDLE);
}


static void
test_reporter()
{
	BInputServerDevice device;
	R5TouchReporter touch(device);
	r5_digitizer_info info = { true, true, 344, 194, NULL };
	touch.SetTo(info);
	touch.Report(NULL, 0, 1);
	CHECK(device.sent.empty());
	r5_touch_contact fingers[12] = { { 7, 0.5f, 0.25f, false },
		{ 8, 0.6f, 0.25f, true } };
	touch.Report(fingers, 1, 2);
	CHECK(device.sent.size() == 1);
	BMessage& first = device.sent[0];
	CHECK(first.what == B_R5_TOUCH_FRAME && first.lists["id"].size() == 1
		&& first.lists["id"][0] == 7 && first.lists["x"][0] == 0.5
		&& first.lists["y"][0] == 0.25 && first.lists["palm"][0] == 0);
	CHECK(first.numbers.count(R5_DIGITIZER_BUILT_IN_FIELD) == 1);
	CHECK(first.points[R5_DIGITIZER_SIZE_FIELD] == BPoint(344, 194));
	CHECK(first.numbers.count(R5_TOUCH_CANCELED_FIELD) == 0);
	// fingers that rest are no news; another one, or a palm, is
	touch.Report(fingers, 1, 3);
	CHECK(device.sent.size() == 1);
	touch.Report(fingers, 2, 4);
	CHECK(device.sent.size() == 2 && device.sent[1].lists["palm"][1] == 1);
	fingers[1].palm = false;
	touch.Report(fingers, 2, 5);
	fingers[1].x = 0.7f;
	touch.Report(fingers, 2, 6);
	CHECK(device.sent.size() == 4);
	touch.Report(fingers, 0, 7);
	CHECK(device.sent.size() == 5 && device.sent[4].lists.count("id") == 0);
	touch.Report(fingers, 0, 8);
	touch.Cancel();
	CHECK(device.sent.size() == 5);
	for (int i = 0; i < 12; i++)
		fingers[i].id = i;
	touch.Report(fingers, 12, 9);
	CHECK(device.sent.back().lists["id"].size() == 10);
	touch.Cancel();
	CHECK(device.sent.back().lists.count("id") == 0
		&& device.sent.back().numbers.count(R5_TOUCH_CANCELED_FIELD) == 1);
}


static void
test_screen()
{
	const BPoint glass(344, 194);
	const BRect left(0, 0, 1919, 1079);
	const BRect right(1920, 0, 4479, 1439);
	r5_touch_screen_info panel = { left, R5_BUILT_IN_YES, BPoint(340, 190), "" };
	r5_touch_screen_info hdmi = { right, R5_BUILT_IN_NO, BPoint(600, 340), "" };
	r5_touch_screen_info unknown = { left, R5_BUILT_IN_UNKNOWN, BPoint(0, 0), "" };

	// the panel, whichever screen is the main one and in whatever order
	r5_touch_screen_info both[2] = { hdmi, panel };
	CHECK(r5_find_touch_screen(both, 2, right, true, glass, NULL) == 1);
	CHECK(r5_find_touch_screen(both, 2, left, true, BPoint(0, 0), NULL) == 1);
	// the panel is off
	CHECK(r5_find_touch_screen(both, 1, right, true, glass, NULL)
		== R5_TOUCH_NO_SCREEN);
	// a driver that does not say (QEMU, VESA): the only screen
	CHECK(r5_find_touch_screen(&unknown, 1, left, true, glass, NULL) == 0);
	r5_touch_screen_info mixed[2] = { hdmi, unknown };
	CHECK(r5_find_touch_screen(mixed, 2, left, true, glass, NULL) == 1);
	CHECK(r5_find_touch_screen(NULL, 0, left, true, glass, NULL) == -1);
	// a touch monitor on USB: the screen of its size, else the main one
	CHECK(r5_find_touch_screen(both, 2, left, false, BPoint(598, 336), NULL) == 0);
	CHECK(r5_find_touch_screen(both, 2, left, false, BPoint(480, 270), NULL) == 1);
	CHECK(r5_find_touch_screen(both, 2, right, false, BPoint(0, 0), NULL) == 0);
	// two of the same size: the main one
	r5_touch_screen_info twins[2] = { hdmi, hdmi };
	twins[0].frame = left;
	CHECK(r5_find_touch_screen(twins, 2, right, false, BPoint(600, 340), NULL) == 1);
	CHECK(r5_find_touch_screen(twins, 2, left, false, BPoint(600, 340), NULL) == 0);

	// the one that was chosen, also with a picture of another size
	strcpy(twins[0].key, "AAA-0001-1");
	strcpy(twins[1].key, "AAA-0001-2");
	CHECK(r5_find_touch_screen(twins, 2, right, false, BPoint(600, 340),
		"AAA-0001-1") == 0);
	CHECK(r5_find_touch_screen(twins, 2, left, false, BPoint(100, 100),
		"AAA-0001-2") == 1);
	// it is not connected: as if none was chosen
	CHECK(r5_find_touch_screen(twins, 2, right, false, BPoint(600, 340),
		"BBB-0001-1") == 1);
	CHECK(r5_find_touch_screen(twins, 2, right, false, BPoint(600, 340), "")
		== 1);
	// the glass of the computer stays on its panel
	strcpy(both[0].key, "AAA-0001-1");
	CHECK(r5_find_touch_screen(both, 2, right, true, glass, "AAA-0001-1")
		== 1);
}


static void
add_choice(r5_touchscreen_settings& settings, const char* device, BPoint size,
	const char* key)
{
	r5_touchscreen_choice& choice = settings.choices[settings.choiceCount++];
	r5_copy_touch_string(choice.device, device, sizeof(choice.device));
	r5_copy_touch_string(choice.key, key, sizeof(choice.key));
	r5_copy_touch_string(choice.screen, key, sizeof(choice.screen));
	choice.size = size;
}


static void
test_settings()
{
	r5_touchscreen_settings settings;
	const BPoint size(600, 340);
	CHECK(r5_find_touch_choice(settings, "USB Tablet 1", size) == -1);
	add_choice(settings, "USB Tablet 1", size, "A");
	CHECK(r5_find_touch_choice(settings, "USB Tablet 1", size) == 0);
	// plugged in again, or its pen, which says a little less
	CHECK(r5_find_touch_choice(settings, "USB Tablet 2", size) == 0);
	CHECK(r5_find_touch_choice(settings, "USB Tablet 2", BPoint(598, 337))
		== 0);
	// another one under the same name
	CHECK(r5_find_touch_choice(settings, "USB Tablet 1", BPoint(300, 200))
		== -1);
	CHECK(r5_find_touch_choice(settings, "USB Tablet 2", BPoint(0, 0)) == -1);
	CHECK(r5_find_touch_choice(settings, NULL, BPoint(0, 0)) == -1);
	// two of the same size
	add_choice(settings, "USB Tablet 2", size, "B");
	CHECK(r5_find_touch_choice(settings, "USB Tablet 1", size) == 0);
	CHECK(r5_find_touch_choice(settings, "USB Tablet 2", size) == 1);
	CHECK(r5_find_touch_choice(settings, "USB Tablet 3", size) == -1);
	// one that does not say its size goes by its name
	add_choice(settings, "I2C Tablet 1", BPoint(0, 0), "C");
	CHECK(r5_find_touch_choice(settings, "I2C Tablet 1", BPoint(0, 0)) == 2);

	// chosen on the page: two of the same size, one after the other
	r5_touchscreen_settings chosen;
	const char* const both[] = { "USB Tablet 1", "USB Tablet 2" };
	r5_set_touch_choice(chosen, both[0], size, "A", "Screen A", both, 2);
	r5_set_touch_choice(chosen, both[1], size, "B", "Screen B", both, 2);
	CHECK(chosen.choiceCount == 2);
	CHECK(r5_find_touch_choice(chosen, both[0], size) == 0
		&& r5_find_touch_choice(chosen, both[1], size) == 1);
	// the second one finds its own again, and does not follow the first
	r5_set_touch_choice(chosen, both[1], size, "", "", both, 2);
	CHECK(chosen.choiceCount == 2 && chosen.choices[1].key[0] == '\0'
		&& r5_find_touch_choice(chosen, both[1], size) == 1);
	// one that has another name now
	r5_touchscreen_settings again;
	r5_set_touch_choice(again, both[0], size, "A", "Screen A", both, 1);
	r5_set_touch_choice(again, both[1], size, "B", "Screen B", both + 1, 1);
	CHECK(again.choiceCount == 1 && strcmp(again.choices[0].key, "B") == 0);
	r5_set_touch_choice(again, both[1], size, "", "", both + 1, 1);
	CHECK(again.choiceCount == 0);
	// more than there is room for: the oldest goes
	for (int32 i = 0; i < 10; i++) {
		char name[] = "Tablet 0";
		name[7] += i;
		r5_set_touch_choice(again, name, BPoint(0, 0), "A", "", NULL, 0);
	}
	CHECK(again.choiceCount == again.kMaxChoices
		&& strcmp(again.choices[0].device, "Tablet 2") == 0
		&& strcmp(again.choices[7].device, "Tablet 9") == 0);

	settings.enabled = false;
	settings.holdTime = 300;
	settings.showCircle = false;
	settings.penIgnoresFingers = false;
	settings.penButton = B_TERTIARY_MOUSE_BUTTON;
	BMessage message;
	r5_write_touchscreen_settings(settings, message);
	r5_touchscreen_settings back;
	r5_read_touchscreen_settings(message, back);
	CHECK(!back.enabled && back.holdTime == 300 && !back.showCircle
		&& !back.penIgnoresFingers
		&& back.penButton == B_TERTIARY_MOUSE_BUTTON);
	CHECK(back.choiceCount == 3);
	CHECK(strcmp(back.choices[1].device, "USB Tablet 2") == 0
		&& strcmp(back.choices[1].key, "B") == 0
		&& strcmp(back.choices[1].screen, "B") == 0
		&& back.choices[1].size == size);

	// no file
	r5_read_touchscreen_settings(BMessage(), back);
	CHECK(back.enabled && back.holdTime == 500 && back.showCircle
		&& back.penIgnoresFingers
		&& back.penButton == B_SECONDARY_MOUSE_BUTTON
		&& back.choiceCount == 0);

	// a file that somebody wrote by hand
	BMessage strange;
	strange.AddInt32("hold_time", 1);
	strange.AddInt32("pen_button", 6);
	for (int32 i = 0; i < 20; i++) {
		strange.AddString("screen:device", i == 0 ? ""
			: "a name that is far too long for the name of a device in R5");
		strange.AddString("screen:key", "A");
	}
	r5_read_touchscreen_settings(strange, back);
	CHECK(back.holdTime == kMinTouchHoldTime);
	CHECK(back.penButton == B_SECONDARY_MOUSE_BUTTON);
	CHECK(back.choiceCount == back.kMaxChoices);
	CHECK(strlen(back.choices[0].device) == B_OS_NAME_LENGTH - 1);
	strange.AddInt32("hold_time", 100000);
	strange.AddInt32("pen_button", 0);
	r5_read_touchscreen_settings(strange, back);
	CHECK(back.holdTime == kMaxTouchHoldTime);
	CHECK(back.penButton == B_SECONDARY_MOUSE_BUTTON);
}


static void
test_hold_time()
{
	Finger f;
	f.gestures.SetHoldTime(300000);
	f.Down(100, 100);
	f.Pass(299000);
	EXPECT(f, "");
	f.Pass(2000);
	EXPECT(f, "held ");
	f.Up();
	f.Pass(1000000);
	EXPECT(f, "move0(100,100) press2*1(100,100) release(100,100) ");

	f.gestures.SetHoldTime(800000);
	f.Down(100, 100);
	f.Pass(799000);
	EXPECT(f, "");
	f.Pass(2000);
	EXPECT(f, "held ");
	f.Up();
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
	test_pinch();
	test_two_fingers_scroll();
	test_raw();
	test_palm();
	test_pen_near();
	test_reporter();
	test_screen();
	test_settings();
	test_hold_time();
	printf(sFailures == 0 ? "touch gestures: all passed\n"
		: "touch gestures: %d failed\n", sFailures);
	return sFailures == 0 ? 0 : 1;
}
