/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	ThinkPad hot keys that the firmware reports through its HKEY device
	(LEN0268, older LEN0068 and IBM0068) instead of the keyboard.

	The firmware notifies the device with 0x80 and keeps the events in a
	queue that MHKP empties, one event per call, 0 when it is empty.
	Events 0x1001 to 0x1020 are the original hot keys; bit (event - 0x1001)
	of the mask set with MHKM(bit + 1, on) lets one through, and MHKC(1)
	turns the event interface on. The method names, the mask and the event
	numbers are facts from Linux's thinkpad_acpi driver, read for the
	protocol only.

	- 0x101B, microphone mute, becomes a press of the HID Telephony page's
		Phone Mute key on input/keyboard/acpi_thinkpad/<n>; the Shortcuts
		bind it to "setvolume -M". The key's light is not the firmware's:
		MMTS(2) turns it on, MMTS(0) off, through a write to
		power/microphone_light/acpi_thinkpad/<n> (osd_server does that when
		it shows the microphone level).
	- 0x1012: Fn+Space changed the keyboard light. The firmware changes the
		light itself; MLCG(0) & 3 is the new level (0 to 2), published on
		power/keyboard_light/acpi_thinkpad/<n>. MLCG with bit 9 set says that
		there is a keyboard light.

	Brightness comes as ACPI display notifications (acpi_video), volume as
	keyboard scan codes: those events are left as they are.
*/


#include <ACPI.h>
#include <keyboard_mouse_driver.h>
#include <usb/USB_hid.h>
#include <usb/USB_hid_page_telephony.h>

#include <kdevice_manager.h>
#include <kernel.h>
#include <r5_hotkeys.h>

#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>


#define ACPI_THINKPAD_MODULE_NAME			"drivers/power/acpi_thinkpad/driver_v1"
#define ACPI_THINKPAD_DEVICE_MODULE_NAME	"drivers/power/acpi_thinkpad/device_v1"

#define ACPI_THINKPAD_KEYBOARD_BASENAME		"input/keyboard/acpi_thinkpad/%d"
#define ACPI_THINKPAD_LIGHT_BASENAME		"power/keyboard_light/acpi_thinkpad/%d"
#define ACPI_THINKPAD_MICROPHONE_BASENAME	\
	"power/microphone_light/acpi_thinkpad/%d"
#define ACPI_THINKPAD_PATHID_GENERATOR		"acpi_thinkpad/path_id"

#define HKEY_NOTIFY						0x80
#define HKEY_EVENT_FIRST_KEY			0x1001
#define HKEY_EVENT_KEYBOARD_LIGHT		0x1012
#define HKEY_EVENT_MICROPHONE_MUTE		0x101b

#define KEYBOARD_LIGHT_SUPPORTED		(1 << 9)
#define KEYBOARD_LIGHT_LEVEL_MASK		0x3
#define KEYBOARD_LIGHT_LEVELS			2

#define MICROPHONE_LIGHT_ON				2
#define MICROPHONE_LIGHT_OFF			0

// the firmware's queue is short; more is a firmware that never says empty
#define HKEY_MAX_EVENTS_PER_NOTIFY		64

#define KEY_MICROPHONE_MUTE	((B_HID_USAGE_PAGE_TELEPHONY << 16) \
	| B_HID_UID_TEL_PHONE_MUTE)

//#define TRACE_ACPI_THINKPAD
#ifdef TRACE_ACPI_THINKPAD
#	define TRACE(x...) dprintf("acpi_thinkpad: " x)
#else
#	define TRACE(x...)
#endif
#define ERROR(x...) dprintf("acpi_thinkpad: " x)


static const char* const kHotkeyIDs[] = {
	"LEN0268",
	"LEN0068",
	"IBM0068",
};


static device_manager_info* sDeviceManager;
static acpi_module_info* sACPI;


enum acpi_thinkpad_node {
	NODE_KEYS,
	NODE_KEYBOARD_LIGHT,
	NODE_MICROPHONE_LIGHT,
};


struct acpi_thinkpad_device {
	device_node*				node;
	acpi_device_module_info*	acpi;
	acpi_device					acpi_cookie;
	R5HotkeyQueue				keys;
	R5KeyboardLight				light;
	bool						has_light;
	bool						has_microphone_light;
	int32						microphone_light;
		// the value it was last set to, -1 when it never was
};


struct acpi_thinkpad_cookie {
	acpi_thinkpad_device*		device;
	acpi_thinkpad_node			node;
	bool						closed;
	uint32						seen;
};


