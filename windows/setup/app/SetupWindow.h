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

#include "SetupFlow.h"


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

// The confirmations drawn over the panel.
enum SetupAlert {
	ALERT_NONE = 0,
	ALERT_INSTALL,
	ALERT_REMOVE,
	ALERT_STOP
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
			// The window with made-up values, for the build's screen
			// shots: welcome, check, check-bitlocker, room, account,
			// overview, install-alert, installing, failed, done, noentry,
			// resume, remove, remove-alert. Runs no step.
			bool		CreateSample(const wchar_t* name);
			// Shows the window of the R5 Setup that is already open.
	static	bool		BringForward();
			HWND		Window() const { return fWindow; }
			SetupModel&	Model() { return fModel; }
			void		ShowScreen(SetupScreen screen);
			void		ShowAlert(SetupAlert alert);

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
			HWND		_Control(int id, const wchar_t* className,
							DWORD style, const wchar_t* text = L"");
			void		_Place(int id, float left, float top, float width,
							float height);
			void		_SetScale(float scale);
			void		_Layout();
			void		_UpdateRegion();
			void		_UpdateShadow();
			void		_MoveShadow();
			void		_UpdateNext();
			float		_BodyTop() const;

			void		_Paint(HDC dc);
			void		_PaintFrame(Painter& painter);
			void		_PaintHead(Painter& painter);
			void		_PaintBody(Painter& painter);
			void		_PaintAlert(Painter& painter);
			void		_PaintWelcome(Painter& painter, float top);
			void		_PaintCheck(Painter& painter, float top);
			void		_PaintRoom(Painter& painter, float top);
			void		_PaintAccount(Painter& painter, float top);
			void		_PaintOverview(Painter& painter, float top);
			void		_PaintInstalling(Painter& painter, float top);
			void		_PaintFailed(Painter& painter, float top);
			void		_PaintDone(Painter& painter, float top);
			void		_PaintNoEntry(Painter& painter, float top);
			void		_PaintResume(Painter& painter, float top);
			void		_PaintRemove(Painter& painter, float top);
			float		_PaintNote(Painter& painter, float top,
							const wchar_t* bold, const std::wstring& text,
							uint32_t fill, uint32_t border, uint32_t color);

			void		_DrawControl(const DRAWITEMSTRUCT& item);
			void		_PaintSlider(HDC dc);
			void		_TellSlider();
			void		_ShowTicks();

			void		_Command(int id, int code);
			void		_Next();
			void		_Back();
			void		_Left();
			bool		_Writing() const;
			bool		_StartTask(FlowTask task);
			void		_FlowEvent(FlowEvent* event);
			void		_AccountChanged(int id);
			bool		_AccountValid() const;
			void		_ReadAccount();
			void		_SetDefaultRoom();
			void		_ChooseFile();
			void		_FileChanged();
			void		_SaveLog();
			void		_Restart();
			void		_Log(const std::string& line);

	static	LRESULT CALLBACK _SliderProc(HWND window, UINT message,
							WPARAM wParam, LPARAM lParam);
			void		_SetRoom(int64_t mib);

			struct CheckLine {
				std::wstring	title;
				std::wstring	text;
				const char*		mark;		// ok, warn, no, wait
				bool			action;		// "Turn off" / "Try again"
				int				percent;	// a bar, or -1
			};
			std::vector<CheckLine> _CheckLines() const;

			HWND		fWindow;
			HWND		fShadow;
			SetupScreen	fScreen;
			SetupAlert	fAlert;
			bool		fAlertTick;
			float		fScale;
			float		fTabWidth;
			bool		fActive;
			std::vector<uint32_t> fShadowPixels;
			int			fShadowWidth;
			int			fShadowHeight;
			HFONT		fFieldFont;
			HBRUSH		fFieldBrush;

			SetupModel	fModel;
			SetupFlow*	fFlow;
			bool		fChecking;
			std::wstring fFlowStep;
			double		fFraction;
			ULONGLONG	fInstallStart;
			std::string	fError;
			std::string	fDetail;
			std::vector<std::string> fLog;
			int			fCountdown;
			bool		fLoginEdited;
			bool		fShowPassword;
			bool		fUndoing;
			bool		fUndoFailed;
			bool		fRemoved;
			bool		fStopAsked;
			int			fFocusField;
};


#endif	// R5_SETUP_WINDOW_H
