/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * R5's own app_server link codes, kept out of Haiku's ServerProtocol.h
 * enum. Each value is fixed (a four-character code, as ServerApp's
 * kMsgAppQuit is), so it never moves when either list grows, and it is far
 * above AS_LAST_CODE: an app_server that does not know a code answers
 * B_ERROR (ServerApp::_DispatchMessage, default:), which is how a program
 * learns that it runs on an older app_server. Add a code at the end; a
 * code that shipped keeps its value and its meaning.
 * docs/APP-SERVER-COMPOSITOR.md, "The link message".
 */
#ifndef _R5_SERVER_PROTOCOL_H
#define _R5_SERVER_PROTOCOL_H


#include <SupportDefs.h>


enum {
	// #5548, once per shared swapchain, after AS_R5_SHARE_IMAGES, with a
	// reply. Program -> app_server: int32 view token, int32 share id,
	// sem_id wake, sem_id changed. From B_OK on, app_server releases wake
	// after every image semaphore it releases for this share (the image's
	// own first), and changed once when the view's size stops matching
	// the images (changed may be -1: none). B_NOT_ALLOWED: a semaphore of
	// another team, or they were already given; B_BAD_VALUE: no such
	// share. The value is 'r5Sw', written as a number: Mesa's build
	// finds this header in its own include/ (build-radv.sh), not as a
	// system header, and would warn on a multi-character constant.
	AS_R5_SHARE_WAKE = 0x72355377,
	// GPU performance round 1, M1: once per shared FIFO swapchain, after
	// AS_R5_SHARE_IMAGES, with a reply. Program -> app_server: int32 view
	// token, int32 share id. From B_OK on, a present while an image is
	// still pending waits in a queue instead of overtaking it, and the
	// compose shows one image per frame in present order, so the program
	// needs no retrace wait of its own (Wayland's FIFO is paced the same
	// way). B_BAD_VALUE: no such share. 'r5Sf' as a number.
	AS_R5_SHARE_FIFO = 0x72355366
};


#endif	// _R5_SERVER_PROTOCOL_H
