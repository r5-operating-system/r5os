/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	HP laptops: the keys whose presses reach the system as WMI events.

	HP's firmware has two WMI GUIDs: one for events, one for queries to the
	BIOS. A key that is not on the keyboard controller (the microphone mute
	key, the keyboard light key) raises the event 4 ("bezel button"); the
	key's code is then read with the hotkey query (0x0c). The protocol is
	taken as facts from Linux's hp-wmi driver, read for the protocol only:
	the BIOS arguments (signature "SECU", command, query, data size, data),
	the method number from the size of the answer, the 8 or 16 byte event,
	and the key codes.

	- 0x270, microphone mute, becomes a press of the HID Telephony page's
	  Phone Mute key (what Linux and Windows use for it) on
	  input/keyboard/wmi_hp/<n>; the Shortcuts bind it to "setvolume -m".
	- 0x21aa, the keyboard light changed: the firmware changes the light by
	  itself and puts the new level in bits 16 to 23, in percent (0, 50,
	  100 on the models Linux lists). The level is published on
	  power/keyboard_light/wmi_hp/<n> for the on-screen level. Which HP
	  models send it is not known; a model that does not just never shows
	  it.

	Like WMIAsus, this is a part of Haiku's wmi driver, bound to the BIOS
	GUID's node.
*/


#define DRIVER_NAME "wmi_hp"
#include "WMIPrivate.h"

#include <usb/USB_hid.h>
#include <usb/USB_hid_page_telephony.h>

#include <r5_hotkeys.h>


#define HP_WMI_EVENT_GUID	"95F24279-4D7B-4334-9387-ACCDC67EF61C"
#define HP_WMI_BIOS_GUID	"5FB7F034-2C63-45E9-BE91-3D44E2C707E4"

#define WMI_HP_DEVICE_MODULE_NAME	"drivers/wmi/hp/device_v1"
#define WMI_HP_KEYBOARD_BASENAME	"input/keyboard/wmi_hp/%d"
#define WMI_HP_LIGHT_BASENAME		"power/keyboard_light/wmi_hp/%d"
#define WMI_HP_PATHID_GENERATOR		"wmi_hp/path_id"

// events (the first word of the event data)
#define HP_WMI_EVENT_BEZEL_BUTTON	0x04

// BIOS queries
#define HP_WMI_SIGNATURE			0x55434553	// "SECU"
#define HP_WMI_COMMAND_READ			0x01
#define HP_WMI_QUERY_HARDWARE		0x04
#define HP_WMI_QUERY_HOTKEY			0x0c
#define HP_WMI_RETURN_INVALID_PARAMETERS	0x05
#define HP_WMI_DATA_SIZE			128

// key codes of the hotkey query
#define HP_WMI_KEY_MICROPHONE_MUTE	0x270
#define HP_WMI_KEY_KEYBOARD_LIGHT	0x21aa

#define KEY_MICROPHONE_MUTE	((B_HID_USAGE_PAGE_TELEPHONY << 16) \
	| B_HID_UID_TEL_PHONE_MUTE)

#define KEYBOARD_LIGHT_LEVELS		2


struct hp_wmi_bios_args {
	uint32	signature;
	uint32	command;
	uint32	query;
	uint32	data_size;
	uint8	data[HP_WMI_DATA_SIZE];
};


struct hp_wmi_bios_return {
	uint32	signature;
	uint32	return_code;
};


class WMIHP {
public:
								WMIHP(device_node* node);
								~WMIHP();

			status_t			InitCheck() const { return fStatus; }

			R5HotkeyQueue		fKeys;
			R5KeyboardLight		fLight;
			device_node*		fNode;

private:
			status_t			_ReadInt(uint32 query, uint32* value);
	static	void				_NotifyHandler(acpi_handle handle,
									uint32 notify, void* context);
			void				_Notify(uint32 notify);

			wmi_device_interface* fWMI;
			wmi_device			fWMICookie;
			status_t			fStatus;
			bool				fEventHandler;
			bool				fZeroInSize;
};


struct wmi_hp_cookie {
	WMIHP*		device;
	bool		light;
	bool		closed;
	uint32		seen;
};


WMIHP::WMIHP(device_node* node)
	:
	fNode(node),
	fStatus(B_NO_INIT),
	fEventHandler(false),
	fZeroInSize(false)
{
	CALLED();

	device_node* parent = gDeviceManager->get_parent_node(node);
	gDeviceManager->get_driver(parent, (driver_module_info**)&fWMI,
		(void**)&fWMICookie);
	gDeviceManager->put_node(parent);

	fStatus = fKeys.Init("wmi_hp keys");
	if (fStatus != B_OK)
		return;
	fLight.Init("wmi_hp keyboard light", KEYBOARD_LIGHT_LEVELS);

	// Some BIOSes want no input data for a read, and say so when they get
	// some (hp-wmi asks the hardware query to find out).
	uint32 value;
	fZeroInSize = _ReadInt(HP_WMI_QUERY_HARDWARE, &value)
		== HP_WMI_RETURN_INVALID_PARAMETERS;

	fEventHandler = fWMI->install_event_handler(fWMICookie, HP_WMI_EVENT_GUID,
		_NotifyHandler, this) == B_OK;
	if (!fEventHandler)
		ERROR("no event handler for %s\n", HP_WMI_EVENT_GUID);
}


