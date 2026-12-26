/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Which cameras and memory cards there are.
 */
#ifndef CAMERA_ROSTER_H
#define CAMERA_ROSTER_H


#include <Messenger.h>
#include <USBKit.h>

#include <vector>

#include "Camera.h"


enum {
	kMsgCameraAdded = 'crad',
		// "path", "name": string
	kMsgCameraRemoved = 'crrm'
		// "path": string
};


// Tells the target of every camera on USB, those that are there already too.
class CameraRoster : public BUSBRoster {
public:
								CameraRoster(const BMessenger& target);

	virtual	status_t			DeviceAdded(BUSBDevice* device);
	virtual	void				DeviceRemoved(BUSBDevice* device);

private:
			BMessenger			fTarget;
};


// The volumes with photos of a camera on them.
std::vector<CameraSource> find_cards();


#endif	// CAMERA_ROSTER_H