/*!	Calls a method with up to two integer arguments. \a _result may be NULL
	when the method returns nothing that is needed.
*/
static status_t
evaluate(acpi_thinkpad_device* device, const char* method, int argCount,
	uint64 arg0, uint64 arg1, uint64* _result)
{
	acpi_object_type args[2];
	args[0].object_type = ACPI_TYPE_INTEGER;
	args[0].integer.integer = arg0;
	args[1].object_type = ACPI_TYPE_INTEGER;
	args[1].integer.integer = arg1;
	acpi_objects list = { (uint32)argCount, args };

	acpi_data out = { ACPI_ALLOCATE_BUFFER, NULL };
	status_t status = device->acpi->evaluate_method(device->acpi_cookie,
		method, argCount > 0 ? &list : NULL, _result != NULL ? &out : NULL);
	if (status != B_OK || _result == NULL)
		return status;

	acpi_object_type* object = (acpi_object_type*)out.pointer;
	if (object == NULL)
		return B_ERROR;

	status = B_ERROR;
	if (object->object_type == ACPI_TYPE_INTEGER) {
		*_result = object->integer.integer;
		status = B_OK;
	}
	free(object);
	return status;
}


static void
read_keyboard_light(acpi_thinkpad_device* device)
{
	uint64 value;
	if (evaluate(device, "MLCG", 1, 0, 0, &value) != B_OK)
		return;
	device->light.Set(value & KEYBOARD_LIGHT_LEVEL_MASK);
}


/*!	Let the two keys through (a firmware without a mask sends them all), then
	turn the event interface on. At the start, and again after a sleep.
*/
static void
turn_on_events(acpi_thinkpad_device* device)
{
	evaluate(device, "MHKM", 2,
		HKEY_EVENT_MICROPHONE_MUTE - HKEY_EVENT_FIRST_KEY + 1, 1, NULL);
	if (device->has_light) {
		evaluate(device, "MHKM", 2,
			HKEY_EVENT_KEYBOARD_LIGHT - HKEY_EVENT_FIRST_KEY + 1, 1, NULL);
	}
	if (evaluate(device, "MHKC", 1, 1, 0, NULL) != B_OK)
		ERROR("can't turn the hot key events on\n");
}


static void
acpi_thinkpad_notify_handler(acpi_handle handle, uint32 notify, void* context)
{
	acpi_thinkpad_device* device = (acpi_thinkpad_device*)context;
	if (notify != HKEY_NOTIFY) {
		TRACE("notification %#" B_PRIx32 " ignored\n", notify);
		return;
	}

	for (int i = 0; i < HKEY_MAX_EVENTS_PER_NOTIFY; i++) {
		uint64 event;
		if (evaluate(device, "MHKP", 0, 0, 0, &event) != B_OK || event == 0)
			return;

		switch (event) {
			case HKEY_EVENT_MICROPHONE_MUTE:
				device->keys.Press(KEY_MICROPHONE_MUTE);
				break;
			case HKEY_EVENT_KEYBOARD_LIGHT:
				if (device->has_light)
					read_keyboard_light(device);
				break;
			default:
				TRACE("event %#" B_PRIx64 " ignored\n", event);
				break;
		}
	}
}


//	#pragma mark - device module API


static status_t
acpi_thinkpad_init_device(void* driverCookie, void** cookie)
{
	*cookie = driverCookie;
	return B_OK;
}


static void
acpi_thinkpad_uninit_device(void* cookie)
{
}


static status_t
acpi_thinkpad_open(void* _device, const char* path, int flags,
	void** _cookie)
{
	acpi_thinkpad_device* device = (acpi_thinkpad_device*)_device;

	acpi_thinkpad_cookie* cookie = new(std::nothrow) acpi_thinkpad_cookie;
	if (cookie == NULL)
		return B_NO_MEMORY;

	cookie->device = device;
	cookie->closed = false;
	cookie->seen = 0;
	if (strstr(path, "keyboard_light") != NULL)
		cookie->node = NODE_KEYBOARD_LIGHT;
	else if (strstr(path, "microphone_light") != NULL)
		cookie->node = NODE_MICROPHONE_LIGHT;
	else {
		cookie->node = NODE_KEYS;
		device->keys.Opened();
	}

	*_cookie = cookie;
	return B_OK;
}


static status_t
acpi_thinkpad_close(void* _cookie)
{
	acpi_thinkpad_cookie* cookie = (acpi_thinkpad_cookie*)_cookie;
	cookie->closed = true;
	if (cookie->node == NODE_KEYS)
		cookie->device->keys.Closed();
	else if (cookie->node == NODE_KEYBOARD_LIGHT)
		cookie->device->light.Closed();
	return B_OK;
}


static status_t
acpi_thinkpad_free(void* cookie)
{
	delete (acpi_thinkpad_cookie*)cookie;
	return B_OK;
}


