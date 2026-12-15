/*
 * Copyright 2020, Jérôme Duval, jerome.duval@gmail.com.
 * Copyright 2008-2011, Michael Lotz <mmlr@mlotz.ch>
 * Distributed under the terms of the MIT license.
 */


//!	Driver for I2C Human Interface Devices.


#include "Driver.h"
#include "HIDDevice.h"
#include "HIDReport.h"
#include "HIDReportItem.h"
#include "HIDWriter.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 duncanmcqueen
// SPDX-License-Identifier: MIT
#include "InputReadyLine.h"
// SPDX-SnippetEnd
#include "ProtocolHandler.h"

#include <usb/USB_hid.h>

#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <new>


// As specified in https://learn.microsoft.com/en-us/windows-hardware/design/component-guidelines/touchscreen-required-hid-top-level-collections
#define HID_USAGE_MICROSOFT_THQA_CERTIFICATE 0xC5

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 duncanmcqueen
// SPDX-License-Identifier: MIT
// Poll interval of the input ready line while no report is ready.
static const bigtime_t kInputReadyPollInterval = 1000;
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// drivers/hid/i2c-hid/i2c-hid-core.c (Linux 7.3)
// usleep_range(400, 500) before the second try of a device in deep sleep
static const bigtime_t kWakeRetryDelay = 450;
// msleep(60) after SET_POWER ON
static const bigtime_t kPowerOnDelay = 60000;
// i2c_hid_finish_hwreset(): the reset is acknowledged within 1000 ms
static const bigtime_t kResetAckTimeout = 1000000;
// I2C_HID_QUIRK_NO_IRQ_AFTER_RESET: the wait without an interrupt line
static const bigtime_t kResetNoLineDelay = 100000;
// i2c_hid_parse(): three more tries, msleep(1000) after a failed start
static const int32 kResetTries = 3;
static const bigtime_t kResetRetryDelay = 1000000;
// HID_MAX_DESCRIPTOR_SIZE in include/linux/hid.h
static const uint16 kMaxReportDescriptorSize = 4096;
// The HID descriptor is 30 bytes with bcdVersion 1.00 (i2c_hid_fetch_hid_
// descriptor()).
static const uint16 kHIDDescriptorVersion = 0x0100;
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// Adaptive back-off while idle so polling does not hold laptops at 1000 Hz
// wakeups (GPIO interrupts are the longer-term replacement).
static const bigtime_t kInputReadyWarmInterval = 4000;
static const bigtime_t kInputReadyIdleInterval = 16000;
static const bigtime_t kInputWarmThreshold = 200000;
static const bigtime_t kInputIdleThreshold = 1000000;
// SPDX-SnippetEnd


