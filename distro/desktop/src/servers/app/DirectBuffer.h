/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Display scaling, phase 1 (docs/design/SCALING.md): what a BDirectWindow
 * writes to while the desktop is scaled.
 */
#ifndef DIRECT_BUFFER_H
#define DIRECT_BUFFER_H


#include <map>

#include <OS.h>
#include <Referenceable.h>
#include <Region.h>

#include "RenderingBuffer.h"
#include "ServerBitmap.h"


class Desktop;
class Window;


/*!	A BDirectWindow writes pixels at its place on the screen, in the units its
	frame is in. At a scale of 1 that is the screen's frame buffer, and the
	compositor pauses. At another scale it is this memory instead (owner,
	24 Dec 2026): as large as the desktop in logical units, so the program's
	frame and clipping fit it as they are. A thread draws each window's
	visible part into the window, enlarged, up to 60 times a second.

	One per Desktop, made for the first such window. The programs clone the
	area, so a new size (the old area goes) does not take the memory from
	under a program that still has it.
*/
class DirectBuffer : public RenderingBuffer {
public:
								DirectBuffer(Desktop* desktop);
	virtual						~DirectBuffer();

	// All windows locked. B_OK with memory of this size.
			status_t			SetTo(uint32 width, uint32 height);
	// All windows locked: a window starts to write.
			void				Wake();
	// All windows locked: the clipping or the place of one changed.
			void				WindowsChanged() { fWindowsChanged = true; }

	virtual	status_t			InitCheck() const;
	virtual	color_space			ColorSpace() const { return B_RGB32; }
	virtual	void*				Bits() const { return fBits; }
	virtual	uint32				BytesPerRow() const { return fWidth * 4; }
	virtual	uint32				Width() const { return fWidth; }
	virtual	uint32				Height() const { return fHeight; }

private:
	struct Shown {
		BReference<UtilityBitmap> bitmap;
		BRegion					region;
		int32					same;
		uint32					round;
		bool					draw;
	};
	typedef std::map<Window*, Shown> ShownMap;

	static	status_t			_Thread(void* self);
			void				_Loop();
			bool				_Update();
			bool				_Look(bool& _any);
			bool				_Copy(Shown& shown);
			void				_UpdateWindow(Window* window);

			Desktop*			fDesktop;
			area_id				fArea;
			uint8*				fBits;
			uint32				fWidth;
			uint32				fHeight;
			sem_id				fWake;
			thread_id			fThread;
			bool				fQuit;
			bool				fWindowsChanged;
			uint32				fRound;
			ShownMap			fShown;
};


#endif	// DIRECT_BUFFER_H
