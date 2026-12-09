/*
 * Copyright (c) 2002, Jerome Duval (jerome.duval@free.fr)
 * Distributed under the terms of the MIT License.
 */


#include "MultiAudioAddOn.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>

#include <Autolock.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <DataIO.h>
#include <R5Admin.h>
// SPDX-SnippetEnd
#include <Directory.h>
#include <Entry.h>
#include <FindDirectory.h>
#include <File.h>
#include <Looper.h>
#include <NodeMonitor.h>
#include <Path.h>

#include <string.h>

#include "debug.h"
#include "MultiAudioNode.h"
#include "MultiAudioDevice.h"


#define MULTI_SAVE

const char* kSettingsName = "Media/multi_audio_settings";
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static const char* kSettingsRelative
	= "config/settings/Media/multi_audio_settings";
// SPDX-SnippetEnd

/* A flavor index is the list index. Removing a slot would point a later
 * device at an old index. A gone device stays, with present clear, and a
 * replug gets a new slot. RenkuOS cf885a005b, adapted to the watcher
 * this tree already has.
 */
struct MultiAudioSlot {
	MultiAudioDevice*	device;
	bool				present;
};


//! instantiation function
class DeviceWatch : public BLooper {
public:
	DeviceWatch(MultiAudioAddOn* addon)
		:
		BLooper("multi audio devices"),
		fAddOn(addon)
	{
	}

	virtual void MessageReceived(BMessage* message)
	{
		if (message->what != B_NODE_MONITOR) {
			BLooper::MessageReceived(message);
			return;
		}

		int32 opcode = 0;
		message->FindInt32("opcode", &opcode);
		if (opcode == B_ENTRY_CREATED) {
			node_ref ref;
			if (message->FindInt32("device", &ref.device) == B_OK
				&& message->FindInt64("node", &ref.node) == B_OK) {
				BDirectory directory(&ref);
				if (directory.InitCheck() == B_OK)
					watch_node(&ref, B_WATCH_DIRECTORY, this, this);
			}
		}

		fAddOn->DevicesChanged();
	}

private:
	MultiAudioAddOn*	fAddOn;
};


extern "C" BMediaAddOn*
make_media_addon(image_id image)
{
	CALLED();
	return new MultiAudioAddOn(image);
}


//	#pragma mark -


MultiAudioAddOn::MultiAudioAddOn(image_id image)
	: BMediaAddOn(image),
	fDevices(),
	fLock("multi audio devices"),
	fDeviceWatch(NULL)
{
	CALLED();
	fInitStatus = _RecursiveScan("/dev/audio/hmulti/");
	if (fInitStatus != B_OK)
		return;

	_LoadSettings();

	// Start the watcher after the first scan. A node-monitor message then
	// takes fLock in DevicesChanged(), which must not run on this thread.
	fDeviceWatch = new(std::nothrow) DeviceWatch(this);
	if (fDeviceWatch != NULL) {
		fDeviceWatch->Run();
		BAutolock _(fLock);
		_RecursiveScan("/dev/audio/hmulti/");
	}

	fInitStatus = B_OK;
}


MultiAudioAddOn::~MultiAudioAddOn()
{
	CALLED();

	if (fDeviceWatch != NULL) {
		stop_watching(fDeviceWatch, fDeviceWatch);
		fDeviceWatch->Lock();
		fDeviceWatch->Quit();
		fDeviceWatch = NULL;
	}

	for (int32 i = 0; i < fDevices.CountItems(); i++) {
		MultiAudioSlot* slot = (MultiAudioSlot*)fDevices.ItemAt(i);
		if (slot != NULL)
			delete slot->device;
		delete slot;
	}

	_SaveSettings();
}


status_t
MultiAudioAddOn::InitCheck(const char** _failureText)
{
	CALLED();
	return fInitStatus;
}


int32
MultiAudioAddOn::CountFlavors()
{
	CALLED();
	BAutolock _(fLock);
	return fDevices.CountItems();
}


status_t
MultiAudioAddOn::GetFlavorAt(int32 index, const flavor_info** _info)
{
	CALLED();

	BAutolock _(fLock);
	MultiAudioSlot* slot = (MultiAudioSlot*)fDevices.ItemAt(index);
	if (slot == NULL || !slot->present || slot->device == NULL)
		return B_BAD_INDEX;
	MultiAudioDevice* device = slot->device;

	flavor_info* info = new (std::nothrow) flavor_info;
	if (info == NULL)
		return B_NO_MEMORY;

	MultiAudioNode::GetFlavor(info, index);
	const multi_description& description = device->Description();
	info->name = description.friendly_name;
	// GetFlavor() sets both directions. An output-only card must not
	// appear as an input. RenkuOS bd571637d2.
	if (description.input_channel_count <= 0)
		info->kinds &= ~(uint64)B_PHYSICAL_INPUT;
	if (description.output_channel_count <= 0)
		info->kinds &= ~(uint64)B_PHYSICAL_OUTPUT;

	*_info = info;
	return B_OK;
}


