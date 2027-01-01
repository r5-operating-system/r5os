/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef GPU_HDR_TEST_H
#define GPU_HDR_TEST_H


#include <SupportDefs.h>

struct r5_drm_screen;
struct r5_screen_commit;
struct r5_screen_flip;


//!	Before the first screen opens: "gpu_hdr_test" of the settings.
void hdr_test_start(bool wanted);

// All of these only in the thread of the screens.

//!	What app_server shows now.
void hdr_test_saw(const r5_screen_commit& commit);
void hdr_test_saw_flip(const r5_screen_flip& flip);
//!	The card slept, so the wait begins again.
void hdr_test_woke();
//!	The screens close.
void hdr_test_forget();
//!	When hdr_test_run() has to be called; B_INFINITE_TIMEOUT: never.
bigtime_t hdr_test_time();
/*!	Shows the test picture and puts back what app_server had. The thread does nothing
	else meanwhile, so the desktop stands still. It ends early when "rests" is not 0.
*/
void hdr_test_run(r5_drm_screen* screen, int32* rests);


#endif	// GPU_HDR_TEST_H
