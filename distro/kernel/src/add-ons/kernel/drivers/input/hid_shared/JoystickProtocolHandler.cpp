/*
 * Copyright 2011 Michael Lotz <mmlr@mlotz.ch>
 * Distributed under the terms of the MIT license.
 */


//!	Driver for USB Human Interface Devices.


#include "Driver.h"
#include "JoystickProtocolHandler.h"

#include "HIDCollection.h"
#include "HIDDevice.h"
#include "HIDReport.h"
#include "HIDReportItem.h"

#include <new>
#include <string.h>
#include <usb/USB_hid.h>

#include <kernel.h>
#include <util/AutoLock.h>


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static const uint32 kKeptReports = 32;
// SPDX-SnippetEnd


JoystickProtocolHandler::JoystickProtocolHandler(HIDReport &report)
	:
	ProtocolHandler(report.Device(), "joystick/" DEVICE_PATH_SUFFIX "/", 0),
	fReport(report),
	fAxisCount(0),
	fAxis(NULL),
	fHatCount(0),
	fHats(NULL),
	fButtonCount(0),
	fMaxButton(0),
	fButtons(NULL),
	fOpenCount(0),
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 atomozero
	// SPDX-License-Identifier: MIT
	fUpdateThread(-1),
	// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 atomozero (RenkuOS)
// SPDX-License-Identifier: MIT
	fLastUpdateThread(-1),
// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	fBatteryItem(NULL),
	fBattery(-1)
	// SPDX-SnippetEnd
{
	mutex_init(&fUpdateLock, "joystick update lock");
	memset(&fJoystickModuleInfo, 0, sizeof(joystick_module_info));
	memset(&fCurrentValues, 0, sizeof(variable_joystick));

	for (uint32 i = 0; i < report.CountItems(); i++) {
		HIDReportItem *item = report.ItemAt(i);
		if (!item->HasData())
			continue;

		switch (item->UsagePage()) {
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			// SPDX-License-Identifier: MIT
			// Battery Strength (Generic Device Controls page 0x06, usage
			// 0x20), which some controllers put in their input report.
			case 0x06:
				if (item->UsageID() == 0x20 && fBatteryItem == NULL)
					fBatteryItem = item;
				break;
			// SPDX-SnippetEnd

			case B_HID_USAGE_PAGE_BUTTON:
			{
				if (item->UsageID() > INT16_MAX)
					break;

				HIDReportItem **newButtons = (HIDReportItem **)realloc(fButtons,
					++fButtonCount * sizeof(HIDReportItem *));
				if (newButtons == NULL) {
					fButtonCount--;
					break;
				}

				fButtons = newButtons;
				fButtons[fButtonCount - 1] = item;

				if (fMaxButton < item->UsageID())
					fMaxButton = item->UsageID();
				break;
			}

			case B_HID_USAGE_PAGE_GENERIC_DESKTOP:
			{
				if (item->UsageID() == B_HID_UID_GD_HAT_SWITCH) {
					HIDReportItem **newHats = (HIDReportItem **)realloc(fHats,
						++fHatCount * sizeof(HIDReportItem *));
					if (newHats == NULL) {
						fHatCount--;
						break;
					}

					fHats = newHats;
					fHats[fHatCount - 1] = item;
					break;
				}

// TODO: "axis" is set but not used!
//				uint16 axis = 0;
				if (item->UsageID() >= B_HID_UID_GD_X
					&& item->UsageID() <= B_HID_UID_GD_WHEEL) {
//					axis = item->UsageID() - B_HID_UID_GD_X;
				} else if (item->UsageID() >= B_HID_UID_GD_VX
					&& item->UsageID() <= B_HID_UID_GD_VNO) {
//					axis = item->UsageID() - B_HID_UID_GD_VX;
				} else
					break;

				HIDReportItem **newAxis = (HIDReportItem **)realloc(fAxis,
					++fAxisCount * sizeof(HIDReportItem *));
				if (newAxis == NULL) {
					fAxisCount--;
					break;
				}

				fAxis = newAxis;
				fAxis[fAxisCount - 1] = item;
				break;
			}
		}
	}


	fCurrentValues.initialize(fAxisCount, fHatCount, fMaxButton);

	TRACE("joystick device with %" B_PRIu32 " buttons, %" B_PRIu32
		" axes and %" B_PRIu32 " hats\n",
		fButtonCount, fAxisCount, fHatCount);
	TRACE("report id: %u\n", report.ID());

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A report that comes in between two reads would be lost, and a lost one
	// can say that a button was let go.
	report.KeepReports(kKeptReports);
	// SPDX-SnippetEnd
}


