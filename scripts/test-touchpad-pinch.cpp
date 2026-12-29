/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5 Operating System Contributors
 *
 * Host test of two fingers on a touchpad: a pinch or scrolling, with the real
 * movement_maker.cpp and made-up touchpads (docs/design/TOUCH.md, 1.3).
 */


#include "HostKits.h"
#include "Input.h"

inline void debug_printf(const char*, ...) {}

inline uint32
count_set_bits(uint32 value)
{
	return __builtin_popcount(value);
}


#define private public
#include "movement_maker.cpp"
#undef private


bigtime_t gNow = 1000000;
static int sFailures;

#define CHECK(condition) \
	do { \
		if (!(condition)) { \
			printf("FAIL line %d: %s\n", __LINE__, #condition); \
			sFailures++; \
		} \
	} while (0)


/*!	A touchpad of 100 by 60 mm. */
struct Touchpad {
	Touchpad(bool tellsSpan = true)
		:
		tellsSpan(tellsSpan),
		scale(0),
		scrolled(0),
		buttons(0)
	{
		touchpad_specs specs = {};
		specs.areaEndX = 3000;
		specs.areaEndY = 1800;
		specs.edgeMotionWidth = 40;
		specs.realMaxPressure = 50;
		specs.maxPressure = 255;
		maker.SetSpecs(specs);
		maker.SetSettings(kDefaultTouchpadSettings);
		maker.click_speed = 500000;
	}

	/*!	Two fingers; "x" and "y" is where the driver says that they are. */
	void Two(float x, float y, float spanX, float spanY, uint8 button = 0)
	{
		touchpad_movement event = {};
		event.fingers = 3;
		event.fingerWidth = 0;
		event.xPosition = (uint32)x;
		event.yPosition = (uint32)y;
		event.zPressure = 50;
		event.buttons = button;
		if (tellsSpan) {
			event.fingerSpanX = (uint32)fabsf(spanX);
			event.fingerSpanY = (uint32)fabsf(spanY);
		}
		Send(event);
	}

	void One(float x, float y)
	{
		touchpad_movement event = {};
		event.fingers = 1;
		event.fingerWidth = 5;
		event.xPosition = (uint32)x;
		event.yPosition = (uint32)y;
		event.zPressure = 50;
		Send(event);
	}

	void None()
	{
		touchpad_movement event = {};
		event.fingerWidth = 5;
		Send(event);
	}

	void Send(const touchpad_movement& event)
	{
		gNow += 8000;
		mouse_movement movement;
		scroll_movement scroll;
		bigtime_t timeout;
		CHECK(maker.EventToMovement(&event, &movement, timeout, &scroll)
			== B_OK);
		if (scroll.phase == B_WHEEL_PHASE_BEGAN)
			log += "scroll( ";
		else if (scroll.phase == B_WHEEL_PHASE_ENDED)
			log += ") ";
		if (maker.pinch_phase == B_WHEEL_PHASE_BEGAN)
			log += "pinch( ";
		else if (maker.pinch_phase == B_WHEEL_PHASE_ENDED)
			log += ") ";
		if (maker.pinch_phase != B_WHEEL_PHASE_NONE) {
			scale = maker.pinch_scale;
			CHECK(movement.xdelta == 0 && movement.ydelta == 0);
		}
		scrolled += fabsf(scroll.x) + fabsf(scroll.y);
		buttons |= movement.buttons;
	}

	std::string Log()
	{
		std::string result = log;
		log.clear();
		return result;
	}

	TouchpadMovement	maker;
	bool				tellsSpan;
	float				scale;
	float				scrolled;
	uint32				buttons;
		// all that were pressed
	std::string			log;
};


static void
test_apart()
{
	// Two fingers scroll until it is clear that they do not; nothing moves
	// meanwhile. Here both fingers move, and the middle stays.
	Touchpad pad;
	for (int i = 0; i <= 50; i++)
		pad.Two(1500, 900, 600 + i * 24, 0);
	CHECK(pad.Log() == "scroll( ) pinch( ");
	CHECK(pad.scale > 2.2f && pad.scale < 2.6f && pad.scrolled == 0);
	pad.One(2000, 900);
	CHECK(pad.Log() == ") ");
	pad.None();
	CHECK(pad.Log() == "" && pad.buttons == 0);

	// one finger is still: the middle moves half as far, or the driver
	// follows the one that moves
	for (int whole = 1; whole <= 2; whole++) {
		Touchpad one;
		for (int i = 0; i <= 50; i++)
			one.Two(1500 + i * 5 * whole, 900, 600 + i * 10, 0);
		CHECK(one.Log() == "scroll( ) pinch( ");
		// the page moved less than half a step of a wheel before that
		CHECK(one.scrolled < 0.5f);
		one.None();
		CHECK(one.Log() == ") ");
	}

	// together, slanted, until they touch each other
	Touchpad together;
	for (int i = 0; i <= 40; i++)
		together.Two(1500, 900, 800 - i * 20, 400 - i * 10);
	CHECK(together.Log() == "scroll( ) pinch( ");
	CHECK(together.scale >= 0 && together.scale < 0.1f);
}


static void
test_scroll()
{
	// fingers never stay exactly as far apart
	Touchpad pad;
	for (int i = 0; i <= 50; i++)
		pad.Two(1500, 400 + i * 20, 600 + i * 3, i % 5);
	CHECK(pad.Log() == "scroll( " && pad.scrolled > 1);
	// and what scrolls keeps scrolling
	for (int i = 0; i <= 20; i++)
		pad.Two(1500, 1400, 750 + i * 40, 0);
	CHECK(pad.Log() == "");
	pad.None();
	CHECK(pad.Log() == ") ");
	// the next touch can be a pinch again
	for (int i = 0; i <= 20; i++)
		pad.Two(1500, 900, 600 + i * 24, 0);
	CHECK(pad.Log() == "scroll( ) pinch( ");

	// a touchpad that does not tell where each finger is scrolls as before
	Touchpad old(false);
	for (int i = 0; i <= 50; i++)
		old.Two(1500, 400 + i * 20, 600 + i * 24, 0);
	CHECK(old.Log() == "scroll( ");
}


static void
test_click()
{
	// two fingers that tap are the secondary button, also when they roll
	Touchpad pad;
	pad.Two(1500, 900, 600, 0);
	pad.Two(1500, 900, 640, 0);
	pad.None();
	CHECK(pad.buttons == 2 && pad.Log().find("pinch") == std::string::npos);

	// a quick pinch is not
	Touchpad quick;
	for (int i = 0; i <= 8; i++)
		quick.Two(1500, 900, 600 + i * 60, 0);
	quick.None();
	CHECK(quick.Log() == "scroll( ) pinch( ) " && quick.buttons == 0);

	// the button of the touchpad is held: that drags
	Touchpad held;
	for (int i = 0; i <= 20; i++)
		held.Two(1500, 900, 600 + i * 24, 0, 1);
	CHECK(held.Log().find("pinch") == std::string::npos && held.buttons != 0);
}


int
main()
{
	test_apart();
	test_scroll();
	test_click();
	printf(sFailures == 0 ? "touchpad pinch: all passed\n"
		: "touchpad pinch: %d failed\n", sFailures);
	return sFailures == 0 ? 0 : 1;
}
