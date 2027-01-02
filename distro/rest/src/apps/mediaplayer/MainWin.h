/*
 * MainWin.h - Media Player for the Haiku Operating System
 *
 * Copyright (C) 2006 Marcus Overhagen <marcus@overhagen.de>
 * Copyright (C) 2007-2010 Stephan Aßmus <superstippi@gmx.de> (MIT ok)
 *
 * Released under the terms of the MIT license.
 */

/*
 * R5 Operating System modifications in this file are MIT, like the original
 * work. They are wrapped in SPDX-Snippet markers. The copyright and license
 * notice above still cover the original work.
 */
#ifndef __MAIN_WIN_H
#define __MAIN_WIN_H


#include <Window.h>
#include <Menu.h>
#include <Button.h>
#include <Slider.h>

#include "Controller.h"
#include "ControllerView.h"
#include "InfoWin.h"
#include "ListenerAdapter.h"
#include "Playlist.h"
#include "PlaylistItem.h"
#include "VideoView.h"

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <CastKit.h>
#include <PowerRoster.h>
// SPDX-SnippetEnd


class ControllerObserver;
class PlaylistObserver;
class PlaylistWindow;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
class FullScreenBar;
class NowPlayingView;
class PlayOnNote;
class PlayOnView;
// SPDX-SnippetEnd


class MainWin : public BWindow {
public:
								MainWin(bool isFirstWindow,
									BMessage* message = NULL);
	virtual						~MainWin();

	virtual	void				FrameResized(float newWidth, float newHeight);
	virtual	void				Zoom(BPoint rectPosition, float rectWidth,
									float rectHeight);
	virtual	void				DispatchMessage(BMessage* message,
									BHandler* handler);
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				WindowActivated(bool active);
	virtual	bool				QuitRequested();
	virtual	void				MenusBeginning();

			void				OpenPlaylist(const BMessage* playlistArchive);
			void				OpenPlaylistItem(const PlaylistItemRef& item);
			void				Eject();
			void				ShowFileInfo();
			void				ShowPlaylistWindow();
			void				ShowSettingsWindow();

			void				VideoAspectChange(int forcedWidth,
									int forcedHeight, float widthScale);
			void				VideoAspectChange(float widthScale);
			void				VideoAspectChange(int widthAspect,
									int heightAspect);
			void				VideoFormatChange(int width, int height,
									int widthAspect, int heightAspect);

			void				GetQuitMessage(BMessage* message);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			void				QuitFullScreenBar();
			void				SetQuitting(bool quitting);
			// SPDX-SnippetEnd

	virtual	BHandler*			ResolveSpecifier(BMessage* message, int32 index,
									BMessage* specifier, int32 what,
									const char* property);
	virtual	status_t			GetSupportedSuites(BMessage* data);

private:
			void				_RefsReceived(BMessage* message);
			void				_PlaylistItemOpened(
									const PlaylistItemRef& item,
									status_t result);

			void				_SetupWindow();
			void				_CreateMenu();
			void				_SetupVideoAspectItems(BMenu* menu);
			void				_SetupTrackMenus(BMenu* audioTrackMenu,
									BMenu* videoTrackMenu,
									BMenu* subTitleTrackMenu);
			void				_UpdateAudioChannelCount(int32 audioTrackIndex);

			void				_GetMinimumWindowSize(int& width,
										int& height) const;
			void				_SetWindowSizeLimits();
			void				_GetUnscaledVideoSize(int& videoWidth,
									int& videoHeight) const;
			int					_CurrentVideoSizeInPercent() const;
			void				_ZoomVideoView(int percentDiff);
			void				_ResizeWindow(int percent,
									bool useNoVideoWidth = false,
									bool stayOnScreen = false);
			void				_ResizeVideoView(int x, int y, int width,
									int height);

			void				_MouseDown(BMessage* message,
									BView* originalHandler);
			void				_MouseMoved(BMessage* message,
									BView* originalHandler);
			void				_MouseUp(BMessage* message);
			void				_ShowContextMenu(const BPoint& screenPoint);
			bool				_KeyDown(BMessage* message);

			void				_ToggleFullscreen();
			void				_ToggleAlwaysOnTop();
			void				_ToggleNoInterface();
			void				_ShowIfNeeded();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			void				_ShowFullscreenControls(bool show);
			float				_FullScreenScale() const;
			void				_UpdateControlsSize();
			void				_UpdatePeakMeter();
			void				_ShowNowPlaying(
									const PlaylistItemRef& item);
			void				_CoverLoaded(BMessage* message);
// SPDX-SnippetEnd