WMIHP::~WMIHP()
{
	if (fEventHandler)
		fWMI->remove_event_handler(fWMICookie, HP_WMI_EVENT_GUID);
	if (fStatus == B_OK) {
		fKeys.Uninit();
		fLight.Uninit();
	}
}


/*!	A read query of four bytes. Returns B_OK, an error, or the BIOS's own
	return code (a small positive number) when it refused.
*/
status_t
WMIHP::_ReadInt(uint32 query, uint32* _value)
{
	hp_wmi_bios_args args;
	memset(&args, 0, sizeof(args));
	args.signature = HP_WMI_SIGNATURE;
	args.command = HP_WMI_COMMAND_READ;
	args.query = query;
	args.data_size = fZeroInSize ? 0 : sizeof(uint32);

	// The method number says how large the answer may be: 2 is up to four
	// bytes.
	acpi_data in = { sizeof(args), &args };
	acpi_data out = { ACPI_ALLOCATE_BUFFER, NULL };
	status_t status = fWMI->evaluate_method(fWMICookie, 0, 2, &in, &out);
	if (status != B_OK)
		return status;

	acpi_object_type* object = (acpi_object_type*)out.pointer;
	if (object == NULL)
		return B_ERROR;

	status = B_ERROR;
	if (object->object_type == ACPI_TYPE_BUFFER
		&& object->buffer.length >= sizeof(hp_wmi_bios_return)) {
		hp_wmi_bios_return answer;
		memcpy(&answer, object->buffer.buffer, sizeof(answer));
		if (answer.return_code != 0)
			status = answer.return_code;
		else {
			uint32 value = 0;
			memcpy(&value,
				(uint8*)object->buffer.buffer + sizeof(answer),
				min_c(sizeof(value),
					object->buffer.length - sizeof(answer)));
			*_value = value;
			status = B_OK;
		}
	}
	free(object);
	return status;
}


void
WMIHP::_NotifyHandler(acpi_handle handle, uint32 notify, void* context)
{
	((WMIHP*)context)->_Notify(notify);
}


void
WMIHP::_Notify(uint32 notify)
{
	acpi_data response = { ACPI_ALLOCATE_BUFFER, NULL };
	if (fWMI->get_event_data(fWMICookie, notify, &response) != B_OK)
		return;

	acpi_object_type* object = (acpi_object_type*)response.pointer;
	if (object == NULL)
		return;

	// The id, then the data: 8 or 16 bytes, by the firmware's ACPI version.
	uint32 event = 0;
	bool known = false;
	if (object->object_type == ACPI_TYPE_BUFFER
		&& (object->buffer.length == 8 || object->buffer.length == 16)) {
		memcpy(&event, object->buffer.buffer, sizeof(event));
		known = true;
	}
	free(object);

	if (!known || event != HP_WMI_EVENT_BEZEL_BUTTON) {
		TRACE("event %#" B_PRIx32 " ignored\n", event);
		return;
	}

	uint32 key;
	if (_ReadInt(HP_WMI_QUERY_HOTKEY, &key) != B_OK)
		return;

	if (key == HP_WMI_KEY_MICROPHONE_MUTE) {
		fKeys.Press(KEY_MICROPHONE_MUTE);
	} else if ((key & 0xffff) == HP_WMI_KEY_KEYBOARD_LIGHT) {
		uint32 percent = (key >> 16) & 0xff;
		fLight.Set(percent == 0 ? 0 : percent <= 50 ? 1 : 2);
	} else
		TRACE("key %#" B_PRIx32 " ignored\n", key);
}


//	#pragma mark - device module API


static status_t
wmi_hp_init_device(void* driverCookie, void** _cookie)
{
	*_cookie = driverCookie;
	return B_OK;
}


static void
wmi_hp_uninit_device(void* cookie)
{
}


static status_t
wmi_hp_open(void* _device, const char* path, int flags, void** _cookie)
{
	WMIHP* device = (WMIHP*)_device;

	wmi_hp_cookie* cookie = new(std::nothrow) wmi_hp_cookie;
	if (cookie == NULL)
		return B_NO_MEMORY;

	cookie->device = device;
	cookie->light = strstr(path, "keyboard_light") != NULL;
	cookie->closed = false;
	cookie->seen = 0;
	if (!cookie->light)
		device->fKeys.Opened();

	*_cookie = cookie;
	return B_OK;
}


