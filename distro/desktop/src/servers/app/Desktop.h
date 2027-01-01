/*
 * Copyright 2001-2020, Haiku.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Adrian Oanca, adioanca@cotty.iren.ro
 *		Stephan Aßmus, superstippi@gmx.de
 *		Axel Dörfler, axeld@pinc-software.de
 *		Andrej Spielmann, andrej.spielmann@seh.ox.ac.uk
 *		Brecht Machiels, brecht@mos6581.org
 *		Clemens Zeidler, haiku@clemens-zeidler.de
 *		Joseph Groover, looncraz@looncraz.net
 *		Tri-Edge AI
 *		Jacob Secunda, secundja@gmail.com
 */

/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */
#ifndef DESKTOP_H
#define DESKTOP_H


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <vector>

// SPDX-SnippetEnd
#include <AutoDeleter.h>
#include <Autolock.h>
#include <InterfaceDefs.h>
#include <List.h>
#include <Menu.h>
#include <ObjectList.h>
#include <Region.h>
#include <String.h>
#include <Window.h>

#include <ServerProtocolStructs.h>

#include "CursorManager.h"
#include "DelayedMessage.h"
#include "DesktopListener.h"
#include "DesktopSettings.h"
#include "EventDispatcher.h"
#include "MessageLooper.h"
#include "MultiLocker.h"
#include "Screen.h"
#include "ScreenManager.h"
#include "ServerCursor.h"
#include "StackAndTile.h"
#include "VirtualScreen.h"
#include "WindowList.h"
#include "Workspace.h"
#include "WorkspacePrivate.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <r5_display_outputs.h>
// SPDX-SnippetEnd


class BMessage;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
class Compositor;
class DirectBuffer;
class RenderingBuffer;
class BitmapHWInterface;
class UtilityBitmap;
// SPDX-SnippetEnd
class DecorAddOn;
class DrawingEngine;
class HWInterface;
class ServerApp;
class Window;
class WorkspacesView;
struct server_read_only_memory;

namespace BPrivate {
	class LinkSender;
};


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Counts a change of string widths on every desktop (Desktop.cpp).
void r5_font_generation_changed();
// SPDX-SnippetEnd


