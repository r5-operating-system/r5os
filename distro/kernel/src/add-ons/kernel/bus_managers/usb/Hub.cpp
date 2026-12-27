/*
 * Copyright 2003-2006, Haiku Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Michael Lotz <mmlr@mlotz.ch>
 *		Niels S. Reedijk
 */


#include "usb_private.h"

#include <stdio.h>

#include <algorithm>


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Resets of a port in a row. A device that still fails after that is broken.
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-License-Identifier: MIT
static const uint8 kMaxPlatformResets = 3;
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// The bounded per-port retry and power-cycle backoff is enabled on x86,
// 32-bit and 64-bit. It was written for old 32-bit machines. On 64-bit it
// stops a device that keeps failing setup from being reset several times
// a second for as long as it stays plugged in. Every other architecture
// keeps servicing a failing port on every poll.
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 David Beckman
// SPDX-License-Identifier: MIT
#if defined(__i386__) || defined(__x86_64__)
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 rainygirl
// SPDX-License-Identifier: MIT
static const bool kBoundedPortRetries = true;
#else
static const bool kBoundedPortRetries = false;
#endif
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Consecutive failed setups, with no real disconnect in between, before a
// port is no longer retried on every poll. Each attempt is a debounce, a
// port reset and up to three address attempts.
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 rainygirl
// SPDX-License-Identifier: MIT
static const uint8 kMaxPortFailedAttempts = 2;
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Power-off and power-on cycles after those failures, before the port is
// left alone. Only a hub that switches power per port gets this.
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 rainygirl
// SPDX-License-Identifier: MIT
static const uint8 kMaxPortPowerCycleAttempts = 2;
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// After the retries and the power cycles, a fresh connection that arrives
// after this wait earns another round, up to kMaxPortRearms times. An
// internal device can be present but unpowered for the first seconds of
// boot. After the last re-arm the port stays ignored for the rest of the
// boot.
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 rainygirl
// SPDX-License-Identifier: MIT
static const bigtime_t kPortIgnoreCooldown = 5000000;
static const uint8 kMaxPortRearms = 3;
// SPDX-SnippetEnd


