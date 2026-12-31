/*
 * Copyright 2004-2013 Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers.
 *
 * Authors:
 *		Axel Dörfler, axeld@pinc-software.de
 *		Jérôme Duval
 *		Marcus Overhagen
 *		John Scipione, jscipione@gmail.com
 */


//! Manager for input_server add-ons (devices, filters, methods)


#include "AddOnManager.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <syslog.h>

#include <Autolock.h>
#include <Deskbar.h>
#include <Directory.h>
#include <Entry.h>
#include <FindDirectory.h>
#include <image.h>
#include <Path.h>
#include <Roster.h>
#include <String.h>

#include <PathMonitor.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <MessengerPrivate.h>
#include <R5Admin.h>

#include <map>
#include <string>
#include <vector>

#include <sys/stat.h>
// SPDX-SnippetEnd
#include <driver_settings.h>
#include <safemode_defs.h>
#include <syscalls.h>

#include "InputServer.h"
#include "InputServerTypes.h"
#include "MethodReplicant.h"


#undef TRACE
//#define TRACE_ADD_ON_MONITOR
#ifdef TRACE_ADD_ON_MONITOR
#	define TRACE(x...) debug_printf(x)
#	define ERROR(x...) debug_printf(x)
#else
#	define TRACE(x...) ;
// TODO: probably better to the syslog
#	define ERROR(x...) debug_printf(x)
#endif



// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// input_server loads the add-ons of a few system folders and unloads them when
// they go. The kernel says that something changed there with a B_NODE_MONITOR
// message, sent in the name of the program that made the change, so its sender
// proves nothing. The message therefore only says "look again": at the next
// pulse the folders are read, and what is really different is passed on.
// SPDX-SnippetEnd
class AddOnManager::MonitorHandler : public AddOnMonitorHandler {
public:
	MonitorHandler(AddOnManager* manager)
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		:
		fChanged(false)
// SPDX-SnippetEnd
	{
		fManager = manager;
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	virtual void MessageReceived(BMessage* message);
	virtual status_t AddDirectory(const node_ref* ref, bool sync = false);
// SPDX-SnippetEnd

	virtual void AddOnEnabled(const add_on_entry_info* entryInfo)
	{
		CALLED();
		entry_ref ref;
		make_entry_ref(entryInfo->dir_nref.device, entryInfo->dir_nref.node,
			entryInfo->name, &ref);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		// A file that appeared while its folder was being added is seen by
		// both readers of the folder: it is loaded once.
		if (fManager->_HasAddOn(ref))
			return;
// SPDX-SnippetEnd
		BEntry entry(&ref, false);

		fManager->_RegisterAddOn(entry);
	}

	virtual void AddOnDisabled(const add_on_entry_info* entryInfo)
	{
		CALLED();
		entry_ref ref;
		make_entry_ref(entryInfo->dir_nref.device, entryInfo->dir_nref.node,
			entryInfo->name, &ref);
		BEntry entry(&ref, false);

		fManager->_UnregisterAddOn(entry);
	}

private:
	AddOnManager* fManager;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	struct Entry {
		node_ref	node;
		node_ref	target;
			// of a symbolic link, else the same as node
		off_t		size;
		time_t		modified;
	};
	typedef std::map<std::string, Entry> EntryMap;

	struct Directory {
		node_ref	node;
		EntryMap	entries;
	};

	static status_t _ReadDirectory(const node_ref& ref, EntryMap& entries);
	bool _LookAgain();

	std::vector<Directory> fDirectories;
	bool fChanged;
// SPDX-SnippetEnd
};


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
AddOnManager::MonitorHandler::MessageReceived(BMessage* message)
{
	if (message->what == B_NODE_MONITOR) {
		fChanged = true;
		return;
	}
	if (message->what == B_PULSE && fChanged)
		fChanged = !_LookAgain();

	AddOnMonitorHandler::MessageReceived(message);
}


status_t
AddOnManager::MonitorHandler::AddDirectory(const node_ref* ref, bool sync)
{
	for (size_t i = 0; i < fDirectories.size(); i++) {
		if (fDirectories[i].node == *ref)
			return B_OK;
	}

	// Read before AddOnMonitorHandler watches and reads it: what appears
	// in between is then new at the first look.
	Directory directory;
	directory.node = *ref;
	status_t status = _ReadDirectory(*ref, directory.entries);
	if (status != B_OK)
		return status;
	status = AddOnMonitorHandler::AddDirectory(ref, sync);
	if (status == B_OK)
		fDirectories.push_back(directory);
	return status;
}


/*!	The entries of the folder \a ref. A folder that is gone has none; any
	other error is returned, so that a passing one does not unload anything.
*/
/*static*/ status_t
AddOnManager::MonitorHandler::_ReadDirectory(const node_ref& ref,
	EntryMap& entries)
{
	entries.clear();

	BDirectory directory(&ref);
	status_t status = directory.InitCheck();
	if (status == B_ENTRY_NOT_FOUND)
		return B_OK;
	if (status != B_OK)
		return status;

	BEntry entry;
	while ((status = directory.GetNextEntry(&entry)) == B_OK) {
		char name[B_FILE_NAME_LENGTH];
		Entry info;
		if (entry.GetName(name) != B_OK
			|| entry.GetNodeRef(&info.node) != B_OK) {
			// removed meanwhile
			continue;
		}

		info.target = info.node;
		info.size = 0;
		info.modified = 0;
		BEntry target(&directory, name, true);
		struct stat st;
		if (target.GetStat(&st) == B_OK) {
			info.target = node_ref(st.st_dev, st.st_ino);
			info.size = st.st_size;
			info.modified = st.st_mtime;
		}
		entries[name] = info;
	}
	return status == B_ENTRY_NOT_FOUND ? B_OK : status;
}


/*!	Compares the folders with what was seen last, and passes on what is
	different through the hooks a B_NODE_MONITOR message used to reach.
	Returns false when it must look once more: a folder could not be read, or
	a file is still being written.
*/
bool
AddOnManager::MonitorHandler::_LookAgain()
{
	bool complete = true;
	std::vector<EntryMap> now(fDirectories.size());
	std::vector<bool> read(fDirectories.size());
	const time_t time = real_time_clock();

	// What is gone, in every folder, before what is new: the hidden add-on
	// of a later folder comes back before its replacement is there.
	for (size_t i = 0; i < fDirectories.size(); i++) {
		Directory& directory = fDirectories[i];
		read[i] = _ReadDirectory(directory.node, now[i]) == B_OK;
		if (!read[i]) {
			complete = false;
			continue;
		}

		EntryMap::iterator it = directory.entries.begin();
		while (it != directory.entries.end()) {
			EntryMap::iterator found = now[i].find(it->first);
			if (found != now[i].end() && found->second.node == it->second.node
				&& found->second.target == it->second.target) {
				it++;
				continue;
			}
			EntryRemoved(it->first.c_str(), directory.node.node,
				directory.node.device, it->second.node.node);
			directory.entries.erase(it++);
		}
	}

	for (size_t i = 0; i < fDirectories.size(); i++) {
		if (!read[i])
			continue;
		Directory& directory = fDirectories[i];
		for (EntryMap::iterator it = now[i].begin(); it != now[i].end();
				it++) {
			const Entry& entry = it->second;
			EntryMap::iterator known = directory.entries.find(it->first);
			if (known == directory.entries.end()) {
				EntryCreated(it->first.c_str(), directory.node.node,
					directory.node.device, entry.node.node);
				directory.entries[it->first] = entry;
				continue;
			}
			if (known->second.size == entry.size
				&& known->second.modified == entry.modified) {
				continue;
			}
			if (entry.modified == time) {
				complete = false;
				continue;
			}
			known->second = entry;
			StatChanged(entry.target.node, entry.target.device,
				B_STAT_MODIFICATION_TIME);
		}
	}
	return complete;
}
// SPDX-SnippetEnd


//	#pragma mark -


template<class T> T*
instantiate_add_on(image_id image, const char* path, const char* type)
{
	T* (*instantiateFunction)();

	BString functionName = "instantiate_input_";
	functionName += type;

	if (get_image_symbol(image, functionName.String(), B_SYMBOL_TYPE_TEXT,
			(void**)&instantiateFunction) < B_OK) {
		ERROR("AddOnManager::_RegisterAddOn(): can't find %s() in \"%s\"\n",
			functionName.String(), path);
		return NULL;
	}

	T* addOn = (*instantiateFunction)();
	if (addOn == NULL) {
		ERROR("AddOnManager::_RegisterAddOn(): %s() in \"%s\" returned "
			"NULL\n", functionName.String(), path);
		return NULL;
	}

	status_t status = addOn->InitCheck();
	if (status != B_OK) {
		ERROR("AddOnManager::_RegisterAddOn(): InitCheck() in \"%s\" "
			"returned %s\n", path, strerror(status));
		delete addOn;
		return NULL;
	}

	return addOn;
}


//	#pragma mark - AddOnManager


AddOnManager::AddOnManager()
	:
	AddOnMonitor(),
	fHandler(new(std::nothrow) MonitorHandler(this)),
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	fDevicePort(-1),
	fDeviceProxy(NULL),
	fDeviceStatus(B_NO_INIT),
	fQuitting(false)
// SPDX-SnippetEnd
{
	openlog("input_server", LOG_PERROR, LOG_USER);
	SetHandler(fHandler);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Before the add-ons are loaded: they ask for their devices then. Without
	// this port they still find the devices that are there, but none that
	// comes later (fails closed).
	BMessenger self(this);
	BMessenger::Private selfPrivate(self);
	fDevicePort = create_port(B_LOOPER_PORT_DEFAULT_CAPACITY,
		"input_server devices");
	fDeviceStatus = fDevicePort < 0 ? fDevicePort
		: r5_admin_proxy_start(fDevicePort, selfPrivate.Port(),
			&fDeviceProxy);
	if (fDeviceStatus == B_OK) {
		BMessenger::Private(fDeviceMessenger).SetTo(selfPrivate.Team(),
			fDevicePort, selfPrivate.Token());
	} else {
		syslog(LOG_ERR, "input_server: devices that are connected later are "
			"not seen: %s\n", strerror(fDeviceStatus));
		if (fDevicePort >= 0)
			delete_port(fDevicePort);
		fDevicePort = -1;
	}
// SPDX-SnippetEnd
}


AddOnManager::~AddOnManager()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (fDeviceProxy != NULL)
		r5_admin_proxy_stop(fDeviceProxy);
// SPDX-SnippetEnd
	delete fHandler;
}


