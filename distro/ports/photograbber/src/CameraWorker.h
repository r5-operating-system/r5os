/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Reads and copies in its own thread, so that the window goes on.
 */
#ifndef CAMERA_WORKER_H
#define CAMERA_WORKER_H


#include <Looper.h>
#include <Messenger.h>
#include <Size.h>

#include <atomic>
#include <deque>
#include <memory>
#include <vector>

#include "Camera.h"


// Every message to the window has "worker": int32, the number of the worker.
enum {
	// to the worker
	kMsgCopyPhotos = 'cwcp',
		// "index": int32, more than one
	kMsgDeletePhotos = 'cwdl',
		// the same

	// to the window
	kMsgPhotosFound = 'cwph',
		// "photos": pointer to a std::vector<Photo>, for the window
	kMsgListed = 'cwls',
		// "status": int32, "removable": bool
	kMsgThumbnail = 'cwth',
		// "index": int32, "bitmap": pointer to a BBitmap, for the window
	kMsgPhotoCopied = 'cwpc',
		// "index": int32, "status": int32
	kMsgPhotoDeleted = 'cwpd',
		// the same
	kMsgWorkDone = 'cwwd'
};


class CameraWorker : public BLooper {
public:
								CameraWorker(int32 number,
									const CameraSource& source,
									const BMessenger& window,
									const BSize& thumbnail);
	virtual						~CameraWorker();

	virtual	void				MessageReceived(BMessage* message);

			// These two can be called from another thread.
			void				StopWork() { fStop = true; }
									// after the photo it is copying
			void				GiveUp() { fStop = true; fGiveUp = true; }
									// now

private:
			void				_List();
			void				_NextThumbnail();
			void				_Copy(const BMessage& message);
			void				_Delete(const BMessage& message);
			status_t			_CopyOne(const Photo& photo);
			status_t			_Send(BMessage& message);
			void				_SendPhotos(std::vector<Photo>* photos);

			int32				fNumber;
			BMessenger			fWindow;
			BSize				fThumbnailSize;
			std::atomic<bool>	fStop;
			std::atomic<bool>	fGiveUp;
			std::unique_ptr<Camera> fCamera;
			std::vector<Photo>	fPhotos;
			std::deque<int32>	fThumbnails;
				// still to be read
};


#endif	// CAMERA_WORKER_H