JoystickProtocolHandler::~JoystickProtocolHandler()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 atomozero (RenkuOS)
	// SPDX-License-Identifier: MIT
	// RenkuOS 823649eb6e: the update thread can still be on its way out
	// after the last close: it must be gone before its data is. The device
	// is removed by now, so waiting for a report returns at once.
	if (fLastUpdateThread >= 0) {
		fUpdateThread = -1;
		status_t result;
		wait_for_thread_etc(fLastUpdateThread, B_RELATIVE_TIMEOUT, 1000000,
			&result);
	}
	// SPDX-SnippetEnd

	free(fCurrentValues.data);
	free(fAxis);
	free(fHats);
	free(fButtons);
}


void
JoystickProtocolHandler::AddHandlers(HIDDevice &device,
	HIDCollection &collection, ProtocolHandler *&handlerList)
{
	if (collection.UsagePage() != B_HID_USAGE_PAGE_GENERIC_DESKTOP
		|| (collection.UsageID() != B_HID_UID_GD_JOYSTICK
			&& collection.UsageID() != B_HID_UID_GD_GAMEPAD
			&& collection.UsageID() != B_HID_UID_GD_MULTIAXIS)) {
		TRACE("collection not a joystick or gamepad\n");
		return;
	}

	HIDParser &parser = device.Parser();
	uint32 maxReportCount = parser.CountReports(HID_REPORT_TYPE_INPUT);
	if (maxReportCount == 0)
		return;

	uint32 inputReportCount = 0;
	HIDReport *inputReports[maxReportCount];
	collection.BuildReportList(HID_REPORT_TYPE_INPUT, inputReports,
		inputReportCount);

	for (uint32 i = 0; i < inputReportCount; i++) {
		HIDReport *inputReport = inputReports[i];

		// try to find at least one axis
		bool foundAxis = false;
		for (uint32 j = 0; j < inputReport->CountItems(); j++) {
			HIDReportItem *item = inputReport->ItemAt(j);
			if (item == NULL || !item->HasData())
				continue;

			if (item->UsagePage() != B_HID_USAGE_PAGE_GENERIC_DESKTOP)
				continue;

			if (item->UsageID() >= B_HID_UID_GD_X
				&& item->UsageID() <= B_HID_UID_GD_RZ) {
				foundAxis = true;
				break;
			}
		}

		if (!foundAxis)
			continue;

		ProtocolHandler *newHandler
			= new(std::nothrow) JoystickProtocolHandler(*inputReport);
		if (newHandler == NULL) {
			TRACE("failed to allocated joystick protocol handler\n");
			continue;
		}

		newHandler->SetNextHandler(handlerList);
		handlerList = newHandler;
	}
}


status_t
JoystickProtocolHandler::Open(uint32 flags, uint32 *cookie)
{
	if (fCurrentValues.data == NULL)
		return B_NO_INIT;

	status_t result = mutex_lock(&fUpdateLock);
	if (result != B_OK)
		return result;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// what was played while nobody read is over
	if (fUpdateThread < 0)
		fReport.ForgetReports();
	// SPDX-SnippetEnd

	if (fUpdateThread < 0) {
		fUpdateThread = spawn_kernel_thread(_UpdateThread, "joystick update",
			B_NORMAL_PRIORITY, (void *)this);

		if (fUpdateThread < 0)
			result = fUpdateThread;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 atomozero
		// SPDX-License-Identifier: MIT
		else {
		// SPDX-SnippetEnd
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 atomozero (RenkuOS)
			// SPDX-License-Identifier: MIT
			fLastUpdateThread = fUpdateThread;
			// SPDX-SnippetEnd
			resume_thread(fUpdateThread);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 atomozero
		// SPDX-License-Identifier: MIT
		}
		// SPDX-SnippetEnd
	}

	if (result == B_OK)
		fOpenCount++;

	mutex_unlock(&fUpdateLock);
	if (result != B_OK)
		return result;

	return ProtocolHandler::Open(flags, cookie);
}


