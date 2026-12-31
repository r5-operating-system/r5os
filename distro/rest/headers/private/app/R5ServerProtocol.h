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
	AS_R5_SHARE_FIFO = 0x72355366,
	// #5613: once per shared swapchain made with
	// VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR, after AS_R5_SHARE_IMAGES
	// and before the first present, with a reply. Program -> app_server:
	// int32 view token, int32 share id. From B_OK on, the compose draws the
	// share's images premultiplied over the window's own pixels and glass
	// under the view, instead of copying them. B_BAD_VALUE: no such share;
	// B_NOT_ALLOWED: no compositor. The WSI also sends it with view token
	// and share id -1 to learn whether app_server knows it: an older one
	// answers B_ERROR, and the WSI then offers only the opaque swapchain.
	// 'r5Sa' as a number.
	AS_R5_SHARE_ALPHA = 0x72355361,
	// #5670: the Mouse page of Settings wrote the pointer size of the
	// desktop's person (r5_cursor_scale). Program -> app_server, no data,
	// no reply; ServerApp passes it on to the Desktop, which makes its
	// cursors again. 'r5Cs' as a number.
	AS_R5_CURSOR_SCALE_CHANGED = 0x72354373,
	// Display scaling (docs/design/SCALING.md): the size of a view in
	// pixels, for the images of a Vulkan surface, with a reply. Program ->
	// app_server: int32 view token, uint32 width, uint32 height (the
	// view's size as the program has it). Back: uint32 width, uint32
	// height, the same numbers at a scale of 1. B_BAD_VALUE: no such view.
	// An older app_server answers B_ERROR: it has no scale. 'r5Vp' as a
	// number.
	AS_R5_VIEW_PIXELS = 0x72355670,
	// Display scaling: the scale of a screen, with a reply. Program ->
	// app_server: int32 screen id. Back: float the scale in use now, int32
	// the person's choice in percent (0: none), int32 the recommended step,
	// int32 count, and that many int32 steps the person may choose (0 when
	// the desktop cannot be scaled: Safe mode, no Skia). B_BAD_VALUE: no
	// such screen. An older app_server answers B_ERROR. 'r5Sg' as a number.
	AS_R5_GET_SCREEN_SCALE = 0x72355367,
	// Chooses the scale for the person of the desktop, stored for the main
	// screen's monitor and used on every screen at once, with a reply.
	// Program -> app_server: int32 screen id, int32 percent (0 forgets the
	// choice). B_BAD_VALUE: no such screen, or not a step it may have;
	// B_NOT_SUPPORTED: the desktop cannot be scaled. 'r5Sc' as a number.
	AS_R5_SET_SCREEN_SCALE = 0x72355363,
	// Whether a screen can show HDR, with a reply (docs/design/HDR.md).
	// Program -> app_server: int32 screen id. Back: bool, what the screen
	// itself says; bool, whether it can be switched on here; bool, whether it
	// is on; int32, int32 and int32, the light of ordinary white, the person's
	// choice for it (0: none) and the most it may be, in cd/m2. B_BAD_VALUE:
	// no such screen. B_NOT_SUPPORTED: the graphics driver cannot read it.
	// 'r5Hd' as a number.
	AS_R5_GET_SCREEN_HDR = 0x72354864,
	// HDR on or off for a screen until app_server ends, as a screen mode that
	// is tried, with a reply when it is on the screen. The computer's settings
	// (screen_hdr) are for the next start. Program -> app_server: int32 screen
	// id, bool on. B_BAD_VALUE: no such screen; B_NOT_SUPPORTED: not here; any
	// other: the screen is ordinary. 'r5Hs' as a number.
	AS_R5_SET_SCREEN_HDR = 0x72354873,
	// The light of ordinary white on a screen in HDR, for the person of the
	// desktop, with a reply. Program -> app_server: int32 screen id, int32
	// cd/m2 (0 forgets the choice), bool whether it is stored too. B_BAD_VALUE:
	// no such screen. 'r5Hw' as a number.
	AS_R5_SET_SCREEN_WHITE = 0x72354877,
	// HDR of a screen ended by itself. Only from app_server to its Desktop, no
	// data and no reply. 'r5He' as a number.
	AS_R5_HDR_ENDED = 0x72354865,
	// Display scaling: gives a bitmap a sharp picture, the same picture made
	// larger, with a reply. Program -> app_server: int32 token of the
	// bitmap, int32 token of the sharp one (-1 takes it away). app_server
	// keeps the pixels the bitmap has now, and draws the sharp one on a
	// scaled screen as long as the bitmap still has exactly those pixels.
	// B_BAD_VALUE: no such bitmap, another colour space, a smaller picture,
	// or a bitmap that takes views. An older app_server answers B_ERROR.
	// 'r5Bs' as a number.
	AS_R5_SET_SHARP_BITMAP = 0x72354273,
	// Whether a bitmap still has the pixels it had when it got its sharp
	// picture, with a reply. Program -> app_server: int32 token. B_OK: it
	// has; B_ENTRY_NOT_FOUND: it has not, or it has no sharp picture.
	// 'r5Bc' as a number.
	AS_R5_CHECK_SHARP_BITMAP = 0x72354263,
	// Display scaling: the default fonts took another size with the scale.
	// Only from the Desktop to itself, no data that counts, no reply: it
	// tells the windows and the programs once no lock is held. 'r5Df' as a
	// number.
	AS_R5_DEFAULT_FONTS_CHANGED = 0x72354466
};