void
AddOnManager::MessageReceived(BMessage* message)
{
	CALLED();

	BMessage reply;
	status_t status;

	TRACE("%s what: %.4s\n", __PRETTY_FUNCTION__, (char*)&message->what);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// input_server checked who asked before it passed a request on
	// (InputServer::MessageReceived()); another program that writes to this
	// port directly is refused (audit R15).
	switch (message->what) {
		case IS_FIND_DEVICES:
		case IS_WATCH_DEVICES:
		case IS_NOTIFY_DEVICE:
		case IS_IS_DEVICE_RUNNING:
		case IS_START_DEVICE:
		case IS_STOP_DEVICE:
		case IS_CONTROL_DEVICES:
		case SYSTEM_SHUTTING_DOWN:
		case IS_METHOD_REGISTER:
			if (!r5_admin_is_local(message)) {
				syslog(LOG_WARNING, "input_server: refused %.4s that "
					"input_server did not pass on\n", (char*)&message->what);
				reply.AddInt32("status", B_NOT_ALLOWED);
				message->SendReply(&reply);
				return;
			}
			break;
	}

// SPDX-SnippetEnd
	switch (message->what) {
		case IS_FIND_DEVICES:
			status = _HandleFindDevices(message, &reply);
			break;
		case IS_WATCH_DEVICES:
			status = _HandleWatchDevices(message, &reply);
			break;
		case IS_NOTIFY_DEVICE:
			status = _HandleNotifyDevice(message, &reply);
			break;
		case IS_IS_DEVICE_RUNNING:
			status = _HandleIsDeviceRunning(message, &reply);
			break;
		case IS_START_DEVICE:
			status = _HandleStartStopDevices(message, &reply);
			break;
		case IS_STOP_DEVICE:
			status = _HandleStartStopDevices(message, &reply);
			break;
		case IS_CONTROL_DEVICES:
			status = _HandleControlDevices(message, &reply);
			break;
		case SYSTEM_SHUTTING_DOWN:
			status = _HandleSystemShuttingDown(message, &reply);
			break;
		case IS_METHOD_REGISTER:
			status = _HandleMethodReplicant(message, &reply);
			break;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		case B_PATH_MONITOR:
		{
			// BPathMonitor runs in this team; nobody else says which devices
			// there are.
			r5_admin_sender sender;
			if (!r5_admin_proxy_sender(fDeviceProxy, message, &sender)
				|| sender.team != Team()) {
				syslog(LOG_WARNING, "input_server: refused a device message "
					"from another program\n");
				return;
			}
			_HandleDeviceMonitor(message);
			return;
		}
// SPDX-SnippetEnd

		default:
			AddOnMonitor::MessageReceived(message);
			return;
	}

	reply.AddInt32("status", status);
	message->SendReply(&reply);
}


void
AddOnManager::LoadState()
{
	_RegisterAddOns();
}


void
AddOnManager::SaveState()
{
	CALLED();
	_UnregisterAddOns();
}


status_t
AddOnManager::StartMonitoringDevice(DeviceAddOn* addOn, const char* device)
{
	CALLED();

	BString path;
	if (device[0] != '/')
		path = "/dev/";
	path += device;

	TRACE("AddOnMonitor::StartMonitoringDevice(%s)\n", path.String());

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (fDeviceStatus != B_OK)
		return fDeviceStatus;
// SPDX-SnippetEnd

	bool newPath;
	status_t status = _AddDevicePath(addOn, path.String(), newPath);
	if (status == B_OK && newPath) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		status = BPathMonitor::StartWatching(path.String(),
			B_WATCH_FILES_ONLY | B_WATCH_RECURSIVELY, fDeviceMessenger);
// SPDX-SnippetEnd
		if (status != B_OK) {
			bool lastPath;
			_RemoveDevicePath(addOn, path.String(), lastPath);
		}
	}

	return status;
}


status_t
AddOnManager::StopMonitoringDevice(DeviceAddOn* addOn, const char *device)
{
	CALLED();

	BString path;
	if (device[0] != '/')
		path = "/dev/";
	path += device;

	TRACE("AddOnMonitor::StopMonitoringDevice(%s)\n", path.String());

	bool lastPath;
	status_t status = _RemoveDevicePath(addOn, path.String(), lastPath);
	if (status == B_OK && lastPath)
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		BPathMonitor::StopWatching(path.String(), fDeviceMessenger);
// SPDX-SnippetEnd

	return status;
}


// #pragma mark -


