/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Which PCI devices get their lowest power state in S0ix, and which USB device
 * may wake the computer (docs/POWER.md, section 6). It needs no hardware, so
 * scripts/test-sleep-order.sh can test it.
 */
#ifndef _KERNEL_R5_SLEEP_POWER_H
#define _KERNEL_R5_SLEEP_POWER_H


#include <SupportDefs.h>

#include <r5_sleep_request.h>


/*!	Whether a function may go to D3hot at all, by its class (PCI Code and ID
	Assignment). These stay on:
	- the display: its driver decides, and it has no sleep yet;
	- memory, and what belongs to the system such as interrupt controllers;
	- bridges, but for the ports of PCI Express: what is behind the others (the
	host, ISA with the keyboard and the embedded controller) is still needed.
*/
static inline bool
r5_sleep_class_may_power_down(uint8 classBase, uint8 classSub, bool isPCIePort)
{
	switch (classBase) {
		case 0x03:	// display
		case 0x05:	// memory
		case 0x08:	// system
			return false;
		case 0x06:	// bridge
			return classSub == 0x04 && isPCIePort;
	}
	return true;
}


/*!	Powers down what is on \a bus, the devices behind a bridge before the bridge
	itself. A bridge stays on when anything behind it does, and when a device
	behind it may wake the computer: its signal has to get through. Returns
	whether the bridge above \a bus may go, too.

	Tree has First(bus), Next(node), Below(node), which is NULL without a bus,
	bool PowerDown(node), false when it stays on, and bool Wakes(node).
*/
template<typename Tree, typename Bus>
static bool
r5_sleep_power_down(Tree& tree, Bus* bus)
{
	bool allDown = true;
	for (typename Tree::Node* node = tree.First(bus); node != NULL;
			node = tree.Next(node)) {
		Bus* below = tree.Below(node);
		bool down = below == NULL || r5_sleep_power_down(tree, below);
		down = down && tree.PowerDown(node);
		if (!down || tree.Wakes(node))
			allDown = false;
	}
	return allDown;
}


/*!	What an interface of a USB device is for the wake: R5_WAKE_* or 0. Only the
	keyboards and mice of the boot protocol (HID 1.11, 4.2 and 4.3), which
	nearly all are.
*/
static inline uint32
r5_usb_wake_source(uint8 interfaceClass, uint8 interfaceSubclass,
	uint8 protocol)
{
	if (interfaceClass != 0x03 || interfaceSubclass != 0x01)
		return 0;
	if (protocol == 0x01)
		return R5_WAKE_KEYBOARD;
	return protocol == 0x02 ? R5_WAKE_POINTER : 0;
}


#endif	/* _KERNEL_R5_SLEEP_POWER_H */
