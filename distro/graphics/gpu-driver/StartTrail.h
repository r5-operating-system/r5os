/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef START_TRAIL_H
#define START_TRAIL_H


#include <SupportDefs.h>


/*!	What the core says while it starts, on the disk before the next thing happens.

	When a card stops the computer, the log is still in memory and is lost. Here a
	thread waits until its line is on the disk, so the last line of the file is the
	step that did not end. A line of an interrupt follows within a moment. Only for
	the first minute with the setting "gpu_debug": each line costs a write.

	The file is start.txt in /boot/system/var/log/r5-gpu, and the start before it
	is start-before.txt.
*/
void	start_trail_begin(const char* driver);
// Can be called at any time and from anywhere, also from an interrupt. After the
// first minute it does nothing.
void	start_trail_add(const char* line);
void	start_trail_end();


#endif	// START_TRAIL_H
