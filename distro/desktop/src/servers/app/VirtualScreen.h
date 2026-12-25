/*
 * Copyright 2005-2009, Haiku.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Axel Dörfler, axeld@pinc-software.de
 */
#ifndef VIRTUAL_SCREEN_H
#define VIRTUAL_SCREEN_H


#include "ScreenConfigurations.h"
#include "ScreenManager.h"

#include <Message.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <Region.h>
#include <Locker.h>

#include <vector>

#include "R5Scale.h"
// SPDX-SnippetEnd


class Desktop;
class DrawingEngine;
class HWInterface;


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// The key a monitor is remembered by (r5_monitor_key.h), "" without one.
void r5_screen_key(Screen* screen, char* key, size_t size);
// SPDX-SnippetEnd


class VirtualScreen {
public:
								VirtualScreen();
								~VirtualScreen();

			::DrawingEngine*	DrawingEngine() const
									{ return fDrawingEngine; }

			// TODO: can we have a multiplexing HWInterface as well?
			//	If not, this would need to be hidden, and only made
			//	available for the Screen class
			::HWInterface*		HWInterface() const
									{ return fHWInterface; }

			status_t			SetConfiguration(Desktop& desktop,
									const ScreenConfigurations& configurations,
									ScreenConfigurations& currentConfigurations,
									uint32* _changedScreens = NULL);

			status_t			AddScreen(Screen* screen,
									const ScreenConfigurations& configurations,
									ScreenConfigurations& currentConfigurations);
			status_t			RemoveScreen(Screen* screen);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			void				SetOffscreen(::HWInterface* interface,
									::DrawingEngine* engine, BRect frame);
// SPDX-SnippetEnd

			void				UpdateFrame();
			BRect				Frame() const;

			// TODO: we need to play with a real multi-screen configuration to
			//	figure out the specifics here
			void				SetScreenFrame(int32 index, BRect frame);

			Screen*				ScreenAt(int32 index) const;
			Screen*				ScreenByID(int32 id) const;
			BRect				ScreenFrameAt(int32 index) const;
			int32				CountScreens() const;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// Step 4 (docs/DISPLAY-CORE.md): the screen with this id (exact;
			// B_MAIN_SCREEN_ID is the first), its place on the desktop, the
			// id after it, and the screen that holds most of a frame.
			Screen*				ScreenByExactID(int32 id) const;
			bool				ScreenFrameByID(int32 id, BRect& frame) const;
			bool				NextScreenID(int32 id, int32& next) const;
			Screen*				ScreenFor(BRect frame) const;
			// The union of the screens (not the bounding rectangle).
			void				GetScreenRegion(BRegion& region) const;
			// The main screen (multi_screen_main, chosen on the Display
			// page): where the Deskbar is, and the screen of BScreen()
			// without an id. Inside app_server the first screen keeps id 0
			// and owns the drawing; between app_server and its clients the
			// ids of the first screen and the chosen main screen are swapped
			// (R5ClientScreenID(), its own inverse), so B_MAIN_SCREEN_ID is
			// the chosen screen there.
			int32				R5ClientScreenID(int32 id) const;
			int32				R5MainIndex() const
									{ return fR5MainIndex; }
			// The main screen's place on the desktop.
			BRect				R5MainFrame() const
									{ return ScreenFrameAt(fR5MainIndex); }
			// Client coordinates (owner, 1 Dec 2026): applications see the
			// main screen at (0, 0), as on Windows and macOS; a screen left
			// of or above it has negative coordinates. Inside app_server
			// the desktop still starts at (0, 0), because it draws into one
			// buffer from there. R5Origin() is the main screen's place in
			// app_server's coordinates; every point and frame that crosses
			// to or from a client is moved by it. It stays while the
			// desktop is hidden, and is read without the screen lock.
			BPoint				R5Origin() const;
			BPoint				R5ToClient(BPoint point) const
									{ return point - R5Origin(); }
			BRect				R5ToClient(BRect frame) const
									{ BPoint o = R5Origin();
									  return frame.OffsetByCopy(-o.x, -o.y); }
			BPoint				R5FromClient(BPoint point) const
									{ return point + R5Origin(); }
			BRect				R5FromClient(BRect frame) const
									{ BPoint o = R5Origin();
									  return frame.OffsetByCopy(o.x, o.y); }