HIDDevice::HIDDevice(uint16 descriptorAddress, i2c_device_interface* i2c,
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 duncanmcqueen
	// SPDX-License-Identifier: MIT
	i2c_device i2cCookie, InputReadyLine* inputReady)
	// SPDX-SnippetEnd
	:	fStatus(B_NO_INIT),
		fTransferLastschedule(0),
		fTransferScheduled(0),
		fTransferBufferSize(0),
		fTransferBuffer(NULL),
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 duncanmcqueen
		// SPDX-License-Identifier: MIT
		fInputReady(inputReady),
		// SPDX-SnippetEnd
		fOpenCount(0),
		fRemoved(false),
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		fLoggedInputs(0),
		// SPDX-SnippetEnd
		fParser(this),
		fProtocolHandlerCount(0),
		fProtocolHandlerList(NULL),
		fDescriptorAddress(descriptorAddress),
		fI2C(i2c),
		fI2CCookie(i2cCookie)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// i2c_hid_core_probe(): is there a device at this address at all
	fStatus = _ProbeAddress();
	if (fStatus != B_OK) {
		ERROR("nothing answers at this address: %s\n", strerror(fStatus));
		return;
	}
	// SPDX-SnippetEnd

	// fetch HID descriptor
	fStatus = _FetchBuffer((uint8*)&fDescriptorAddress,
		sizeof(fDescriptorAddress), &fDescriptor, sizeof(fDescriptor));
	if (fStatus != B_OK) {
		ERROR("failed to fetch HID descriptor\n");
		return;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fStatus = _CheckDescriptor();
	if (fStatus != B_OK)
		return;

	// i2c_hid_parse(): power the device on and reset it before the report
	// descriptor is read, as Linux and Windows do. A device that the
	// previous system left in SET_POWER SLEEP (a restart from Windows or
	// Linux) only answers after this.
	fStatus = _HardwareReset();
	if (fStatus != B_OK) {
		ERROR("failed to reset the device: %s\n", strerror(fStatus));
		return;
	}
	// SPDX-SnippetEnd

	// fetch HID Report descriptor

	HIDWriter descriptorWriter;

	uint16 descriptorLength = fDescriptor.wReportDescLength;
	fReportDescriptor = (uint8 *)malloc(descriptorLength);
	if (fReportDescriptor == NULL) {
		ERROR("failed to allocate buffer for report descriptor\n");
		fStatus = B_NO_MEMORY;
		return;
	}

	uint16 reportDescRegister = fDescriptor.wReportDescRegister;
	fStatus = _FetchBuffer((uint8*)&reportDescRegister,
		sizeof(reportDescRegister), fReportDescriptor,
		descriptorLength);
	if (fStatus != B_OK) {
		ERROR("failed tot get report descriptor\n");
		free(fReportDescriptor);
		return;
	}

#if 1
	// save report descriptor for troubleshooting
	char outputFile[128];
	sprintf(outputFile, "/tmp/i2c_hid_report_descriptor_%04x_%04x.bin",
		fDescriptor.wVendorID, fDescriptor.wProductID);
	int fd = open(outputFile, O_WRONLY | O_CREAT | O_TRUNC, 0644);
	if (fd >= 0) {
		write(fd, fReportDescriptor, descriptorLength);
		close(fd);
	}
#endif

	status_t result = fParser.ParseReportDescriptor(fReportDescriptor,
		descriptorLength);
	free(fReportDescriptor);

	if (result != B_OK) {
		ERROR("parsing the report descriptor failed\n");
		fStatus = result;
		return;
	}

// enable for debugging hid reports
#if 0
	for (uint32 i = 0; i < fParser.CountReports(HID_REPORT_TYPE_ANY); i++)
		fParser.ReportAt(HID_REPORT_TYPE_ANY, i)->PrintToStream();
#endif

	fTransferBufferSize = fParser.MaxReportSize();
	if (fTransferBufferSize == 0) {
		TRACE_ALWAYS("report claims a report size of 0\n");
		return;
	}

	// We pad the allocation size so that we can always read 32 bits at a time
	// (as done in HIDReportItem) without the need for an additional boundary
	// check. We don't increase the transfer buffer size though as to not expose
	// this implementation detail onto the device when scheduling transfers.
	fTransferBuffer = (uint8 *)malloc(fDescriptor.wMaxInputLength + 3);
	if (fTransferBuffer == NULL) {
		TRACE_ALWAYS("failed to allocate transfer buffer\n");
		fStatus = B_NO_MEMORY;
		return;
	}

	for (uint32 i = 0; i < fParser.CountReports(HID_REPORT_TYPE_FEATURE); i++) {
		HIDReport *report = fParser.ReportAt(HID_REPORT_TYPE_FEATURE, i);

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// The input mode is set when the touchpad handler is opened. Reading
		// it here timed out on the 5625U (4 bytes, TX abort) and the pad
		// never left its boot mode.
		// SPDX-SnippetEnd

		// we do nothing with this value other than debugging
		// perhaps we can get rid of this in a future patch
		HIDReportItem *latencyMode = report->FindItem(B_HID_USAGE_PAGE_DIGITIZER,
			B_HID_UID_DIG_LATENCY_MODE);

		if (latencyMode) {
			status_t result = MaybeScheduleTransfer(report);
			if (result != B_OK)
				continue;

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			if (latencyMode->Extract() == B_OK && latencyMode->Valid()) {
			// SPDX-SnippetEnd
				uint32 value = latencyMode->Data();
				TRACE_ALWAYS("Current latency mode:%d\n", value);
				report->DoneProcessing();
			}
		}

		// Some trackpads expects this blob to be fetched before running
		// https://learn.microsoft.com/en-us/windows-hardware/design/component-guidelines/touchpad-windows-precision-touchpad-collection#device-certification-status-feature-report
		// https://patchwork.kernel.org/project/linux-input/patch/1457344958-9987-1-git-send-email-benjamin.tissoires@redhat.com/
		HIDReportItem *win8Blob = report->FindItem(B_HID_USAGE_PAGE_MICROSOFT,
			HID_USAGE_MICROSOFT_THQA_CERTIFICATE);

		if (win8Blob != NULL) {

			status_t result = MaybeScheduleTransfer(report);

			if (result != B_OK)
				continue;

			report->DoneProcessing();
			TRACE_ALWAYS("Fetched a Win8 trackpad blob\n");
		}
	}

	ProtocolHandler::AddHandlers(*this, fProtocolHandlerList,
		fProtocolHandlerCount);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// Which device is which, for the input lines below.
	TRACE_ALWAYS("%04x:%04x at 0x%02x: %" B_PRIu32 " handlers\n",
		fDescriptor.wVendorID, fDescriptor.wProductID, fDescriptorAddress,
		fProtocolHandlerCount);
	// SPDX-SnippetEnd
	fStatus = B_OK;
}


