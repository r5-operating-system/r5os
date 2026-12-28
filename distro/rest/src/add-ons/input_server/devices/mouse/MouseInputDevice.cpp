/*
 * Copyright 2004-2025, Haiku.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Stefano Ceccherini (stefano.ceccherini@gmail.com)
 *		Jérôme Duval
 *		Axel Dörfler, axeld@pinc-software.de
 *		Clemens Zeidler, haiku@clemens-zeidler.de
 *		Stephan Aßmus, superstippi@gmx.de
 *		Samuel Rodríguez Pérez, samuelrp84@gmail.com
 */


#include "MouseInputDevice.h"

#include <errno.h>
#include <new>
#include <stdio.h>
#include <stdlib.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <syslog.h>
// SPDX-SnippetEnd
#include <unistd.h>

#include <Autolock.h>
#include <Debug.h>
#include <Directory.h>
#include <Entry.h>
#include <File.h>
#include <FindDirectory.h>
#include <NodeMonitor.h>
#include <Path.h>
#include <String.h>
#include <View.h>

#include <kb_mouse_settings.h>
#include <keyboard_mouse_driver.h>
#include <touchpad_settings.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <InputServerTypes.h>
// SPDX-SnippetEnd

#include "movement_maker.h"


#undef TRACE
//#define TRACE_MOUSE_DEVICE
#ifdef TRACE_MOUSE_DEVICE

#include <private/shared/FunctionTracer.h>

	static int32 sFunctionDepth = -1;
#	define CALLED(x...)	FunctionTracer _ft(debug_printf, this, \
								__PRETTY_FUNCTION__, sFunctionDepth)
#	define TRACE(x...)	do { BString _to; \
							_to.Append(' ', (sFunctionDepth + 1) * 2); \
							debug_printf("%p -> %s", this, _to.String()); \
							debug_printf(x); } while (0)
#	define LOG_EVENT(text...) do {} while (0)
#	define LOG_ERROR(text...) TRACE(text)
#else
#	define TRACE(x...) do {} while (0)
#	define CALLED(x...) TRACE(x)
#	define LOG_ERROR(x...) debug_printf(x)
#	define LOG_EVENT(x...) TRACE(x)
#endif


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// input_server's (InputServer.cpp, #5195): the touchpad settings of the
// person on screen, else uid 0's. input_server runs as uid 0, so its own
// settings folder is not the person's.
extern "C" status_t _r5_input_server_touchpad_settings(BMessage* settings);
// libbe's (input_globals.h, a private header this add-on does not use):
// the wheel settings come from input_server like Haiku's other values.
status_t _control_input_server_(BMessage* command, BMessage* reply);
// SPDX-SnippetEnd


const static uint32 kMouseThreadPriority = B_FIRST_REAL_TIME_PRIORITY + 4;
const static char* kMouseDevicesDirectory = "/dev/input/mouse";
const static char* kTouchpadDevicesDirectory = "/dev/input/touchpad";


class MouseDevice {
public:
								MouseDevice(MouseInputDevice& target,
									const char* path);
								~MouseDevice();

			status_t			Start();
			void				Stop();

			status_t			UpdateSettings();
			status_t			UpdateTouchpadSettings(const BMessage* message);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			bool				IsTouchpad() const;
// SPDX-SnippetEnd

			const char*			Path() const { return fPath.String(); }
			input_device_ref*	DeviceRef() { return &fDeviceRef; }

private:
			char*				_BuildShortName() const;

	static	status_t			_ControlThreadEntry(void* arg);
			void				_ControlThread();
			void				_ControlThreadCleanup();
			void				_UpdateSettings();

			status_t			_GetTouchpadSettingsPath(BPath& path);
			status_t			_UpdateTouchpadSettings(BMessage* message);

			BMessage*			_BuildMouseMessage(uint32 what,
									uint64 when, uint32 buttons,
									int32 deltaX, int32 deltaY) const;
			void				_ComputeAcceleration(
									const mouse_movement& movements,
									int32& deltaX, int32& deltaY,
									float& historyDeltaX,
									float& historyDeltaY) const;
			uint32				_RemapButtons(uint32 buttons) const;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			void				_ApplyWheelSettings(
									mouse_movement& movements);
// SPDX-SnippetEnd

private:
			MouseInputDevice&	fTarget;
			BString				fPath;
			int					fDevice;

			input_device_ref	fDeviceRef;
			mouse_settings		fSettings;
			bool				fDeviceRemapsButtons;

			thread_id			fThread;
	volatile bool				fActive;
	volatile bool				fUpdateSettings;