enum {
	// #5613: a bit of the options of BView::SetViewBitmap(), above every
	// Haiku option: the bitmap (B_RGBA32) has straight alpha. app_server
	// fills the view's colour first (alpha 0 on a glass view, as for any
	// glass view) and blends the bitmap over it with B_ALPHA_COMPOSITE,
	// instead of copying it. The WSI's copy path sets it for a
	// premultiplied swapchain, after it made the pixels straight.
	R5_VIEW_BITMAP_STRAIGHT_ALPHA = 0x40000000,
	// Display scaling: another bit of the same options, for a view that lies
	// right in a desktop window and covers a whole screen. The program draws
	// nothing into the view and gives it no children: its colour and this
	// bitmap are all there is. On a screen with another scale than the main
	// one, app_server then draws the view in the pixels of that screen
	// (docs/design/SCALING.md, "The wallpaper on the other screens").
	R5_VIEW_BITMAP_OWN_SCREEN = 0x20000000,
	// Display scaling: three more bits, the fit (r5_wallpaper_fit in
	// R5WallpaperFit.h) of a picture on a desktop view that covers a whole
	// screen: Fill, Fit, Stretch or Span. On a scaled screen app_server
	// works out the place again in the pixels of the screen; the one the
	// program gives is in whole units, and those need not end at the edge
	// of the screen. 0: the place is as given.
	R5_VIEW_BITMAP_FIT_MASK = 0x1c000000,
	R5_VIEW_BITMAP_FIT_SHIFT = 26
};


// The work area (docs/design/SNAP.md, section 4): the screen without the
// strip along the edge where the Deskbar is.
enum {
	// Deskbar's window keeps the strip along an edge free. Deskbar ->
	// app_server, no reply: int32 window token, int32 edge (R5_EDGE_*),
	// float margin (what a floating Deskbar leaves between itself and the
	// edge, in logical units). The size of the strip follows from the
	// window. From another program it is ignored. 'r5Re' as a number.
	AS_R5_RESERVE_SCREEN_EDGE = 0x72355265,
	// Program -> app_server, with a reply: int32 screen id. Back: BRect,
	// the work area on the current workspace, in the coordinates and units
	// of AS_GET_SCREEN_FRAME. An older app_server answers B_ERROR.
	// 'r5Wa' as a number.
	AS_R5_GET_WORK_AREA = 0x72355761
};


enum {
	R5_EDGE_NONE	= 0,
	R5_EDGE_LEFT	= 1,
	R5_EDGE_TOP		= 2,
	R5_EDGE_RIGHT	= 3,
	R5_EDGE_BOTTOM	= 4
};


enum {
	// Over app_server's admin port, from uid 0 only (AppServer.cpp), with a
	// reply: bool "sleep". The power service turns every screen off right
	// before a sleep in S0ix, and on again after it (docs/POWER.md, "The
	// screens"). The reply's what: B_OK; B_NOT_SUPPORTED, nothing was done:
	// the graphics driver has no such call (R5_DISPLAY_SLEEP); B_DEV_NOT_READY:
	// the main screen did not come back; another error on the way to sleep:
	// the screens are on. 'r5Ds' as a number.
	AS_R5_SLEEP_SCREENS = 0x72354473,

	// The same way, for the person at the computer, whichever desktop is on
	// screen: a program that asks through its own desktop, with BScreen or
	// idle_time(), hears nothing of use while that one is hidden (#6163).
	// Request: bool "on", or without it only the question. The reply's what is
	// the answer to "on" (HWInterface::SetDPMSMode()), or B_OK. Its int64
	// "idle" is the time since the last input, its int32 "screens" the number
	// of screens. 'r5Dp' as a number.
	AS_R5_SCREENS_IN_USE = 0x72354470
};


#endif	// _R5_SERVER_PROTOCOL_H
