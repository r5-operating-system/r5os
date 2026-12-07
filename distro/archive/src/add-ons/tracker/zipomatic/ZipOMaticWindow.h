/*
 * From Haiku's ZipOMatic (MIT). R5 modifications in this file are MIT too,
 * wrapped in SPDX-Snippet markers.
 */
#ifndef _ZIPOMATIC_WINDOW_H
#define _ZIPOMATIC_WINDOW_H


#include <Button.h>
#include <List.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <MenuField.h>
// SPDX-SnippetEnd
#include <Rect.h>
#include <StringView.h>
#include <Window.h>

#include "ZipOMaticActivity.h"
#include "ZipperThread.h"


enum direction {
	up,
	down,
	left,
	right
};


class ZippoWindow : public BWindow
{
public:
							ZippoWindow(BList windowList,
								bool keepOpen = false);
							~ZippoWindow();
							
	virtual	void			MessageReceived(BMessage* message);
	virtual	bool			QuitRequested();
	
			bool			IsZipping();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// Files are here, waiting for the format and Compress.
			bool			IsWaiting();
// SPDX-SnippetEnd
			void			StopZipping();
			
private:

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			void			_SetPending(BMessage* message);
			void			_StartZipping();
			const char*		_ChosenFormat();
// SPDX-SnippetEnd
			void			_CloseWindowOrKeepOpen();

			void			_FindBestPlacement();
			void			_OffsetRect(BRect* rect, direction whereTo);
			void			_OffscreenBounceBack(BRect* rect,
								direction* primaryDirection,
								direction secondaryDirection);
			BRect			_NearestRect(BRect goalRect, BRect a, BRect b);

			BList			fWindowList;

			Activity*		fActivityView;
			BStringView*	fArchiveNameView;
			BStringView*	fZipOutputView;
			BButton*		fStopButton;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			BMenuField*		fFormatField;
			BButton*		fCompressButton;
			BMessage*		fPendingRefs;
// SPDX-SnippetEnd

			ZipperThread*	fThread;
			BString			fArchiveName;
	
			bool			fKeepOpen;
			bool			fZippingWasStopped;
			int32			fFileCount;
			
			BInvoker*		fWindowInvoker;
};

#endif	// _ZIPOMATIC_WINDOW_H