void
AddOnManager::_RegisterAddOns()
{
	CALLED();
	BAutolock locker(this);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// R5: input_server sees every key and click, also on Sign in and the
	// administrator prompt. Since the administrator is no longer uid 0 a
	// home folder is not the system's, so input add-ons come only from the
	// system folders, never from a home (B_USER_*ADDONS_DIRECTORY).
	static const char* const kLeaves[] = {
		"input_server/devices",
		"input_server/filters",
		"input_server/methods"
	};
	static const directory_which kSystemFolders[] = {
		B_SYSTEM_NONPACKAGED_ADDONS_DIRECTORY,
		B_SYSTEM_ADDONS_DIRECTORY
	};
	// Safe mode keeps Haiku's rule: only the packaged system add-ons.
	size_t first = 0;
	char parameter[32];
	size_t parameterLength = sizeof(parameter);
	if (_kern_get_safemode_option(B_SAFEMODE_SAFE_MODE, parameter,
			&parameterLength) == B_OK
		&& (!strcasecmp(parameter, "enabled") || !strcasecmp(parameter, "on")
			|| !strcasecmp(parameter, "true") || !strcasecmp(parameter, "yes")
			|| !strcasecmp(parameter, "enable") || !strcmp(parameter, "1"))) {
		first = 1;
	}
	for (size_t leaf = 0; leaf < B_COUNT_OF(kLeaves); leaf++) {
		for (size_t folder = first; folder < B_COUNT_OF(kSystemFolders);
				folder++) {
			BPath path;
			BDirectory directory;
			node_ref nodeRef;
			if (find_directory(kSystemFolders[folder], &path) == B_OK
				&& path.Append(kLeaves[leaf]) == B_OK
				&& directory.SetTo(path.Path()) == B_OK
				&& directory.GetNodeRef(&nodeRef) == B_OK) {
				fHandler->AddDirectory(&nodeRef);
			}
		}
	}
// SPDX-SnippetEnd
}


void
AddOnManager::_UnregisterAddOns()
{
	BAutolock locker(this);

	// We have to stop manually the add-ons because the monitor doesn't
	// disable them on exit

	while (device_info* info = fDeviceList.RemoveItemAt(0)) {
		gInputServer->StartStopDevices(*info->add_on, false);
		delete info;
	}

	// TODO: what about the filters/methods lists in the input_server?

	while (filter_info* info = fFilterList.RemoveItemAt(0)) {
		delete info;
	}

	while (method_info* info = fMethodList.RemoveItemAt(0)) {
		delete info;
	}
}


bool
AddOnManager::_IsDevice(const char* path) const
{
	return strstr(path, "input_server/devices") != 0;
}


bool
AddOnManager::_IsFilter(const char* path) const
{
	return strstr(path, "input_server/filters") != 0;
}


