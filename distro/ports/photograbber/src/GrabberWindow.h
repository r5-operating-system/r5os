/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The window of PhotoGrabber.
 */
#ifndef GRABBER_WINDOW_H
#define GRABBER_WINDOW_H


#include <VolumeRoster.h>
#include <Window.h>

#include <memory>
#include <set>
#include <string>
#include <vector>

#include "CameraRoster.h"
#include "PhotoGrid.h"


class BButton;
class BMenuField;
class BStatusBar;
class BStringView;
class CameraWorker;

namespace BAppearanceKit {
	class BAccentButton;
	class BChromeView;
	class BToolButton;
}


enum {
	kMsgAbout = 'pgab'
};


class GrabberWindow : public BWindow {
public:
								GrabberWindow();
	virtual						~GrabberWindow();

	virtual	void				Show();
	virtual	void				DispatchMessage(BMessage* message,
									BHandler* handler);
	virtual	void				MessageReceived(BMessage* message);
	virtual	bool				QuitRequested();

private:
			void				_BuildToolBar();
			void				_UpdateIcons();
			void				_AddSource(const CameraSource& source);
			void				_RemoveSource(const char* path);
			void				_FindCards();
			void				_UpdateSourceMenu();
			void				_OpenSource(int32 index);
			void				_EndWorker(bool wait);
			bool				_IsFromWorker(const BMessage& message) const;

			void				_Listed(const BMessage& message);
			void				_Start(uint32 what);
			void				_Delete();
			void				_PhotoDone(const BMessage& message,
									bool copied);
			void				_WorkDone();
			void				_UpdateBottom();
			void				_LoadCopied();
			void				_AddCopied(int32 index);
			void				_ShowPictures();
			void				_ShowMenu();

			CameraRoster		fRoster;
			BVolumeRoster		fVolumes;
				// it only watches as long as it exists
			std::vector<CameraSource> fSources;
			BString				fOpenPath;
				// of the source that is shown
			CameraWorker*		fWorker;
			thread_id			fWorkerThread;
			int32				fWorkerNumber;
			std::set<std::string> fCopied;

			bool				fListing;
			bool				fRemovable;
			uint32				fWork;
				// what the worker does: kMsgCopyPhotos, kMsgDeletePhotos or 0
			bool				fWorkHasFilm;
			int32				fWorkCount;
			int32				fWorkDone;
			int32				fWorkFailed;
			status_t			fWorkStatus;
				// why the first one failed
			BString				fResult;
				// what the last work did, until something else is selected

			BAppearanceKit::BChromeView* fToolBar;
			BMenuField*			fSourceField;
			BAppearanceKit::BToolButton* fPicturesButton;
			BAppearanceKit::BToolButton* fMoreButton;
			PhotoGrid*			fGrid;
			BStringView*		fStatus;
			BStatusBar*			fProgress;
			BButton*			fDeleteButton;
			BAppearanceKit::BAccentButton* fCopyButton;
};


#endif	// GRABBER_WINDOW_H