static status_t
wmi_hp_close(void* _cookie)
{
	wmi_hp_cookie* cookie = (wmi_hp_cookie*)_cookie;
	cookie->closed = true;
	if (cookie->light)
		cookie->device->fLight.Closed();
	else
		cookie->device->fKeys.Closed();
	return B_OK;
}


static status_t
wmi_hp_free(void* cookie)
{
	delete (wmi_hp_cookie*)cookie;
	return B_OK;
}


static status_t
wmi_hp_read(void* _cookie, off_t position, void* buffer, size_t* _length)
{
	wmi_hp_cookie* cookie = (wmi_hp_cookie*)_cookie;
	if (!cookie->light) {
		*_length = 0;
		return B_NOT_ALLOWED;
	}
	return cookie->device->fLight.Read(&cookie->seen, buffer, _length,
		&cookie->closed);
}


static status_t
wmi_hp_write(void* cookie, off_t position, const void* buffer,
	size_t* _length)
{
	*_length = 0;
	return B_NOT_ALLOWED;
}


static status_t
wmi_hp_control(void* _cookie, uint32 op, void* buffer, size_t length)
{
	wmi_hp_cookie* cookie = (wmi_hp_cookie*)_cookie;
	if (cookie->light)
		return B_DEV_INVALID_IOCTL;
	return cookie->device->fKeys.Control(op, buffer, &cookie->closed);
}


//	#pragma mark - driver module API


static float
wmi_hp_support(device_node* parent)
{
	const char* bus;
	if (gDeviceManager->get_attr_string(parent, B_DEVICE_BUS, &bus, false)
			!= B_OK
		|| strcmp(bus, "wmi") != 0) {
		return 0.0;
	}

	const char* guid;
	if (gDeviceManager->get_attr_string(parent, WMI_GUID_STRING_ITEM, &guid,
			false) != B_OK
		|| strcmp(guid, HP_WMI_BIOS_GUID) != 0) {
		return 0.0;
	}

	TRACE("found an HP wmi device\n");
	return 0.6;
}


static status_t
wmi_hp_register_device(device_node* node)
{
	device_attr attrs[] = {
		{ B_DEVICE_PRETTY_NAME, B_STRING_TYPE, { .string = "WMI HP" }},
		{ NULL }
	};

	return gDeviceManager->register_node(node, WMI_HP_DRIVER_NAME, attrs,
		NULL, NULL);
}


static status_t
wmi_hp_init_driver(device_node* node, void** driverCookie)
{
	WMIHP* device = new(std::nothrow) WMIHP(node);
	if (device == NULL)
		return B_NO_MEMORY;
	if (device->InitCheck() != B_OK) {
		status_t status = device->InitCheck();
		delete device;
		return status;
	}

	*driverCookie = device;
	return B_OK;
}


static void
wmi_hp_uninit_driver(void* driverCookie)
{
	delete (WMIHP*)driverCookie;
}


static status_t
wmi_hp_register_child_devices(void* driverCookie)
{
	WMIHP* device = (WMIHP*)driverCookie;

	int id = gDeviceManager->create_id(WMI_HP_PATHID_GENERATOR);
	if (id < 0)
		return id;

	char name[B_DEV_NAME_LENGTH];
	snprintf(name, sizeof(name), WMI_HP_KEYBOARD_BASENAME, id);
	status_t status = gDeviceManager->publish_device(device->fNode, name,
		WMI_HP_DEVICE_MODULE_NAME);
	if (status != B_OK) {
		gDeviceManager->free_id(WMI_HP_PATHID_GENERATOR, id);
		return status;
	}

	snprintf(name, sizeof(name), WMI_HP_LIGHT_BASENAME, id);
	gDeviceManager->publish_device(device->fNode, name,
		WMI_HP_DEVICE_MODULE_NAME);
	return B_OK;
}


driver_module_info gWMIHPDriverModule = {
	{
		WMI_HP_DRIVER_NAME,
		0,
		NULL
	},

	wmi_hp_support,
	wmi_hp_register_device,
	wmi_hp_init_driver,
	wmi_hp_uninit_driver,
	wmi_hp_register_child_devices,
	NULL,	// rescan
	NULL,	// removed
};


struct device_module_info gWMIHPDeviceModule = {
	{
		WMI_HP_DEVICE_MODULE_NAME,
		0,
		NULL
	},

	wmi_hp_init_device,
	wmi_hp_uninit_device,
	NULL,	// removed

	wmi_hp_open,
	wmi_hp_close,
	wmi_hp_free,
	wmi_hp_read,
	wmi_hp_write,
	NULL,	// io
	wmi_hp_control,
	NULL,	// select
	NULL	// deselect
};