static status_t
acpi_thinkpad_read(void* _cookie, off_t position, void* buffer,
	size_t* _length)
{
	acpi_thinkpad_cookie* cookie = (acpi_thinkpad_cookie*)_cookie;
	if (cookie->node != NODE_KEYBOARD_LIGHT) {
		*_length = 0;
		return B_NOT_ALLOWED;
	}
	return cookie->device->light.Read(&cookie->seen, buffer, _length,
		&cookie->closed);
}


static status_t
acpi_thinkpad_write(void* _cookie, off_t position, const void* buffer,
	size_t* _length)
{
	acpi_thinkpad_cookie* cookie = (acpi_thinkpad_cookie*)_cookie;
	if (cookie->node != NODE_MICROPHONE_LIGHT || *_length < sizeof(int32)) {
		*_length = 0;
		return cookie->node != NODE_MICROPHONE_LIGHT
			? B_NOT_ALLOWED : B_BAD_VALUE;
	}

	int32 on;
	if (IS_USER_ADDRESS(buffer)) {
		if (user_memcpy(&on, buffer, sizeof(on)) != B_OK) {
			*_length = 0;
			return B_BAD_ADDRESS;
		}
	} else
		memcpy(&on, buffer, sizeof(on));

	const int32 value = on != 0 ? MICROPHONE_LIGHT_ON : MICROPHONE_LIGHT_OFF;
	status_t status = evaluate(cookie->device, "MMTS", 1, value, 0, NULL);
	if (status == B_OK)
		atomic_set(&cookie->device->microphone_light, value);
	*_length = status == B_OK ? sizeof(on) : 0;
	return status;
}


static status_t
acpi_thinkpad_control(void* _cookie, uint32 op, void* buffer, size_t length)
{
	acpi_thinkpad_cookie* cookie = (acpi_thinkpad_cookie*)_cookie;
	if (cookie->node != NODE_KEYS)
		return B_DEV_INVALID_IOCTL;
	return cookie->device->keys.Control(op, buffer, &cookie->closed);
}


//	#pragma mark - driver module API


static float
acpi_thinkpad_support(device_node* parent)
{
	const char* bus;
	if (sDeviceManager->get_attr_string(parent, B_DEVICE_BUS, &bus, false)
			!= B_OK
		|| strcmp(bus, "acpi") != 0) {
		return 0.0f;
	}

	uint32 type;
	if (sDeviceManager->get_attr_uint32(parent, ACPI_DEVICE_TYPE_ITEM, &type,
			false) != B_OK
		|| type != ACPI_TYPE_DEVICE) {
		return 0.0f;
	}

	const char* hid;
	if (sDeviceManager->get_attr_string(parent, ACPI_DEVICE_HID_ITEM, &hid,
			false) != B_OK) {
		return 0.0f;
	}

	for (size_t i = 0; i < B_COUNT_OF(kHotkeyIDs); i++) {
		if (strcmp(hid, kHotkeyIDs[i]) == 0) {
			dprintf("acpi_thinkpad: hot key device %s\n", hid);
			return 0.6f;
		}
	}

	return 0.0f;
}


static status_t
acpi_thinkpad_register_device(device_node* node)
{
	device_attr attrs[] = {
		{ B_DEVICE_PRETTY_NAME, B_STRING_TYPE,
			{ .string = "ThinkPad Hot Keys" }},
		{ NULL }
	};

	return sDeviceManager->register_node(node, ACPI_THINKPAD_MODULE_NAME,
		attrs, NULL, NULL);
}


static status_t
acpi_thinkpad_init_driver(device_node* node, void** _driverCookie)
{
	acpi_thinkpad_device* device = new(std::nothrow) acpi_thinkpad_device;
	if (device == NULL)
		return B_NO_MEMORY;

	device->node = node;
	device->microphone_light = -1;
	status_t status = device->keys.Init("acpi_thinkpad keys");
	if (status != B_OK) {
		delete device;
		return status;
	}
	device->light.Init("acpi_thinkpad keyboard light", KEYBOARD_LIGHT_LEVELS);

	device_node* parent = sDeviceManager->get_parent_node(node);
	sDeviceManager->get_driver(parent, (driver_module_info**)&device->acpi,
		(void**)&device->acpi_cookie);

	// MMTS takes an argument: look for it, do not call it
	const char* path;
	acpi_handle handle;
	acpi_handle method;
	device->has_microphone_light = sDeviceManager->get_attr_string(parent,
			ACPI_DEVICE_PATH_ITEM, &path, false) == B_OK
		&& sACPI->get_handle(NULL, path, &handle) == B_OK
		&& sACPI->get_handle(handle, "MMTS", &method) == B_OK;
	sDeviceManager->put_node(parent);

	uint64 value;
	device->has_light = evaluate(device, "MLCG", 1, 0, 0, &value) == B_OK
		&& (value & KEYBOARD_LIGHT_SUPPORTED) != 0;
	if (device->has_light)
		device->light.Set(value & KEYBOARD_LIGHT_LEVEL_MASK);

	status = device->acpi->install_notify_handler(device->acpi_cookie,
		ACPI_DEVICE_NOTIFY, acpi_thinkpad_notify_handler, device);
	if (status != B_OK) {
		ERROR("can't install notify handler: %s\n", strerror(status));
		device->keys.Uninit();
		device->light.Uninit();
		delete device;
		return status;
	}

	turn_on_events(device);

	*_driverCookie = device;
	return B_OK;
}


