/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Where photos come from: a camera on USB, or a memory card.
 */
#ifndef CAMERA_H
#define CAMERA_H


#include <String.h>
#include <SupportDefs.h>

#include <atomic>

#include "Photo.h"


class BBitmap;
class BPositionIO;


// All calls are made in one thread, that of CameraWorker. Every one of them
// can take a while.
class Camera {
public:
	virtual						~Camera() {}

			// B_NOT_ALLOWED: the system does not let this program use it.
	virtual	status_t			Open() = 0;
	virtual	int32				CountFiles() const = 0;
			// B_ENTRY_NOT_FOUND for a file that is not a photo or a film; any
			// other error ends it.
	virtual	status_t			FileAt(int32 index, Photo* photo) = 0;
			// NULL when there is none. The caller deletes it.
	virtual	BBitmap*			Thumbnail(const Photo& photo) = 0;
	virtual	status_t			Copy(const Photo& photo,
									BPositionIO& target) = 0;
	virtual	bool				CanRemove() const = 0;
	virtual	status_t			Remove(const Photo& photo) = 0;
};


struct CameraSource {
	bool						isCard;
	BString						path;
		// of the USB device, or of the volume
	BString						name;
};


// "giveUp" can be set by another thread, when the program has to end now.
Camera*		new_camera(const CameraSource& source,
				const std::atomic<bool>& giveUp);


#endif	// CAMERA_H