			bool				fIsTouchpad;
			TouchpadMovement	fTouchpadMovementMaker;
			BMessage*			fTouchpadSettingsMessage;
			BLocker				fTouchpadSettingsLock;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// The wheel (#5670): percent of a step and natural
			// scrolling, and what is left of a step between two events.
			int32				fWheelSpeed = kR5DefaultWheelSpeed;
			bool				fWheelReverse = kR5DefaultWheelReverse;
			float				fWheelRestX = 0.0f;
			float				fWheelRestY = 0.0f;
// SPDX-SnippetEnd
};


extern "C" BInputServerDevice*
instantiate_input_device()
{
	return new(std::nothrow) MouseInputDevice();
}


//	#pragma mark -


MouseDevice::MouseDevice(MouseInputDevice& target, const char* driverPath)
	:
	fTarget(target),
	fPath(driverPath),
	fDevice(-1),
	fDeviceRemapsButtons(false),
	fThread(-1),
	fActive(false),
	fUpdateSettings(false),
	fIsTouchpad(false),
	fTouchpadSettingsMessage(NULL),
	fTouchpadSettingsLock("Touchpad settings lock")
{
	CALLED();

	fDeviceRef.name = _BuildShortName();
	fDeviceRef.type = B_POINTING_DEVICE;
	fDeviceRef.cookie = this;

#ifdef HAIKU_TARGET_PLATFORM_HAIKU
	for (int i = 0; i < B_MAX_MOUSE_BUTTONS; i++)
		fSettings.map.button[i] = B_MOUSE_BUTTON(i + 1);
#endif
};


MouseDevice::~MouseDevice()
{
	CALLED();
	TRACE("delete\n");

	if (fActive)
		Stop();

	free(fDeviceRef.name);
	delete fTouchpadSettingsMessage;
}


status_t
MouseDevice::Start()
{
	CALLED();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	fDevice = open(fPath.String(), O_RDWR);
	if (fDevice < 0)
		return B_ERROR;
// SPDX-SnippetEnd

	char threadName[B_OS_NAME_LENGTH];
	snprintf(threadName, B_OS_NAME_LENGTH, "%s watcher", fDeviceRef.name);

	fThread = spawn_thread(_ControlThreadEntry, threadName,
		kMouseThreadPriority, (void*)this);

	status_t status;
	if (fThread < 0)
		status = fThread;
	else {
		fActive = true;
		status = resume_thread(fThread);
	}

	if (status < B_OK) {
		LOG_ERROR("%s: can't spawn/resume watching thread: %s\n",
			fDeviceRef.name, strerror(status));
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		if (fDevice >= 0) {
			close(fDevice);
			fDevice = -1;
		}
		fThread = -1;
// SPDX-SnippetEnd

		return status;
	}

	return B_OK;
}


void
MouseDevice::Stop()
{
	CALLED();

	fActive = false;
		// this will stop the thread as soon as it reads the next packet

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (fDevice >= 0) {
		close(fDevice);
		fDevice = -1;
	}

	if (fThread >= 0) {
		// unblock the thread, which might wait on a semaphore.
		suspend_thread(fThread);
		resume_thread(fThread);

		status_t dummy;
		wait_for_thread(fThread, &dummy);
		fThread = -1;
	}
// SPDX-SnippetEnd
}


