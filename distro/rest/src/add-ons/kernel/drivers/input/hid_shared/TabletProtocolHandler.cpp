/*
 * Copyright 2013 Stephan Aßmus <superstippi@gmx.de>
 * Copyright 2010-2011 Enrique Medina Gremaldos <quiqueiii@gmail.com>
 * Copyright 2008-2011 Michael Lotz <mmlr@mlotz.ch>
 * Distributed under the terms of the MIT license.
 */


//!	Driver for USB Human Interface Devices.


#include "Driver.h"
#include "TabletProtocolHandler.h"

#include "HIDCollection.h"
#include "HIDDevice.h"
#include "HIDReport.h"
#include "HIDReportItem.h"

#include <new>
#include <kernel.h>
#include <string.h>
#include <usb/USB_hid.h>

#include <keyboard_mouse_driver.h>


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Reports that are kept while nobody reads. A touch screen sends one about
// every 10 ms, and a frame with ten fingers can take ten of them.
static const uint32 kKeptReports = 32;
// SPDX-SnippetEnd


TabletProtocolHandler::TabletProtocolHandler(HIDReport &report,
	HIDReportItem &xAxis, HIDReportItem &yAxis)
	:
	ProtocolHandler(report.Device(), "input/tablet/" DEVICE_PATH_SUFFIX "/",
		0),
	fReport(report),

	fXAxis(xAxis),
	fYAxis(yAxis),
	fWheel(NULL),

	fPressure(NULL),
	fInRange(NULL),
	fXTilt(NULL),
	fYTilt(NULL),

	fLastButtons(0),
	fLastSwitches(0),
	fClickCount(0),
	fLastClickTime(0),
	fClickSpeed(250000)
{
	uint32 buttonCount = 0;
	uint32 switchCount = 0;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	memset(fButtons, 0, sizeof(fButtons));
	memset(fSwitches, 0, sizeof(fSwitches));
	fSpecs.flags = 0;
	fSpecs.width = xAxis.Millimeters();
	fSpecs.height = yAxis.Millimeters();
	fFingerSlots = 0;
	fContactCount = NULL;
	fFrameSlots = 0;
	fFrameRemaining = 0;
	fContactTotal = 0;
	// SPDX-SnippetEnd

	for (uint32 i = 0; i < report.CountItems(); i++) {
		HIDReportItem *item = report.ItemAt(i);
		if (!item->HasData())
			continue;

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 jmgasper
		// SPDX-License-Identifier: MIT
		// Every finger has a tip switch of its own: more of them than there
		// is room for wrote past the array (and there is no button 0).
		if (buttonCount < B_MAX_MOUSE_BUTTONS
			&& item->UsagePage() == B_HID_USAGE_PAGE_BUTTON
			&& item->UsageID() >= 1
			&& item->UsageID() <= B_MAX_MOUSE_BUTTONS) {
			fButtons[buttonCount++] = item;
		}

		if (switchCount < B_MAX_DIGITIZER_SWITCHES
			&& item->UsagePage() == B_HID_USAGE_PAGE_DIGITIZER
			&& item->UsageID() >= B_HID_UID_DIG_TIP_SWITCH
			&& item->UsageID() <= B_HID_UID_DIG_TABLET_PICK) {
			fSwitches[switchCount++] = item;
		}
		// SPDX-SnippetEnd
	}

	fWheel = report.FindItem(B_HID_USAGE_PAGE_GENERIC_DESKTOP,
		B_HID_UID_GD_WHEEL);

	fPressure = report.FindItem(B_HID_USAGE_PAGE_DIGITIZER,
		B_HID_UID_DIG_TIP_PRESSURE);

	fInRange = report.FindItem(B_HID_USAGE_PAGE_DIGITIZER,
		B_HID_UID_DIG_IN_RANGE);

	fXTilt = report.FindItem(B_HID_USAGE_PAGE_DIGITIZER,
		B_HID_UID_DIG_X_TILT);

	fYTilt = report.FindItem(B_HID_USAGE_PAGE_DIGITIZER,
		B_HID_UID_DIG_Y_TILT);

	TRACE("tablet device with %" B_PRIu32 " buttons, %" B_PRIu32 " switches,"
		"%spressure, and %stilt\n",
		buttonCount,
		switchCount,
		fPressure == NULL ? "no " : "",
		fXTilt == NULL && fYTilt == NULL ? "no " : "");

	TRACE("report id: %u\n", report.ID());

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A pen and the fingers take turns on one input: without this a report
	// for one is lost while only the other waits, and a lost "lifted" leaves
	// the finger down.
	report.KeepReports(kKeptReports);
	// SPDX-SnippetEnd
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	For a digitizer that is part of a display: its flags (B_TABLET_*) and,
	for a touch screen, the fingers in its report.
*/
void
TabletProtocolHandler::_SetOnDisplay(HIDCollection& collection, uint32 flags)
{
	fSpecs.flags = flags;
	if (fInRange != NULL)
		fSpecs.flags |= B_TABLET_IN_RANGE;

	if ((flags & B_TABLET_TOUCH_SCREEN) == 0)
		return;

	fFingerSlots = FindHIDFingers(collection, fReport, fFingers,
		kMaxTabletContacts);
	// A screen for one finger that is not told apart by a number reports
	// like a pen.
	if (fFingerSlots == 1 && fFingers[0].id == NULL)
		fFingerSlots = 0;
	fContactCount = fReport.FindItem(B_HID_USAGE_PAGE_DIGITIZER,
		B_HID_UID_DIG_CONTACT_COUNT);
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-License-Identifier: MIT
/*!	Whether the device has a touch screen or the pen of a display among its
	application collections.
*/
static bool
has_display_digitizer(HIDDevice& device)
{
	HIDCollection* root = device.Parser().RootCollection();
	if (root == NULL)
		return false;
	uint32 count = root->CountChildrenFlat(COLLECTION_APPLICATION);
	for (uint32 i = 0; i < count; i++) {
		HIDCollection* collection = root->ChildAtFlat(COLLECTION_APPLICATION,
			i);
		if (collection != NULL
			&& collection->UsagePage() == B_HID_USAGE_PAGE_DIGITIZER
			&& (collection->UsageID() == B_HID_UID_DIG_TOUCH_SCREEN
				|| collection->UsageID() == B_HID_UID_DIG_PEN)) {
			return true;
		}
	}
	return false;
}
// SPDX-SnippetEnd


void
TabletProtocolHandler::AddHandlers(HIDDevice &device, HIDCollection &collection,
	ProtocolHandler *&handlerList)
{
	bool supported = false;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	// A touch screen and a pen are digitizers built into a display (the
	// "Pen" of the usage tables is one "integrated with a display"); what
	// they report are places on that display. A "Digitizer" is a tablet on
	// the desk.
	uint32 flags = 0;
	// SPDX-SnippetEnd
	switch (collection.UsagePage()) {
		case B_HID_USAGE_PAGE_GENERIC_DESKTOP:
		{
			switch (collection.UsageID()) {
				case B_HID_UID_GD_MOUSE:
				case B_HID_UID_GD_POINTER:
					// NOTE: Maybe it is supported if X-axis and Y-axis are
					// absolute. This is determined below by scanning the
					// report items for absolute X and Y axis.
					supported = true;
					// SPDX-SnippetBegin
					// SPDX-SnippetCopyrightText: 2026 jmgasper
					// SPDX-License-Identifier: MIT
					// A touch screen's own absolute "mouse" (what some report
					// in until they are switched to their multi-touch mode)
					// is on the display too.
					if (has_display_digitizer(device))
						flags = B_TABLET_ON_DISPLAY;
					// SPDX-SnippetEnd
					break;
			}

			break;
		}

		case B_HID_USAGE_PAGE_DIGITIZER:
		{
			switch (collection.UsageID()) {
				case B_HID_UID_DIG_DIGITIZER:
				case B_HID_UID_DIG_LIGHT_PEN:
				case B_HID_UID_DIG_TOUCH_PAD:
				case B_HID_UID_DIG_WHITE_BOARD:
					TRACE("found tablet/digitizer\n");
					supported = true;
					break;
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
				// SPDX-License-Identifier: MIT
				case B_HID_UID_DIG_TOUCH_SCREEN:
					supported = true;
					flags = B_TABLET_ON_DISPLAY | B_TABLET_TOUCH_SCREEN;
					break;

				case B_HID_UID_DIG_PEN:
					supported = true;
					flags = B_TABLET_ON_DISPLAY;
					break;
				// SPDX-SnippetEnd
			}

			break;
		}
	}

	if (!supported) {
		TRACE("collection not a tablet/digitizer\n");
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

		// try to find at least an absolute x and y axis
		HIDReportItem *xAxis = inputReport->FindItem(
			B_HID_USAGE_PAGE_GENERIC_DESKTOP, B_HID_UID_GD_X);
		if (xAxis == NULL || xAxis->Relative())
			continue;

		HIDReportItem *yAxis = inputReport->FindItem(
			B_HID_USAGE_PAGE_GENERIC_DESKTOP, B_HID_UID_GD_Y);
		if (yAxis == NULL || yAxis->Relative())
			continue;

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		TabletProtocolHandler* newHandler = new(std::nothrow)
			TabletProtocolHandler(*inputReport, *xAxis, *yAxis);
		// SPDX-SnippetEnd
		if (newHandler == NULL) {
			TRACE("failed to allocated tablet protocol handler\n");
			continue;
		}

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (flags != 0)
			newHandler->_SetOnDisplay(collection, flags);
		// SPDX-SnippetEnd

		newHandler->SetNextHandler(handlerList);
		handlerList = newHandler;
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
status_t
TabletProtocolHandler::Open(uint32 flags, uint32* cookie)
{
	status_t status = ProtocolHandler::Open(flags, cookie);
	if (status != B_OK)
		return status;

	// what was touched while nobody read is over
	fReport.ForgetReports();
	return B_OK;
}
// SPDX-SnippetEnd


status_t
TabletProtocolHandler::Control(uint32 *cookie, uint32 op, void *buffer,
	size_t length)
{
	switch (op) {

		case B_GET_DEVICE_NAME:
		{
			const char name[] = DEVICE_NAME" Tablet";
			return IOGetDeviceName(name,buffer,length);
		}

		case MS_READ:
		{
			if (length < sizeof(tablet_movement))
				return B_BUFFER_OVERFLOW;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			if ((fSpecs.flags & B_TABLET_TOUCH_SCREEN) != 0)
				return B_NOT_SUPPORTED;
			// SPDX-SnippetEnd

			while (true) {
				tablet_movement movement;
				status_t result = _ReadReport(&movement, cookie);
				if (result == B_INTERRUPTED)
					return result;
				if (result == B_BUSY)
					continue;
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
				// SPDX-License-Identifier: MIT
				// without this the caller got what was on the stack
				if (result != B_OK)
					return result;
				// SPDX-SnippetEnd

				if (!IS_USER_ADDRESS(buffer)
					|| user_memcpy(buffer, &movement, sizeof(movement))
						!= B_OK) {
					return B_BAD_ADDRESS;
				}

				return result;
			}
		}

		case MS_NUM_EVENTS:
		{
			if (fReport.Device()->IsRemoved())
				return B_DEV_NOT_READY;

			// we are always on demand, so 0 queued events
			return 0;
		}

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		case MS_GET_TABLET_SPECS:
			if (length < sizeof(fSpecs))
				return B_BUFFER_OVERFLOW;
			if (!IS_USER_ADDRESS(buffer))
				return B_BAD_ADDRESS;
			return user_memcpy(buffer, &fSpecs, sizeof(fSpecs));

		case MS_READ_CONTACTS:
		{
			if ((fSpecs.flags & B_TABLET_TOUCH_SCREEN) == 0)
				return B_NOT_SUPPORTED;
			if (length < sizeof(tablet_contacts))
				return B_BUFFER_OVERFLOW;

			tablet_contacts frame;
			status_t result;
			do {
				result = _ReadReport(&frame, cookie);
			} while (result == B_BUSY);
			if (result != B_OK)
				return result;

			if (!IS_USER_ADDRESS(buffer)
				|| user_memcpy(buffer, &frame, sizeof(frame)) != B_OK) {
				return B_BAD_ADDRESS;
			}
			return B_OK;
		}
		// SPDX-SnippetEnd

		case MS_SET_CLICKSPEED:
				if (!IS_USER_ADDRESS(buffer)
					|| user_memcpy(&fClickSpeed, buffer, sizeof(bigtime_t))
						!= B_OK) {
					return B_BAD_ADDRESS;
				}

				return B_OK;
	}

	return B_ERROR;
}


status_t
TabletProtocolHandler::_ReadReport(void *buffer, uint32 *cookie)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status_t result = fReport.WaitForReport(B_INFINITE_TIMEOUT,
		(int32*)cookie, PROTOCOL_HANDLER_COOKIE_FLAG_CLOSED, 0);
	// SPDX-SnippetEnd
	if (result != B_OK) {
		if (fReport.Device()->IsRemoved()) {
			TRACE("device has been removed\n");
			return B_DEV_NOT_READY;
		}

		if (result == B_INTERRUPTED)
			return result;
		if ((*cookie & PROTOCOL_HANDLER_COOKIE_FLAG_CLOSED) != 0)
			return B_FILE_ERROR;

		if (result != B_BUSY) {
			// "busy" happens when other reports come in on the same input as ours
			TRACE_ALWAYS("error waiting for report: %s\n", strerror(result));
		}

		// signal that we simply want to try again
		return B_BUSY;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if ((fSpecs.flags & B_TABLET_TOUCH_SCREEN) != 0)
		return _ReadFrame((tablet_contacts*)buffer);
	// SPDX-SnippetEnd

	float axisAbsoluteData[2];
	axisAbsoluteData[0] = 0.0f;
	axisAbsoluteData[1] = 0.0f;

	if (fXAxis.Extract() == B_OK && fXAxis.Valid())
		axisAbsoluteData[0] = fXAxis.ScaledFloatData();

	if (fYAxis.Extract() == B_OK && fYAxis.Valid())
		axisAbsoluteData[1] = fYAxis.ScaledFloatData();

	uint32 wheelData = 0;
	if (fWheel != NULL && fWheel->Extract() == B_OK && fWheel->Valid())
		wheelData = fWheel->Data();

	uint32 buttons = 0;
	for (uint32 i = 0; i < B_MAX_MOUSE_BUTTONS; i++) {
		HIDReportItem *button = fButtons[i];
		if (button == NULL)
			break;

		if (button->Extract() == B_OK && button->Valid())
			buttons |= (button->Data() & 1) << (button->UsageID() - 1);
	}

	uint32 switches = 0;
	for (uint32 i = 0; i < B_MAX_DIGITIZER_SWITCHES; i++) {
		HIDReportItem *dswitch = fSwitches[i];
		if (dswitch == NULL)
			break;

		if (dswitch->Extract() == B_OK && dswitch->Valid())
			switches |= (dswitch->Data() & 1) << (dswitch->UsageID()
				- B_HID_UID_DIG_TIP_SWITCH);
	}

	float pressure = 1.0f;
	if (fPressure != NULL && fPressure->Extract() == B_OK
		&& fPressure->Valid()) {
		pressure = fPressure->ScaledFloatData();
	}

	float xTilt = 0.0f;
	if (fXTilt != NULL && fXTilt->Extract() == B_OK && fXTilt->Valid())
		xTilt = fXTilt->ScaledFloatData();

	float yTilt = 0.0f;
	if (fYTilt != NULL && fYTilt->Extract() == B_OK && fYTilt->Valid())
		yTilt = fYTilt->ScaledFloatData();

	bool inRange = true;
	if (fInRange != NULL && fInRange->Extract() == B_OK && fInRange->Valid())
		inRange = ((fInRange->Data() & 1) != 0);

	fReport.DoneProcessing();
	TRACE("got tablet report\n");

	int32 clicks = 0;
	bigtime_t timestamp = system_time();
	if (buttons != 0) {
		if (fLastButtons == 0) {
			if (fLastClickTime + fClickSpeed > timestamp)
				fClickCount++;
			else
				fClickCount = 1;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// Only when it goes down: a click right after a long press is not
			// a double click.
			fLastClickTime = timestamp;
			// SPDX-SnippetEnd
		}

		clicks = fClickCount;
	}

	fLastButtons = buttons;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	if (switches != 0 && buttons == 0) {
		// The tip touching down is a click too: a finger and a pen have no
		// buttons. Counted, so that a double tap opens what a double click
		// does.
		if (fLastSwitches == 0) {
			if (fLastClickTime + fClickSpeed > timestamp)
				fClickCount++;
			else
				fClickCount = 1;
			fLastClickTime = timestamp;
		}
		clicks = fClickCount;
	}
	// SPDX-SnippetEnd

	fLastSwitches = switches;

	tablet_movement *info = (tablet_movement *)buffer;
	memset(info, 0, sizeof(tablet_movement));

	info->xpos = axisAbsoluteData[0];
	info->ypos = axisAbsoluteData[1];
	info->has_contact = inRange;
	info->pressure = pressure;
	info->tilt_x = xTilt;
	info->tilt_y = yTilt;

	info->switches = switches;
	info->buttons = buttons;
	info->clicks = clicks;
	info->timestamp = timestamp;
	info->wheel_ydelta = -wheelData;

	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-License-Identifier: MIT
/*!	Reads the fingers of a report into fContacts and returns whether the frame
	is complete. A screen with fewer places in its report than fingers on it
	sends a frame in several reports: the first one has the number of
	fingers, the others none. Fingers that are lifted count, but are not
	among fContacts.
*/
bool
TabletProtocolHandler::_ReadContacts()
{
	uint32 count = 0;
	if (fContactCount != NULL && fContactCount->Extract() == B_OK
		&& fContactCount->Valid()) {
		count = fContactCount->Data();
	}
	if (count != 0 || fFrameRemaining == 0) {
		fContactTotal = 0;
		fFrameSlots = fContactCount == NULL ? fFingerSlots : count;
		fFrameRemaining = fFrameSlots;
	}

	uint32 slots = min_c(fFrameRemaining, fFingerSlots);
	for (uint32 i = 0; i < slots && fContactTotal < kMaxTabletContacts; i++) {
		HIDFinger& finger = fFingers[i];
		if (finger.tip->Extract() != B_OK || !finger.tip->Valid()
			|| finger.x->Extract() != B_OK || !finger.x->Valid()
			|| finger.y->Extract() != B_OK || !finger.y->Valid()) {
			continue;
		}

		// A finger can turn into a palm while it is down, and what it did is to
		// be undone then, not finished. Some screens say so only in the report
		// that it is off. Without a count of the contacts an empty slot looks
		// the same.
		bool down = finger.tip->Data() != 0;
		bool palm = finger.confidence != NULL
			&& finger.confidence->Extract() == B_OK
			&& finger.confidence->Valid() && finger.confidence->Data() == 0;
		if (!down && (!palm || fContactCount == NULL))
			continue;

		uint32 id = fFrameSlots - fFrameRemaining + i;
		if (finger.id != NULL) {
			if (finger.id->Extract() != B_OK || !finger.id->Valid())
				continue;
			id = finger.id->Data();
		}

		bool duplicate = false;
		for (uint32 j = 0; j < fContactTotal; j++)
			duplicate |= fContacts[j].id == id;
		if (duplicate)
			continue;

		tablet_contact& contact = fContacts[fContactTotal++];
		contact.id = id;
		contact.flags = (palm ? B_TABLET_CONTACT_PALM : 0)
			| (down ? 0 : B_TABLET_CONTACT_LIFTED);
		contact.x = finger.x->ScaledFloatData();
		contact.y = finger.y->ScaledFloatData();
	}

	fFrameRemaining -= slots;
	return fFrameRemaining == 0;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	A touch screen for one finger, which reports like a pen. */
void
TabletProtocolHandler::_ReadOneContact()
{
	fContactTotal = 0;
	if (fInRange != NULL && fInRange->Extract() == B_OK && fInRange->Valid()
		&& (fInRange->Data() & 1) == 0) {
		return;
	}

	HIDReportItem* tip = fReport.FindItem(B_HID_USAGE_PAGE_DIGITIZER,
		B_HID_UID_DIG_TIP_SWITCH);
	if (tip == NULL || tip->Extract() != B_OK || !tip->Valid()
		|| (tip->Data() & 1) == 0
		|| fXAxis.Extract() != B_OK || !fXAxis.Valid()
		|| fYAxis.Extract() != B_OK || !fYAxis.Valid()) {
		return;
	}

	tablet_contact& contact = fContacts[fContactTotal++];
	contact.id = 0;
	contact.flags = 0;
	contact.x = fXAxis.ScaledFloatData();
	contact.y = fYAxis.ScaledFloatData();
}


/*!	One frame of a touch screen: every finger that is on it. */
status_t
TabletProtocolHandler::_ReadFrame(tablet_contacts* frame)
{
	bool complete = true;
	if (fFingerSlots > 0)
		complete = _ReadContacts();
	else
		_ReadOneContact();
	fReport.DoneProcessing();
	if (!complete)
		return B_BUSY;

	memset(frame, 0, sizeof(*frame));
	frame->timestamp = system_time();
	frame->count = fContactTotal;
	memcpy(frame->contacts, fContacts, fContactTotal * sizeof(fContacts[0]));
	return B_OK;
}
// SPDX-SnippetEnd
