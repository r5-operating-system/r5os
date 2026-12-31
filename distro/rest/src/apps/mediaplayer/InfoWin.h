/*
 * MainWin.h - Media Player for the Haiku Operating System
 *
 * Copyright (C) 2006 Marcus Overhagen <marcus@overhagen.de>
 *
 * Released under the terms of the MIT license.
 */
#ifndef __FILE_INFO_WIN_H
#define __FILE_INFO_WIN_H


#include <Window.h>


class BLayoutItem;
class BStringView;
class BTextView;
class Controller;
class ControllerObserver;
class LocationStringView;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
class PictureView;
class WrappedStringView;
// SPDX-SnippetEnd


#define INFO_STATS		0x00000001
#define INFO_TRANSPORT	0x00000002
#define INFO_FILE		0x00000004
#define INFO_AUDIO		0x00000008
#define INFO_VIDEO		0x00000010
#define INFO_COPYRIGHT	0x00000020

#define INFO_ALL		0xffffffff


class InfoWin : public BWindow {
public:
								InfoWin(BPoint leftTop,
									Controller* controller);
	virtual						~InfoWin();

	virtual	void				MessageReceived(BMessage* message);
	virtual	bool				QuitRequested();
	virtual void				Pulse();

			void				Update(uint32 which = INFO_ALL);

private:
			void				_UpdateFile();
			void				_UpdateVideo();
			void				_UpdateAudio();
			void				_UpdateDuration();
			void				_UpdateCopyright();
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			void				_UpdateKind();
			void				_CoverLoaded(BMessage* message);
			// SPDX-SnippetEnd

			BStringView*		_CreateLabel(const char* name,
									const char* label);
			BStringView*		_CreateInfo(const char* name);
			LocationStringView*	_CreateInfoLocation(const char* name);
			BLayoutItem*		_CreateSeparator();
			void				_SetVisible(BView* view, bool visible);

private:
			Controller*			fController;
			ControllerObserver*	fControllerObserver;

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			PictureView*		fPictureView;
			WrappedStringView*	fFilenameView;
			BStringView*		fKindView;
			// SPDX-SnippetEnd

			BStringView*		fContainerInfo;
			BLayoutItem*		fVideoSeparator;
			BStringView*		fVideoLabel;
			BStringView*		fVideoFormatInfo;
			BStringView*		fVideoConfigInfo;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			BStringView*		fHDRInfo;
			// SPDX-SnippetEnd
			BStringView*		fDisplayModeLabel;
			BStringView*		fDisplayModeInfo;
			BLayoutItem*		fAudioSeparator;
			BStringView*		fAudioLabel;
			BStringView*		fAudioFormatInfo;
			BStringView*		fAudioConfigInfo;
			BStringView*		fDurationInfo;
			LocationStringView*	fLocationInfo;
			BLayoutItem*		fCopyrightSeparator;
			BStringView*		fCopyrightLabel;
			BStringView*		fCopyrightInfo;
};


#endif // __FILE_INFO_WIN_H
