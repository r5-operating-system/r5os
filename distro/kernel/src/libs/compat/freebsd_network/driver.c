/*
 * Copyright 2007-2010, Axel Dörfler. All rights reserved.
 * Copyright 2009-2022, Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 */


#include "device.h"
#include "sysinit.h"

#include <stdlib.h>
#include <sys/sockio.h>

#include <Drivers.h>
#include <ether_driver.h>

#include <compat/sys/haiku-module.h>

#include <compat/sys/bus.h>
#include <compat/sys/mbuf.h>
#include <compat/net/ethernet.h>

#include <dev/usb/usb.h>
#include <dev/usb/usbdi.h>
#include <dev/usb/usb_device.h>


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <compat/net/if.h>
#include <compat/net/if_media.h>
#include <compat/net/if_var.h>
#include <compat/sys/sockio.h>

#include <r5_sleep.h>
#include <r5_usb.h>
// SPDX-SnippetEnd

//#define TRACE_DRIVER
#ifdef TRACE_DRIVER
#	define TRACE(x) dprintf x
#else
#	define TRACE(x)
#endif


static struct {
	driver_t* driver;
	int bus;
	struct pci_info pci_info;

	void* compat_device;
	void (*prepare_attach)(void*, device_t);
	void (*free_compat_device)(void*);
} sProbedDevices[MAX_DEVICES];

const char* gDeviceNameList[MAX_DEVICES + 1];
struct ifnet* gDevices[MAX_DEVICES];
int32 gDeviceCount;


status_t
init_root_device(device_t *_root, int bus_type)
{
	static driver_t sRootDriverPCI = {
		"pci",
		NULL,
		sizeof(struct root_device_softc),
	};
	static driver_t sRootDriverUSB = {
		"uhub",
		NULL,
		sizeof(struct root_device_softc),
	};

	device_t root = device_add_child(NULL, NULL, 0);
	if (root == NULL)
		return B_NO_MEMORY;

	root->softc = malloc(sizeof(struct root_device_softc));
	if (root->softc == NULL) {
		device_delete_child(NULL, root);
		return B_NO_MEMORY;
	}

	bzero(root->softc, sizeof(struct root_device_softc));

	if (bus_type == BUS_pci)
		root->driver = &sRootDriverPCI;
	else if (bus_type == BUS_uhub)
		root->driver = &sRootDriverUSB;
	else
		panic("unknown bus type");
	((struct root_device_softc*)root->softc)->bus = bus_type;

	root->root = root;

	if (_root != NULL)
		*_root = root;

	return B_OK;
}


static status_t
add_child_device(driver_t* driver, device_t root, device_t* _child)
{
	device_t child = device_add_child(root, NULL, 0);
	if (child == NULL)
		return B_ERROR;

	strlcpy(child->device_name, driver->name, sizeof(child->device_name));
	if (device_set_driver(child, driver) != 0)
		return B_ERROR;

	if (_child != NULL)
		*_child = child;

	return B_OK;
}


static void
uninit_probed_devices()
{
	for (int p = 0; sProbedDevices[p].bus != BUS_INVALID; p++) {
		if (sProbedDevices[p].bus == BUS_pci) {
			gPci->unreserve_device(sProbedDevices[p].pci_info.bus,
				sProbedDevices[p].pci_info.device, sProbedDevices[p].pci_info.function,
				gDriverName, NULL);
		} else {
			sProbedDevices[p].free_compat_device(sProbedDevices[p].compat_device);
		}
	}
}


void
report_probed_device(int bus, void* compat_device, driver_t* driver,
	void (*prepare_attach)(void*, device_t), void (*free_compat_device)(void*))
{
	int p = 0;
	while (sProbedDevices[p].bus != BUS_INVALID && p < MAX_DEVICES)
		p++;
	if (p == MAX_DEVICES) {
		free_compat_device(compat_device);
		return;
	}

	sProbedDevices[p].bus = bus;
	sProbedDevices[p].driver = driver;
	sProbedDevices[p].compat_device = compat_device;
	sProbedDevices[p].prepare_attach = prepare_attach;
	sProbedDevices[p].free_compat_device = free_compat_device;

	if ((p + 1) < MAX_DEVICES)
		sProbedDevices[p + 1].bus = BUS_INVALID;
}


//	#pragma mark - Haiku Driver API


