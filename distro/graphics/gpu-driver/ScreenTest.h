/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Only in a driver for a test stick (R5_SCREEN_TEST): lets r5-screen-test hold the
 * screen and measure it. Screen.cpp calls these in the thread of the screens.
 */
#ifndef GPU_DRIVER_SCREEN_TEST_H
#define GPU_DRIVER_SCREEN_TEST_H


#include <Drivers.h>

#include "r5_drm_screen.h"


extern const char* const kScreenTestNode;
extern device_hooks gScreenTestHooks;

/*!	app_server showed this. */
void screen_test_saw(const r5_screen_commit& commit);
/*!	True while the test has the screen: it is kept for the end. */
bool screen_test_keeps_flip(const r5_screen_flip& flip);
bool screen_test_keeps_pointer(const r5_screen_cursor& cursor);
/*!	How long the thread may wait before it calls screen_test_end(). */
bigtime_t screen_test_wait();
/*!	The screen is app_server's again. Does nothing without a test. */
void screen_test_end(r5_drm_screen* screen);


#endif	// GPU_DRIVER_SCREEN_TEST_H
