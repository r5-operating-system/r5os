/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Watches for USB printers (interface class 7, subclass 1). It reads each
 * printer's IEEE 1284 device ID (its own make, model and languages), keeps
 * the list for the Printers page (R5_PSRV_LIST_USB), and notifies
 * "Printer found" when a printer that is not added yet is plugged in.
 */
#ifndef R5_USB_PRINTERS_H
#define R5_USB_PRINTERS_H


#include <Locker.h>
#include <Message.h>
#include <USBKit.h>


class R5UsbPrinters : public BUSBRoster {
public:
								R5UsbPrinters();

	virtual	status_t			DeviceAdded(BUSBDevice* device);
	virtual	void				DeviceRemoved(BUSBDevice* device);

			// One "printer" message per connected printer: "port" (the
			// USB Port transport's address), "name", "make", "model",
			// "languages" (the 1284 command set) and "added" (bool).
			void				GetPrinters(BMessage& reply);

	// The USB Port transport names a printer by its serial number, or by
	// "<vendor>/<product>" when it has none.
	static	BString				PortFor(const BUSBDevice* device);

private:
			BLocker				fLock;
			BMessage			fPrinters;
				// device path -> "printer" message
};


#endif	// R5_USB_PRINTERS_H