Hub::Hub(Object *parent, int8 hubAddress, uint8 hubPort,
	usb_device_descriptor &desc, int8 deviceAddress, usb_speed speed,
	uint8 depth, void *controllerCookie)
	:	Device(parent, hubAddress, hubPort, desc, deviceAddress, speed,
			depth, controllerCookie),
		fInterruptPipe(NULL),
		fPortCount(0),
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		fPowerOnToPowerGood(0),
		// SPDX-SnippetEnd
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 jmgasper
		// SPDX-License-Identifier: MIT
		fEnumeratingPort(0)
		// SPDX-SnippetEnd
{
	TRACE("creating hub\n");

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	memset(fNextWarmReset, 0, sizeof(fNextWarmReset));
	memset(fWarmResets, 0, sizeof(fWarmResets));
	memset(fPlatformResets, 0, sizeof(fPlatformResets));
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fHubCharacteristics = 0;
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 rainygirl
	// SPDX-License-Identifier: MIT
	for (int32 i = 0; i < USB_MAX_PORT_COUNT; i++) {
	// SPDX-SnippetEnd
		fChildren[i] = NULL;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 rainygirl
		// SPDX-License-Identifier: MIT
		fFailedAttempts[i] = 0;
		fPowerCycleAttempts[i] = 0;
		fIgnoredUntil[i] = 0;
		fRearmCount[i] = 0;
	}
		// SPDX-SnippetEnd

	if (!fInitOK) {
		TRACE_ERROR("device failed to initialize\n");
		return;
	}

	// Set to false again for the hub init.
	fInitOK = false;

	if (fDeviceDescriptor.device_class != 9) {
		TRACE_ERROR("wrong class! bailing out\n");
		return;
	}

	TRACE("getting hub descriptor...\n");
	size_t actualLength;
	usb_hub_descriptor hubDescriptor;
	usb_hub_ss_descriptor hubSsDescriptor;
#ifdef TRACE_USB
	usb_hub_descriptor* descriptor = &hubDescriptor;
#endif
	if (speed >= USB_SPEED_SUPERSPEED) {
		status_t status;
		if (depth > 0) {
			status = DefaultPipe()->SendRequest(USB_REQTYPE_DEVICE_OUT | USB_REQTYPE_CLASS,
				USB_REQUEST_SET_HUB_DEPTH, depth - 1, 0, 0, NULL, 0, NULL);
			if (status < B_OK) {
				TRACE_ERROR("error setting hub depth %s\n", strerror(status));
				return;
			}
		}
#ifdef TRACE_USB
		descriptor = (usb_hub_descriptor*)&hubSsDescriptor;
#endif
		memset(&hubSsDescriptor, 0, sizeof(hubSsDescriptor));
		status = GetDescriptor(USB_DESCRIPTOR_HUB_SS, 0, 0,
			(void *)&hubSsDescriptor, sizeof(hubSsDescriptor), &actualLength);
		if (status < B_OK || actualLength != 12) {
			TRACE_ERROR("error getting hub descriptor %s\n", strerror(status));
			return;
		}

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// From jmgasper's fork (air/OS), commit f05c40b74d. The Intel Comet
		// Lake PCH xHCI has 18 ports; its last two were ignored (#5261).
		// SPDX-SnippetEnd
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 jmgasper
		// SPDX-License-Identifier: MIT
		// An external SuperSpeed hub has at most 15 ports, but an xHCI root
		// hub (depth 0) reports every port of the controller through this
		// descriptor: USB 2 and USB 3 ports together, 22 on an AMD X399
		// chipset. Clamping those to 16 left the devices on the upper ports
		// unseen (the board's internal USB 2 header, with the Bluetooth
		// radio, is on port 20).
		const uint8 maxPorts = depth == 0 ? USB_MAX_PORT_COUNT : 16;
		if (hubSsDescriptor.num_ports > maxPorts) {
			TRACE_ALWAYS("hub supports more ports than we do (%d vs. %d)\n",
				hubSsDescriptor.num_ports, maxPorts);
			hubSsDescriptor.num_ports = maxPorts;
		}
		// SPDX-SnippetEnd
		fPortCount = hubSsDescriptor.num_ports;
		fPowerOnToPowerGood = hubSsDescriptor.power_on_to_power_good;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		fHubCharacteristics = hubSsDescriptor.characteristics;
		// SPDX-SnippetEnd
	} else {
		memset(&hubDescriptor, 0, sizeof(hubDescriptor));
		status_t status = GetDescriptor(USB_DESCRIPTOR_HUB, 0, 0,
			(void *)&hubDescriptor, sizeof(hubDescriptor), &actualLength);

		// we need at least 8 bytes
		if (status < B_OK || actualLength < 8) {
			TRACE_ERROR("error getting hub descriptor\n");
			return;
		}

		if (hubDescriptor.num_ports > 127) {
			TRACE_ALWAYS("hub supports more ports than we do (%d vs. %d)\n",
				hubDescriptor.num_ports, 127);
			hubDescriptor.num_ports = 127;
		}
		fPortCount = hubDescriptor.num_ports;
		fPowerOnToPowerGood = hubDescriptor.power_on_to_power_good;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		fHubCharacteristics = hubDescriptor.characteristics;
		// SPDX-SnippetEnd
	}

	TRACE("hub descriptor (%ld bytes):\n", actualLength);
	TRACE("\tlength:..............%d\n", descriptor->length);
	TRACE("\tdescriptor_type:.....0x%02x\n", descriptor->descriptor_type);
	TRACE("\tnum_ports:...........%d\n", descriptor->num_ports);
	TRACE("\tcharacteristics:.....0x%04x\n", descriptor->characteristics);
	TRACE("\tpower_on_to_power_g:.%d\n", descriptor->power_on_to_power_good);
	TRACE("\tmax_power:...........%d\n", descriptor->max_power);
	if (speed >= USB_SPEED_SUPERSPEED) {
		TRACE("\tdelay:...............%d\n", hubSsDescriptor.delay);
		TRACE("\tdecode_latency:......0x%04x\n", hubSsDescriptor.decode_latency);
		TRACE("\tdevice_removeable:...0x%02x\n", hubSsDescriptor.device_removeable);
	} else {
		TRACE("\tpower_control_mask:..0x%02x\n", hubDescriptor.power_control_mask);
		TRACE("\tdevice_removeable:...0x%02x\n", hubDescriptor.device_removeable);
	}
	usb_interface_list *list = Configuration()->interface;
	Object *object = GetStack()->GetObject(list->active->endpoint[0].handle);
	if (object != NULL && (object->Type() & USB_OBJECT_INTERRUPT_PIPE) != 0) {
		fInterruptPipe = (InterruptPipe *)object;
		fInterruptPipe->QueueInterrupt(fInterruptStatus,
			sizeof(fInterruptStatus), InterruptCallback, this);
	} else {
		TRACE_ALWAYS("no interrupt pipe found\n");
	}
	if (object != NULL)
		object->ReleaseReference();

	// Wait some time before powering up the ports
	if (depth > 0)
		snooze(USB_DELAY_HUB_POWER_UP);

	// Enable port power on all ports
	for (int32 i = 0; i < fPortCount; i++) {
		status_t status = DefaultPipe()->SendRequest(USB_REQTYPE_CLASS | USB_REQTYPE_OTHER_OUT,
			USB_REQUEST_SET_FEATURE, PORT_POWER, i + 1, 0, NULL, 0, NULL);

		if (status < B_OK)
			TRACE_ERROR("power up failed on port %" B_PRId32 "\n", i);
	}

	// Wait for power to stabilize
	snooze(fPowerOnToPowerGood * 2000);

	fInitOK = true;
	TRACE("initialised ok\n");
}


Hub::~Hub()
{
	delete fInterruptPipe;
}