status_t
JoystickProtocolHandler::Close(uint32 *cookie)
{
	status_t result = mutex_lock(&fUpdateLock);
	if (result == B_OK) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (--fOpenCount == 0) {
			atomic_set(&fUpdateThread, -1);
			// The device can be open elsewhere, so that nothing else ends the
			// wait of the thread.
			fReport.WakeListeners();
		}
		// SPDX-SnippetEnd
		mutex_unlock(&fUpdateLock);
	}

	return ProtocolHandler::Close(cookie);
}



status_t
JoystickProtocolHandler::Read(uint32 *cookie, off_t position, void *buffer,
	size_t *numBytes)
{
	if (*numBytes < fCurrentValues.data_size)
		return B_BUFFER_OVERFLOW;

	// this is a polling interface, we just return the current value
	MutexLocker locker(fUpdateLock);
	if (!locker.IsLocked()) {
		*numBytes = 0;
		return B_ERROR;
	}

	if (!IS_USER_ADDRESS(buffer) || user_memcpy(buffer, fCurrentValues.data,
			fCurrentValues.data_size) != B_OK)
		return B_BAD_ADDRESS;

	*numBytes = fCurrentValues.data_size;
	return B_OK;
}


status_t
JoystickProtocolHandler::Write(uint32 *cookie, off_t position,
	const void *buffer, size_t *numBytes)
{
	*numBytes = 0;
	return B_NOT_SUPPORTED;
}


status_t
JoystickProtocolHandler::Control(uint32 *cookie, uint32 op, void *buffer,
	size_t length)
{
	switch (op) {
		case B_GET_DEVICE_NAME:
		{
			const char name[] = DEVICE_NAME" Joystick";
			return IOGetDeviceName(name, buffer, length);
		}

		case B_JOYSTICK_SET_DEVICE_MODULE:
		{
			if (length < sizeof(joystick_module_info))
				return B_BAD_VALUE;

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 jmgasper
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// Copied before the lock is taken: a bad buffer returned with the
			// lock still held, and a copy that failed halfway left half a
			// module info behind.
			joystick_module_info moduleInfo;
			if (!IS_USER_ADDRESS(buffer)
				|| user_memcpy(&moduleInfo, buffer, sizeof(moduleInfo))
					!= B_OK) {
				return B_BAD_ADDRESS;
			}

			status_t result = mutex_lock(&fUpdateLock);
			if (result != B_OK)
				return result;

			fJoystickModuleInfo = moduleInfo;
			// SPDX-SnippetEnd

			bool supportsVariable = (fJoystickModuleInfo.flags
				& js_flag_variable_size_reads) != 0;
			if (!supportsVariable) {
				// We revert to a structure that we can support using only
				// the data available in an extended_joystick structure.
				free(fCurrentValues.data);
				fCurrentValues.initialize_to_extended_joystick();
				if (fAxisCount > MAX_AXES)
					fAxisCount = MAX_AXES;
				if (fHatCount > MAX_HATS)
					fHatCount = MAX_HATS;
				if (fMaxButton > MAX_BUTTONS)
					fMaxButton = MAX_BUTTONS;

				TRACE_ALWAYS("using joystick in extended_joystick mode\n");
			} else {
				TRACE_ALWAYS("using joystick in variable mode\n");
			}

			fJoystickModuleInfo.num_axes = fAxisCount;
			fJoystickModuleInfo.num_buttons = fMaxButton;
			fJoystickModuleInfo.num_hats = fHatCount;
			fJoystickModuleInfo.num_sticks = 1;
			fJoystickModuleInfo.config_size = 0;
			mutex_unlock(&fUpdateLock);
			return B_OK;
		}

		case B_JOYSTICK_GET_DEVICE_MODULE:
			if (length < sizeof(joystick_module_info))
				return B_BAD_VALUE;

			if (!IS_USER_ADDRESS(buffer)
				|| user_memcpy(buffer, &fJoystickModuleInfo,
					sizeof(joystick_module_info)) != B_OK) {
				return B_BAD_ADDRESS;
			}
			return B_OK;

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		case R5_JOYSTICK_GET_INFO:
			return _GetInfo(buffer, length);

		case R5_JOYSTICK_SEND_REPORT:
			return _SendReport(buffer, length);
		case R5_JOYSTICK_GET_REPORT:
			return _GetReport(buffer, length);
		case R5_JOYSTICK_GET_DESCRIPTOR:
			return _GetDescriptor(buffer, length);
		// SPDX-SnippetEnd
	}

	return B_ERROR;
}