static void
acpi_thinkpad_uninit_driver(void* driverCookie)
{
	acpi_thinkpad_device* device = (acpi_thinkpad_device*)driverCookie;

	device->acpi->remove_notify_handler(device->acpi_cookie,
		ACPI_DEVICE_NOTIFY, acpi_thinkpad_notify_handler);
	device->keys.Uninit();
	device->light.Uninit();
	delete device;
}


static status_t
acpi_thinkpad_suspend(void* /*driverCookie*/, int32 /*state*/)
{
	return B_OK;
}


/*!	The firmware can have forgotten which keys to report, and both lights. The
	embedded controller that its methods talk to is on the LPC bus, and answers
	from the first moment. An error here is not a failed wake.
*/
static status_t
acpi_thinkpad_resume(void* driverCookie)
{
	acpi_thinkpad_device* device = (acpi_thinkpad_device*)driverCookie;
	turn_on_events(device);
	if (device->has_light)
		read_keyboard_light(device);
	const int32 light = atomic_get(&device->microphone_light);
	if (light >= 0)
		evaluate(device, "MMTS", 1, light, 0, NULL);
	return B_OK;
}


static status_t
acpi_thinkpad_register_child_devices(void* driverCookie)
{
	acpi_thinkpad_device* device = (acpi_thinkpad_device*)driverCookie;

	int id = sDeviceManager->create_id(ACPI_THINKPAD_PATHID_GENERATOR);
	if (id < 0)
		return id;

	char name[B_DEV_NAME_LENGTH];
	snprintf(name, sizeof(name), ACPI_THINKPAD_KEYBOARD_BASENAME, id);
	status_t status = sDeviceManager->publish_device(device->node, name,
		ACPI_THINKPAD_DEVICE_MODULE_NAME);
	if (status != B_OK) {
		sDeviceManager->free_id(ACPI_THINKPAD_PATHID_GENERATOR, id);
		return status;
	}

	if (device->has_light) {
		snprintf(name, sizeof(name), ACPI_THINKPAD_LIGHT_BASENAME, id);
		sDeviceManager->publish_device(device->node, name,
			ACPI_THINKPAD_DEVICE_MODULE_NAME);
	}
	if (device->has_microphone_light) {
		snprintf(name, sizeof(name), ACPI_THINKPAD_MICROPHONE_BASENAME, id);
		sDeviceManager->publish_device(device->node, name,
			ACPI_THINKPAD_DEVICE_MODULE_NAME);
	}
	return B_OK;
}


module_dependency module_dependencies[] = {
	{ B_DEVICE_MANAGER_MODULE_NAME, (module_info**)&sDeviceManager },
	{ B_ACPI_MODULE_NAME, (module_info**)&sACPI },
	{}
};


static driver_module_info sACPIThinkPadDriverModule = {
	{
		ACPI_THINKPAD_MODULE_NAME,
		0,
		NULL
	},

	acpi_thinkpad_support,
	acpi_thinkpad_register_device,
	acpi_thinkpad_init_driver,
	acpi_thinkpad_uninit_driver,
	acpi_thinkpad_register_child_devices,
	NULL,	// rescan
	NULL,	// removed
	acpi_thinkpad_suspend,
	acpi_thinkpad_resume
};


static struct device_module_info sACPIThinkPadDeviceModule = {
	{
		ACPI_THINKPAD_DEVICE_MODULE_NAME,
		0,
		NULL
	},

	acpi_thinkpad_init_device,
	acpi_thinkpad_uninit_device,
	NULL,	// removed

	acpi_thinkpad_open,
	acpi_thinkpad_close,
	acpi_thinkpad_free,
	acpi_thinkpad_read,
	acpi_thinkpad_write,
	NULL,	// io
	acpi_thinkpad_control,
	NULL,	// select
	NULL	// deselect
};


module_info* modules[] = {
	(module_info*)&sACPIThinkPadDriverModule,
	(module_info*)&sACPIThinkPadDeviceModule,
	NULL
};
