/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "R5UsbPrinters.h"

#include <string.h>

#include <Autolock.h>
#include <Catalog.h>
#include <Directory.h>
#include <Entry.h>
#include <FindDirectory.h>
#include <Node.h>
#include <Path.h>
#include <String.h>
#include <StringList.h>

#include <pr_server.h>

#include "R5PrintNotify.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "PrintServerApp"


static const uint8 kPrinterClass = 0x07;
static const uint8 kPrinterSubclass = 0x01;
static const uint8 kGetDeviceId = 0x00;
	// class request, interface, device to host (USB printer class 1.1)
static const uint8 kClassInterfaceIn = 0xA1;
static const char* kUsbTransport = "USB Port";


/*!	"MFG:HP;MDL:LaserJet M110;CMD:PCL,PJL;" -> one value, by any of its
	long or short keys.
*/
static BString
device_id_value(const BString& deviceId, const char* longKey,
	const char* shortKey)
{
	BStringList fields;
	deviceId.Split(";", true, fields);
	for (int32 i = 0; i < fields.CountStrings(); i++) {
		BString field = fields.StringAt(i);
		field.Trim();
		int32 colon = field.FindFirst(':');
		if (colon <= 0)
			continue;
		BString key;
		field.CopyInto(key, 0, colon);
		key.Trim();
		if (key.ICompare(longKey) == 0 || key.ICompare(shortKey) == 0) {
			BString value;
			field.CopyInto(value, colon + 1, field.Length() - colon - 1);
			value.Trim();
			return value;
		}
	}
	return BString();
}


static bool
is_added(const BString& port)
{
	BPath path;
	if (find_directory(B_USER_PRINTERS_DIRECTORY, &path) != B_OK)
		return false;
	BDirectory printers(path.Path());
	BEntry entry;
	while (printers.GetNextEntry(&entry) == B_OK) {
		BNode node(&entry);
		BString transport, address;
		if (node.ReadAttrString(PSRV_PRINTER_ATTR_TRANSPORT, &transport)
				== B_OK
			&& transport == kUsbTransport
			&& node.ReadAttrString(PSRV_PRINTER_ATTR_TRANSPORT_ADDR, &address)
				== B_OK
			&& address == port) {
			return true;
		}
	}
	return false;
}


R5UsbPrinters::R5UsbPrinters()
	:
	fLock("usb printers")
{
}


/*static*/ BString
R5UsbPrinters::PortFor(const BUSBDevice* device)
{
	BString port = device->SerialNumberString();
	if (port.Length() == 0)
		port << device->VendorID() << "/" << device->ProductID();
	return port;
}


status_t
R5UsbPrinters::DeviceAdded(BUSBDevice* device)
{
	const BUSBConfiguration* config = device->ActiveConfiguration();
	if (config == NULL)
		return B_ERROR;

	const BUSBInterface* printer = NULL;
	for (uint32 i = 0; printer == NULL && i < config->CountInterfaces(); i++) {
		const BUSBInterface* interface = config->InterfaceAt(i);
		for (uint32 a = 0; a < interface->CountAlternates(); a++) {
			const BUSBInterface* alternate = interface->AlternateAt(a);
			if (alternate != NULL && alternate->Class() == kPrinterClass
				&& alternate->Subclass() == kPrinterSubclass) {
				printer = alternate;
				break;
			}
		}
	}
	// Not ours: say B_ERROR, and the roster forgets the device.
	if (printer == NULL)
		return B_ERROR;

	// IEEE 1284 device ID: two bytes of length (big endian, including
	// themselves), then "KEY:value;" text.
	uint8 buffer[1024];
	BString deviceId;
	ssize_t length = device->ControlTransfer(
		kClassInterfaceIn, kGetDeviceId,
		config->Index(), (printer->Index() << 8) | printer->AlternateIndex(),
		sizeof(buffer), buffer);
	if (length > 2) {
		size_t size = ((size_t)buffer[0] << 8) | buffer[1];
		if (size > (size_t)length)
			size = length;
		if (size > 2)
			deviceId.SetTo((const char*)buffer + 2, size - 2);
	}

	BString make = device_id_value(deviceId, "MANUFACTURER", "MFG");
	BString model = device_id_value(deviceId, "MODEL", "MDL");
	if (make.Length() == 0)
		make = device->ManufacturerString();
	if (model.Length() == 0)
		model = device->ProductString();
	// "HP" + "HP LaserJet M110" is "HP LaserJet M110", not "HP HP …".
	BString name = model;
	if (make.Length() > 0 && model.IFindFirst(make) != 0) {
		name = make;
		if (model.Length() > 0)
			name << " " << model;
	}
	if (name.Length() == 0)
		name = B_TRANSLATE("USB printer");

	BString port = PortFor(device);
	bool added = is_added(port);

	BMessage entry('prnt');
	entry.AddString("port", port);
	entry.AddString("transport", kUsbTransport);
	entry.AddString("name", name);
	entry.AddString("make", make);
	entry.AddString("model", model);
	entry.AddString("languages",
		device_id_value(deviceId, "COMMAND SET", "CMD"));
	{
		BAutolock lock(fLock);
		fPrinters.RemoveName(device->Location());
		fPrinters.AddMessage(device->Location(), &entry);
	}

	if (!added) {
		BString text(B_TRANSLATE("%printer% is connected with USB. Add it?"));
		text.ReplaceAll("%printer%", name);
		BString id;
		id.SetToFormat("printer found usb %s", port.String());
		r5_print_notify(B_INFORMATION_NOTIFICATION,
			B_TRANSLATE("Printer found"), text, id, NULL, kUsbTransport,
			port);
	}
	return B_OK;
}


void
R5UsbPrinters::DeviceRemoved(BUSBDevice* device)
{
	BAutolock lock(fLock);
	fPrinters.RemoveName(device->Location());
}


void
R5UsbPrinters::GetPrinters(BMessage& reply)
{
	BAutolock lock(fLock);
	char* name;
	type_code type;
	for (int32 i = 0; fPrinters.GetInfo(B_MESSAGE_TYPE, i, &name, &type)
			== B_OK; i++) {
		BMessage entry;
		if (fPrinters.FindMessage(name, &entry) != B_OK)
			continue;
		entry.RemoveName("added");
		entry.AddBool("added", is_added(entry.GetString("port", "")));
		reply.AddMessage("printer", &entry);
	}
}