			void				_Wind(bigtime_t howMuch, int64 frames);

			void				_UpdatePlaylistItemFile();
			void				_UpdateAttributesMenu(const BNode& node);
			void				_SetRating(int32 rating);

			void				_UpdateControlsEnabledStatus();
			void				_UpdatePlaylistMenu();
			void				_AddPlaylistItem(PlaylistItem* item,
									int32 index);
			void				_RemovePlaylistItem(int32 index);
			void				_MarkPlaylistItem(int32 index);
			void				_MarkItem(BMenu* menu, uint32 command,
									bool mark);

			void				_AdoptGlobalSettings();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			void				_UpdateScreenHold(uint32 state);
			void				_UpdateHDR();

			// "Play on" (docs/design/CHROMECAST.md)
			bool				_GetCastRef(entry_ref& ref);
			void				_ChooseCastDevice();
			bool				_IsCastAlive();
			void				_CastDeviceChosen(BMessage* message);
			void				_CastFrom(bigtime_t position);
			void				_CastStatusChanged(BMessage* message);
			void				_EndCasting();
			void				_CastFailed(const char* text,
									bool again);
			void				_ShowCastNote(const char* text,
									bool again);
			void				_HideCastNote();
			void				_ShowCastView();
			void				_SetGlass();
// SPDX-SnippetEnd

private:
			bigtime_t			fCreationTime;

			BMenuBar*			fMenuBar;
			BView*				fBackground;
			VideoView*			fVideoView;
			ControllerView*		fControls;
			InfoWin*			fInfoWin;
			PlaylistWindow*		fPlaylistWindow;

			BMenu*				fFileMenu;
			BMenu*				fPlaylistMenu;
			BMenu*				fAudioMenu;
			BMenu*				fVideoMenu;
			BMenu*				fVideoAspectMenu;
			BMenu*				fAudioTrackMenu;
			BMenu*				fVideoTrackMenu;
			BMenu*				fSubTitleTrackMenu;
			BMenuItem*			fNoInterfaceMenuItem;
			BMenu*				fAttributesMenu;
			BMenu*				fRatingMenu;
			BMenuItem*			fResetRatingItem;

			bool				fHasFile;
			bool				fHasVideo;
			bool				fHasAudio;

			Playlist*			fPlaylist;
			PlaylistObserver*	fPlaylistObserver;
			Controller*			fController;
			ControllerObserver*	fControllerObserver;

			bool				fIsFullscreen;
			bool				fAlwaysOnTop;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			uint32				fNormalWorkspaces;
			// SPDX-SnippetEnd
			bool				fNoInterface;
			bool				fShowsFullscreenControls;

			int					fSourceWidth;
			int					fSourceHeight;
			int					fWidthAspect;
			int					fHeightAspect;
			int					fMenuBarWidth;
			int					fMenuBarHeight;
			int					fControlsHeight;
			int					fControlsWidth;
			int					fNoVideoWidth;
			BRect				fSavedFrame;
			BRect				fNoVideoFrame;

			bool				fMouseDownTracking;
			BPoint				fMouseDownMousePos;
			BPoint				fMouseDownWindowPos;
			BPoint				fLastMousePos;
			bigtime_t			fLastMouseMovedTime;
			float				fMouseMoveDist;

			ListenerAdapter		fGlobalSettingsListener;
			bool				fCloseWhenDonePlayingMovie;
			bool				fCloseWhenDonePlayingSound;
			bool				fLoopMovies;
			bool				fLoopSounds;
			bool				fScaleFullscreenControls;
			bigtime_t			fInitialSeekPosition;
			bool				fAllowWinding;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			BPowerKit::BPowerHold* fScreenHold;
				// while a video plays (docs/design/KEEP-SCREEN-ON.md)

			BCastKit::BCastRequest* fCastRequest;
				// "Play on" is open
			BCastKit::BCastPlayer fCastPlayer;
			BCastKit::BCastDevice fCastDevice;
			int32				fCastSession;
				// -1: nothing of this window plays on a TV
			bigtime_t			fCastPosition;
				// where Try again goes on
			PlayOnView*			fCastView;
			PlayOnNote*			fCastNote;
			int					fCastNoteHeight;
				// 0 while it is hidden
			NowPlayingView*		fNowPlaying;
			int					fNowPlayingHeight;
			FullScreenBar*		fFullScreenBar;
				// NULL until the controls are first shown in full screen
			bool				fShowPeakMeter;
			uint32				fEnabledButtons;
			bool				fQuitting;
// SPDX-SnippetEnd

	static	int					sNoVideoWidth;
};

#endif // __MAIN_WIN_H