BMediaNode*
MultiAudioAddOn::InstantiateNodeFor(const flavor_info* info, BMessage* config,
	status_t* _error)
{
	CALLED();

	fLock.Lock();
	MultiAudioSlot* slot = (MultiAudioSlot*)fDevices.ItemAt(info->internal_id);
	MultiAudioDevice* device = slot != NULL && slot->present
		? slot->device : NULL;
	fLock.Unlock();
	if (device == NULL) {
		*_error = B_ERROR;
		return NULL;
	}

#ifdef MULTI_SAVE
	if (fSettings.FindMessage(device->Description().friendly_name, config)
			== B_OK) {
		fSettings.RemoveData(device->Description().friendly_name);
	}
#endif

	MultiAudioNode* node = new (std::nothrow) MultiAudioNode(this,
		device->Description().friendly_name, device, info->internal_id, config);
	if (node == NULL)
		*_error = B_NO_MEMORY;
	else
		*_error = node->InitCheck();

	return node;
}


status_t
MultiAudioAddOn::GetConfigurationFor(BMediaNode* _node, BMessage* message)
{
	CALLED();
	MultiAudioNode* node = dynamic_cast<MultiAudioNode*>(_node);
	if (node == NULL)
		return B_BAD_TYPE;

#ifdef MULTI_SAVE
	if (message == NULL) {
		BMessage settings;
		if (node->GetConfigurationFor(&settings) == B_OK) {
			fSettings.AddMessage(node->Name(), &settings);
		}
		return B_OK;
	}
#endif

	// currently never called by the media kit. Seems it is not implemented.

	return node->GetConfigurationFor(message);
}


bool
MultiAudioAddOn::WantsAutoStart()
{
	CALLED();
	return false;
}


status_t
MultiAudioAddOn::AutoStart(int count, BMediaNode** _node, int32* _internalID,
	bool* _hasMore)
{
	CALLED();
	return B_OK;
}


status_t
MultiAudioAddOn::_RecursiveScan(const char* rootPath, BEntry* rootEntry, uint32 depth)
{
	CALLED();
	if (depth > 16)
		return B_ERROR;

	BDirectory root;
	if (rootEntry != NULL)
		root.SetTo(rootEntry);
	else if (rootPath != NULL)
		root.SetTo(rootPath);
	else {
		PRINT(("Error in MultiAudioAddOn::RecursiveScan() null params\n"));
		return B_ERROR;
	}

	if (rootEntry == NULL && rootPath != NULL) {
		BEntry rootWatch(rootPath);
		_WatchDirectory(rootWatch);
	}

	BEntry entry;
	while (root.GetNextEntry(&entry) == B_OK) {
		if (entry.IsDirectory()) {
			_WatchDirectory(entry);
			_RecursiveScan(rootPath, &entry, depth + 1);
		} else {
			BPath path;
			entry.GetPath(&path);
			if (_HasDevice(path.Path()))
				continue;

			MultiAudioDevice *device = 
				new(std::nothrow) MultiAudioDevice(path.Path()
					+ strlen(rootPath), path.Path());
			if (device != NULL && device->InitCheck() == B_OK) {
				MultiAudioSlot* slot = new(std::nothrow) MultiAudioSlot;
				if (slot == NULL) {
					delete device;
				} else {
					slot->device = device;
					slot->present = true;
					fDevices.AddItem(slot);
				}
			} else
				delete device;
		}
	}

	return B_OK;
}


void
MultiAudioAddOn::DevicesChanged()
{
	bool changed = false;
	{
		BAutolock _(fLock);
		int32 before = fDevices.CountItems();
		_RecursiveScan("/dev/audio/hmulti/");
		if (fDevices.CountItems() != before)
			changed = true;

		for (int32 i = 0; i < fDevices.CountItems(); i++) {
			MultiAudioSlot* slot = (MultiAudioSlot*)fDevices.ItemAt(i);
			if (slot == NULL || !slot->present || slot->device == NULL)
				continue;
			BEntry entry(slot->device->Path());
			if (entry.Exists())
				continue;
			slot->present = false;
			changed = true;
		}
	}

	if (changed)
		NotifyFlavorChange();
}


bool
MultiAudioAddOn::_HasDevice(const char* path) const
{
	for (int32 i = 0; i < fDevices.CountItems(); i++) {
		MultiAudioSlot* slot = (MultiAudioSlot*)fDevices.ItemAt(i);
		if (slot != NULL && slot->present && slot->device != NULL
			&& strcmp(slot->device->Path(), path) == 0)
			return true;
	}
	return false;
}


void
MultiAudioAddOn::_WatchDirectory(const BEntry& entry)
{
	if (fDeviceWatch == NULL)
		return;

	node_ref ref;
	if (entry.GetNodeRef(&ref) == B_OK)
		watch_node(&ref, B_WATCH_DIRECTORY, fDeviceWatch, fDeviceWatch);
}


void
MultiAudioAddOn::_SaveSettings()
{
	CALLED();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// media_addon_server is uid 0 and the administrator owns /boot/home:
	// written in one step without following a link (root services audit
	// R10).
	BMallocIO buffer;
	if (fSettings.Flatten(&buffer) == B_OK) {
		r5_admin_replace_home_file(NULL, kSettingsRelative, buffer.Buffer(),
			buffer.BufferLength(), 0644);
	}
	// SPDX-SnippetEnd
}


void
MultiAudioAddOn::_LoadSettings()
{
	CALLED();
	fSettings.MakeEmpty();

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Read without following a link or waiting on a FIFO, at most 256 KB.
	BMallocIO file;
	if (r5_admin_read_home_file(NULL, kSettingsRelative, file, 256 * 1024)
			== B_OK
		&& fSettings.Unflatten(&file) == B_OK) {
		PRINT_OBJECT(fSettings);
	} else {
		fSettings.MakeEmpty();
		PRINT(("Error unflattening settings file %s\n", kSettingsRelative));
	}
	// SPDX-SnippetEnd
}