			// Display scaling (R5Scale.h, docs/design/SCALING.md): a scale
			// per screen. Every frame above is in logical units; the real
			// frames are the pixels of the screens and of the drawing
			// buffer. With every scale at 1 both are the same. The calls
			// below are safe from any thread; they answer from the last
			// layout, also while the desktop is hidden.
			// \a scales: one per screen, in the order of ScreenAt(); \a main
			// is the main screen's, and the desktop's while it is hidden.
			void				SetR5Scales(const std::vector<float>& scales,
									float main);
			bool				R5HasScales(const std::vector<float>& scales,
									float main) const;
			// Whether a screen is not at 100 %.
			bool				R5IsScaled() const { return fR5Scaled; }
			// The main screen's scale.
			float				R5Scale() const { return fR5Scale; }
			// The largest of the screens on the desktop.
			float				R5LargestScale() const;
			// The scale of the screen a point in units lies on.
			float				R5ScaleAt(BPoint point) const
									{ return R5MapFor(point).scale; }
			float				R5ScaleByID(int32 id) const;
			BRect				R5RealFrame() const;
			// The map of a window whose left top corner is \a anchor, on
			// the grid of the screen with the id \a home (Window::R5Home()),
			// or of the nearest screen.
			r5_scale_map		R5MapFor(BPoint anchor,
									int32 home = -1) const;
			// The same for each screen a frame lies on: \a home's first.
			struct r5_part {
				r5_scale_map	map;
				BRect			real;
				// the screen in units, and its own grid (map is the one of
				// a window at anchor)
				BRect			frame;
				r5_scale_map	grid;
			};
			// \a exact: also a screen where only the first pixel is off
			// (a desktop window, whose pictures end with the screens).
			int32				R5PartsFor(BPoint anchor, int32 home,
									const BRect& frame, r5_part* parts,
									int32 maxParts, bool exact = false) const;
			// The frame in units of the screen with that id.
			bool				R5PlaceFrame(int32 id, BRect& frame) const;
			// The pixels a wallpaper has to fit into, on the screen with
			// exactly the frame \a frame (units), or with \a span on all
			// screens together. False when \a map is not that screen's grid.
			bool				R5PictureArea(const BRect& frame,
									const r5_scale_map& map, bool span,
									BRect& area) const;
			BPoint				R5ToReal(BPoint point) const;
			BPoint				R5FromReal(BPoint point) const;
			// \a region, screen by screen; what is on no screen goes.
			// exact: only the pixels that are the region's on the grid of
			// the screen, else one more on every side.
			void				R5ToReal(BRegion& region,
									bool exact = false) const;
			// The screens in pixels (GetScreenRegion(), ScreenFrameAt()).
			void				R5GetRealRegion(BRegion& region) const;
			BRect				R5RealFrameAt(int32 index) const;
			// input_server works in pixels with the main screen at (0, 0):
			// to the pixels of the desktop and to logical units.
			BPoint				R5RealOrigin() const;
			BPoint				R5InputToReal(BPoint point) const
									{ return point + R5RealOrigin(); }
			BPoint				R5FromInput(BPoint point) const
									{ return R5FromReal(R5InputToReal(point)); }
			BRect				R5RealToInput(BRect frame) const
									{ return frame.OffsetByCopy(
										-R5RealOrigin().x, -R5RealOrigin().y); }
			// A frame a screen configuration holds (pixels), in the logical
			// units of the screen with that id, or of the main screen.
			BRect				R5FromStored(BRect frame, int32 id = -1) const;
			static const int32	kR5MaxPlaces = 16;
// SPDX-SnippetEnd

private:
			status_t			_GetMode(Screen* screen,
									const ScreenConfigurations& configurations,
									display_mode& mode) const;
			void				_Reset();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			void				_R5Layout();
			BRect				_R5PlaceReal();
			BRect				_R5PlaceLogical();
			void				_R5SharePlaces();
			float				_R5KnownScale(int32 id) const;
// SPDX-SnippetEnd

	struct screen_item {
		Screen*	screen;
		BRect	frame;
		// TODO: do we want to have a different color per screen as well?
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		BRect	real;
		float	scale;
// SPDX-SnippetEnd
	};

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	struct r5_place {
		BRect	frame;
		BRect	real;
		float	scale;
		int32	id;

		r5_scale_map Map() const
		{
			r5_scale_map map;
			map.scale = scale;
			map.left = (int32)frame.left;
			map.top = (int32)frame.top;
			map.realLeft = (int32)real.left;
			map.realTop = (int32)real.top;
			return map;
		}
	};
	struct r5_known_scale {
		int32	id;
		float	scale;
	};
// SPDX-SnippetEnd

			BRect				fFrame;
			BObjectList<screen_item, true> fScreenList;
			::DrawingEngine*	fDrawingEngine;
			::HWInterface*		fHWInterface;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			int32				fR5MainIndex;
			int32				fR5MainID;
				// read without the screen lock (R5ClientScreenID())
			int64				fR5Origin;
				// x in the high, y in the low 32 bits (R5Origin())
			int64				fR5RealOrigin;
				// the same in pixels (R5RealOrigin())
			// display scaling: the screens of the last layout, and the scales
			// for the next (SetConfiguration() makes the list again)
			float				fR5Scale;
			bool				fR5Scaled;
			std::vector<r5_known_scale> fR5KnownScales;
			BRect				fR5RealFrame;
	mutable	BLocker				fR5PlacesLock;
			r5_place			fR5Places[kR5MaxPlaces];
			int32				fR5PlaceCount;
// SPDX-SnippetEnd
};

#endif	/* VIRTUAL_SCREEN_H */
