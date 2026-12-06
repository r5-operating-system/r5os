/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef PREVIEW_WINDOW_H
#define PREVIEW_WINDOW_H


#include <Entry.h>
#include <Messenger.h>
#include <String.h>
#include <Window.h>

#include <vector>


class BButton;
class BCardLayout;
class BTextView;
class PreviewBar;
class PreviewView;

namespace BAppearanceKit {
	class BAccentButton;
}


// What Tracker sends with the files (B_REFS_RECEIVED): "refs", the messenger
// "TrackerViewToken" of the window's pose view (as for every program Tracker
// opens), and with one file the place of that file in the window:
#define kPreviewIndexField		"r5:index"		// int32, from 0
#define kPreviewCountField		"r5:count"		// int32, files in the window
#define kPreviewFolderSizeField	"r5:folder_size" // int64, a counted folder
#define kPreviewWindowFrameField "r5:window_frame" // BRect, Tracker's window

// To the application when the window closes: the messenger "window". The
// application sends no files to that window any more and answers with
// kMsgPreviewWindowQuit; files that were already on their way come before
// that answer and go back to the application.
const uint32 kMsgPreviewWindowClosed = 'R5pc';
// The application's answer to the window: it can go now.
const uint32 kMsgPreviewWindowQuit = 'R5pq';
// To the application when that window is gone, after those files.
const uint32 kMsgPreviewWindowGone = 'R5pg';


class PreviewWindow : public BWindow {
public:
								PreviewWindow(BRect frame);
	virtual						~PreviewWindow();

			// The window's thread, with the window locked: post the
			// B_REFS_RECEIVED message to the window.
			void				SetFiles(const BMessage* refsReceived);

	// The frame the window had when it was last closed, or `fallback`.
	static	BRect				SavedFrame(BRect fallback);
	// Before the program ends: waits for the files still being read.
	static	void				WaitForLoads();

	virtual	void				MessageReceived(BMessage* message);
	virtual	bool				QuitRequested();

private:
			void				_Load(const entry_ref& ref);
			void				_StartLoad();
			void				_Loaded(BMessage* message);
			void				_Step(int32 delta);
			void				_Open();
			void				_Update();
			void				_SelectInTracker(const entry_ref& ref);
			bool				_NextInTracker(const entry_ref& from,
									bool next, entry_ref* _ref,
									int32* _index);

	static	status_t			_LoadThread(void* data);

private:
			BCardLayout*		fCards;
			PreviewView*		fPicture;
			BTextView*			fText;
			PreviewBar*			fBar;
			BButton*			fPrevious;
			BButton*			fNext;
			BAppearanceKit::BAccentButton* fOpen;

			// With one file from a Tracker window, the window's own order:
			// the next file comes from Tracker, and the selection follows.
			// Otherwise the files that were sent, in their order.
			BMessenger			fTracker;
			std::vector<entry_ref> fFiles;
			entry_ref			fCurrent;
			int32				fIndex;
			int32				fCount;
			off_t				fFolderSize;
			entry_ref			fFolderSizeRef;
			BString				fDetails;

			int32				fGeneration;
			bool				fLoading;
			bool				fLoadPending;
			bool				fClosing;
			thread_id			fLoadThread;
			entry_ref			fApp;
			bool				fHasApp;
			bool				fChooseApp;
				// no application of its own: Open with asks which one
};


#endif	// PREVIEW_WINDOW_H