bool
AddOnManager::_IsMethod(const char* path) const
{
	return strstr(path, "input_server/methods") != 0;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
bool
AddOnManager::_HasAddOn(const entry_ref& ref) const
{
	for (int32 i = 0; i < fDeviceList.CountItems(); i++) {
		if (fDeviceList.ItemAt(i)->ref == ref)
			return true;
	}
	for (int32 i = 0; i < fFilterList.CountItems(); i++) {
		if (fFilterList.ItemAt(i)->ref == ref)
			return true;
	}
	for (int32 i = 0; i < fMethodList.CountItems(); i++) {
		if (fMethodList.ItemAt(i)->ref == ref)
			return true;
	}
	return false;
}
// SPDX-SnippetEnd


status_t
AddOnManager::_RegisterAddOn(BEntry& entry)
{
	BPath path(&entry);

	entry_ref ref;
	status_t status = entry.GetRef(&ref);
	if (status < B_OK)
		return status;

	TRACE("AddOnManager::RegisterAddOn(): trying to load \"%s\"\n",
		path.Path());

	image_id image = load_add_on(path.Path());
	if (image < B_OK) {
		ERROR("load addon %s failed\n", path.Path());
		return image;
	}

	status = B_ERROR;

	if (_IsDevice(path.Path())) {
		BInputServerDevice* device = instantiate_add_on<BInputServerDevice>(
			image, path.Path(), "device");
		if (device != NULL)
			status = _RegisterDevice(device, ref, image);
	} else if (_IsFilter(path.Path())) {
		BInputServerFilter* filter = instantiate_add_on<BInputServerFilter>(
			image, path.Path(), "filter");
		if (filter != NULL)
			status = _RegisterFilter(filter, ref, image);
	} else if (_IsMethod(path.Path())) {
		BInputServerMethod* method = instantiate_add_on<BInputServerMethod>(
			image, path.Path(), "method");
		if (method != NULL)
			status = _RegisterMethod(method, ref, image);
	} else {
		ERROR("AddOnManager::_RegisterAddOn(): addon type not found for "
			"\"%s\" \n", path.Path());
	}

	if (status != B_OK)
		unload_add_on(image);

	return status;
}


status_t
AddOnManager::_UnregisterAddOn(BEntry& entry)
{
	BPath path(&entry);

	entry_ref ref;
	status_t status = entry.GetRef(&ref);
	if (status < B_OK)
		return status;

	TRACE("AddOnManager::UnregisterAddOn(): trying to unload \"%s\"\n",
		path.Path());

	BAutolock _(this);

	if (_IsDevice(path.Path())) {
		for (int32 i = fDeviceList.CountItems(); i-- > 0;) {
			device_info* info = fDeviceList.ItemAt(i);
			if (!strcmp(info->ref.name, ref.name)) {
				gInputServer->StartStopDevices(*info->add_on, false);
				delete fDeviceList.RemoveItemAt(i);
				break;
			}
		}
	} else if (_IsFilter(path.Path())) {
		for (int32 i = fFilterList.CountItems(); i-- > 0;) {
			filter_info* info = fFilterList.ItemAt(i);
			if (!strcmp(info->ref.name, ref.name)) {
				BAutolock locker(InputServer::gInputFilterListLocker);
				InputServer::gInputFilterList.RemoveItem(info->add_on);
				delete fFilterList.RemoveItemAt(i);
				break;
			}
		}
	} else if (_IsMethod(path.Path())) {
		int32 cookie = -1;

		for (int32 i = fMethodList.CountItems(); i-- > 0;) {
			method_info* info = fMethodList.ItemAt(i);
			if (!strcmp(info->ref.name, ref.name)) {
				BAutolock locker(InputServer::gInputMethodListLocker);
				InputServer::gInputMethodList.RemoveItem(info->add_on);
				cookie = info->add_on->fOwner->Cookie();
				fMethodList.RemoveItemAt(i);
				locker.Unlock();

				delete info;
				break;
			}
		}

		if (fMethodList.CountItems() <= 0) {
			// we remove the method replicant
			BDeskbar().RemoveItem(REPLICANT_CTL_NAME);
			gInputServer->SetMethodReplicant(NULL);
		} else if (cookie >= 0) {
			BMessage msg(IS_REMOVE_METHOD);
			msg.AddInt32("cookie", cookie);
			if (gInputServer->MethodReplicant())
				gInputServer->MethodReplicant()->SendMessage(&msg);
		}
	}

	return B_OK;
}


//!	Takes over ownership of the \a device, regardless of success.
status_t
AddOnManager::_RegisterDevice(BInputServerDevice* device, const entry_ref& ref,
	image_id addOnImage)
{
	BAutolock locker(this);

	for (int32 i = fDeviceList.CountItems(); i-- > 0;) {
		device_info* info = fDeviceList.ItemAt(i);
		if (!strcmp(info->ref.name, ref.name)) {
			// we already know this device
			delete device;
			return B_NAME_IN_USE;
		}
	}

	TRACE("AddOnManager::RegisterDevice, name %s\n", ref.name);

	device_info* info = new(std::nothrow) device_info;
	if (info == NULL) {
		delete device;
		return B_NO_MEMORY;
	}

	info->ref = ref;
	info->add_on = device;

	if (!fDeviceList.AddItem(info)) {
		delete info;
		return B_NO_MEMORY;
	}

	info->image = addOnImage;

	return B_OK;
}


//!	Takes over ownership of the \a filter, regardless of success.
status_t
AddOnManager::_RegisterFilter(BInputServerFilter* filter, const entry_ref& ref,
	image_id addOnImage)
{
	BAutolock _(this);

	for (int32 i = fFilterList.CountItems(); i-- > 0;) {
		filter_info* info = fFilterList.ItemAt(i);
		if (strcmp(info->ref.name, ref.name) == 0) {
			// we already know this ref
			delete filter;
			return B_NAME_IN_USE;
		}
	}

	TRACE("%s, name %s\n", __PRETTY_FUNCTION__, ref.name);

	filter_info* info = new(std::nothrow) filter_info;
	if (info == NULL) {
		delete filter;
		return B_NO_MEMORY;
	}

	info->ref = ref;
	info->add_on = filter;

	if (!fFilterList.AddItem(info)) {
		delete info;
		return B_NO_MEMORY;
	}

	BAutolock locker(InputServer::gInputFilterListLocker);
	if (!InputServer::gInputFilterList.AddItem(filter)) {
		fFilterList.RemoveItem(info, false);
		delete info;
		return B_NO_MEMORY;
	}

	info->image = addOnImage;

	return B_OK;
}


//!	Takes over ownership of the \a method, regardless of success.
status_t
AddOnManager::_RegisterMethod(BInputServerMethod* method, const entry_ref& ref,
	image_id addOnImage)
{
	BAutolock _(this);

	for (int32 i = fMethodList.CountItems(); i-- > 0;) {
		method_info* info = fMethodList.ItemAt(i);
		if (!strcmp(info->ref.name, ref.name)) {
			// we already know this ref
			delete method;
			return B_NAME_IN_USE;
		}
	}

	TRACE("%s, name %s\n", __PRETTY_FUNCTION__, ref.name);

	method_info* info = new(std::nothrow) method_info;
	if (info == NULL) {
		delete method;
		return B_NO_MEMORY;
	}

	info->ref = ref;
	info->add_on = method;

	if (!fMethodList.AddItem(info)) {
		delete info;
		return B_NO_MEMORY;
	}

	BAutolock locker(InputServer::gInputMethodListLocker);
	if (!InputServer::gInputMethodList.AddItem(method)) {
		fMethodList.RemoveItem(info);
		delete info;
		return B_NO_MEMORY;
	}

	info->image = addOnImage;

	if (gInputServer->MethodReplicant() == NULL) {
		_LoadReplicant();

		if (gInputServer->MethodReplicant()) {
			_BMethodAddOn_ *addon = InputServer::gKeymapMethod.fOwner;
			addon->AddMethod();
		}
	}

	if (gInputServer->MethodReplicant() != NULL) {
		_BMethodAddOn_ *addon = method->fOwner;
		addon->AddMethod();
	}

	return B_OK;
}


// #pragma mark -


void
AddOnManager::_UnloadReplicant()
{
	BDeskbar().RemoveItem(REPLICANT_CTL_NAME);
}


void
AddOnManager::_LoadReplicant()
{
	CALLED();
	app_info info;
	be_app->GetAppInfo(&info);

	status_t err = BDeskbar().AddItem(&info.ref);
	if (err != B_OK)
		ERROR("Deskbar refuses to add method replicant: %s\n", strerror(err));

	BMessage request(B_GET_PROPERTY);
	BMessenger to;
	BMessenger status;

	request.AddSpecifier("Messenger");
	request.AddSpecifier("Shelf");

	// In the Deskbar the Shelf is in the View "Status" in Window "Deskbar"
	request.AddSpecifier("View", "Status");
	request.AddSpecifier("Window", "Deskbar");
	to = BMessenger("application/x-vnd.Be-TSKB", -1);

	BMessage reply;

	if (to.SendMessage(&request, &reply) == B_OK
		&& reply.FindMessenger("result", &status) == B_OK) {
		// enum replicant in Status view
		int32 index = 0;
		int32 uid;
		while ((uid = _GetReplicantAt(status, index++)) >= B_OK) {
			BMessage replicantInfo;
			if (_GetReplicantName(status, uid, &replicantInfo) != B_OK)
				continue;

			const char *name;
			if (replicantInfo.FindString("result", &name) == B_OK
				&& !strcmp(name, REPLICANT_CTL_NAME)) {
				BMessage replicant;
				if (_GetReplicantView(status, uid, &replicant) == B_OK) {
					BMessenger result;
					if (replicant.FindMessenger("result", &result) == B_OK) {
						gInputServer->SetMethodReplicant(new BMessenger(result));
					}
				}
			}
		}
	}

	if (!gInputServer->MethodReplicant()) {
		ERROR("LoadReplicant(): Method replicant not found!\n");
	}
}


int32
AddOnManager::_GetReplicantAt(BMessenger target, int32 index) const
{
	// So here we want to get the Unique ID of the replicant at the given index
	// in the target Shelf.

	BMessage request(B_GET_PROPERTY);// We're getting the ID property
	BMessage reply;
	status_t err;

	request.AddSpecifier("ID");// want the ID
	request.AddSpecifier("Replicant", index);// of the index'th replicant

	if ((err = target.SendMessage(&request, &reply)) != B_OK)
		return err;

	int32 uid;
	if ((err = reply.FindInt32("result", &uid)) != B_OK)
		return err;

	return uid;
}


status_t
AddOnManager::_GetReplicantName(BMessenger target, int32 uid,
	BMessage* reply) const
{
	// We send a message to the target shelf, asking it for the Name of the
	// replicant with the given unique id.

	BMessage request(B_GET_PROPERTY);
	BMessage uid_specifier(B_ID_SPECIFIER);// specifying via ID
	status_t err;
	status_t e;

	request.AddSpecifier("Name");// ask for the Name of the replicant

	// IDs are specified using code like the following 3 lines:
	uid_specifier.AddInt32("id", uid);
	uid_specifier.AddString("property", "Replicant");
	request.AddSpecifier(&uid_specifier);

	if ((err = target.SendMessage(&request, reply)) != B_OK)
		return err;

	if (((err = reply->FindInt32("error", &e)) != B_OK) || (e != B_OK))
		return err != B_OK ? err : e;

	return B_OK;
}


status_t
AddOnManager::_GetReplicantView(BMessenger target, int32 uid,
	BMessage* reply) const
{
	// We send a message to the target shelf, asking it for the Name of the
	// replicant with the given unique id.

	BMessage request(B_GET_PROPERTY);
	BMessage uid_specifier(B_ID_SPECIFIER);
		// specifying via ID
	status_t err;
	status_t e;

	request.AddSpecifier("View");
		// ask for the Name of the replicant

	// IDs are specified using code like the following 3 lines:
	uid_specifier.AddInt32("id", uid);
	uid_specifier.AddString("property", "Replicant");
	request.AddSpecifier(&uid_specifier);

	if ((err = target.SendMessage(&request, reply)) != B_OK)
		return err;

	if (((err = reply->FindInt32("error", &e)) != B_OK) || (e != B_OK))
		return err != B_OK ? err : e;

	return B_OK;
}


status_t
AddOnManager::_HandleStartStopDevices(BMessage* message, BMessage* reply)
{
	const char *name = NULL;
	int32 type = 0;
	if (!((message->FindInt32("type", &type) != B_OK)
			^ (message->FindString("device", &name) != B_OK)))
		return B_ERROR;

	return gInputServer->StartStopDevices(name, (input_device_type)type,
		message->what == IS_START_DEVICE);
}


status_t
AddOnManager::_HandleFindDevices(BMessage* message, BMessage* reply)
{
	CALLED();
	const char *name = NULL;
	input_device_type type;
	if (message->FindString("device", &name) == B_OK) {
		if (gInputServer->GetDeviceInfo(name, &type) != B_OK)
			return B_NAME_NOT_FOUND;
		reply->AddString("device", name);
		reply->AddInt32("type", type);
	} else {
		gInputServer->GetDeviceInfos(reply);
	}
	return B_OK;
}


status_t
AddOnManager::_HandleWatchDevices(BMessage* message, BMessage* reply)
{
	BMessenger watcherMessenger;
	if (message->FindMessenger("target", &watcherMessenger) != B_OK)
		return B_ERROR;

	bool startWatching;
	if (message->FindBool("start", &startWatching) != B_OK)
		return B_ERROR;

	if (fWatcherMessengerList.find(watcherMessenger)
		== fWatcherMessengerList.end()) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		// One program cannot grow this list without end (audit R15).
		if (startWatching) {
			static const size_t kMaxWatchers = 256;
			static const int32 kMaxWatchersPerTeam = 16;
			int32 sameTeam = 0;
			std::set<BMessenger>::iterator it = fWatcherMessengerList.begin();
			for (; it != fWatcherMessengerList.end(); it++) {
				if (it->Team() == watcherMessenger.Team())
					sameTeam++;
			}
			if (fWatcherMessengerList.size() >= kMaxWatchers
				|| sameTeam >= kMaxWatchersPerTeam) {
				return B_NO_MEMORY;
			}
		}
// SPDX-SnippetEnd
		if (startWatching)
			fWatcherMessengerList.insert(watcherMessenger);
		else
			return B_BAD_VALUE;
	} else {
		if (!startWatching)
			fWatcherMessengerList.erase(watcherMessenger);
	}

	return B_OK;
}


