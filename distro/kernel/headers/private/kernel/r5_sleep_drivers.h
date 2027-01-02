/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Which drivers of the device tree can sleep, apart from the device manager,
 * so that scripts/test-sleep-order.sh can test it with the tree of a computer.
 *
 * A driver with a suspend and a resume hook can sleep, one with only one of
 * them cannot. A driver without hooks can when it is a layer without hardware
 * of its own: what is below it in the tree answers for the hardware. One that
 * sits directly on a device needs the hooks, unless it is in the list of
 * drivers that have nothing to put to sleep.
 */
#ifndef _KERNEL_R5_SLEEP_DRIVERS_H
#define _KERNEL_R5_SLEEP_DRIVERS_H


#include <SupportDefs.h>

#include <string.h>


// The nodes that stand for a piece of hardware, or a piece of a virtual one
static const char* const kR5SleepDeviceNodes[] = {
	"bus_managers/acpi/driver_v1",
	"bus_managers/i2c/device/driver_v1",
	"bus_managers/pci/driver_v1",
	"bus_managers/usb/device/driver_v1",
	"bus_managers/virtio/device/v1"
};

// Drivers that sit on a device and have nothing to put to sleep
static const char* const kR5SleepStatelessDrivers[] = {
	// A device of ACPI below another one, as nearly all are. It only gives
	// access to the firmware's methods; the firmware restores itself in _WAK.
	"bus_managers/acpi/driver_v1",
	// The note that an old-style driver uses a PCI function. The PCI bus
	// manager asks whether that driver has a sleep hook (PCI::CheckSleep()).
	"bus_managers/pci/legacy_v1",
	// A USB device behind a hub; its host controller sets it up again.
	"bus_managers/usb/device/driver_v1",
	// The same goes for a USB network card of this kind. All that it was told
	// is which alternate settings to use, and the host controller repeats that.
	"drivers/network/usb_ecm/driver_v1",
	// They only give access to the configuration space.
	"busses/pci/ecam/driver_v1",
	"busses/pci/x86/driver_v1",
	// They only call methods of the firmware or pass its messages on.
	"drivers/display/acpi_video/driver_v1",
	"drivers/power/acpi_ac/driver_v1",
	"drivers/power/acpi_battery/driver_v1",
	"drivers/power/acpi_embedded_controller/driver_v1",
	"drivers/power/acpi_thermal/driver_v1",
	"drivers/sensor/acpi_als/driver_v1",
	// It writes the number of the register before each read, and nothing else.
	"drivers/power/amd_thermal/driver_v1"
};


template<size_t kCount>
static inline bool
r5_sleep_is_in_list(const char* const (&list)[kCount], const char* name)
{
	for (size_t i = 0; i < kCount; i++) {
		if (strcmp(list[i], name) == 0)
			return true;
	}
	return false;
}


/*!	Whether the driver \a name can sleep. \a parent is the driver of the node
	above it, NULL for the root.
*/
static inline bool
r5_sleep_driver_can_sleep(const char* name, const char* parent, bool suspend,
	bool resume)
{
	if (suspend || resume)
		return suspend && resume;
	return parent == NULL
		|| !r5_sleep_is_in_list(kR5SleepDeviceNodes, parent)
		|| r5_sleep_is_in_list(kR5SleepStatelessDrivers, name);
}


/*!	Visits \a node and everything below it, children first. Calls
	tree.Refuse(node) for every driver that cannot sleep and goes on, so that
	all of them are known at once. Returns how many drivers have hooks.
	tree.IsInitialized() is false for a node whose driver is not loaded; it
	holds no hardware then.
*/
template<typename Tree>
static int32
r5_sleep_walk_drivers(Tree& tree, typename Tree::Node* node,
	const char* parent = NULL)
{
	int32 hooks = 0;
	for (typename Tree::Node* child = tree.FirstChild(node); child != NULL;
			child = tree.NextChild(node, child)) {
		hooks += r5_sleep_walk_drivers(tree, child, tree.Name(node));
	}

	if (!tree.IsInitialized(node))
		return hooks;
	if (!r5_sleep_driver_can_sleep(tree.Name(node), parent,
			tree.HasSuspend(node), tree.HasResume(node))) {
		tree.Refuse(node);
	} else if (tree.HasSuspend(node))
		hooks++;
	return hooks;
}


#endif	/* _KERNEL_R5_SLEEP_DRIVERS_H */
