/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A driver of R5 whose drawing side is a core from the maker of the card
 * (docs/design/GPU-LINUX-CORE.md, section 3). Driver.cpp has what is the same
 * for every maker, and another file the card.
 */
#ifndef GPU_DRIVER_H
#define GPU_DRIVER_H


#include <Drivers.h>
#include <OS.h>

#include "r5_core.h"

struct drm_device;
#ifdef R5_SCREEN_TEST
struct r5_drm_screen;
struct r5_screen_test;
#endif


struct gpu_driver_card {
	uint16		vendor;
	uint16		device;
	// where it is on the bus
	uint8		bus;
	uint8		slot;
	uint8		function;
};


/*	The screens of a card whose core runs them (Screen.cpp). Start() comes after
	the core's, and gives the name of the node. The node closes before the core
	stops.
*/
struct gpu_driver_screen {
	// whether all is there that app_server needs for it
	bool				(*can_be_used)();
	// "pointer": the card may draw it
	const char*			(*start)(const gpu_driver_card& card,
							r5_core_card* core, bool pointer);
	// Around the core's sleep. Sleep() comes before it: calls from programs then
	// wait until wake(), which comes after it. That one says false when a picture
	// was moving before and none is now.
	void				(*sleep)();
	bool				(*wake)();
	device_hooks*		hooks;
	// The computer restarts or goes off, and app_server still runs. From here on
	// every call is refused, and when this says B_OK none is in the core. It waits
	// until "end" at most.
	status_t			(*rest)(bigtime_t end);
};


/*	What the file of a maker gives. Take() and GiveBack() are about the driver
	that has the screen of the card, and run where the kernel loads or unloads
	this driver. Start() and Stop() are about the core, and run in a thread of
	their own.
*/
/*	What take() says when another add-on for the same card is the one that the
	settings chose. That is no failure, so nobody hears of it. */
#define GPU_DRIVER_NOT_ITS_TURN		B_NAME_IN_USE


struct gpu_driver_maker {
	// The driver of the screen: its settings, and its name in the paths and in
	// the log. A person sees one driver for the card.
	const char*			name;
	const char*			gpu_node;
	const char*			sensor_node;
	// the folder with the maker's firmware, in data/firmware
	const char*			firmware;
	// How the files begin that say how a start went (StartCheck.h, VideoStart.h).
	// Two add-ons for one card have the same name above; each keeps files of its own,
	// or a bad start of one turns off the other
	const char*			marks;
	uint16				vendor;
	// Whether r5_gpu_maker.h can turn it on. The cards of xe are not in there.
	bool				by_table;
	const r5_core_ops*	ops;

	status_t			(*take)(gpu_driver_card* _card);
	void				(*give_back)();
	// R5_CORE_*. With "video" also the engines for video, where the card has them.
	// With "screen" the core runs the screens too, and the picture of the
	// computer's firmware goes.
	int					(*start)(bool video, bool screen, r5_core_card** _core);
	void				(*stop)(r5_core_card* core);
	// The computer restarts or goes off, and nothing else stops the card. Its
	// screens and its shell are at rest by then. Or NULL: the driver of the
	// screen does it.
	void				(*rest)(r5_core_card* core);

	// These are NULL when another driver has the screens of the card. The node is
	// "screen_node" and the place on the bus.
	const gpu_driver_screen*	screen;
	const char*			screen_node;
	drm_device*			(*screen_device)(r5_core_card* core);

	// Whether the card draws. A core with the screens may start without that, so
	// that there is a picture. NULL: a core that started draws.
	bool				(*draws)(r5_core_card* core);

	// Around sleep, in a thread of the kernel; R5_CORE_*. After sleep() did not
	// work the core goes on. A core with the screens turns them off and on again.
	// Both are NULL for a card that cannot sleep.
	// "idle": it keeps its power, S0ix; else S3.
	int					(*sleep)(r5_core_card* core, bool idle);
	int					(*wake)(r5_core_card* core);
	// Why this card cannot sleep now, to go behind "has no driver that can sleep",
	// or NULL. The hook itself is NULL when there is never a reason.
	const char*			(*stays_awake)(r5_core_card* core);
	// "marks" of the add-on that gets the card when this one does not pass, and has
	// the same core. Or NULL.
	const char*			next_marks;

#ifdef R5_SCREEN_TEST
	// What r5-screen-test asks of the card (ScreenTest.cpp).
	int					(*measure)(r5_drm_screen* screen, uint32 connector,
							uint32 op, r5_screen_test* test);
#endif
};

extern const gpu_driver_maker kMaker;


/*!	Runs the function in a thread of the kernel of its own, waits for it, and
	gives its answer.
*/
status_t gpu_driver_run(status_t (*function)(void* data), void* data,
	const char* name);
/*!	A screen shows a picture of this driver, so the log need not go to the disk every
	second any more. Whether the start was good is for StartWatch.h.
*/
void gpu_driver_start_is_good();
#ifdef R5_SCREEN_TEST
/*!	Only the card goes to sleep, for that time, and wakes up again. The computer and
	its programs go on, as far as they do not need the card.
*/
status_t gpu_driver_test_sleep(bool idle, bigtime_t time, bigtime_t* _down,
	bigtime_t* _up);
#endif

// Tested.cpp
//!	What the settings say about the core.
enum gpu_driver_choice {
	GPU_DRIVER_OFF,
	GPU_DRIVER_ON,
	GPU_DRIVER_BY_CARD		// nothing: r5_gpu_maker.h knows
};

bool gpu_driver_is_safe_mode();
gpu_driver_choice gpu_driver_read_choice();
/*!	Whether the core is on in this start, by the settings or for a card of this
	computer.
*/
bool gpu_driver_is_wanted();


#endif	// GPU_DRIVER_H