status_t
AddOnManager::_HandleNotifyDevice(BMessage* message, BMessage* reply)
{
	if (!message->HasBool("added") && !message->HasBool("started"))
		return B_BAD_VALUE;

	BString deviceName;
	if (message->FindString("name", &deviceName) != B_OK)
		return B_BAD_VALUE;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// By pointer: with the type itself this is FindInt32(name, index), which
	// returns the value (#6344).
	int32 deviceType = B_UNDEFINED_DEVICE;
	if (message->FindInt32("type", &deviceType) != B_OK)
		return B_BAD_VALUE;
// SPDX-SnippetEnd

	BMessage changeMessage(B_INPUT_DEVICES_CHANGED);

	changeMessage.AddString("be:device_name", deviceName);
	changeMessage.AddInt32("be:device_type", deviceType);

	const char* event = NULL;
	bool yes;
	if (message->FindBool("added", &yes) == B_OK) {
		changeMessage.AddInt32("be:opcode", yes ? B_INPUT_DEVICE_ADDED : B_INPUT_DEVICE_REMOVED);
		event = yes ? "added" : "removed";
	}

	if (message->FindBool("started", &yes) == B_OK) {
		changeMessage.AddInt32("be:opcode", yes ? B_INPUT_DEVICE_STARTED : B_INPUT_DEVICE_STOPPED);
		event = yes ? "started" : "stopped";
	}

	if (event == NULL) {
		// failed to retrieve value of "added" or "started" field message !?
		return B_BAD_VALUE;
	}

	const char* typeName;
	switch (deviceType) {
		case B_POINTING_DEVICE:
			typeName = "pointing";
			break;
		case B_KEYBOARD_DEVICE:
			typeName = "keyboard";
			break;
		default:
			typeName = "???";
	}

	syslog(LOG_NOTICE, "Input %s device \"%s\" %s.", typeName, deviceName.String(), event);

	std::set<BMessenger>::iterator it = fWatcherMessengerList.begin();
	while (it != fWatcherMessengerList.end()) {
		const BMessenger& currentMessenger = *it;

		status_t result = currentMessenger.SendMessage(&changeMessage);

		if (result != B_OK && !currentMessenger.IsValid())
			fWatcherMessengerList.erase(it++);
		else
			it++;
	}

	return B_OK;
}


