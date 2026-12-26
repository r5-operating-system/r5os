/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Which cameras and memory cards there are.
 */


#include "CameraRoster.h"

#include <Catalog.h>
#include <Directory.h>
#include <Entry.h>
#include <Path.h>
#include <Volume.h>
#include <VolumeRoster.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "CameraRoster"


static const uint8 kImageClass = 6;


static BString
device_path(const BUSBDevice* device)
{
	BString path("/dev/bus/usb");
	const BString location(device->Location());
	if (!location.StartsWith("/"))
		path << "/";
	return path << location;
}


CameraRoster::CameraRoster(const BMessenger& target)
	:
	fTarget(target)
{
}


status_t
CameraRoster::DeviceAdded(BUSBDevice* device)
{
	const BUSBConfiguration* const configuration
		= device->ActiveConfiguration();
	if (configuration == NULL)
		return B_ERROR;
	for (uint32 i = 0; i < configuration->CountInterfaces(); i++) {
		const BUSBInterface* const interface = configuration->InterfaceAt(i);
		if (interface == NULL || interface->Class() != kImageClass)
			continue;
		BString name(device->ProductString());
		name.Trim();
		if (name.IsEmpty())
			name = B_TRANSLATE("Camera");
		BMessage added(kMsgCameraAdded);
		added.AddString("path", device_path(device));
		added.AddString("name", name);
		fTarget.SendMessage(&added);
		return B_OK;
	}
	// not for us
	return B_ERROR;
}


void
CameraRoster::DeviceRemoved(BUSBDevice* device)
{
	BMessage removed(kMsgCameraRemoved);
	removed.AddString("path", device_path(device));
	fTarget.SendMessage(&removed);
}


std::vector<CameraSource>
find_cards()
{
	std::vector<CameraSource> cards;
	BVolumeRoster roster;
	BVolume boot;
	roster.GetBootVolume(&boot);
	BVolume volume;
	while (roster.GetNextVolume(&volume) == B_OK) {
		BDirectory root;
		BEntry photos;
		if (volume == boot || !volume.IsPersistent()
			|| volume.GetRootDirectory(&root) != B_OK
			|| root.FindEntry("DCIM", &photos) != B_OK
			|| !photos.IsDirectory()) {
			continue;
		}
		BEntry entry;
		BPath path;
		char name[B_FILE_NAME_LENGTH];
		if (root.GetEntry(&entry) != B_OK || entry.GetPath(&path) != B_OK
			|| volume.GetName(name) != B_OK) {
			continue;
		}
		CameraSource card;
		card.isCard = true;
		card.path = path.Path();
		card.name = name[0] != '\0' ? name : B_TRANSLATE("Memory card");
		cards.push_back(card);
	}
	return cards;
}