status_t
_fbsd_init_hardware_pci(driver_t* drivers[])
{
	status_t status;
	int i = 0;
	pci_info* info;
	device_t root;

	int p = 0;
	while (sProbedDevices[p].bus != BUS_INVALID)
		p++;

	status = init_pci();
	if (status != B_OK)
		return status;

	status = init_root_device(&root, BUS_pci);
	if (status != B_OK)
		return status;

	bool found = false;
	for (info = get_device_pci_info(root); gPci->get_nth_pci_info(i, info) == B_OK; i++) {
		int best = 0;
		driver_t* driver = NULL;

		struct device device = {};
		device.parent = root;
		device.root = root;

		driver = __haiku_probe_drivers(&device, drivers);
		if (driver == NULL)
			continue;

		// We've found a driver; now try to reserve the device and store it
		if (gPci->reserve_device(info->bus, info->device, info->function,
				gDriverName, NULL) != B_OK) {
			dprintf("%s: Failed to reserve PCI:%d:%d:%d\n",
				gDriverName, info->bus, info->device, info->function);
			continue;
		}
		sProbedDevices[p].bus = BUS_pci;
		sProbedDevices[p].driver = driver;
		sProbedDevices[p].pci_info = *info;
		found = true;
		p++;
	}
	sProbedDevices[p].bus = BUS_INVALID;

	device_delete_child(NULL, root);

	if (found)
		return B_OK;

	uninit_pci();
	return B_NOT_SUPPORTED;
}