status_t
AddOnManager::_HandleIsDeviceRunning(BMessage* message, BMessage* reply)
{
	const char* name;
	bool running;
	if (message->FindString("device", &name) != B_OK
		|| gInputServer->GetDeviceInfo(name, NULL, &running) != B_OK)
		return B_NAME_NOT_FOUND;

	return running ? B_OK : B_ERROR;
}


status_t
AddOnManager::_HandleControlDevices(BMessage* message, BMessage* reply)
{
	CALLED();
	const char *name = NULL;
	int32 type = 0;
	if (!((message->FindInt32("type", &type) != B_OK)
			^ (message->FindString("device", &name) != B_OK)))
		return B_BAD_VALUE;

	uint32 code = 0;
	BMessage controlMessage;
	bool hasMessage = true;
	if (message->FindInt32("code", (int32*)&code) != B_OK)
		return B_BAD_VALUE;
	if (message->FindMessage("message", &controlMessage) != B_OK)
		hasMessage = false;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	status_t status = gInputServer->ControlDevices(name,
		(input_device_type)type, code, hasMessage ? &controlMessage : NULL);
	// BInputDevice::Control() reads the message back from the reply: a
	// device may answer in it (B_R5_GET_POINTING_DEVICE_SUBTYPE, #5670).
	if (hasMessage)
		reply->AddMessage("message", &controlMessage);
	return status;
// SPDX-SnippetEnd
}