HIDDevice::~HIDDevice()
{
	ProtocolHandler *handler = fProtocolHandlerList;
	while (handler != NULL) {
		ProtocolHandler *next = handler->NextHandler();
		delete handler;
		handler = next;
	}

	free(fTransferBuffer);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 duncanmcqueen
	// SPDX-License-Identifier: MIT
	delete fInputReady;
	// SPDX-SnippetEnd
}


status_t
HIDDevice::Open(ProtocolHandler *handler, uint32 flags)
{
	atomic_add(&fOpenCount, 1);

	return B_OK;
}


status_t
HIDDevice::Close(ProtocolHandler *handler)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// The device stays powered, as on Linux. A touch screen is published
	// as several devices (finger and pen); closing one of them put the
	// whole screen to sleep while the others stayed open, and Open()
	// never woke it again. Some devices also do not wake from a SET_POWER
	// sleep the way the specification says.
	// SPDX-SnippetEnd
	atomic_add(&fOpenCount, -1);

	return B_OK;
}


void
HIDDevice::Removed()
{
	fRemoved = true;
}


status_t
HIDDevice::MaybeScheduleTransfer(HIDReport *report)
{
	if (fRemoved)
		return ENODEV;

	if (atomic_get_and_set(&fTransferScheduled, 1) != 0) {
		// someone else already caused a transfer to be scheduled
		return B_OK;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 duncanmcqueen
	// SPDX-License-Identifier: MIT
	if (fInputReady != NULL && report->Type() == HID_REPORT_TYPE_INPUT) {
		// Read the input register only when the device has a report ready.
		// Some devices return their last report again otherwise, and a
		// pointer then continues to move after the finger is lifted.
		while (!fInputReady->IsAsserted()) {
			if (fRemoved || atomic_get(&fOpenCount) == 0) {
				atomic_set(&fTransferScheduled, 0);
				return B_DEV_NOT_READY;
			}
	// SPDX-SnippetEnd

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			// SPDX-License-Identifier: MIT
			bigtime_t idleTime = system_time() - fTransferLastschedule;
			bigtime_t interval = kInputReadyPollInterval;
			if (idleTime > kInputIdleThreshold)
				interval = kInputReadyIdleInterval;
			else if (idleTime > kInputWarmThreshold)
				interval = kInputReadyWarmInterval;

			status_t status = snooze_etc(interval,
			// SPDX-SnippetEnd
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 duncanmcqueen
				// SPDX-License-Identifier: MIT
				B_SYSTEM_TIMEBASE, B_RELATIVE_TIMEOUT | B_CAN_INTERRUPT);
			if (status == B_INTERRUPTED) {
				atomic_set(&fTransferScheduled, 0);
				return status;
			}
		}
				// SPDX-SnippetEnd
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		fTransferLastschedule = system_time();
		// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 duncanmcqueen
	// SPDX-License-Identifier: MIT
	}
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// i2c_hid_get_input(): with the interrupt line, Linux reads the report
	// without writing the input register first. Without the line R5 polls,
	// and keeps reading the input register as before.
	status_t status;
	if (fInputReady != NULL && report->Type() == HID_REPORT_TYPE_INPUT)
		status = _ReadInput(fTransferBuffer, fDescriptor.wMaxInputLength);
	else {
		status = _FetchBuffer((uint8*)&fDescriptor.wInputRegister,
			sizeof(fDescriptor.wInputRegister), fTransferBuffer,
			fDescriptor.wMaxInputLength);
	}
	// SPDX-SnippetEnd
	if (status != B_OK) {
		atomic_set(&fTransferScheduled, 0);
		ERROR("failed to fetch HID report\n");
		return status;
	}

	uint16 actualLength = fTransferBuffer[0] | (fTransferBuffer[1] << 8);

	if (actualLength <= 2 || actualLength == 0xffff)
		actualLength = 0;
	else
		actualLength -= 2;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// i2c_hid_get_input(): a length larger than the read is an incomplete
	// report, and is dropped.
	if (actualLength > 0 && actualLength + 2 > fDescriptor.wMaxInputLength) {
		ERROR("incomplete report (%u/%u)\n", fDescriptor.wMaxInputLength,
			actualLength + 2);
		actualLength = 0;
	}
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// The first input reports of each device go to the syslog, so a boot
	// shows whether a device (a touch screen) sends anything at all.
	if (actualLength > 0 && report->Type() == HID_REPORT_TYPE_INPUT
		&& atomic_add(&fLoggedInputs, 1) < 20) {
		uint16 readable = fDescriptor.wMaxInputLength > 2
			? fDescriptor.wMaxInputLength - 2 : 0;
		uint16 count = min_c(min_c(actualLength, readable), 8);
		char bytes[3 * 8 + 1] = "";
		for (uint16 i = 0; i < count; i++)
			snprintf(bytes + 3 * i, 4, " %02x", fTransferBuffer[2 + i]);
		TRACE_ALWAYS("%04x:%04x: input of %u bytes:%s\n",
			fDescriptor.wVendorID, fDescriptor.wProductID, actualLength,
			bytes);
	}
	// SPDX-SnippetEnd

	atomic_set(&fTransferScheduled, 0);

	fParser.SetReport(status,
		(uint8*)((addr_t)fTransferBuffer + 2), actualLength);

	return B_OK;

}


status_t
HIDDevice::SendReport(HIDReport *report)
{
	uint8 reportType = 0;

	switch (report->Type()) {
		case HID_REPORT_TYPE_INPUT:
			reportType = 1;
			break;

		case HID_REPORT_TYPE_OUTPUT:
			reportType = 2;
			break;

		case HID_REPORT_TYPE_FEATURE:
			reportType = 3;
			break;
	}

	return _WriteReport(reportType, report->ID(), report->CurrentReport(), report->ReportSize());
}


ProtocolHandler *
HIDDevice::ProtocolHandlerAt(uint32 index) const
{
	ProtocolHandler *handler = fProtocolHandlerList;
	while (handler != NULL) {
		if (index == 0)
			return handler;

		handler = handler->NextHandler();
		index--;
	}

	return NULL;
}

// current implementation polls input buffer, maybe in the future
// we can move to something more asynchronous as we already do in usb hid
#if 0
void
HIDDevice::_UnstallCallback(void *cookie, status_t status, void *data,
	size_t actualLength)
{
	HIDDevice *device = (HIDDevice *)cookie;
	if (status != B_OK) {
		TRACE_ALWAYS("Unable to unstall device: %s\n", strerror(status));
	}

	// Now report the original failure, since we're ready to retry
	_TransferCallback(cookie, B_ERROR, device->fTransferBuffer, 0);
}


void
HIDDevice::_TransferCallback(void *cookie, status_t status, void *data,
	size_t actualLength)
{
	HIDDevice *device = (HIDDevice *)cookie;

	atomic_set(&device->fTransferScheduled, 0);
	device->fParser.SetReport(status, device->fTransferBuffer, actualLength);
}
#endif


status_t
HIDDevice::_Reset()
{
	CALLED();
	status_t status = _SetPower(I2C_HID_POWER_ON);
	if (status != B_OK)
		return status;

	uint8 cmd[] = {
		(uint8)(fDescriptor.wCommandRegister & 0xff),
		(uint8)(fDescriptor.wCommandRegister >> 8),
		0,
		I2C_HID_CMD_RESET,
	};

	status = _ExecCommand(I2C_OP_WRITE_STOP, cmd, sizeof(cmd), NULL, 0);
	if (status != B_OK) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		ERROR("failed to reset device: %s\n", strerror(status));
		// SPDX-SnippetEnd
		_SetPower(I2C_HID_POWER_OFF);
		return status;
	}

	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	i2c_hid_parse(): start the reset (_Reset(), as i2c_hid_start_hwreset())
	and finish it, up to four times, with 1 s after a start that failed.
*/
status_t
HIDDevice::_HardwareReset()
{
	status_t status = B_ERROR;
	for (int32 tries = kResetTries; tries >= 0; tries--) {
		status = _Reset();
		if (status == B_OK)
			status = _FinishReset();
		else
			snooze(kResetRetryDelay);
		if (status == B_OK)
			break;
	}
	return status;
}


/*!	i2c_hid_probe_address(): a one-byte read. A device in deep sleep may
	miss the first one.
*/
status_t
HIDDevice::_ProbeAddress()
{
	uint8 byte;
	status_t status = _ReadInput(&byte, sizeof(byte));
	if (status != B_OK) {
		snooze(kWakeRetryDelay);
		status = _ReadInput(&byte, sizeof(byte));
	}
	return status;
}


//!	i2c_hid_fetch_hid_descriptor() and i2c_hid_parse(): sanity checks.
status_t
HIDDevice::_CheckDescriptor()
{
	if (fDescriptor.bcdVersion != kHIDDescriptorVersion) {
		ERROR("unexpected HID descriptor bcdVersion (0x%04x)\n",
			fDescriptor.bcdVersion);
		return B_BAD_DATA;
	}
	if (fDescriptor.wHIDDescLength != sizeof(i2c_hid_descriptor)) {
		ERROR("weird size of HID descriptor (%u)\n",
			fDescriptor.wHIDDescLength);
		return B_BAD_DATA;
	}
	if (fDescriptor.wReportDescLength == 0
		|| fDescriptor.wReportDescLength > kMaxReportDescriptorSize) {
		ERROR("weird size of report descriptor (%u)\n",
			fDescriptor.wReportDescLength);
		return B_BAD_DATA;
	}
	if (fDescriptor.wMaxInputLength < 2) {
		ERROR("weird maximum input length (%u)\n",
			fDescriptor.wMaxInputLength);
		return B_BAD_DATA;
	}
	return B_OK;
}


/*!	i2c_hid_finish_hwreset(): the device acknowledges the reset with an
	input report of length 0 and holds its interrupt line until the host
	has read it. Then SET_POWER ON once more.
*/
status_t
HIDDevice::_FinishReset()
{
	uint8* buffer = (uint8*)malloc(fDescriptor.wMaxInputLength);
	if (buffer == NULL)
		return B_NO_MEMORY;

	bool acknowledged = false;
	if (fInputReady != NULL) {
		bigtime_t deadline = system_time() + kResetAckTimeout;
		while (system_time() < deadline) {
			if (fInputReady->IsAsserted()) {
				if (_ReadInput(buffer, fDescriptor.wMaxInputLength) == B_OK
					&& buffer[0] == 0 && buffer[1] == 0) {
					acknowledged = true;
					break;
				}
			}
			snooze(kInputReadyPollInterval);
		}
		if (!acknowledged)
			ERROR("device did not ack reset within 1000 ms\n");
	} else {
		snooze(kResetNoLineDelay);
		if (_ReadInput(buffer, fDescriptor.wMaxInputLength) == B_OK
			&& buffer[0] == 0 && buffer[1] == 0) {
			acknowledged = true;
		}
	}
	free(buffer);
	TRACE_ALWAYS("%04x:%04x: reset %s\n", fDescriptor.wVendorID,
		fDescriptor.wProductID,
		acknowledged ? "acknowledged" : "not acknowledged");

	return _SetPower(I2C_HID_POWER_ON);
}


//!	i2c_master_recv(): a read without a register write first.
status_t
HIDDevice::_ReadInput(void* buffer, size_t length)
{
	return _ExecCommand(I2C_OP_READ_STOP, NULL, 0, buffer, length);
}
// SPDX-SnippetEnd


status_t
HIDDevice::_SetPower(uint8 power)
{
	CALLED();
	uint8 cmd[] = {
		(uint8)(fDescriptor.wCommandRegister & 0xff),
		(uint8)(fDescriptor.wCommandRegister >> 8),
		power,
		I2C_HID_CMD_SET_POWER
	};

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// i2c_hid_set_power(): a device in deep sleep may miss the first
	// SET_POWER ON; after ON, wait 60 ms as Windows does.
	status_t status = _ExecCommand(I2C_OP_WRITE_STOP, cmd, sizeof(cmd), NULL,
		0);
	if (status != B_OK && power == I2C_HID_POWER_ON) {
		snooze(kWakeRetryDelay);
		status = _ExecCommand(I2C_OP_WRITE_STOP, cmd, sizeof(cmd), NULL, 0);
	}
	if (status != B_OK)
		ERROR("failed to change power setting: %s\n", strerror(status));
	else if (power == I2C_HID_POWER_ON)
		snooze(kPowerOnDelay);
	return status;
	// SPDX-SnippetEnd
}


status_t
HIDDevice::_WriteReport(uint8 type, uint8 id, void *data, size_t reportSize)
{
	uint8 reportId = id > 15 ? 15 : id;
	size_t cmdLength = 6;
	uint8 cmd[] = {
		(uint8)(fDescriptor.wCommandRegister & 0xff),
		(uint8)(fDescriptor.wCommandRegister >> 8),
		(uint8)(reportId | (type << 4)),
		I2C_HID_CMD_SET_REPORT,
		0, 0, 0,
	};

	int dataOffset = 4;
	int reportIdLength = 1;
	if (reportId == 15) {
		cmd[dataOffset++] = id;
		cmdLength++;
		reportIdLength++;
	}

	cmd[dataOffset++] = fDescriptor.wDataRegister & 0xff;
	cmd[dataOffset++] = fDescriptor.wDataRegister >> 8;

	size_t bufferLength = reportSize + 1 + 2;

	fTransferBuffer[0] = bufferLength & 0x00ff;
	fTransferBuffer[1] = (bufferLength & 0xff00) >> 8;
	fTransferBuffer[2] = id;

	memcpy(fTransferBuffer + 3, data, reportSize);

	status_t status = _ExecCommand(I2C_OP_WRITE_STOP, cmd, cmdLength,
		fTransferBuffer, bufferLength);

	return status;
}


status_t
HIDDevice::_FetchReport(uint8 type, uint8 id, size_t reportSize)
{
	uint8 reportId = id > 15 ? 15 : id;
	size_t cmdLength = 6;
	uint8 cmd[] = {
		(uint8)(fDescriptor.wCommandRegister & 0xff),
		(uint8)(fDescriptor.wCommandRegister >> 8),
		(uint8)(reportId | (type << 4)),
		I2C_HID_CMD_GET_REPORT,
		0, 0, 0,
	};

	int dataOffset = 4;
	int reportIdLength = 1;
	if (reportId == 15) {
		cmd[dataOffset++] = id;
		cmdLength++;
		reportIdLength++;
	}
	cmd[dataOffset++] = fDescriptor.wDataRegister & 0xff;
	cmd[dataOffset++] = fDescriptor.wDataRegister >> 8;

	size_t bufferLength = reportSize + reportIdLength + 2;

	status_t status = _FetchBuffer(cmd, cmdLength, fTransferBuffer,
		bufferLength);
	if (status != B_OK) {
		atomic_set(&fTransferScheduled, 0);
		return status;
	}

	uint16 actualLength = fTransferBuffer[0] | (fTransferBuffer[1] << 8);
	TRACE("_FetchReport %" B_PRIuSIZE " %" B_PRIu16 "\n", reportSize,
		actualLength);
	if (actualLength <= 2 || actualLength == 0xffff || bufferLength == 0)
		actualLength = 0;
	else
		actualLength -= 2;

	atomic_set(&fTransferScheduled, 0);

	fParser.SetReport(status,
		(uint8*)((addr_t)fTransferBuffer + 2), actualLength);
	return B_OK;
}


status_t
HIDDevice::_FetchBuffer(uint8* cmd, size_t cmdLength, void* buffer,
	size_t bufferLength)
{
	return _ExecCommand(I2C_OP_READ_STOP, cmd, cmdLength,
		buffer, bufferLength);
}


status_t
HIDDevice::_ExecCommand(i2c_op op, uint8* cmd, size_t cmdLength, void* buffer,
	size_t bufferLength)
{
	status_t status = fI2C->acquire_bus(fI2CCookie);
	if (status != B_OK)
		return status;
	status = fI2C->exec_command(fI2CCookie, op, cmd, cmdLength, buffer, bufferLength);
	fI2C->release_bus(fI2CCookie);
	return status;
}