status_t
MouseDevice::UpdateSettings()
{
	CALLED();

	if (fThread < 0)
		return B_ERROR;

	// trigger updating the settings in the control thread
	fUpdateSettings = true;

	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//! A touchpad driver publishes under /dev/input/touchpad and answers
//! MS_IS_TOUCHPAD; a touch screen is a tablet of another add-on (#5670).
bool
MouseDevice::IsTouchpad() const
{
	return fIsTouchpad || fPath.StartsWith(kTouchpadDevicesDirectory);
}
// SPDX-SnippetEnd


status_t
MouseDevice::UpdateTouchpadSettings(const BMessage* message)
{
	if (!fIsTouchpad)
		return B_BAD_TYPE;
	if (fThread < 0)
		return B_ERROR;

	BAutolock _(fTouchpadSettingsLock);

	// trigger updating the settings in the control thread
	fUpdateSettings = true;

	delete fTouchpadSettingsMessage;
	fTouchpadSettingsMessage = new BMessage(*message);
	if (fTouchpadSettingsMessage == NULL)
		return B_NO_MEMORY;

	return B_OK;
}


char*
MouseDevice::_BuildShortName() const
{
	// TODO It would be simpler and better to use B_GET_DEVICE_NAME, but...
	// - This is currently called before the device is open
	// - We need to implement that in our input drivers first
	BString string(fPath);
	BString deviceName;
	BString name;

	int32 slash = string.FindLast("/");
	string.CopyInto(deviceName, slash + 1, string.Length() - slash);
	// FIXME the device name may be more than just a number (for example
	// ibm_trackpoint_0)
	int32 index = atoi(deviceName.String()) + 1;

	int32 previousSlash = string.FindLast("/", slash);
	string.CopyInto(name, previousSlash + 1, slash - previousSlash - 1);

	if (name == "ps2")
		name = "PS/2";

	if (name.Length() <= 4)
		name.ToUpper();
	else
		name.Capitalize();

	// Check the whole string for "touchpad" because it's a different directory
	// FIXME use MS_IS_TOUCHPAD ioctl instead (or fIsTouchpad which caches its
	// result) but this can only be done after the control thread is running
	if (string.FindFirst("touchpad") >= 0) {
		name << " Touchpad ";
	} else if (deviceName.FindFirst("trackpoint") >= 0) {
		// That's always PS/2, so don't keep the bus name
		name = "Trackpoint ";
	} else {
		if (deviceName.FindFirst("intelli") >= 0)
			name.Prepend("Extended ");

		name << " Mouse ";
	}
	name << index;

	return strdup(name.String());
}


// #pragma mark - control thread


status_t
MouseDevice::_ControlThreadEntry(void* arg)
{
	MouseDevice* device = (MouseDevice*)arg;
	device->_ControlThread();
	return B_OK;
}


void
MouseDevice::_ControlThread()
{
	CALLED();

	if (fDevice < 0) {
		_ControlThreadCleanup();
		// TOAST!
		return;
	}

	// touchpad settings
	touchpad_specs touchpadSpecs;
	if (ioctl(fDevice, MS_IS_TOUCHPAD, &touchpadSpecs, sizeof(touchpadSpecs)) == B_OK) {
		TRACE("is touchpad %s\n", fPath.String());
		fIsTouchpad = true;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		// The settings input_server gave the touchpads last: those of the
		// person on screen (#5195). Missing fields keep the defaults.
		BMessage settingsMsg;
		if (_r5_input_server_touchpad_settings(&settingsMsg) == B_OK)
			_UpdateTouchpadSettings(&settingsMsg);
		else
			fTouchpadMovementMaker.SetSettings(kDefaultTouchpadSettings);
// SPDX-SnippetEnd

		fTouchpadMovementMaker.SetSpecs(touchpadSpecs);
	}

	_UpdateSettings();

	uint32 lastButtons = 0;
	float historyDeltaX = 0.0;
	float historyDeltaY = 0.0;

	// Middle-button scrolling for trackpoints: while the middle button is
	// held, moving the stick scrolls instead of moving the pointer. A press
	// and release without scrolling is still delivered as a middle click.
	const bool trackpointScroll = fPath.FindFirst("trackpoint") >= 0;
	static const int32 kScrollInertia = 10;
		// stick motion counts per wheel step
	bool middleHeld = false;
	bool middleScrolled = false;
	int32 scrollRestX = 0;
	int32 scrollRestY = 0;

	static const bigtime_t kTransferDelay = 1000000 / 125;
		// 125 transfers per second should be more than enough
#define USE_REGULAR_INTERVAL 1
#if USE_REGULAR_INTERVAL
	bigtime_t nextTransferTime = system_time() + kTransferDelay;
#endif

	// touchpads only
	touchpad_movement lastTouchpadMovement;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	int32 loggedGestures = 0;
	int32 gestureSteps = 0;
	// SPDX-SnippetEnd
	bigtime_t touchpadEventTimeout = B_INFINITE_TIMEOUT;

	while (fActive) {
		mouse_movement movements;
		scroll_movement scroll = { 0, 0, B_WHEEL_PHASE_NONE };

#if USE_REGULAR_INTERVAL
		snooze_until(nextTransferTime, B_SYSTEM_TIMEBASE);
		nextTransferTime += kTransferDelay;
#endif

		if (!fIsTouchpad) {
			if (ioctl(fDevice, MS_READ, &movements, sizeof(movements)) != B_OK) {
				if (errno == B_INTERRUPTED)
					continue;

				LOG_ERROR("Mouse device exiting, %s\n", strerror(errno));
				_ControlThreadCleanup();
				// TOAST!
				return;
			}
		} else {
			touchpad_read read;
			read.timeout = touchpadEventTimeout;

			status_t status = ioctl(fDevice, MS_READ_TOUCHPAD, &read, sizeof(read));
			if (status < 0)
				status = errno;
			if (status == B_TIMED_OUT || status == B_WOULD_BLOCK || status == B_BAD_DATA) {
				read.event = MS_READ_TOUCHPAD;
				read.u.touchpad = lastTouchpadMovement;
			} else if (status != B_OK && status != B_INTERRUPTED) {
				LOG_ERROR("Mouse (touchpad) device exiting, %s\n", strerror(errno));
				_ControlThreadCleanup();
				// TOAST!
				return;
			}

			if (read.event == MS_READ_TOUCHPAD) {
				status = fTouchpadMovementMaker.EventToMovement(&read.u.touchpad,
					&movements, touchpadEventTimeout, &scroll);
				if (status == B_OK)
					lastTouchpadMovement = read.u.touchpad;
			} else if (read.event == MS_READ) {
				movements = read.u.mouse;
				touchpadEventTimeout = -1;
			}

			if (status != B_OK)
				continue;
		}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#if USE_REGULAR_INTERVAL
		{
			bigtime_t now = system_time();
			if (nextTransferTime < now)
				nextTransferTime = now + kTransferDelay;
		}
#endif
// SPDX-SnippetEnd

		// take care of updating the settings first, if necessary
		if (fUpdateSettings) {
			fUpdateSettings = false;
			if (fIsTouchpad) {
				BAutolock _(fTouchpadSettingsLock);
				if (fTouchpadSettingsMessage != NULL) {
					_UpdateTouchpadSettings(fTouchpadSettingsMessage);
					delete fTouchpadSettingsMessage;
					fTouchpadSettingsMessage = NULL;
				}
			}
			_UpdateSettings();
		}

		bool suppressMotion = false;
		if (trackpointScroll) {
			if ((movements.buttons & B_TERTIARY_MOUSE_BUTTON) != 0) {
				movements.buttons &= ~B_TERTIARY_MOUSE_BUTTON;
				if (!middleHeld) {
					middleHeld = true;
					middleScrolled = false;
					scrollRestX = 0;
					scrollRestY = 0;
				}
				if (movements.xdelta != 0 || movements.ydelta != 0) {
					suppressMotion = true;
					scrollRestX += movements.xdelta;
					scrollRestY += movements.ydelta;
					// Pushing the stick up scrolls up (negative wheel delta)
					movements.wheel_xdelta += scrollRestX / kScrollInertia;
					movements.wheel_ydelta += -(scrollRestY / kScrollInertia);
					scrollRestX %= kScrollInertia;
					scrollRestY %= kScrollInertia;
					if (movements.wheel_xdelta != 0
						|| movements.wheel_ydelta != 0) {
						middleScrolled = true;
					}
				}
			} else if (middleHeld) {
				middleHeld = false;
				if (!middleScrolled) {
					BMessage* message = _BuildMouseMessage(B_MOUSE_DOWN,
						movements.timestamp,
						_RemapButtons(B_TERTIARY_MOUSE_BUTTON), 0, 0);
					if (message != NULL) {
						message->AddInt32("clicks", 1);
						fTarget.EnqueueMessage(message);
					}
					message = _BuildMouseMessage(B_MOUSE_UP,
						movements.timestamp, 0, 0, 0);
					if (message != NULL)
						fTarget.EnqueueMessage(message);
				}
			}
		}

		uint32 buttons = lastButtons ^ movements.buttons;

		uint32 remappedButtons = _RemapButtons(movements.buttons);
		int32 deltaX, deltaY;
		_ComputeAcceleration(movements, deltaX, deltaY, historyDeltaX,
			historyDeltaY);

		LOG_EVENT("%s: buttons: 0x%" B_PRIx32 ", x: %" B_PRId32 ", y: %" B_PRId32
			", clicks:%" B_PRId32 ", wheel_x:%" B_PRId32 ", wheel_y:%" B_PRId32 "\n",
			fDeviceRef.name, movements.buttons,
			movements.xdelta, movements.ydelta, movements.clicks,
			movements.wheel_xdelta, movements.wheel_ydelta);
		LOG_EVENT("%s: x: %" B_PRId32 ", y: %" B_PRId32 " (%.4f, %.4f)\n", fDeviceRef.name,
			deltaX, deltaY, historyDeltaX, historyDeltaY);

		// Send single messages for each event

		if (buttons != 0) {
			bool pressedButton = (buttons & movements.buttons) > 0;
			BMessage* message = _BuildMouseMessage(
				pressedButton ? B_MOUSE_DOWN : B_MOUSE_UP,
				movements.timestamp, remappedButtons, deltaX, deltaY);
			if (message != NULL) {
				if (pressedButton) {
					message->AddInt32("clicks", movements.clicks);
					LOG_EVENT("B_MOUSE_DOWN\n");
				} else
					LOG_EVENT("B_MOUSE_UP\n");

				fTarget.EnqueueMessage(message);
				lastButtons = movements.buttons;
			}
		}

		if (!suppressMotion && (movements.xdelta != 0 || movements.ydelta != 0)) {
			BMessage* message = _BuildMouseMessage(B_MOUSE_MOVED,
				movements.timestamp, remappedButtons, deltaX, deltaY);
			if (message != NULL)
				fTarget.EnqueueMessage(message);
		}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		if (!fIsTouchpad)
			_ApplyWheelSettings(movements);
// SPDX-SnippetEnd

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// The first gestures go to the syslog: when nothing scrolls, it tells
		// whether the touchpad or the window is the cause.
		if (fIsTouchpad && loggedGestures < 40) {
			gestureSteps += abs(movements.wheel_xdelta)
				+ abs(movements.wheel_ydelta);
			if (fTouchpadMovementMaker.pinch_phase == B_WHEEL_PHASE_BEGAN) {
				syslog(LOG_INFO, "input_server: touchpad: pinch\n");
				loggedGestures++;
			}
			if (scroll.phase == B_WHEEL_PHASE_ENDED) {
				syslog(LOG_INFO, "input_server: touchpad: scrolled %d steps\n",
					(int)gestureSteps);
				gestureSteps = 0;
				loggedGestures++;
			}
		}
		// SPDX-SnippetEnd

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (fIsTouchpad
			&& fTouchpadMovementMaker.pinch_phase != B_WHEEL_PHASE_NONE) {
			BMessage* message = new(std::nothrow) BMessage(B_PINCH_CHANGED);
			if (message != NULL) {
				message->AddInt64("when", movements.timestamp);
				message->AddInt32("be:pinch_phase",
					fTouchpadMovementMaker.pinch_phase);
				message->AddFloat("be:pinch_scale",
					fTouchpadMovementMaker.pinch_scale);
				message->AddInt32("be:device_subtype",
					B_TOUCHPAD_POINTING_DEVICE);
				if (fTarget.EnqueueMessage(message) != B_OK)
					delete message;
			}
			// once: the next turn can be for a stick beside the touchpad
			fTouchpadMovementMaker.pinch_phase = B_WHEEL_PHASE_NONE;
		}
		// SPDX-SnippetEnd

		// A touchpad also reports the scrolling between whole wheel steps
		// (be:wheel_delta_* stay whole steps, which existing programs expect)
		// and where the gesture is: began, changed, ended.
		if (movements.wheel_ydelta != 0 || movements.wheel_xdelta != 0
			|| scroll.phase != B_WHEEL_PHASE_NONE) {
			BMessage* message = new BMessage(B_MOUSE_WHEEL_CHANGED);
			if (message == NULL)
				continue;

			if (message->AddInt64("when", movements.timestamp) == B_OK
				&& message->AddFloat("be:wheel_delta_x",
					movements.wheel_xdelta) == B_OK
				&& message->AddFloat("be:wheel_delta_y",
					movements.wheel_ydelta) == B_OK
				&& message->AddInt32("be:device_subtype",
					fIsTouchpad
						? B_TOUCHPAD_POINTING_DEVICE
						: B_MOUSE_POINTING_DEVICE) == B_OK
				&& (scroll.phase == B_WHEEL_PHASE_NONE
					|| (message->AddFloat("be:wheel_precise_delta_x",
							scroll.x) == B_OK
						&& message->AddFloat("be:wheel_precise_delta_y",
							scroll.y) == B_OK
						&& message->AddInt32("be:wheel_phase",
							scroll.phase) == B_OK)))
				fTarget.EnqueueMessage(message);
			else
				delete message;
		}

#if !USE_REGULAR_INTERVAL
		snooze(kTransferDelay);
#endif
	}
}


void
MouseDevice::_ControlThreadCleanup()
{
	// NOTE: Only executed when the control thread detected an error
	// and from within the control thread!

	if (fActive) {
		fThread = -1;
		fTarget._RemoveDevice(fPath.String());
	} else {
		// In case active is already false, another thread
		// waits for this thread to quit, and may already hold
		// locks that _RemoveDevice() wants to acquire. In other
		// words, the device is already being removed, so we simply
		// quit here.
	}
}


void
MouseDevice::_UpdateSettings()
{
	CALLED();
	// retrieve current values

	if (get_mouse_map(fDeviceRef.name, &fSettings.map) != B_OK)
		LOG_ERROR("error when get_mouse_map\n");
	else
		fDeviceRemapsButtons = ioctl(fDevice, MS_SET_MAP, &fSettings.map) == B_OK;

	if (get_click_speed(fDeviceRef.name, &fSettings.click_speed) == B_OK) {
		if (fIsTouchpad)
			fTouchpadMovementMaker.click_speed = fSettings.click_speed;
		ioctl(fDevice, MS_SET_CLICKSPEED, &fSettings.click_speed);
	} else
		LOG_ERROR("error when get_click_speed\n");

	if (get_mouse_speed(fDeviceRef.name, &fSettings.accel.speed) != B_OK)
		LOG_ERROR("error when get_mouse_speed\n");
	else {
		if (get_mouse_acceleration(fDeviceRef.name, &fSettings.accel.accel_factor) != B_OK)
			LOG_ERROR("error when get_mouse_acceleration\n");
		else {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			mouse_accel accel = fSettings.accel;
			ioctl(fDevice, MS_GET_ACCEL, &accel);
			accel.speed = fSettings.accel.speed;
			accel.accel_factor = fSettings.accel.accel_factor;
			fSettings.accel = accel;
			ioctl(fDevice, MS_SET_ACCEL, &fSettings.accel);
// SPDX-SnippetEnd
		}
	}

	if (get_mouse_type(fDeviceRef.name, &fSettings.type) != B_OK)
		LOG_ERROR("error when get_mouse_type\n");
	else
		ioctl(fDevice, MS_SET_TYPE, &fSettings.type);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The wheel (#5670); a touchpad has its own scrolling settings.
	if (!fIsTouchpad) {
		BMessage command(IS_R5_GET_MOUSE_WHEEL);
		BMessage reply;
		if (command.AddString("mouse_name", fDeviceRef.name) == B_OK
			&& _control_input_server_(&command, &reply) == B_OK) {
			int32 speed = reply.GetInt32("r5:wheel_speed",
				kR5DefaultWheelSpeed);
			if (speed < kR5WheelSpeedMin)
				speed = kR5WheelSpeedMin;
			if (speed > kR5WheelSpeedMax)
				speed = kR5WheelSpeedMax;
			fWheelSpeed = speed;
			fWheelReverse = reply.GetBool("r5:wheel_reverse",
				kR5DefaultWheelReverse);
		} else
			LOG_ERROR("error when getting the wheel settings\n");
		fWheelRestX = 0.0f;
		fWheelRestY = 0.0f;
	}
// SPDX-SnippetEnd
}


status_t
MouseDevice::_GetTouchpadSettingsPath(BPath& path)
{
	status_t status = find_directory(B_USER_SETTINGS_DIRECTORY, &path);
	if (status < B_OK)
		return status;
	return path.Append(TOUCHPAD_SETTINGS_FILE);
}


status_t
MouseDevice::_UpdateTouchpadSettings(BMessage* message)
{
	touchpad_settings settings;
	settings = kDefaultTouchpadSettings;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Not FindBool() and its kin: those clear the value when the field is
	// missing. Somebody who never changed a setting has no fields at all, and
	// then nothing scrolled and no tap clicked (#5266).
	settings.scroll_reverse = message->GetBool("scroll_reverse",
		settings.scroll_reverse);
	settings.scroll_twofinger = message->GetBool("scroll_twofinger",
		settings.scroll_twofinger);
	settings.scroll_twofinger_horizontal
		= message->GetBool("scroll_twofinger_horizontal",
			settings.scroll_twofinger_horizontal);
	settings.scroll_rightrange = message->GetFloat("scroll_rightrange",
		settings.scroll_rightrange);
	settings.scroll_bottomrange = message->GetFloat("scroll_bottomrange",
		settings.scroll_bottomrange);

	settings.scroll_xstepsize = message->GetInt16("scroll_xstepsize",
		settings.scroll_xstepsize);
	settings.scroll_ystepsize = message->GetInt16("scroll_ystepsize",
		settings.scroll_ystepsize);
	settings.scroll_acceleration = message->GetInt8("scroll_acceleration",
		settings.scroll_acceleration);
	settings.tapgesture_sensibility = message->GetInt8("tapgesture_sensibility",
		settings.tapgesture_sensibility);

	settings.scroll_twofinger_natural_scrolling
		= message->GetBool("scroll_twofinger_natural_scrolling",
			settings.scroll_twofinger_natural_scrolling);
	settings.edge_motion = message->GetInt8("edge_motion",
		settings.edge_motion);
	settings.finger_click = message->GetBool("finger_click",
		settings.finger_click);
	settings.software_button_areas = message->GetBool("software_button_areas",
		settings.software_button_areas);
	// SPDX-SnippetEnd

	if (fIsTouchpad)
		fTouchpadMovementMaker.SetSettings(settings);

	return B_OK;
}


BMessage*
MouseDevice::_BuildMouseMessage(uint32 what, uint64 when, uint32 buttons,
	int32 deltaX, int32 deltaY) const
{
	BMessage* message = new BMessage(what);
	if (message == NULL)
		return NULL;

	if (message->AddInt64("when", when) < B_OK
		|| message->AddInt32("buttons", buttons) < B_OK
		|| message->AddInt32("x", deltaX) < B_OK
		|| message->AddInt32("y", deltaY) < B_OK
		|| message->AddInt32("be:device_subtype",
			fIsTouchpad ? B_TOUCHPAD_POINTING_DEVICE : B_MOUSE_POINTING_DEVICE) < B_OK) {
		delete message;
		return NULL;
	}

	return message;
}


void
MouseDevice::_ComputeAcceleration(const mouse_movement& movements,
	int32& _deltaX, int32& _deltaY, float& historyDeltaX,
	float& historyDeltaY) const
{
	// basic mouse speed
	float deltaX = (float)movements.xdelta * fSettings.accel.speed / 65536.0
		+ historyDeltaX;
	float deltaY = (float)movements.ydelta * fSettings.accel.speed / 65536.0
		+ historyDeltaY;

	// acceleration
	double acceleration = 1;
	if (fSettings.accel.accel_factor) {
		acceleration = 1 + sqrt(deltaX * deltaX + deltaY * deltaY)
			* fSettings.accel.accel_factor / 524288.0;
	}

	deltaX *= acceleration;
	deltaY *= acceleration;

	if (deltaX >= 0)
		_deltaX = (int32)floorf(deltaX);
	else
		_deltaX = (int32)ceilf(deltaX);

	if (deltaY >= 0)
		_deltaY = (int32)floorf(deltaY);
	else
		_deltaY = (int32)ceilf(deltaY);

	historyDeltaX = deltaX - _deltaX;
	historyDeltaY = deltaY - _deltaY;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//! The wheel speed and direction of this mouse (#5670). A speed under 100
//! percent needs several steps for one; what is left waits for the next
//! step in the same direction.
void
MouseDevice::_ApplyWheelSettings(mouse_movement& movements)
{
	if (movements.wheel_xdelta == 0 && movements.wheel_ydelta == 0)
		return;

	const float factor = fWheelSpeed / 100.0f;
	float x = movements.wheel_xdelta * factor;
	float y = movements.wheel_ydelta * factor;
	if ((x < 0) != (fWheelRestX < 0))
		fWheelRestX = 0.0f;
	if ((y < 0) != (fWheelRestY < 0))
		fWheelRestY = 0.0f;
	x += fWheelRestX;
	y += fWheelRestY;
	int32 wholeX = (int32)x;
	int32 wholeY = (int32)y;
	fWheelRestX = movements.wheel_xdelta != 0 ? x - wholeX : 0.0f;
	fWheelRestY = movements.wheel_ydelta != 0 ? y - wholeY : 0.0f;

	if (fWheelReverse) {
		wholeX = -wholeX;
		wholeY = -wholeY;
	}
	movements.wheel_xdelta = wholeX;
	movements.wheel_ydelta = wholeY;
}
// SPDX-SnippetEnd


uint32
MouseDevice::_RemapButtons(uint32 buttons) const
{
	if (fDeviceRemapsButtons)
		return buttons;

	uint32 newButtons = 0;
	for (int32 i = 0; buttons; i++) {
		if (buttons & 0x1) {
#if defined(HAIKU_TARGET_PLATFORM_HAIKU) || defined(HAIKU_TARGET_PLATFORM_DANO)
			newButtons |= fSettings.map.button[i];
#else
			if (i == 0)
				newButtons |= fSettings.map.left;
			if (i == 1)
				newButtons |= fSettings.map.right;
			if (i == 2)
				newButtons |= fSettings.map.middle;
#endif
		}
		buttons >>= 1;
	}

	return newButtons;
}


//	#pragma mark -


MouseInputDevice::MouseInputDevice()
	:
	fDevices(2),
	fDeviceListLock("MouseInputDevice list")
{
	CALLED();

	StartMonitoringDevice(kMouseDevicesDirectory);
	StartMonitoringDevice(kTouchpadDevicesDirectory);
	_RecursiveScan(kMouseDevicesDirectory);
	_RecursiveScan(kTouchpadDevicesDirectory);
}


MouseInputDevice::~MouseInputDevice()
{
	CALLED();

	StopMonitoringDevice(kTouchpadDevicesDirectory);
	StopMonitoringDevice(kMouseDevicesDirectory);
	fDevices.MakeEmpty();
}


status_t
MouseInputDevice::InitCheck()
{
	CALLED();

	return BInputServerDevice::InitCheck();
}


status_t
MouseInputDevice::Start(const char* name, void* cookie)
{
	CALLED();

	MouseDevice* device = (MouseDevice*)cookie;

	return device->Start();
}


status_t
MouseInputDevice::Stop(const char* name, void* cookie)
{
	TRACE("%s(%s)\n", __PRETTY_FUNCTION__, name);

	MouseDevice* device = (MouseDevice*)cookie;
	device->Stop();

	return B_OK;
}


status_t
MouseInputDevice::Control(const char* name, void* cookie,
	uint32 command, BMessage* message)
{
	TRACE("%s(%s, code: %" B_PRIu32 ")\n", __PRETTY_FUNCTION__, name, command);

	MouseDevice* device = (MouseDevice*)cookie;

	if (command == B_NODE_MONITOR)
		return _HandleMonitor(message);

	if (command == B_SET_TOUCHPAD_SETTINGS)
		return device->UpdateTouchpadSettings(message);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// What kind of pointing device this is (#5670): the Mouse and Touchpad
	// pages of Settings ask, through BInputDevice::Control().
	if (command == B_R5_GET_POINTING_DEVICE_SUBTYPE) {
		if (message == NULL)
			return B_BAD_VALUE;
		message->RemoveName("be:device_subtype");
		return message->AddInt32("be:device_subtype",
			device->IsTouchpad()
				? B_TOUCHPAD_POINTING_DEVICE : B_MOUSE_POINTING_DEVICE);
	}

	if (command == B_R5_MOUSE_WHEEL_CHANGED)
		return device->UpdateSettings();
// SPDX-SnippetEnd

	if (command >= B_MOUSE_TYPE_CHANGED
		&& command <= B_MOUSE_ACCELERATION_CHANGED)
		return device->UpdateSettings();

	return B_BAD_VALUE;
}


status_t
MouseInputDevice::_HandleMonitor(BMessage* message)
{
	CALLED();

	const char* path;
	int32 opcode;
	if (message->FindInt32("opcode", &opcode) != B_OK
		|| (opcode != B_ENTRY_CREATED && opcode != B_ENTRY_REMOVED)
		|| message->FindString("path", &path) != B_OK)
		return B_BAD_VALUE;

	if (opcode == B_ENTRY_CREATED)
		return _AddDevice(path);

#if 0
	return _RemoveDevice(path);
#else
	// Don't handle B_ENTRY_REMOVED, let the control thread take care of it.
	return B_OK;
#endif
}


void
MouseInputDevice::_RecursiveScan(const char* directory)
{
	CALLED();

	BEntry entry;
	BDirectory dir(directory);
	while (dir.GetNextEntry(&entry) == B_OK) {
		BPath path;
		entry.GetPath(&path);

		if (!strcmp(path.Leaf(), "serial")) {
			// skip serial
			continue;
		}

		if (entry.IsDirectory())
			_RecursiveScan(path.Path());
		else
			_AddDevice(path.Path());
	}
}


MouseDevice*
MouseInputDevice::_FindDevice(const char* path) const
{
	CALLED();

	for (int32 i = fDevices.CountItems() - 1; i >= 0; i--) {
		MouseDevice* device = fDevices.ItemAt(i);
		if (strcmp(device->Path(), path) == 0)
			return device;
	}

	return NULL;
}


status_t
MouseInputDevice::_AddDevice(const char* path)
{
	CALLED();

	BAutolock _(fDeviceListLock);

	_RemoveDevice(path);

	MouseDevice* device = new(std::nothrow) MouseDevice(*this, path);
	if (device == NULL) {
		TRACE("No memory\n");
		return B_NO_MEMORY;
	}

	if (!fDevices.AddItem(device)) {
		TRACE("No memory in list\n");
		delete device;
		return B_NO_MEMORY;
	}

	input_device_ref* devices[2];
	devices[0] = device->DeviceRef();
	devices[1] = NULL;

	TRACE("adding path: %s, name: %s\n", path, devices[0]->name);

	return RegisterDevices(devices);
}


status_t
MouseInputDevice::_RemoveDevice(const char* path)
{
	CALLED();

	BAutolock _(fDeviceListLock);

	MouseDevice* device = _FindDevice(path);
	if (device == NULL) {
		TRACE("%s not found\n", path);
		return B_ENTRY_NOT_FOUND;
	}

	input_device_ref* devices[2];
	devices[0] = device->DeviceRef();
	devices[1] = NULL;

	TRACE("removing path: %s, name: %s\n", path, devices[0]->name);

	UnregisterDevices(devices);

	fDevices.RemoveItem(device);

	return B_OK;
}
