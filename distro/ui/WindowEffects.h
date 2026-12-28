/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */
#ifndef _WINDOW_EFFECTS_H
#define _WINDOW_EFFECTS_H


#include <GraphicsDefs.h>
#include <SupportDefs.h>


class BView;
class BWindow;


namespace BAppearanceKit {


// The user's window effects (Settings and the Appearance program). They
// show in the GPU mode only; the CPU mode accepts and stores them.
enum {
	B_WINDOW_SHADOW			= 0x00000001,
	B_WINDOW_FROSTED_GLASS	= 0x00000002,
	B_WINDOW_ANIMATIONS		= 0x00000004
};

uint32		window_effects();
status_t	set_window_effects(uint32 effects);

// A program asks for glass behind its own content. Opt-in. The window
// must exist on the screen side (after the BWindow constructor); a view
// must be attached to a window, and that window must be locked.
status_t	set_window_glass(BWindow* window, bool glass);
status_t	set_view_glass(BView* view, bool glass);

// One step for both the shadow and the glass. The function has the name
// of the type, as stat() has that of struct stat: where the type is meant
// after this point, write "enum window_effect_strength".
enum window_effect_strength {
	B_WINDOW_EFFECTS_QUIET		= 1,
	B_WINDOW_EFFECTS_BALANCED	= 2,
	B_WINDOW_EFFECTS_GLASSY		= 3
};

window_effect_strength	window_effect_strength();
status_t	set_window_effect_strength(
				enum window_effect_strength strength);

// M12 (Q13): true while the GPU draws the letters (Skia, its own subpixel
// filter). Painter's average weight then has no effect. False in the CPU
// mode and when app_server cannot be asked.
bool		gpu_draws_text();

// A program rounds the corners of its own window, radius in pixels (0:
// square, the default; at most 64). The corners leave the window in both
// modes: blended in the GPU mode, stepped in the CPU mode. Content in a
// corner is clipped. For a window whose decorator draws round corners
// itself, the decorator's outline counts. Scale the radius with the font
// size, like other R5 measures (18 at 12 points).
status_t	set_window_corner_radius(BWindow* window, float radius);

// Deskbar styles (22 Nov 2026). The shadow of the program's own window,
// GPU mode only: B_WINDOW_SHADOW_DEFAULT as the decorator gives it (the
// default), B_WINDOW_SHADOW_FULL the full soft shadow of the effect step
// whatever the focus, also without a decorator, B_WINDOW_SHADOW_EDGE the
// same without the offset down, for a window against a screen edge.
enum window_shadow_kind {
	B_WINDOW_SHADOW_DEFAULT	= 0,
	B_WINDOW_SHADOW_FULL	= 1,
	B_WINDOW_SHADOW_EDGE	= 2
};

status_t	set_window_shadow(BWindow* window,
				enum window_shadow_kind kind);

// True while the compositor shows the window effects (the GPU mode):
// glass, shadow and animations can show. False in the CPU mode (Safe
// mode, no GPU) and when app_server cannot be asked.
bool		window_effects_active();

// The line along the outer edge of the program's own window, carried round
// the arc of its round corners by the compositor (stepped in the CPU mode).
// For a window without a decorator line, such as a borderless one; the
// program draws the straight sides itself. Width 0 (the default) is no
// line; at most 4.
status_t	set_window_edge_line(BWindow* window, rgb_color color,
				float width);

// External review, 23 Nov 2026. app_server sends this to every program when
// the window effects change or the compositor turns off (the GPU to the CPU
// mode), as B_COLORS_UPDATED for colours: bool "active" (as
// window_effects_active()) and uint32 "effects" (as window_effects()).
enum {
	B_WINDOW_EFFECTS_CHANGED	= 'r5we'
};

// Notifications (29 Nov 2026). How the program's own window shows and
// hides in the GPU mode with "Animations" on, also without a decorator:
// on every Show() it moves \a distance pixels from \a edge into its place
// while it fades in over \a showDuration (ease-out); on Hide() or Quit()
// it fades out over \a hideDuration where it is. B_SLIDE_NONE only fades.
// Both durations 0 (the default) give the window back the compositor's
// own open and close (decorated windows) or none. Nothing moves in the
// CPU mode or with "Animations" off. Distance 0 to 64, durations 0 to
// 1 second.
enum window_slide_edge {
	B_SLIDE_NONE		= 0,
	B_SLIDE_FROM_LEFT	= 1,
	B_SLIDE_FROM_TOP	= 2,
	B_SLIDE_FROM_RIGHT	= 3,
	B_SLIDE_FROM_BOTTOM	= 4
};

status_t	set_window_transition(BWindow* window,
				enum window_slide_edge edge, float distance,
				bigtime_t showDuration, bigtime_t hideDuration);

// 28 Dec 2026, for a window that lies against the edge of another one of
// the program, as a bar on glass along the bottom of a game.

// As set_window_corner_radius(), each corner with a radius of its own: 0
// leaves that one square.
status_t	set_window_corner_radii(BWindow* window, float leftTop,
				float rightTop, float leftBottom, float rightBottom);

// The corners of the frame that the window decorator draws round \a window
// now, as set_window_corner_radii() takes them (what the program set for its
// own window does not count): 0 for a square frame, and without one, as
// B_NO_BORDER_WINDOW_LOOK. A radius belongs to the outside of the frame; the
// arc of what lies inside it is smaller by the border (DecoratorFrame()).
// Ask again on B_THEME_CHANGED, B_COLORS_UPDATED and B_FONTS_UPDATED, after
// SetLook(), and when the window is activated: Appearance can change the
// decorator alone. A pointer may be NULL. Without B_OK nothing is written.
status_t	get_window_frame_radii(BWindow* window, float* leftTop,
				float* rightTop, float* leftBottom, float* rightBottom);

// The tab of the program's own window becomes a button of the program: the
// decorator the user chose always draws it as the tab of the active window,
// and a click on it sends BMessage(what) to \a window. The focus itself does
// not change. Nothing but the tab shows, no border, content or shadow, so it
// can stand on the edge of another window of the program. The width of the
// window is the most the tab can have.
// As for the close box, the click counts at the release of the primary
// button, where the press was: both on the tab, or both on the box (which
// then does not send B_QUIT_REQUESTED). A double click is two clicks.
// Nothing is sent while a modal window waits for an answer. The mouse and
// the window modifier keys do not move, resize, slide or activate the window,
// and it cannot be stacked or tiled. MoveTo(), ResizeTo() and Activate()
// work as before; B_AVOID_FOCUS keeps the keyboard away from it.
// 0 for \a what gives the ordinary window back. Without a tab, as with
// B_NO_BORDER_WINDOW_LOOK, it counts from the next SetLook() on.
status_t	set_window_tab_button(BWindow* window, uint32 what);


}	// namespace BAppearanceKit


#endif	// _WINDOW_EFFECTS_H