status_t
_fbsd_init_hardware()
{
	sProbedDevices[0].bus = BUS_INVALID;

	__haiku_init_hardware();

	return (sProbedDevices[0].bus != BUS_INVALID) ? B_OK : B_NOT_SUPPORTED;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// The devices with a sleep hook, by their root device, and whether their
// interface goes up again after the sleep, with which speed.
static device_t sSleepRoots[MAX_DEVICES];
static bool sDownForSleep[MAX_DEVICES];
static int sMediaForSleep[MAX_DEVICES];
static bool sRanBeforeSleep[MAX_DEVICES];
static bool sHasSleepCheck = false;
static void* sSleepUSBDevices[MAX_DEVICES];
	// what usb.cpp attached

// in usb.cpp, which only the drivers of USB cards have
bool is_usb_device_connected(void* compatDevice, char* name, size_t size)
	__attribute__((weak));

// in ieee80211_haiku.cpp, which only the Wi-Fi drivers have: after the interface
// \a cookie went down for a sleep, or before it goes up again
status_t wlan_sleep(void* cookie, bool resume) __attribute__((weak));

// in bus.cpp
void bus_hold_interrupts(device_t root, bool hold);


/*!	Puts the interface of one device to sleep and wakes it. It goes down for
	the sleep, which stops the hardware, and is set up again after it. The
	suspend method of a wired card is not called: it arms wake on LAN, which
	wakes the computer again right away, and the device loses its power anyway.
	That of a Wi-Fi card is, as in FreeBSD. The drivers from OpenBSD have none:
	there, too, their interface goes down and up.

	Going up loads the firmware of a Wi-Fi card again, from the disk, which is
	awake by then. The network is joined again as after any lost connection: by
	the supplicant, or by the OpenBSD stack, which still has the key.

	Locks: Giant for the interface's own calls, as in compat_open(). Like in
	FreeBSD, the resume method is called without it. Interrupts stay on, but
	from the end of the suspend method to the start of the resume method the
	interrupt handlers of the driver are not called: another device on the same
	line may wake first, when this one does not answer yet. The
	stack may still send meanwhile; an interface that is down drops that.
*/
static status_t
sleep_hook(void* cookie, bool resume)
{
	device_t root = (device_t)cookie;
	device_t child = NULL;
	status_t status = B_OK;
	const bool wireless = HAIKU_DRIVER_REQUIRES(FBSD_WLAN_FEATURE);
	pci_info* info;
	uint32 id, command;
	int32 i;

	if (!resume) {
		for (i = 0; i < gDeviceCount; i++) {
			struct ifnet* ifp = gDevices[i];
			struct ifmediareq media;
			if (ifp == NULL || ifp->root_device != root)
				continue;

			sDownForSleep[i] = false;
			sRanBeforeSleep[i] = (ifp->if_drv_flags & IFF_DRV_RUNNING) != 0;
			if (ifp->if_ioctl == NULL || (ifp->if_flags & IFF_UP) == 0)
				continue;

			IFF_LOCKGIANT(ifp);
			sMediaForSleep[i] = IFM_MAKEWORD(IFM_ETHER, IFM_AUTO, 0, 0);
			memset(&media, 0, sizeof(media));
			if (!wireless && ifp->if_ioctl(ifp, SIOCGIFMEDIA, (caddr_t)&media) == 0
				&& media.ifm_current != 0) {
				sMediaForSleep[i] = media.ifm_current;
			}
			ifp->if_flags &= ~IFF_UP;
			ifp->if_ioctl(ifp, SIOCSIFFLAGS, NULL);
			IFF_UNLOCKGIANT(ifp);
			sDownForSleep[i] = true;
		}
		if (!wireless) {
			bus_hold_interrupts(root, true);
			return B_OK;
		}

		for (i = 0; i < gDeviceCount; i++) {
			if (gDevices[i] != NULL && gDevices[i]->root_device == root
				&& wlan_sleep != NULL) {
				wlan_sleep(gDevices[i], false);
			}
		}
		while ((child = list_get_next_item(&root->children, child)) != NULL) {
			int error;
			if (!device_is_attached(child)
				|| child->methods.device_suspend == NULL) {
				continue;
			}
			error = child->methods.device_suspend(child);
			if (error != 0) {
				dprintf("%s: %s does not go to sleep: %d\n", gDriverName,
					device_get_nameunit(child), error);
				sleep_hook(cookie, true);
				return B_ERROR;
			}
		}
		bus_hold_interrupts(root, true);
		return B_OK;
	}

	// Most resume methods return nothing useful. They are not called for a card
	// that is not there or has no registers; its interface stays down.
	info = get_device_pci_info(root);
	id = gPci->read_pci_config(info->bus, info->device, info->function,
		PCI_vendor_id, 4);
	command = gPci->read_pci_config(info->bus, info->device, info->function,
		PCI_command, 2);
	if (id != (((uint32)info->device_id << 16) | info->vendor_id)
		|| (command & (PCI_command_io | PCI_command_memory)) == 0) {
		dprintf("%s: the card does not answer after the sleep: it is %#x, "
			"command %#x\n", gDriverName, (unsigned)id, (unsigned)command);
		return B_DEV_NOT_READY;
	}
	bus_hold_interrupts(root, false);

	while ((child = list_get_next_item(&root->children, child)) != NULL) {
		int error;
		if (!device_is_attached(child)
			|| child->methods.device_resume == NULL) {
			continue;
		}
		error = child->methods.device_resume(child);
		if (error != 0) {
			dprintf("%s: %s does not resume: %d\n", gDriverName,
				device_get_nameunit(child), error);
			status = B_ERROR;
		}
	}

	// Start the interface again the same way it is started when opened:
	// resuming alone does not always get the hardware going again. One that
	// was down is stopped, as the resume method may have started it.
	for (i = 0; i < gDeviceCount; i++) {
		struct ifnet* ifp = gDevices[i];
		int error;
		if (ifp == NULL || ifp->root_device != root || ifp->if_ioctl == NULL)
			continue;

		if (wireless && wlan_sleep != NULL)
			wlan_sleep(ifp, true);

		IFF_LOCKGIANT(ifp);
		if (sDownForSleep[i]) {
			struct ifreq request;
			memset(&request, 0, sizeof(request));
			request.ifr_media = sMediaForSleep[i];
			if (!wireless)
				ifp->if_ioctl(ifp, SIOCSIFMEDIA, (caddr_t)&request);
			ifp->if_flags |= IFF_UP;
			sDownForSleep[i] = false;
		}
		error = ifp->if_ioctl(ifp, SIOCSIFFLAGS, NULL);
		if ((ifp->if_flags & IFF_UP) != 0
			&& (ifp->if_drv_flags & IFF_DRV_RUNNING) == 0
			&& (!wireless || sRanBeforeSleep[i])) {
			dprintf("%s: the interface does not start after the sleep: %d\n",
				gDriverName, error);
			// The switch that turns the radio off can have been used: that is
			// EPERM, and the FreeBSD stack does not say why. The card itself
			// did answer.
			if (status == B_OK && (!wireless || (error != 0 && error != EPERM)))
				status = B_ERROR;
		}
		IFF_UNLOCKGIANT(ifp);
	}
	return status;
}


/*!	Registers a sleep hook for a PCI device that can come back from a sleep.
	Without a hook the computer stays awake and names the driver: a driver
	without a resume method, except those from OpenBSD (sleep_hook()).
*/
static void
register_sleep_hook(device_t root, device_t device)
{
	pci_info* info = get_device_pci_info(root);
	r5_sleep_pci_device pciDevice;
	int32 i;

	if (HAIKU_DRIVER_REQUIRES(OBSD_WLAN) != OBSD_WLAN
		&& (device->methods.device_suspend == NULL
			|| device->methods.device_resume == NULL)) {
		return;
	}
	for (i = 0; i < MAX_DEVICES && sSleepRoots[i] != NULL; i++)
		;
	if (i == MAX_DEVICES)
		return;

	pciDevice.bus = info->bus;
	pciDevice.device = info->device;
	pciDevice.function = info->function;
	if (r5_register_sleep_hook(gDriverName, &pciDevice, &sleep_hook, root)
			== B_OK) {
		sSleepRoots[i] = root;
	}
}


/*!	A USB device is not in the device tree and has no hook yet. The driver stays
	when its device is pulled out; then there is nothing to keep awake for.
*/
static status_t
usb_sleep_check(void* cookie, char* reason, size_t size)
{
	status_t result = B_OK;
	int32 i;
	for (i = 0; i < MAX_DEVICES && sSleepUSBDevices[i] != NULL; i++) {
		char name[R5_USB_NAME_LENGTH];
		if (!is_usb_device_connected(sSleepUSBDevices[i], name, sizeof(name)))
			continue;
		r5_sleep_refuse(reason, size, "the USB device \"%s\" cannot sleep "
			"(driver %s)", name, gDriverName);
		result = B_NOT_SUPPORTED;
	}
	return result;
}


static void
register_usb_sleep_check(void* compatDevice)
{
	int32 i;
	for (i = 0; i < MAX_DEVICES && sSleepUSBDevices[i] != NULL; i++)
		;
	if (i == MAX_DEVICES)
		return;
	sSleepUSBDevices[i] = compatDevice;
	if (!sHasSleepCheck)
		sHasSleepCheck = r5_register_sleep_check(&usb_sleep_check, NULL) == B_OK;
}


static void
unregister_sleep_hooks()
{
	int32 i;

	if (sHasSleepCheck) {
		r5_unregister_sleep_check(&usb_sleep_check, NULL);
		sHasSleepCheck = false;
	}
	memset(sSleepUSBDevices, 0, sizeof(sSleepUSBDevices));
	for (i = 0; i < MAX_DEVICES && sSleepRoots[i] != NULL; i++) {
		r5_unregister_sleep_hook(&sleep_hook, sSleepRoots[i]);
		sSleepRoots[i] = NULL;
	}
}
// SPDX-SnippetEnd


status_t
_fbsd_init_drivers()
{
	status_t status = init_mutexes();
	if (status < B_OK)
		goto err2;

	status = init_mbufs();
	if (status < B_OK)
		goto err3;

	status = init_callout();
	if (status < B_OK)
		goto err4;

	if (HAIKU_DRIVER_REQUIRES(FBSD_TASKQUEUES)) {
		status = init_taskqueues();
		if (status < B_OK)
			goto err5;
	}

	init_sysinit();

	status = init_wlan_stack();
	if (status < B_OK)
		goto err6;

	// Always hold the giant lock during attach.
	mtx_lock(&Giant);

	for (int p = 0; sProbedDevices[p].bus != BUS_INVALID; p++) {
		device_t root, device = NULL;
		status = init_root_device(&root, sProbedDevices[p].bus);
		if (status != B_OK)
			break;

		status = add_child_device(sProbedDevices[p].driver, root, &device);
		if (status != B_OK)
			break;

		if (sProbedDevices[p].bus == BUS_pci) {
			pci_info* info = get_device_pci_info(root);
			*info = sProbedDevices[p].pci_info;
		} else {
			sProbedDevices[p].prepare_attach(sProbedDevices[p].compat_device, device);
		}

		// some drivers expect probe() to be called before attach()
		// (i.e. they set driver softc in probe(), etc.)
		if (device->methods.device_probe(device) >= 0
				&& device_attach(device) == 0) {
			dprintf("%s: init_driver(%p)\n", gDriverName,
				sProbedDevices[p].driver);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			if (sProbedDevices[p].bus == BUS_pci)
				register_sleep_hook(root, device);
			else
				register_usb_sleep_check(sProbedDevices[p].compat_device);
			// SPDX-SnippetEnd
		} else
			device_delete_child(NULL, root);
	}

	mtx_unlock(&Giant);

	if (gDeviceCount > 0)
		return B_OK;

	if (status == B_OK)
		status = B_ERROR;

err7:
	uninit_wlan_stack();
err6:
	uninit_sysinit();
	if (HAIKU_DRIVER_REQUIRES(FBSD_TASKQUEUES))
		uninit_taskqueues();
err5:
	uninit_callout();
err4:
	uninit_mbufs();
err3:
	uninit_mutexes();
err2:
	uninit_probed_devices();

	if (uninit_usb != NULL)
		uninit_usb();
	uninit_pci();

	return status;
}


status_t
_fbsd_uninit_drivers()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	unregister_sleep_hooks();
	// SPDX-SnippetEnd
	for (int i = 0; i < gDeviceCount; i++)
		device_delete_child(NULL, gDevices[i]->root_device);

	uninit_wlan_stack();
	uninit_sysinit();
	if (HAIKU_DRIVER_REQUIRES(FBSD_TASKQUEUES))
		uninit_taskqueues();
	uninit_callout();
	uninit_mbufs();
	uninit_mutexes();

	uninit_probed_devices();

	if (uninit_usb != NULL)
		uninit_usb();
	uninit_pci();

	return B_OK;
}
