/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_SETUP_WINDOW_H
#define R5_SETUP_WINDOW_H


#include <windows.h>

#include <stdint.h>
#include <string>
#include <vector>


class Painter;


// The screens of the approved mockup, in its order.
enum SetupScreen {
	SCREEN_WELCOME = 0,
	SCREEN_CHECK,
	SCREEN_ROOM,
	SCREEN_ACCOUNT,
	SCREEN_OVERVIEW,
	SCREEN_INSTALLING,
	SCREEN_FAILED,
	SCREEN_DONE,
	SCREEN_NO_ENTRY,
	SCREEN_RESUME,
	SCREEN_REMOVE,
	SCREEN_COUNT
};


/*!	R5 Setup's one window (docs/design/WINDOWS-SETUP.md, section 9): R5's
	yellow tab and a square panel in a window without Windows' frame.

	Windows still treats it as an ordinary window (taskbar, Alt+Tab); it
	draws no title bar or border of its own (WM_NCCALCSIZE), the window's
	region is the tab and the panel, so the strip beside the tab is the
	desktop, and the tab drags the window. The shadow is R5's own, drawn
	with per-pixel alpha in a second window under this one, which owns it:
	a window drawn with UpdateLayeredWindow() cannot show the edit fields
	and buttons, which are real Windows controls here (keyboard,
	clipboard, input methods, screen readers).
*/
class SetupWindow {
public:
						SetupWindow();
						~SetupWindow();

			bool		Create(SetupScreen screen);
			HWND		Window() const { return fWindow; }
			void		ShowScreen(SetupScreen screen);

			// A picture of the window with its shadow, 32 bits with
			// alpha, for the build's screen shots.
			bool		Capture(std::vector<uint32_t>& pixels, int& width,
							int& height);

private:
	static	LRESULT CALLBACK _WindowProc(HWND window, UINT message,
							WPARAM wParam, LPARAM lParam);
			LRESULT		_Message(UINT message, WPARAM wParam,
							LPARAM lParam);

			float		_Px(float dip) const;
			void		_SetScale(float scale);
			void		_Layout();
			void		_UpdateRegion();
			void		_UpdateShadow();
			void		_MoveShadow();

			void		_Paint(HDC dc);
			void		_PaintFrame(Painter& painter);
			void		_PaintHead(Painter& painter);
			void		_PaintBody(Painter& painter);
			void		_PaintWelcome(Painter& painter, float top);
			void		_DrawButton(const DRAWITEMSTRUCT& item);

			void		_Command(int id);

			HWND		fWindow;
			HWND		fShadow;
			HWND		fLeft;
			HWND		fBack;
			HWND		fNext;
			SetupScreen	fScreen;
			float		fScale;
			float		fTabWidth;
			bool		fActive;
			std::vector<uint32_t> fShadowPixels;
			int			fShadowWidth;
			int			fShadowHeight;
};


#endif	// R5_SETUP_WINDOW_H