class Desktop : public DesktopObservable, public MessageLooper,
	public ScreenOwner {
public:
								Desktop(uid_t userID,
									const char* targetScreen);
	virtual						~Desktop();

			void				RegisterListener(DesktopListener* listener);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			status_t			Init(bool startHidden = false);

			bool				IsShown() const { return fShown; }
			status_t			Activate();
			status_t			Deactivate();
			// Tells input_server the screens of this desktop when it is the
			// shown one (#4760; also when input_server registers).
			void				R5SendScreensToInput();
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// Display scaling (AS_R5_GET_SCREEN_SCALE and
			// AS_R5_SET_SCREEN_SCALE in R5ServerProtocol.h). \a steps has
			// room for kR5ScaleStepCount.
			status_t			R5GetScale(int32 screenID, float& scale,
									int32& chosen, int32& recommended,
									int32* steps, int32& count);
			status_t			R5SetScale(int32 screenID, int32 percent);
			// AS_R5_GET_SCREEN_HDR
			struct screen_hdr {
				bool			supported;
				bool			canSwitch;
				bool			on;
				int32			white;
				int32			chosenWhite;
				int32			mostWhite;
			};
			status_t			R5GetHDR(int32 screenID, screen_hdr& hdr);
			// AS_R5_SET_SCREEN_HDR and AS_R5_SET_SCREEN_WHITE
			status_t			R5SetHDR(int32 screenID, bool on);
			status_t			R5SetWhite(int32 screenID, int32 white,
									bool store);
			// All windows locked: a program began or stopped to write into
			// the screen's memory itself.
			void				R5DirectAccessChanged();
			// All windows locked: the pointer is at \a where, in units, and
			// takes the size of the screen there.
			void				R5PointerMoved(BPoint where);
			// A finger is on a touch screen, was held or left it (an
			// r5_touch_state): a circle takes the place of the arrow,
			// or nothing without "circle".
			void				R5Touch(int32 state, BPoint where,
									BPoint realWhere, bool circle);
			// What a finger does at a place: the r5_touch_target bits, and
			// the view that asked for a pinch or for the fingers. "finger"
			// is false for two fingers on a touchpad, which only pinch.
			int32				R5TouchTarget(BPoint where, bool finger,
									BMessenger& window, int32& view);
			// Another pointing device is used: the arrow is back.
			void				R5LeaveTouch();
			// All windows locked: a mouse button went up. A window that was
			// moved to a screen with another scale is drawn for it now.
			void				R5SettleHomes();
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT

			// Fast user switching: where a uid 0 program attached to this
			// desktop goes when this desktop quits (the shown desktop's
			// port). Set by AppServer before B_QUIT_REQUESTED.
			void				SetHandoffPort(port_id port)
									{ fHandoffPort = port; }
			// Hand off uid 0 system services (excluding Login) to the newly
			// activated user desktop using the same _AdoptApp() path.
			void				HandoffSystemApps(port_id targetPort);
// SPDX-SnippetEnd

			uid_t				UserID() const { return fUserID; }
			const char*			TargetScreen() { return fTargetScreen; }
	virtual port_id				MessagePort() const { return fMessagePort; }
			area_id				SharedReadOnlyArea() const
									{ return fSharedReadOnlyArea; }

			::EventDispatcher&	EventDispatcher() { return fEventDispatcher; }

			void				BroadcastToAllApps(int32 code);
			void				BroadcastToAllWindows(int32 code);
			void				BroadcastToAllClients(BMessage* message);

			int32				GetAllWindowTargets(DelayedMessage& message);
			int32				GetAllAppTargets(DelayedMessage& message);

			filter_result		KeyEvent(uint32 what, int32 key,
									int32 modifiers);
	// Locking
			bool				LockSingleWindow()
									{ return fWindowLock.ReadLock(); }
			void				UnlockSingleWindow()
									{ fWindowLock.ReadUnlock(); }

			bool				LockAllWindows()
									{ return fWindowLock.WriteLock(); }
			void				UnlockAllWindows()
									{ fWindowLock.WriteUnlock(); }

			const MultiLocker&	WindowLocker() { return fWindowLock; }

	// Mouse and cursor methods

			void				SetCursor(ServerCursor* cursor);
			ServerCursorReference Cursor() const;
			void				SetManagementCursor(ServerCursor* newCursor);

			void				SetLastMouseState(const BPoint& position,
									int32 buttons, Window* windowUnderMouse);
									// for use by the mouse filter only
									// both mouse position calls require
									// the Desktop object to be locked
									// already
			void				GetLastMouseState(BPoint* position,
									int32* buttons) const;
									// for use by ServerWindow

			CursorManager&		GetCursorManager() { return fCursorManager; }

	// Screen and drawing related methods

			status_t			SetScreenMode(int32 workspace, int32 id,
									const display_mode& mode, bool makeDefault);
			status_t			GetScreenMode(int32 workspace, int32 id,
									display_mode& mode);
			status_t			GetScreenFrame(int32 workspace, int32 id,
									BRect& frame);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// The main screen as programs of this desktop see it, also while
			// it is hidden: in units, in pixels, and the map between them.
			void				R5MainScreen(BRect& frame, BRect& real,
									r5_scale_map& map);
// SPDX-SnippetEnd

			void				RevertScreenModes(uint32 workspaces);

			status_t			SetBrightness(int32 id, float brightness);

			MultiLocker&		ScreenLocker() { return fScreenLock; }

			status_t			LockDirectScreen(team_id team);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// all: the team ended, give back every nested lock (M11 review)
			status_t			UnlockDirectScreen(team_id team,
									bool all = false);
// SPDX-SnippetEnd

			const ::VirtualScreen& VirtualScreen() const
									{ return fVirtualScreen; }
			DrawingEngine*		GetDrawingEngine() const
									{ return fVirtualScreen.DrawingEngine(); }
			::HWInterface*		HWInterface() const
									{ return fVirtualScreen.HWInterface(); }

			void				RebuildAndRedrawAfterWindowChange(
									Window* window, BRegion& dirty);
									// the window lock must be held when calling
									// this function

	// ScreenOwner implementation
	virtual	void				ScreenRemoved(Screen* screen) {}
	virtual	void				ScreenAdded(Screen* screen) {}
	virtual	void				ScreenChanged(Screen* screen);
	virtual	bool				ReleaseScreen(Screen* screen) { return false; }

	// Workspace methods

			void				SetWorkspaceAsync(int32 index,
									bool moveFocusWindow = false);
			void				SetWorkspace(int32 index,
									bool moveFocusWindow = false);
			int32				CurrentWorkspace()
									{ return fCurrentWorkspace; }
			Workspace::Private&	WorkspaceAt(int32 index)
									{ return fWorkspaces[index]; }
			status_t			SetWorkspacesLayout(int32 columns, int32 rows);
			BRect				WorkspaceFrame(int32 index) const;

			void				StoreWorkspaceConfiguration(int32 index);

			void				AddWorkspacesView(WorkspacesView* view);
			void				RemoveWorkspacesView(WorkspacesView* view);

	// Window methods

			void				SelectWindow(Window* window);
			void				ActivateWindow(Window* window);
			void				SendWindowBehind(Window* window,
									Window* behindOf = NULL,
									bool sendStack = true);

			void				ShowWindow(Window* window);
			void				HideWindow(Window* window,
									bool fromMinimize = false);
			void				MinimizeWindow(Window* window, bool minimize);

			void				MoveWindowBy(Window* window, float x, float y,
									int32 workspace = -1);
			void				ResizeWindowBy(Window* window, float x,
									float y);
			void				SetWindowOutlinesDelta(Window* window,
									BPoint delta);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// M13 step 4: an outline that grows to the left or to the top
			void				SetWindowOutlinesDelta(Window* window,
									BPoint delta, bool left, bool top);
			// M13 step 4: whether a resize of this window shows only its
			// outline (its B_OUTLINE_RESIZE flag, or the compositor on
			// Lavapipe)
			bool				OutlineResize(Window* window);
// SPDX-SnippetEnd
			bool				SetWindowTabLocation(Window* window,
									float location, bool isShifting);
			bool				SetWindowDecoratorSettings(Window* window,
									const BMessage& settings);

			void				SetWindowWorkspaces(Window* window,
									uint32 workspaces);

			void				AddWindow(Window* window);
			void				RemoveWindow(Window* window);

			bool				AddWindowToSubset(Window* subset,
									Window* window);
			void				RemoveWindowFromSubset(Window* subset,
									Window* window);

			void				FontsChanged(Window* window);
			void				ColorUpdated(Window* window, color_which which,
									rgb_color color);

			void				SetWindowLook(Window* window, window_look look);
			void				SetWindowFeel(Window* window, window_feel feel);
			void				SetWindowFlags(Window* window, uint32 flags);
			void				SetWindowTitle(Window* window,
									const char* title);

			Window*				FocusWindow() const { return fFocus; }
			Window*				FrontWindow() const { return fFront; }
			Window*				BackWindow() const { return fBack; }

			Window*				WindowAt(BPoint where);

			Window*				MouseEventWindow() const
									{ return fMouseEventWindow; }
			void				SetMouseEventWindow(Window* window);

			void				SetViewUnderMouse(const Window* window,
									int32 viewToken);
			int32				ViewUnderMouse(const Window* window);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// With the window locked: its views changed, and another one than
			// the last mouse event went to is under the pointer now.
			bool				R5OtherViewUnderMouse(Window* window);
			// After that, without a lock.
			void				R5SendFakeMouseMoved(Window* window)
									{ _SendFakeMouseMoved(window); }
			// SPDX-SnippetEnd

			EventTarget*		KeyboardEventTarget();

			void				SetFocusWindow(Window* window = NULL);
			void				SetFocusLocked(const Window* window);

			Window*				FindWindowByClientToken(int32 token,
									team_id teamID);
			EventTarget*		FindTarget(BMessenger& messenger);

			void				MarkDirty(BRegion& dirtyRegion, BRegion& exposeRegion);
			void				MarkDirty(BRegion& region)
									{ return MarkDirty(region, region); }
			void				Redraw();
			void				RedrawBackground();

			bool				ReloadDecor(DecorAddOn* oldDecor);

			BRegion&			BackgroundRegion()
									{ return fBackgroundRegion; }

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			Compositor*			GetCompositor() const
									{ return fCompositor; }
			// The compositor ended the GPU mode; all windows are locked.
			void				CompositorTurnedOff();
			// Display scaling: what a BDirectWindow writes to at a scale
			// other than 1, NULL at 1 (then the screen) or without memory.
			// All windows locked.
			RenderingBuffer*	R5DirectBuffer(bool start);
// SPDX-SnippetEnd

			void				MinimizeApplication(team_id team);
			void				BringApplicationToFront(team_id team);
			void				WindowAction(int32 windowToken, int32 action);

			void				WriteWindowList(team_id team,
									BPrivate::LinkSender& sender);
			void				WriteWindowInfo(int32 serverToken,
									BPrivate::LinkSender& sender);
			void				WriteApplicationOrder(int32 workspace,
									BPrivate::LinkSender& sender);
			void				WriteWindowOrder(int32 workspace,
									BPrivate::LinkSender& sender);

			//! The window lock must be held when accessing a window list!
			WindowList&			CurrentWindows();
			WindowList&			AllWindows();

			Window*				WindowForClientLooperPort(port_id port);

			StackAndTile*		GetStackAndTile() { return &fStackAndTile; }
private:
			WindowList&			_Windows(int32 index);

			void				_FlushPendingColors();

			void				_LaunchInputServer();
			void				_GetLooperName(char* name, size_t size);
			void				_PrepareQuit();
			void				_DispatchMessage(int32 code,
									BPrivate::LinkReceiver &link);

			void				_UpdateFloating(int32 previousWorkspace = -1,
									int32 nextWorkspace = -1,
									Window* mouseEventWindow = NULL);
			void				_UpdateBack();
			void				_UpdateFront(bool updateFloating = true);
			void				_UpdateFronts(bool updateFloating = true);
			bool				_WindowHasModal(Window* window) const;
			bool				_WindowCanHaveFocus(Window* window) const;

			void				_WindowChanged(Window* window);
			void				_WindowRemoved(Window* window);

			void				_ShowWindow(Window* window,
									bool affectsOtherWindows = true);
			void				_HideWindow(Window* window);

			void				_UpdateSubsetWorkspaces(Window* window,
									int32 previousIndex = -1,
									int32 newIndex = -1);
			void				_ChangeWindowWorkspaces(Window* window,
									uint32 oldWorkspaces, uint32 newWorkspaces);
			void				_BringWindowsToFront(WindowList& windows,
									int32 list, bool wereVisible);
			Window*				_LastFocusSubsetWindow(Window* window);
			bool				_CheckSendFakeMouseMoved(
									const Window* lastWindowUnderMouse);
			void				_SendFakeMouseMoved(Window* window = NULL);

			Screen*				_DetermineScreenFor(BRect frame);
			void				_RebuildClippingForAllWindows(
									BRegion& stillAvailableOnScreen);
			void				_TriggerWindowRedrawing(
									BRegion& dirtyRegion, BRegion& exposeRegion);
			void				_SetBackground(BRegion& background);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			void				_MoveWindowComposed(Window* window, int32 x,
									int32 y);
			void				_ResizeWindowComposed(Window* window, int32 x,
									int32 y);
// SPDX-SnippetEnd

			status_t			_ActivateApp(team_id team);

			void				_SuspendDirectFrameBufferAccess();
			void				_ResumeDirectFrameBufferAccess();

			void				_ScreenChanged(Screen* screen);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			void				_R5StoreScreenMode(int32 workspace,
									Screen* screen, const display_mode& mode);
			void				_R5RescueWindows();
			void				_R5PlaceWindowsOnShow(BPoint hiddenOrigin);
			void				_R5PlaceOnMainScreen(Window* window);
			void				_R5AddScreens(BMessage& update) const;
			// display scaling (docs/design/SCALING.md), all windows locked
			struct scaled_screen;
			float				_R5CursorScale() const;
			static void			_R5ReadScreen(Screen* screen,
									scaled_screen& info);
			bool				_R5FindScreen(int32 clientID,
									scaled_screen& info, float& scale,
									bool& isMain);
			int32				_R5ChosenScale(
									const scaled_screen& screen) const;
			void				_R5WantedScales(std::vector<float>& scales,
									float& main);
			bool				_R5HasWantedScales();
			bool				_R5AdoptScale();
			// HDR (docs/design/HDR.md), all windows locked
			Screen*				_R5ScreenForClient(int32 clientID);
			status_t			_R5SetWhite(int32 screenID, int32 white,
									bool store);
			int32				_R5White(::HWInterface* screen,
									const r5_display_hdr_info& light) const;
			status_t			_R5AdoptHDR();
			void				_R5PauseHDR(bool pause);
			int32				fR5HDRPaused = 0;
			bool				fR5HDRWaits = false;
			void				_R5SetHome(Window* window);
			bool				_R5FollowDefaultFonts(bool scaled);
			void				_R5ReadLargeFontSize();
			void				_R5SetDefaultFontSize(float size);
			bool				_R5EdgeUnits(Window* window,
									const BRegion& region,
									BRegion& edge) const;
			void				_R5SetClipping(Window* window,
									BRegion& available) const;
			BPoint				_R5OutsideScreen(Window* window,
									int32 workspace);
			void				_R5KeepOnScreens();
			void				_R5KeepPlaces(
									const std::vector<Screen*>& screens,
									const std::vector<BRect>& before);
			void				_R5ChangeScale();
			ServerCursor*		_R5CursorFor(ServerCursor* cursor);
			ServerCursor*		_R5TouchCursor();
			void				_R5ShowCursor();
// SPDX-SnippetEnd
			void				_SetCurrentWorkspaceConfiguration();
			void				_SetWorkspace(int32 index,
									bool moveFocusWindow = false);

private:
	friend class DesktopSettings;
	friend class LockedDesktopSettings;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			status_t			_EnsureOffscreenTarget(BRect frame);
			void				_RebindWindowsToScreen(::HWInterface* interface);
// SPDX-SnippetEnd
			uid_t				fUserID;
			char*				fTargetScreen;
			::VirtualScreen		fVirtualScreen;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			Compositor*			fCompositor;
			ObjectDeleter<DirectBuffer> fR5DirectBuffer;
			// a program's pointer at the scale of the screen it is on
			ServerCursorReference fR5CursorSource;
			ServerCursorReference fR5CursorScaled;
			float				fR5CursorScaledBy;
			// the scale of the screen the pointer is on, and the system's
			// pointers for a screen with another scale than the main one
			float				fR5PointerScale;
			CursorManager		fR5OtherCursors;
			// the last r5_touch_state, 0 while the arrow is shown; and the
			// circle for it
			int32				fR5TouchState;
			ServerCursorReference fR5TouchCursor;
			float				fR5TouchDiameter;
			bool				fR5TouchCircle;
			float				fR5OtherCursorsScale;
			// _ScreenChanged() is at work: it tells every window
			bool				fR5TellsScreens;
			// Display scaling: what a screen's choice and its recommended
			// step depend on. The main one is kept while the desktop is
			// hidden and has no screens. Written with all windows locked.
			struct scaled_screen {
				char			key[64];
				int32			width;
				int32			height;
				float			cmWidth;
				float			cmHeight;
			};
			scaled_screen		fR5MainScreen;
			// The default font size, and the larger one a large screen gets
			// at 100 %; 0 when the person's own fonts were loaded.
			float				fR5PlainFontSize;
			float				fR5LargeFontSize;
			bool				fShown;
			display_mode		fHiddenMode;
			BReference<UtilityBitmap> fOffscreenBitmap;
			ObjectDeleter<BitmapHWInterface> fOffscreenHW;
			ObjectDeleter<DrawingEngine> fOffscreenEngine;

			// How each ServerApp was started, so a uid 0 program can be
			// handed to another desktop (see SetHandoffPort()).
			struct AppOrigin {
				ServerApp*	app;
				port_id		clientReplyPort;
				port_id		clientLooperPort;
				int32		clientToken;
				port_id		relayReplyPort;
				bool		handOff;
			};
			AppOrigin*			_FindOrigin(ServerApp* app);
			void				_AdoptApp(BPrivate::LinkReceiver& link);
			BObjectList<AppOrigin, true> fOrigins;
			port_id				fHandoffPort;
// SPDX-SnippetEnd
			ObjectDeleter<DesktopSettingsPrivate>
								fSettings;
			port_id				fMessagePort;
			::EventDispatcher	fEventDispatcher;
			area_id				fSharedReadOnlyArea;
			server_read_only_memory* fServerReadOnlyMemory;

			BLocker				fApplicationsLock;
			BObjectList<ServerApp> fApplications;

			sem_id				fShutdownSemaphore;
			int32				fShutdownCount;

			::Workspace::Private fWorkspaces[kMaxWorkspaces];
			MultiLocker			fScreenLock;
			BLocker				fDirectScreenLock;
			team_id				fDirectScreenTeam;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			int32				fDirectScreenCount;
// SPDX-SnippetEnd
			int32				fCurrentWorkspace;
			int32				fPreviousWorkspace;

			WindowList			fAllWindows;
			WindowList			fSubsetWindows;
			WindowList			fFocusList;
			Window*				fLastWorkspaceFocus[kMaxWorkspaces];

			BObjectList<WorkspacesView> fWorkspacesViews;
			BLocker				fWorkspacesLock;

			CursorManager		fCursorManager;
			ServerCursorReference fCursor;
			ServerCursorReference fManagementCursor;

			MultiLocker			fWindowLock;

			BRegion				fBackgroundRegion;
			BRegion				fScreenRegion;

			Window*				fMouseEventWindow;
			const Window*		fWindowUnderMouse;
			const Window*		fLockedFocusWindow;
			int32				fViewUnderMouse;
			BPoint				fLastMousePosition;
			int32				fLastMouseButtons;

			Window*				fFocus;
			Window*				fFront;
			Window*				fBack;

			StackAndTile		fStackAndTile;

			BMessage			fPendingColors;
};

#endif	// DESKTOP_H