int32
JoystickProtocolHandler::_UpdateThread(void *data)
{
	JoystickProtocolHandler *handler = (JoystickProtocolHandler *)data;
	while (handler->fUpdateThread == find_thread(NULL)) {
		status_t result = handler->_Update();
		if (result != B_OK)
			return result;
	}

	return B_OK;
}


status_t
JoystickProtocolHandler::_Update()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// until Close(), or until Open() started another thread after that
	status_t result = fReport.WaitForReport(B_INFINITE_TIMEOUT, &fUpdateThread,
		-1, find_thread(NULL));
	// SPDX-SnippetEnd
	if (result != B_OK) {
		if (fReport.Device()->IsRemoved()) {
			TRACE("device has been removed\n");
			return B_DEV_NOT_READY;
		}

		if (result == B_INTERRUPTED)
			return result;

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// closed: the thread ends
		if (atomic_get(&fUpdateThread) != find_thread(NULL))
			return B_OK;
		// SPDX-SnippetEnd

		if (result != B_BUSY) {
			// "busy" happens when other reports come in on the same input as ours
			TRACE_ALWAYS("error waiting for report: %s\n", strerror(result));
		}

		// signal that we simply want to try again
		return B_OK;
	}

	result = mutex_lock(&fUpdateLock);
	if (result != B_OK) {
		fReport.DoneProcessing();
		return result;
	}

	memset(fCurrentValues.data, 0, fCurrentValues.data_size);

	for (uint32 i = 0; i < fAxisCount; i++) {
		if (fAxis[i] == NULL)
			continue;

		if (fAxis[i]->Extract() == B_OK && fAxis[i]->Valid())
			fCurrentValues.axes[i] = (int16)fAxis[i]->ScaledData(16, true);
	}

	for (uint32 i = 0; i < fHatCount; i++) {
		HIDReportItem *hat = fHats[i];
		if (hat == NULL)
			continue;

		if (hat->Extract() != B_OK || !hat->Valid())
			continue;

		fCurrentValues.hats[i] = hat->ScaledRangeData(1, 8);
	}

	for (uint32 i = 0; i < fButtonCount; i++) {
		HIDReportItem *button = fButtons[i];
		if (button == NULL)
			break;

		uint16 index = button->UsageID() - 1;
		if (index >= fMaxButton)
			continue;

		if (button->Extract() == B_OK && button->Valid()) {
			fCurrentValues.buttons[index / 32]
				|= (button->Data() & 1) << (index % 32);
		}
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	if (fBatteryItem != NULL && fBatteryItem->Extract() == B_OK
		&& fBatteryItem->Valid()) {
		fBattery = (int16)fBatteryItem->ScaledRangeData(0, 100);
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 atomozero
	// SPDX-License-Identifier: MIT
	}
	// SPDX-SnippetEnd

	fReport.DoneProcessing();
	TRACE("got joystick report\n");

	*fCurrentValues.timestamp = system_time();
	mutex_unlock(&fUpdateLock);
	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
status_t
JoystickProtocolHandler::_GetInfo(void* buffer, size_t length)
{
	uint32 size;
	if (length < sizeof(size))
		return B_BAD_VALUE;
	if (!IS_USER_ADDRESS(buffer)
		|| user_memcpy(&size, buffer, sizeof(size)) != B_OK)
		return B_BAD_ADDRESS;
	if (size > length)
		size = length;
	if (size > sizeof(r5_joystick_info))
		size = sizeof(r5_joystick_info);
	if (size < sizeof(size))
		return B_BAD_VALUE;

	r5_joystick_info info;
	memset(&info, 0, sizeof(info));
	info.battery = -1;
	// Bus, vendor and product ID, version and name: what the transport
	// knows (usb_hid: the device descriptor; bluetooth_hid: what
	// bluetooth_server read from the SDP Device ID record).
	fReport.Device()->GetJoystickInfo(info);

	MutexLocker locker(fUpdateLock);
	if (!locker.IsLocked())
		return B_ERROR;
	// bluetooth_hid knows the battery from every report it was fed, also
	// before the first read; the other transports leave it at -1.
	if (info.battery < 0)
		info.battery = fBattery;
	uint32 axes = fAxisCount;
	if (axes > R5_JOYSTICK_MAX_AXIS_USAGES)
		axes = R5_JOYSTICK_MAX_AXIS_USAGES;
	info.axis_count = fAxisCount;
	for (uint32 i = 0; i < axes; i++)
		info.axis_usage[i] = fAxis[i] != NULL ? fAxis[i]->UsageID() : 0;
	// Which Button usages exist: the read numbers a button by its usage
	// (usage 1 is button 0) and leaves gaps where the report has none.
	for (uint32 i = 0; i < fButtonCount; i++) {
		uint32 usage = fButtons[i] != NULL ? fButtons[i]->UsageID() : 0;
		if (usage >= 1 && usage <= R5_JOYSTICK_BUTTON_USAGE_WORDS * 32) {
			info.button_usages[(usage - 1) / 32]
				|= (uint32)1 << ((usage - 1) % 32);
		}
	}
	locker.Unlock();

	info.size = size;
	if (user_memcpy(buffer, &info, size) != B_OK)
		return B_BAD_ADDRESS;
	return B_OK;
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 atomozero
// SPDX-License-Identifier: MIT
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
static bool
r5_user_range(const void* data, size_t length)
{
	// Both ends in user space; user_memcpy() catches what is not mapped.
	return length > 0 && IS_USER_ADDRESS(data)
		&& IS_USER_ADDRESS((const uint8*)data + length - 1)
		&& (addr_t)data + length > (addr_t)data;
}


static status_t
r5_read_request(void* buffer, size_t length, r5_joystick_report& request)
{
	if (length < sizeof(request))
		return B_BAD_VALUE;
	if (!IS_USER_ADDRESS(buffer)
		|| user_memcpy(&request, buffer, sizeof(request)) != B_OK)
		return B_BAD_ADDRESS;
	return B_OK;
}


/*!	An output or feature report from a program: only one the report
	descriptor declares, with that type and ID, at most as long as declared,
	padded with zeros to that length. The driver sends it (usb_hid: the
	interrupt OUT pipe or SET_REPORT; bluetooth_hid: bluetooth_server).
*/
status_t
JoystickProtocolHandler::_SendReport(void* buffer, size_t length)
{
	r5_joystick_report request;
	status_t status = r5_read_request(buffer, length, request);
	if (status != B_OK)
		return status;

	uint8 type;
	if (request.type == R5_JOYSTICK_REPORT_OUTPUT)
		type = HID_REPORT_TYPE_OUTPUT;
	else if (request.type == R5_JOYSTICK_REPORT_FEATURE)
		type = HID_REPORT_TYPE_FEATURE;
	else
		return B_BAD_VALUE;

	HIDDevice* device = fReport.Device();
	HIDParser& parser = device->Parser();
	bool withID = parser.UsesReportIDs();
	if (request.id > 0xff || withID != (request.id != 0))
		return B_BAD_VALUE;
	HIDReport* report = parser.FindReport(type, (uint8)request.id);
	if (report == NULL)
		return B_NOT_SUPPORTED;

	size_t size = report->ReportSize() + (withID ? 1 : 0);
	if (size == 0 || size > R5_JOYSTICK_MAX_REPORT)
		return B_NOT_SUPPORTED;
	if (request.length == 0 || request.length > size)
		return B_BAD_VALUE;
	if (!r5_user_range(request.data, request.length))
		return B_BAD_ADDRESS;

	uint8* data = (uint8*)calloc(1, size);
	if (data == NULL)
		return B_NO_MEMORY;
	if (user_memcpy(data, request.data, request.length) != B_OK) {
		free(data);
		return B_BAD_ADDRESS;
	}
	if (withID)
		data[0] = (uint8)request.id;

	status = device->R5SendReport(type, data, size);
	free(data);
	return status;
}


/*!	The last input report with that ID (kept by the driver as it came), or
	a feature report the descriptor declares, read from the device.
*/
status_t
JoystickProtocolHandler::_GetReport(void* buffer, size_t length)
{
	r5_joystick_report request;
	status_t status = r5_read_request(buffer, length, request);
	if (status != B_OK)
		return status;

	uint8 type;
	if (request.type == R5_JOYSTICK_REPORT_INPUT)
		type = HID_REPORT_TYPE_INPUT;
	else if (request.type == R5_JOYSTICK_REPORT_FEATURE)
		type = HID_REPORT_TYPE_FEATURE;
	else
		return B_BAD_VALUE;

	HIDDevice* device = fReport.Device();
	HIDParser& parser = device->Parser();
	bool withID = parser.UsesReportIDs();
	if (request.id > 0xff || withID != (request.id != 0))
		return B_BAD_VALUE;
	if (parser.FindReport(type, (uint8)request.id) == NULL)
		return B_NOT_SUPPORTED;

	size_t capacity = request.length;
	if (capacity > R5_JOYSTICK_MAX_REPORT)
		capacity = R5_JOYSTICK_MAX_REPORT;
	if (!r5_user_range(request.data, capacity))
		return B_BAD_ADDRESS;

	uint8* data = (uint8*)calloc(1, capacity);
	if (data == NULL)
		return B_NO_MEMORY;
	size_t got = 0;
	bigtime_t when = 0;
	status = device->R5GetReport(type, (uint8)request.id, data, capacity,
		&got, &when);
	if (status == B_OK && got > capacity)
		status = B_ERROR;
	if (status == B_OK && got > 0
		&& user_memcpy(request.data, data, got) != B_OK)
		status = B_BAD_ADDRESS;
	free(data);
	if (status != B_OK)
		return status;

	request.length = (uint32)got;
	request.timestamp = when;
	if (user_memcpy(buffer, &request, sizeof(request)) != B_OK)
		return B_BAD_ADDRESS;
	return B_OK;
}


status_t
JoystickProtocolHandler::_GetDescriptor(void* buffer, size_t length)
{
	r5_joystick_descriptor request;
	if (length < sizeof(request))
		return B_BAD_VALUE;
	if (!IS_USER_ADDRESS(buffer)
		|| user_memcpy(&request, buffer, sizeof(request)) != B_OK)
		return B_BAD_ADDRESS;

	size_t capacity = request.length;
	if (capacity > R5_JOYSTICK_MAX_DESCRIPTOR)
		capacity = R5_JOYSTICK_MAX_DESCRIPTOR;
	if (!r5_user_range(request.data, capacity))
		return B_BAD_ADDRESS;

	uint8* data = (uint8*)malloc(capacity);
	if (data == NULL)
		return B_NO_MEMORY;
	size_t total = 0;
	status_t status = fReport.Device()->R5GetDescriptor(data, capacity,
		&total);
	size_t copy = total < capacity ? total : capacity;
	if (status == B_OK && copy > 0
		&& user_memcpy(request.data, data, copy) != B_OK)
		status = B_BAD_ADDRESS;
	free(data);
	if (status != B_OK)
		return status;

	request.length = (uint32)total;
	if (user_memcpy(buffer, &request, sizeof(request)) != B_OK)
		return B_BAD_ADDRESS;
	return total > capacity ? B_BUFFER_OVERFLOW : B_OK;
}
// SPDX-SnippetEnd