status_t
Hub::Changed(change_item **changeList, bool added)
{
	status_t result = Device::Changed(changeList, added);
	if (added || result < B_OK)
		return result;

	for (int32 i = 0; i < fPortCount; i++) {
		if (fChildren[i] == NULL)
			continue;

		fChildren[i]->Changed(changeList, false);
		fChildren[i] = NULL;
	}

	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-License-Identifier: MIT
uint8
Hub::PortOf(const Device* child) const
{
	for (uint8 i = 0; i < fPortCount; i++) {
		if (fChildren[i] == child)
			return i + 1;
	}
	return 0;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	The speed of the device on a port, from the last port status read. (Was
	part of Explore() in Haiku.)
*/
usb_speed
Hub::_PortSpeed(uint8 index) const
{
	usb_speed speed;

	// PORT_STATUS_LOW_SPEED and PORT_STATUS_SS_POWER are the same, but
	// PORT_STATUS_POWER will not be set for SS devices, hence this somewhat
	// convoluted logic.
	const uint16 status = fPortStatus[index].status;
	if ((status & PORT_STATUS_POWER) != 0) {
		if ((status & PORT_STATUS_HIGH_SPEED) != 0)
			speed = USB_SPEED_HIGHSPEED;
		else if ((status & PORT_STATUS_LOW_SPEED) != 0)
			speed = USB_SPEED_LOWSPEED;
		else
			speed = USB_SPEED_FULLSPEED;
	} else {
		// This must be a SuperSpeed device, which will simply inherit our
		// speed.
		speed = Speed();
	}
	return speed > Speed() ? Speed() : speed;
}


void
Hub::_ClearConnectionChange(uint8 index)
{
	DefaultPipe()->SendRequest(USB_REQTYPE_CLASS | USB_REQTYPE_OTHER_OUT,
		USB_REQUEST_CLEAR_FEATURE, C_PORT_CONNECTION, index + 1, 0, NULL, 0,
		NULL);
}


/*!	A hub that was reset has its ports without power. This is what the
	constructor does with a new one.
*/
status_t
Hub::ResumePorts()
{
	if (Speed() >= USB_SPEED_SUPERSPEED && Depth() > 0) {
		status_t status = DefaultPipe()->SendRequest(
			USB_REQTYPE_DEVICE_OUT | USB_REQTYPE_CLASS,
			USB_REQUEST_SET_HUB_DEPTH, Depth() - 1, 0, 0, NULL, 0, NULL);
		if (status != B_OK)
			return status;
	}

	snooze(USB_DELAY_HUB_POWER_UP);
	for (int32 i = 0; i < fPortCount; i++) {
		status_t status = DefaultPipe()->SendRequest(
			USB_REQTYPE_CLASS | USB_REQTYPE_OTHER_OUT, USB_REQUEST_SET_FEATURE,
			PORT_POWER, i + 1, 0, NULL, 0, NULL);
		if (status != B_OK)
			return status;
	}
	snooze(fPowerOnToPowerGood * 2000);
	return B_OK;
}


/*!	Waits until \a child is connected again and resets its port, so that it
	listens to the address it gets next. That there is a device again says
	nothing about which one; the caller compares it.
*/
status_t
Hub::ResumePort(const Device* child, bigtime_t connectUntil)
{
	uint8 port = PortOf(child);
	if (port == 0)
		return B_ENTRY_NOT_FOUND;
	const uint8 index = port - 1;

	while (true) {
		status_t status = UpdatePortStatus(index);
		if (status != B_OK)
			return status;
		if ((fPortStatus[index].status & PORT_STATUS_CONNECTION) != 0)
			break;
		if (system_time() >= connectUntil)
			return B_DEV_NOT_READY;
		snooze(50000);
	}

	status_t status = _DebouncePort(index);
	if (status == B_OK)
		status = ResetPort(index);
	if (status == B_OK)
		status = UpdatePortStatus(index);
	if (status != B_OK)
		return status;
	if ((fPortStatus[index].status & PORT_STATUS_CONNECTION) == 0
		|| (fPortStatus[index].status & PORT_STATUS_ENABLE) == 0
		|| _PortSpeed(index) != child->Speed()) {
		return B_DEV_NOT_READY;
	}

	// A change that is left would make Explore() take the device for a new
	// one.
	_ClearConnectionChange(index);
	return B_OK;
}
// SPDX-SnippetEnd


status_t
Hub::UpdatePortStatus(uint8 index)
{
	// get the current port status
	size_t actualLength = 0;
	status_t result = DefaultPipe()->SendRequest(USB_REQTYPE_CLASS | USB_REQTYPE_OTHER_IN,
		USB_REQUEST_GET_STATUS, 0, index + 1, sizeof(usb_port_status),
		(void *)&fPortStatus[index], sizeof(usb_port_status), &actualLength);

	if (result < B_OK || actualLength < sizeof(usb_port_status)) {
		TRACE_ERROR("error updating port status\n");
		return B_ERROR;
	}

	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
status_t
Hub::ResetPort(uint8 index)
{
	// A hub may disable a port again right after its reset (the enable
	// change set; seen with a low speed keyboard behind a Genesys hub). Such
	// a port gets another reset, like in Linux' hub_port_reset(), and a port
	// that stays disabled is not addressed: a VL805 (Raspberry Pi 4) that ran
	// an Address Device for a device behind a disabled port fails every later
	// one for a low or full speed device with a Context State error, until
	// the next boot. The root hubs of the older controllers are left out: an
	// EHCI port stays disabled after the reset of a full speed device on
	// purpose, as that one goes to a companion controller. An xHCI root port
	// has no such excuse. One that is still disabled after its reset has a
	// device that did not come up: typically a high speed one whose
	// handshake the port does not see through (cable, connector), which the
	// controller reports as gone at the end of the reset and as back at full
	// speed a moment later. Addressing it then only fails ("unable to set
	// address"), every time.
	// R5: only the first setup attempt of a connection gets the extra
	// resets. A port that failed already is in Explore()'s own retry and
	// power cycle rounds, which would otherwise multiply them, and a dead
	// port could hold up exploring the hub for seconds.
	static const int32 kResetTries = 5;
	const int32 tries = fFailedAttempts[index] == 0
		&& fPowerCycleAttempts[index] == 0 ? kResetTries : 1;
	const bool rootHub = GetBusManager()->GetRootHub() == this;
	const bool checked = !rootHub
		|| strcmp(GetBusManager()->TypeName(), "xhci") == 0;
	status_t result = B_ERROR;
	for (int32 try_ = 0; try_ < tries; try_++) {
		result = _ResetPortOnce(index);
		if (result != B_OK || !checked)
			return result;

		result = UpdatePortStatus(index);
		if (result != B_OK)
			return result;

		if ((fPortStatus[index].status & PORT_STATUS_CONNECTION) == 0
			|| (fPortStatus[index].status & PORT_STATUS_ENABLE) != 0)
			return B_OK;

		TRACE("port %d: not enabled after the reset (%#x, %#x), resetting it "
			"again\n", index, fPortStatus[index].status,
			fPortStatus[index].change);
		if ((fPortStatus[index].change & PORT_STATUS_ENABLE) != 0) {
			DefaultPipe()->SendRequest(USB_REQTYPE_CLASS
				| USB_REQTYPE_OTHER_OUT, USB_REQUEST_CLEAR_FEATURE,
				C_PORT_ENABLE, index + 1, 0, NULL, 0, NULL);
		}
		snooze(USB_DELAY_PORT_RESET_LONG);
	}

	if (rootHub) {
		// what Linux says "Cannot enable. Maybe the USB cable is bad?" about
		TRACE_ALWAYS("port %d: the device does not come up after a reset "
			"(%" B_PRId32 " tries); the cable or the port may not carry its "
			"speed\n", index, tries);
	} else {
		TRACE_ERROR("port %d stays disabled after %" B_PRId32 " resets\n",
			index, tries);
	}
	return B_DEV_NOT_READY;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-License-Identifier: MIT
status_t
Hub::_ResetPortOnce(uint8 index)
// SPDX-SnippetEnd
{
	status_t result = DefaultPipe()->SendRequest(USB_REQTYPE_CLASS | USB_REQTYPE_OTHER_OUT,
		USB_REQUEST_SET_FEATURE, PORT_RESET, index + 1, 0, NULL, 0, NULL);

	if (result < B_OK)
		return result;

	for (int32 i = 0; i < 10; i++) {
		snooze(USB_DELAY_PORT_RESET);

		result = UpdatePortStatus(index);
		if (result < B_OK)
			return result;

		if ((fPortStatus[index].change & PORT_STATUS_RESET) != 0
			|| (fPortStatus[index].status & PORT_STATUS_RESET) == 0) {
			// reset is done
			break;
		}
	}

	if ((fPortStatus[index].change & PORT_STATUS_RESET) == 0
			&& (fPortStatus[index].status & PORT_STATUS_RESET) != 0) {
		TRACE_ERROR("port %d won't reset (%#x, %#x)\n", index,
			fPortStatus[index].change, fPortStatus[index].status);
		return B_ERROR;
	}

	// clear the reset change
	result = DefaultPipe()->SendRequest(USB_REQTYPE_CLASS | USB_REQTYPE_OTHER_OUT,
		USB_REQUEST_CLEAR_FEATURE, C_PORT_RESET, index + 1, 0, NULL, 0, NULL);
	if (result < B_OK)
		return result;

	// wait for reset recovery
	snooze(USB_DELAY_PORT_RESET_RECOVERY);
	TRACE("port %d was reset successfully\n", index);
	return B_OK;
}


status_t
Hub::DisablePort(uint8 index)
{
	return DefaultPipe()->SendRequest(USB_REQTYPE_CLASS
		| USB_REQTYPE_OTHER_OUT, USB_REQUEST_CLEAR_FEATURE, PORT_ENABLE,
		index + 1, 0, NULL, 0, NULL);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 rainygirl
// SPDX-License-Identifier: MIT
status_t
Hub::PowerCyclePort(uint8 index)
{
// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A power-off and power-on is the closest a driver can get to
	// unplugging the device. Only where the hub switches power per port.
	// Bits 0-1 of the characteristics are the switching mode, and any
	// value other than 01b means the ports are ganged or not switchable.
	// Clearing PORT_POWER on a ganged hub takes down every port in the
	// gang, which on a root hub is the whole controller. Every root hub
	// reports characteristics 0x0000, so a device on a root port gets the
	// retry cap and the cooldown, and this step only runs on an external
	// hub that switches power per port. The refusal is a property of the
	// hub, so it is not printed on every failed round.
	if ((fHubCharacteristics & 0x3) != 0x1) {
	// SPDX-SnippetEnd
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 rainygirl
		// SPDX-License-Identifier: MIT
		TRACE("hub does not switch port power individually "
			"(characteristics 0x%04x); not power cycling port %u\n",
		// SPDX-SnippetEnd
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			fHubCharacteristics, index);
			// SPDX-SnippetEnd
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 rainygirl
		// SPDX-License-Identifier: MIT
		return B_NOT_SUPPORTED;
	}

	status_t status = DefaultPipe()->SendRequest(USB_REQTYPE_CLASS
		| USB_REQTYPE_OTHER_OUT, USB_REQUEST_CLEAR_FEATURE, PORT_POWER,
		index + 1, 0, NULL, 0, NULL);
	if (status != B_OK)
		return status;

	snooze(100000);

	status = DefaultPipe()->SendRequest(USB_REQTYPE_CLASS
		| USB_REQTYPE_OTHER_OUT, USB_REQUEST_SET_FEATURE, PORT_POWER,
		index + 1, 0, NULL, 0, NULL);
	if (status != B_OK)
		return status;

	snooze(USB_DELAY_HUB_POWER_UP);
	return B_OK;
}
		// SPDX-SnippetEnd



void
Hub::Explore(change_item **changeList)
{
	for (int32 i = 0; i < fPortCount; i++) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 rainygirl
		// SPDX-License-Identifier: MIT
		if (kBoundedPortRetries && fIgnoredUntil[i] != 0) {
		// SPDX-SnippetEnd
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// Read the status even while the port is ignored. Skipping the
			// read would leave a port written off for the boot unable to
			// notice that the device was unplugged. Reading does not clear
			// the change bits.
			// SPDX-SnippetEnd
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 rainygirl
			// SPDX-License-Identifier: MIT
			if (UpdatePortStatus(i) < B_OK)
				continue;

			if ((fPortStatus[i].status & PORT_STATUS_CONNECTION) == 0) {
				fIgnoredUntil[i] = 0;
				fFailedAttempts[i] = 0;
				fPowerCycleAttempts[i] = 0;
				fRearmCount[i] = 0;
			} else if (fIgnoredUntil[i] == B_INFINITE_TIMEOUT
					|| system_time() < fIgnoredUntil[i]) {
				continue;
			} else if ((fPortStatus[i].change & PORT_STATUS_CONNECTION) == 0) {
				continue;
			} else {
				fRearmCount[i]++;
				fIgnoredUntil[i] = 0;
				fFailedAttempts[i] = 0;
				fPowerCycleAttempts[i] = 0;
				TRACE_ALWAYS("port %" B_PRId32 ": new connection event after "
					"cooldown, giving the port another chance (%u of %u)\n",
					i, fRearmCount[i], kMaxPortRearms);
			}
		}
			// SPDX-SnippetEnd

		status_t result = UpdatePortStatus(i);
		if (result < B_OK)
			continue;

#ifdef TRACE_USB
		if (fPortStatus[i].change) {
			TRACE("port %" B_PRId32 ": status: 0x%04x; change: 0x%04x\n", i,
				fPortStatus[i].status, fPortStatus[i].change);
			TRACE("device at port %" B_PRId32 ": %p (%" B_PRId32 ")\n", i,
				fChildren[i], fChildren[i] != NULL
					? fChildren[i]->USBID() : 0);
		}
#endif

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// Its driver no longer knows what this is (usb_disk after a sleep). The
		// old device goes first. The next pass sees a connected port without a
		// device and sets it up: by then the controller has given up the old
		// slot, without which it does not address the new one.
		if (fChildren[i] != NULL && fChildren[i]->IsToAddAgain()) {
			TRACE_ALWAYS("port %" B_PRId32 ": adding the device again\n", i);
			fChildren[i]->Changed(changeList, false);
			fChildren[i] = NULL;
			continue;
		}
		// SPDX-SnippetEnd

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// A warm reset leaves the device without its address, so it is
		// enumerated again.
		// SPDX-SnippetEnd
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 jmgasper
		// SPDX-License-Identifier: MIT
		if ((fPortStatus[i].change & PORT_CHANGE_BH_PORT_RESET) != 0
			&& (fPortStatus[i].status & PORT_STATUS_CONNECTION) != 0
			&& fChildren[i] != NULL) {
			TRACE_ALWAYS("port %" B_PRId32 ": enumerating the device again "
				"after its warm reset\n", i);
			fChildren[i]->Changed(changeList, false);
			fChildren[i] = NULL;
		}
		// SPDX-SnippetEnd

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (fChildren[i] != NULL
			&& (fPortStatus[i].status & PORT_STATUS_CONNECTION) == 0) {
			// The device is gone. The change can have been cleared already, by
			// _DebouncePort() for a device that did not stay.
			fPortStatus[i].change |= PORT_STATUS_CONNECTION;
		}
		bool freshConnection = (fPortStatus[i].change & PORT_STATUS_CONNECTION)
			!= 0;
		// SPDX-SnippetEnd

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 rainygirl
		// SPDX-License-Identifier: MIT
		if (freshConnection
		// SPDX-SnippetEnd
				|| ((fPortStatus[i].status & PORT_STATUS_CONNECTION)
					&& fChildren[i] == NULL)) {
			// clear status change
			DefaultPipe()->SendRequest(USB_REQTYPE_CLASS | USB_REQTYPE_OTHER_OUT,
				USB_REQUEST_CLEAR_FEATURE, C_PORT_CONNECTION, i + 1,
				0, NULL, 0, NULL);

			if (fPortStatus[i].status & PORT_STATUS_CONNECTION) {
				// new device attached!
				TRACE_ALWAYS("port %" B_PRId32 ": new device connected\n", i);

				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
				// SPDX-License-Identifier: MIT
				// The old one is gone, also when the new one does not come up.
				if (fChildren[i] != NULL) {
					TRACE_ERROR("new device on a port that is already in "
						"use\n");
					fChildren[i]->Changed(changeList, false);
					fChildren[i] = NULL;
				}
				// SPDX-SnippetEnd

				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 jmgasper
				// SPDX-License-Identifier: MIT
				bool setupFailed = false;
				// SPDX-SnippetEnd
				int32 retry = 2;
				while (retry--) {
					// wait for stable device power
					result = _DebouncePort(i);
					if (result != B_OK) {
						TRACE_ERROR("debouncing port %" B_PRId32
							" failed: %s\n", i, strerror(result));
						break;
					}

					// reset the port, this will also enable it
					result = ResetPort(i);
					if (result < B_OK) {
						TRACE_ERROR("resetting port %" B_PRId32 " failed\n",
							i);
						break;
					}

					result = UpdatePortStatus(i);
					if (result < B_OK)
						break;

					if ((fPortStatus[i].status & PORT_STATUS_CONNECTION) == 0) {
						// device has vanished after reset, ignore
						TRACE("device disappeared on reset\n");
						break;
					}

					// SPDX-SnippetBegin
					// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
					// SPDX-License-Identifier: MIT
					usb_speed speed = _PortSpeed(i);
					// SPDX-SnippetEnd

					// either let the device inherit our addresses (if we are
					// already potentially using a transaction translator) or
					// set ourselves as the hub when we might become the
					// transaction translator for the device.
					int8 hubAddress = HubAddress();
					uint8 hubPort = HubPort();
					if (Speed() == USB_SPEED_HIGHSPEED || Speed() >= USB_SPEED_SUPERSPEED) {
						hubAddress = DeviceAddress();
						hubPort = i + 1;
					}

					// SPDX-SnippetBegin
					// SPDX-SnippetCopyrightText: 2026 jmgasper
					// SPDX-License-Identifier: MIT
					fEnumeratingPort = i + 1;
					// SPDX-SnippetEnd
					Device *newDevice = GetBusManager()->AllocateDevice(this,
						hubAddress, hubPort, speed);
					// SPDX-SnippetBegin
					// SPDX-SnippetCopyrightText: 2026 jmgasper
					// SPDX-License-Identifier: MIT
					fEnumeratingPort = 0;
					// SPDX-SnippetEnd

					if (newDevice) {
						newDevice->Changed(changeList, true);
						fChildren[i] = newDevice;
						// SPDX-SnippetBegin
						// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
						// SPDX-License-Identifier: MIT
						// A device that comes up prints nothing else; this
						// tells a set-up device from a silent failure, and
						// when it happened (#5274).
						const usb_device_descriptor* descriptor
							= newDevice->DeviceDescriptor();
						TRACE_ALWAYS("port %" B_PRId32 ": device %04x:%04x, "
							"class %02x, speed %d, address %d, at %"
							B_PRIdBIGTIME " us\n", i,
							descriptor->vendor_id, descriptor->product_id,
							descriptor->device_class, (int)speed,
							newDevice->DeviceAddress(), system_time());
						// SPDX-SnippetEnd
						// SPDX-SnippetBegin
						// SPDX-SnippetCopyrightText: 2026 jmgasper
						// SPDX-License-Identifier: MIT
						fPlatformResets[i] = 0;
						// SPDX-SnippetEnd
						// SPDX-SnippetBegin
						// SPDX-SnippetCopyrightText: 2026 rainygirl
						// SPDX-License-Identifier: MIT
						fFailedAttempts[i] = 0;
						fPowerCycleAttempts[i] = 0;
						// SPDX-SnippetEnd
						// SPDX-SnippetBegin
						// SPDX-SnippetCopyrightText: 2026 jmgasper
						// SPDX-License-Identifier: MIT
						setupFailed = false;
						// SPDX-SnippetEnd
						break;
					} else {
						// the device failed to setup correctly, disable the
						// port so that the device doesn't get in the way of
						// future addressing.
						DisablePort(i);
						// SPDX-SnippetBegin
						// SPDX-SnippetCopyrightText: 2026 jmgasper
						// SPDX-License-Identifier: MIT
						setupFailed = true;
					}
				}
						// SPDX-SnippetEnd

				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
				// SPDX-License-Identifier: MIT
				// An internal device that does not even take an address may
				// have a reset line the platform can pulse. Out of reset, it
				// connects again and is enumerated then.
				// SPDX-SnippetEnd
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 jmgasper
				// SPDX-License-Identifier: MIT
				if (setupFailed && GetBusManager()->GetRootHub() == this
					&& fPlatformResets[i] < kMaxPlatformResets) {
					fPlatformResets[i]++;
					GetBusManager()->PlatformResetPort(i);
				}
				// SPDX-SnippetEnd

				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 rainygirl
				// SPDX-License-Identifier: MIT
				if (kBoundedPortRetries && fChildren[i] == NULL
						&& fFailedAttempts[i] < kMaxPortFailedAttempts) {
					fFailedAttempts[i]++;
					if (fFailedAttempts[i] >= kMaxPortFailedAttempts) {
						if (fPowerCycleAttempts[i] < kMaxPortPowerCycleAttempts
								&& PowerCyclePort(i) == B_OK) {
							fPowerCycleAttempts[i]++;
							fFailedAttempts[i] = 0;
							TRACE_ALWAYS("port %" B_PRId32 ": repeated setup "
								"failures, power-cycled the port (attempt "
								"%u), retrying\n", i,
								fPowerCycleAttempts[i]);
						} else if (fRearmCount[i] < kMaxPortRearms) {
							fIgnoredUntil[i] = system_time()
								+ kPortIgnoreCooldown;
							TRACE_ALWAYS("port %" B_PRId32 ": giving up "
								"after repeated setup failures, ignoring "
								"until a new connection event after "
								"cooldown\n", i);
						} else {
							fIgnoredUntil[i] = B_INFINITE_TIMEOUT;
							TRACE_ALWAYS("port %" B_PRId32 ": giving up after "
								"repeated setup failures, ignoring for the "
								"rest of this boot\n", i);
						}
				// SPDX-SnippetEnd
					}
				}
			} else {
				// Device removed...
				TRACE_ALWAYS("port %" B_PRId32 ": device removed\n", i);
				if (fChildren[i] != NULL) {
					TRACE("removing device %p\n", fChildren[i]);
					fChildren[i]->Changed(changeList, false);
					fChildren[i] = NULL;
				}

				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
				// SPDX-License-Identifier: MIT
				// A clean disconnect, with nothing left connected, starts
				// the counters over. A bounce that reconnects in the same
				// pass does not.
				// SPDX-SnippetEnd
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 rainygirl
				// SPDX-License-Identifier: MIT
				fFailedAttempts[i] = 0;
				fPowerCycleAttempts[i] = 0;
				fRearmCount[i] = 0;
				// SPDX-SnippetEnd
			}
		}

		// other port changes we do not really handle, report and clear them
		if (fPortStatus[i].change & PORT_STATUS_ENABLE) {
			TRACE_ALWAYS("port %" B_PRId32 " %sabled\n", i,
				(fPortStatus[i].status & PORT_STATUS_ENABLE) ? "en" : "dis");
			DefaultPipe()->SendRequest(USB_REQTYPE_CLASS | USB_REQTYPE_OTHER_OUT,
				USB_REQUEST_CLEAR_FEATURE, C_PORT_ENABLE, i + 1,
				0, NULL, 0, NULL);
		}

		if (fPortStatus[i].change & PORT_STATUS_SUSPEND) {
			TRACE_ALWAYS("port %" B_PRId32 " is %ssuspended\n", i,
				(fPortStatus[i].status & PORT_STATUS_SUSPEND) ? "" : "not ");
			DefaultPipe()->SendRequest(USB_REQTYPE_CLASS | USB_REQTYPE_OTHER_OUT,
				USB_REQUEST_CLEAR_FEATURE, C_PORT_SUSPEND, i + 1,
				0, NULL, 0, NULL);
		}

		if (fPortStatus[i].change & PORT_STATUS_OVER_CURRENT) {
			TRACE_ALWAYS("port %" B_PRId32 " is %sin an over current state\n",
				i, (fPortStatus[i].status & PORT_STATUS_OVER_CURRENT) ? "" : "not ");
			DefaultPipe()->SendRequest(USB_REQTYPE_CLASS | USB_REQTYPE_OTHER_OUT,
				USB_REQUEST_CLEAR_FEATURE, C_PORT_OVER_CURRENT, i + 1,
				0, NULL, 0, NULL);

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 jmgasper
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// At an over-current a hub switches the port's power off (all of
			// them with ganged power switching, like the VIA hub of a
			// Raspberry Pi 4), an xHCI root port clears PP. The port stays
			// dead until software powers it again, and what was on it lost
			// its address. Once the over-current is gone, power the port
			// again after a pause, like Linux' port_event() does; what comes
			// back is enumerated as a new device.
			if ((fPortStatus[i].status & PORT_STATUS_OVER_CURRENT) == 0
				&& (fPortStatus[i].status
					& (PORT_STATUS_POWER | PORT_STATUS_SS_POWER)) == 0) {
				if (fChildren[i] != NULL) {
					TRACE_ALWAYS("port %" B_PRId32 ": the device lost its "
						"power\n", i);
					fChildren[i]->Changed(changeList, false);
					fChildren[i] = NULL;
				}
				// what comes back is a new connection, as after a removal
				fFailedAttempts[i] = 0;
				fPowerCycleAttempts[i] = 0;
				fRearmCount[i] = 0;
				snooze(100000);
				status_t status = DefaultPipe()->SendRequest(
					USB_REQTYPE_CLASS | USB_REQTYPE_OTHER_OUT,
					USB_REQUEST_SET_FEATURE, PORT_POWER, i + 1, 0, NULL, 0,
					NULL);
				snooze(fPowerOnToPowerGood * 2000);
				TRACE_ALWAYS("port %" B_PRId32 ": powered again after the "
					"over-current: %s\n", i, strerror(status));
			}
			// SPDX-SnippetEnd
		}

		if (fPortStatus[i].change & PORT_STATUS_RESET) {
			TRACE_ALWAYS("port %" B_PRId32 " was reset\n", i);
			DefaultPipe()->SendRequest(USB_REQTYPE_CLASS | USB_REQTYPE_OTHER_OUT,
				USB_REQUEST_CLEAR_FEATURE, C_PORT_RESET, i + 1,
				0, NULL, 0, NULL);
		}

		if (fPortStatus[i].change & PORT_CHANGE_LINK_STATE) {
			TRACE_ALWAYS("port %" B_PRId32 " link state changed\n", i);
			DefaultPipe()->SendRequest(USB_REQTYPE_CLASS | USB_REQTYPE_OTHER_OUT,
				USB_REQUEST_CLEAR_FEATURE, C_PORT_LINK_STATE, i + 1,
				0, NULL, 0, NULL);
		}

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// A SuperSpeed link in SS.Inactive or Compliance recovers only by a
		// warm reset. Three tries, two seconds apart. A port whose lanes all
		// carry DisplayPort stays inactive.
		// SPDX-SnippetEnd
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 jmgasper
		// SPDX-License-Identifier: MIT
		uint16 linkState = fPortStatus[i].status & (0xf << 5);
		bool stuck = linkState == (0x6 << 5) || linkState == (0xa << 5);
		if (!stuck)
			fWarmResets[i] = 0;
		if ((fPortStatus[i].status & PORT_STATUS_SS_POWER) != 0 && stuck
			&& fWarmResets[i] < 3 && system_time() >= fNextWarmReset[i]) {
			fWarmResets[i]++;
			fNextWarmReset[i] = system_time() + 2000000;
			TRACE_ALWAYS("port %" B_PRId32 ": SuperSpeed link %s, warm reset\n",
				i, linkState == (0x6 << 5) ? "inactive" : "in compliance mode");
			DefaultPipe()->SendRequest(USB_REQTYPE_CLASS | USB_REQTYPE_OTHER_OUT,
				USB_REQUEST_SET_FEATURE, PORT_BH_PORT_RESET, i + 1, 0, NULL, 0,
				NULL);
		}
		// SPDX-SnippetEnd

		if (fPortStatus[i].change & PORT_CHANGE_BH_PORT_RESET) {
			TRACE_ALWAYS("port %" B_PRId32 " was warm reset\n", i);
			DefaultPipe()->SendRequest(USB_REQTYPE_CLASS | USB_REQTYPE_OTHER_OUT,
				USB_REQUEST_CLEAR_FEATURE, C_PORT_BH_PORT_RESET, i + 1,
				0, NULL, 0, NULL);
		}

	}

	// explore down the tree if we have hubs connected
	for (int32 i = 0; i < fPortCount; i++) {
		if (!fChildren[i] || (fChildren[i]->Type() & USB_OBJECT_HUB) == 0)
			continue;

		((Hub *)fChildren[i])->Explore(changeList);
	}
}


void
Hub::InterruptCallback(void *cookie, status_t status, void *data,
	size_t actualLength)
{
	TRACE_STATIC((Hub *)cookie, "interrupt callback!\n");
}


status_t
Hub::GetDescriptor(uint8 descriptorType, uint8 index, uint16 languageID,
	void *data, size_t dataLength, size_t *actualLength)
{
	if (descriptorType != USB_DESCRIPTOR_HUB_SS && descriptorType != USB_DESCRIPTOR_HUB) {
		return Device::GetDescriptor(descriptorType, index, languageID, data, dataLength,
			actualLength);
	}

	return DefaultPipe()->SendRequest(
		USB_REQTYPE_DEVICE_IN | USB_REQTYPE_CLASS,			// type
		USB_REQUEST_GET_DESCRIPTOR,							// request
		(descriptorType << 8) | index,						// value
		languageID,											// index
		dataLength,											// length
		data,												// buffer
		dataLength,											// buffer length
		actualLength);										// actual length
}


status_t
Hub::ReportDevice(usb_support_descriptor *supportDescriptors,
	uint32 supportDescriptorCount, const usb_notify_hooks *hooks,
	usb_driver_cookie **cookies, bool added, bool recursive)
{
	status_t result = B_UNSUPPORTED;

	if (added) {
		// Report hub before children when adding devices
		TRACE("reporting hub before children\n");
		result = Device::ReportDevice(supportDescriptors,
			supportDescriptorCount, hooks, cookies, added, recursive);
	}

	for (int32 i = 0; recursive && i < fPortCount; i++) {
		if (!fChildren[i])
			continue;

		if (fChildren[i]->ReportDevice(supportDescriptors,
				supportDescriptorCount, hooks, cookies, added, true) == B_OK)
			result = B_OK;
	}

	if (!added) {
		// Report hub after children when removing devices
		TRACE("reporting hub after children\n");
		if (Device::ReportDevice(supportDescriptors, supportDescriptorCount,
				hooks, cookies, added, recursive) == B_OK)
			result = B_OK;
	}

	return result;
}


status_t
Hub::BuildDeviceName(char *string, uint32 *index, size_t bufferSize,
	Device *device)
{
	status_t result = Device::BuildDeviceName(string, index, bufferSize, device);
	if (result < B_OK) {
		// recursion to parent failed, we're at the root(hub)
		if (*index < bufferSize) {
			int32 managerIndex = GetStack()->IndexOfBusManager(GetBusManager());
			size_t totalBytes = snprintf(string + *index, bufferSize - *index,
				"%" B_PRId32, managerIndex);
			*index += std::min(totalBytes, (size_t)(bufferSize - *index - 1));
		}
	}

	if (!device) {
		// no device was specified - report the hub
		if (*index < bufferSize) {
			size_t totalBytes = snprintf(string + *index, bufferSize - *index,
				"/hub");
			*index += std::min(totalBytes, (size_t)(bufferSize - *index - 1));
		}
	} else {
		// find out where the requested device sitts
		for (int32 i = 0; i < fPortCount; i++) {
			if (fChildren[i] == device) {
				if (*index < bufferSize) {
					size_t totalBytes = snprintf(string + *index,
						bufferSize - *index, "/%" B_PRId32, i);
					*index += std::min(totalBytes,
						(size_t)(bufferSize - *index - 1));
				}
				break;
			}
		}
	}

	return B_OK;
}


status_t
Hub::_DebouncePort(uint8 index)
{
	uint32 timeout = 0;
	uint32 stableTime = 0;
	while (timeout < USB_DEBOUNCE_TIMEOUT) {
		snooze(USB_DEBOUNCE_CHECK_INTERVAL);
		timeout += USB_DEBOUNCE_CHECK_INTERVAL;

		status_t result = UpdatePortStatus(index);
		if (result != B_OK)
			return result;

		if ((fPortStatus[index].change & PORT_STATUS_CONNECTION) == 0) {
			stableTime += USB_DEBOUNCE_CHECK_INTERVAL;
			if (stableTime >= USB_DEBOUNCE_STABLE_TIME)
				return B_OK;
			continue;
		}

		// clear the connection change and reset stable time
		result = DefaultPipe()->SendRequest(USB_REQTYPE_CLASS
			| USB_REQTYPE_OTHER_OUT, USB_REQUEST_CLEAR_FEATURE,
			C_PORT_CONNECTION, index + 1, 0, NULL, 0, NULL);
		if (result != B_OK)
			return result;

		TRACE("got connection change during debounce, resetting stable time\n");
		stableTime = 0;
	}

	return B_TIMED_OUT;
}