status_t
AddOnManager::_HandleSystemShuttingDown(BMessage* message, BMessage* reply)
{
	CALLED();

	for (int32 i = 0; i < fDeviceList.CountItems(); i++) {
		device_info* info = fDeviceList.ItemAt(i);
		info->add_on->SystemShuttingDown();
	}

	return B_OK;
}


status_t
AddOnManager::_HandleMethodReplicant(BMessage* message, BMessage* reply)
{
	CALLED();

	if (InputServer::gInputMethodList.CountItems() == 0) {
		_UnloadReplicant();
		return B_OK;
	}

	_LoadReplicant();

	BAutolock lock(InputServer::gInputMethodListLocker);

	if (gInputServer->MethodReplicant()) {
		_BMethodAddOn_* addon = InputServer::gKeymapMethod.fOwner;
		addon->AddMethod();

		for (int32 i = 0; i < InputServer::gInputMethodList.CountItems(); i++) {
			BInputServerMethod* method
				= (BInputServerMethod*)InputServer::gInputMethodList.ItemAt(i);

			_BMethodAddOn_* addon = method->fOwner;
			addon->AddMethod();
		}
	}

	return B_OK;
}


void
AddOnManager::_HandleDeviceMonitor(BMessage* message)
{
	int32 opcode;
	if (message->FindInt32("opcode", &opcode) != B_OK)
		return;

	switch (opcode) {
		case B_ENTRY_CREATED:
		case B_ENTRY_REMOVED:
		{
			const char* path;
			const char* watchedPath;
			if (message->FindString("watched_path", &watchedPath) != B_OK
				|| message->FindString("path", &path) != B_OK) {
#if DEBUG
				char string[1024];
				sprintf(string, "message does not contain all fields - "
					"watched_path: %d, path: %d\n",
					message->HasString("watched_path"),
					message->HasString("path"));
				debugger(string);
#endif
				return;
			}

			// Notify all watching devices

			for (int32 i = 0; i < fDeviceAddOns.CountItems(); i++) {
				DeviceAddOn* addOn = fDeviceAddOns.ItemAt(i);
				if (!addOn->HasPath(watchedPath))
					continue;

				addOn->Device()->Control(NULL, NULL, B_NODE_MONITOR, message);
			}

			break;
		}
	}
}


status_t
AddOnManager::_AddDevicePath(DeviceAddOn* addOn, const char* path,
	bool& newPath)
{
	newPath = !fDevicePaths.HasPath(path);

	status_t status = fDevicePaths.AddPath(path);
	if (status == B_OK) {
		status = addOn->AddPath(path);
		if (status == B_OK) {
			if (!fDeviceAddOns.HasItem(addOn)
				&& !fDeviceAddOns.AddItem(addOn)) {
				addOn->RemovePath(path);
				status = B_NO_MEMORY;
			}
		} else
			fDevicePaths.RemovePath(path);
	}

	return status;
}


status_t
AddOnManager::_RemoveDevicePath(DeviceAddOn* addOn, const char* path,
	bool& lastPath)
{
	if (!fDevicePaths.HasPath(path) || !addOn->HasPath(path))
		return B_ENTRY_NOT_FOUND;

	fDevicePaths.RemovePath(path);

	lastPath = !fDevicePaths.HasPath(path);

	addOn->RemovePath(path);
	if (addOn->CountPaths() == 0)
		fDeviceAddOns.RemoveItem(addOn);

	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
status_t
AddOnManager::PostMessage(BMessage* message)
{
	status_t status = r5_admin_mark_local(message);
	if (status != B_OK)
		return status;
	return AddOnMonitor::PostMessage(message);
}


void
AddOnManager::DispatchMessage(BMessage* message, BHandler* handler)
{
	if (message->what == _QUIT_ && !fQuitting) {
		syslog(LOG_WARNING, "input_server: refused to end the add-ons\n");
		return;
	}
	AddOnMonitor::DispatchMessage(message, handler);
}


bool
AddOnManager::QuitRequested()
{
	return false;
}


void
AddOnManager::Quit()
{
	fQuitting = true;
	AddOnMonitor::Quit();
}
// SPDX-SnippetEnd
