/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _KERNEL_R5_PCI_EXTENDED_H
#define _KERNEL_R5_PCI_EXTENDED_H


/*!	The extended configuration space of a PCI Express function over a sleep in
	which R5 powers the devices down itself (docs/POWER.md, section 6). A
	function that resets on its way back from D3hot, or that lost its power,
	forgets it, and in S0ix no firmware sets it up again.

	The registers and their places are those of the PCI Express Base
	Specification 5.0, chapter 7. No hardware is needed here, so
	scripts/test-sleep-order.sh can test it. Access has:
		uint32 Read(Node* node, uint16 offset, uint8 size);
		void Write(Node* node, uint16 offset, uint8 size, uint32 value);
		r5_pci_extended_state& State(Node* node);
		uint16 LinkControl(Node* node);
			// the offset of the link control register, 0 without a link
		uint16 SavedLinkControl(Node* node);
		Node* First(Bus* bus);
		Node* Next(Node* node);
		void Report(Node* node, const char* name, uint32 found, uint32 saved,
			bool isBack);
*/


#include <string.h>

#include <SupportDefs.h>


enum r5_pci_extended_use {
	R5_PCI_LINK,
		// by r5_pci_restore_link(): both ends of the link take part
	R5_PCI_RESTORED,
	R5_PCI_ROOT_PORT,
		// restored, and only there in a root port
	R5_PCI_REPORTED
		// R5 does not set it up again, but says so when it is lost
};

struct r5_pci_extended_register {
	uint16				capability;
	uint16				offset;
	uint8				size;
	r5_pci_extended_use	use;
	uint32				mask;
		// the bits that software sets
	const char*			name;
};

static const r5_pci_extended_register kR5PCIExtended[] = {
	// The first two have to stay the first two.
	{ 0x001e, 0x08, 4, R5_PCI_LINK, 0xffffffff, "L1 substates" },
	{ 0x001e, 0x0c, 4, R5_PCI_LINK, 0xffffffff, "L1 substates (time)" },
	{ 0x0018, 0x04, 4, R5_PCI_RESTORED, 0xffffffff, "LTR" },
	{ 0x000d, 0x06, 2, R5_PCI_RESTORED, 0xffff, "ACS" },
	{ 0x0001, 0x08, 4, R5_PCI_RESTORED, 0xffffffff, "AER, mask" },
	{ 0x0001, 0x0c, 4, R5_PCI_RESTORED, 0xffffffff, "AER, severity" },
	{ 0x0001, 0x14, 4, R5_PCI_RESTORED, 0xffffffff, "AER, corrected mask" },
	{ 0x0001, 0x18, 4, R5_PCI_RESTORED, 0x00000540, "AER, control" },
	{ 0x0001, 0x2c, 4, R5_PCI_ROOT_PORT, 0x00000007, "AER, root port" },
	{ 0x000f, 0x06, 2, R5_PCI_REPORTED, 0xffff, "ATS" },
	{ 0x0010, 0x08, 2, R5_PCI_REPORTED, 0xffff, "virtual functions" },
	{ 0x0013, 0x04, 2, R5_PCI_REPORTED, 0xffff, "page requests" },
	{ 0x0015, 0x08, 4, R5_PCI_REPORTED, 0xffffffff, "resizable BAR" },
	{ 0x001b, 0x06, 2, R5_PCI_REPORTED, 0xffff, "PASID" },
	{ 0x001d, 0x06, 2, R5_PCI_REPORTED, 0xffff, "DPC" },
	{ 0x001f, 0x08, 4, R5_PCI_REPORTED, 0xffffffff, "PTM" }
};

enum {
	kR5PCIExtendedCount = sizeof(kR5PCIExtended) / sizeof(kR5PCIExtended[0]),
	kR5PCIL1Control = 0,
	kR5PCIL1Time = 1,

	kR5PCIL1Enable = 0x0f,
		// in the first control register of the L1 substates: which are on
	kR5PCIASPM = 0x03
		// in the link control register
};

struct r5_pci_extended_state {
	bool	saved;
	uint16	offsets[kR5PCIExtendedCount];
		// 0: the function does not have it
	uint32	values[kR5PCIExtendedCount];
};


/*!	Only for a function with the capability of PCI Express. */
template<typename Access, typename Node>
static void
r5_pci_save_extended(Access& access, Node* node, bool isRootPort)
{
	r5_pci_extended_state& state = access.State(node);
	memset(&state, 0, sizeof(state));
	state.saved = true;

	uint16 capability = 0x100;
	for (int32 i = 0; capability >= 0x100 && i < 48; i++) {
		const uint32 header = access.Read(node, capability, 4);
		if (header == 0 || header == 0xffffffff)
			return;
		for (int32 j = 0; j < kR5PCIExtendedCount; j++) {
			const r5_pci_extended_register& entry = kR5PCIExtended[j];
			if (entry.capability != (header & 0xffff) || state.offsets[j] != 0
				|| (entry.use == R5_PCI_ROOT_PORT && !isRootPort)
				|| capability + entry.offset + entry.size > 0x1000) {
				continue;
			}
			state.offsets[j] = capability + entry.offset;
			state.values[j] = access.Read(node, state.offsets[j], entry.size);
		}
		capability = (header >> 20) & ~3;
	}
}


template<typename Access, typename Node>
static bool
r5_pci_extended_differs(Access& access, Node* node, int32 index, uint32* _found)
{
	const r5_pci_extended_state& state = access.State(node);
	if (!state.saved || state.offsets[index] == 0)
		return false;
	*_found = access.Read(node, state.offsets[index],
		kR5PCIExtended[index].size);
	return ((*_found ^ state.values[index]) & kR5PCIExtended[index].mask) != 0;
}


/*!	Everything but the L1 substates, which follow with the link. Writes nothing
	that is still there. Before LTR is turned on in the device control register,
	because it uses the limits.
*/
template<typename Access, typename Node>
static void
r5_pci_restore_extended(Access& access, Node* node)
{
	const r5_pci_extended_state& state = access.State(node);
	for (int32 i = 0; i < kR5PCIExtendedCount; i++) {
		uint32 found;
		if (!r5_pci_extended_differs(access, node, i, &found))
			continue;
		const r5_pci_extended_use use = kR5PCIExtended[i].use;
		if (use == R5_PCI_LINK)
			continue;
		uint32 now;
		if (use != R5_PCI_REPORTED) {
			access.Write(node, state.offsets[i], kR5PCIExtended[i].size,
				state.values[i]);
		}
		access.Report(node, kR5PCIExtended[i].name, found, state.values[i],
			!r5_pci_extended_differs(access, node, i, &now));
	}
}


template<typename Access, typename Node>
static void
r5_pci_set_aspm(Access& access, Node* node, bool on)
{
	const uint16 offset = access.LinkControl(node);
	if (offset == 0)
		return;
	const uint16 control = access.Read(node, offset, 2);
	const uint16 wanted = (control & ~kR5PCIASPM)
		| (on ? access.SavedLinkControl(node) & kR5PCIASPM : 0);
	if (control != wanted)
		access.Write(node, offset, 2, wanted);
}


template<typename Access, typename Node>
static void
r5_pci_set_l1(Access& access, Node* node, bool on)
{
	const r5_pci_extended_state& state = access.State(node);
	const uint16 offset = state.offsets[kR5PCIL1Control];
	if (offset == 0)
		return;
	if (!on) {
		access.Write(node, offset, 4,
			access.Read(node, offset, 4) & ~(uint32)kR5PCIL1Enable);
		return;
	}
	access.Write(node, offset, 4, state.values[kR5PCIL1Control]);
}


/*!	The times and limits may only change while no substate is on. */
template<typename Access, typename Node>
static void
r5_pci_set_l1_values(Access& access, Node* node)
{
	const r5_pci_extended_state& state = access.State(node);
	if (state.offsets[kR5PCIL1Control] == 0)
		return;
	access.Write(node, state.offsets[kR5PCIL1Time], 4,
		state.values[kR5PCIL1Time]);
	access.Write(node, state.offsets[kR5PCIL1Control], 4,
		state.values[kR5PCIL1Control] & ~(uint32)kR5PCIL1Enable);
}


/*!	Whether a port of this type (PCI Express capabilities register) is the upper
	end of a link: the root port, the downstream port of a switch and the bridge
	from PCI. The upstream port of a switch is the lower end of the link above
	it, and has no link to the ports on its own bus.
*/
static inline bool
r5_pci_is_above_link(uint8 type)
{
	return type == 4 || type == 6 || type == 8;
}


/*!	The power saving of the link between \a port (r5_pci_is_above_link()) and the
	device on \a bus, once both have the rest of their configuration. When an L1
	substate was lost at either end: ASPM off, the substates off at both, their
	values, and then all of it on again. On goes from the port to the device,
	off the other way. ASPM comes last in any case: the PCI bus manager left it
	off where the link control register was lost.
*/
template<typename Access, typename Node, typename Bus>
static void
r5_pci_restore_link(Access& access, Node* port, Bus* bus)
{
	struct lost_register {
		Node*	node;
		int32	index;
		uint32	found;
	};
	lost_register lost[18];
		// the port and eight functions, two each
	int32 count = 0;
	for (Node* node = port; node != NULL;
			node = node == port ? access.First(bus) : access.Next(node)) {
		for (int32 i = kR5PCIL1Control; i <= kR5PCIL1Time && count < 18; i++) {
			if (r5_pci_extended_differs(access, node, i, &lost[count].found)) {
				lost[count].node = node;
				lost[count].index = i;
				count++;
			}
		}
	}

	if (count > 0) {
		Node* node;
		for (node = access.First(bus); node != NULL; node = access.Next(node))
			r5_pci_set_aspm(access, node, false);
		r5_pci_set_aspm(access, port, false);
		for (node = access.First(bus); node != NULL; node = access.Next(node))
			r5_pci_set_l1(access, node, false);
		r5_pci_set_l1(access, port, false);

		r5_pci_set_l1_values(access, port);
		for (node = access.First(bus); node != NULL; node = access.Next(node))
			r5_pci_set_l1_values(access, node);
		r5_pci_set_l1(access, port, true);
		for (node = access.First(bus); node != NULL; node = access.Next(node))
			r5_pci_set_l1(access, node, true);
	}
	for (int32 i = 0; i < count; i++) {
		uint32 now;
		const bool isBack = !r5_pci_extended_differs(access, lost[i].node,
			lost[i].index, &now);
		access.Report(lost[i].node, kR5PCIExtended[lost[i].index].name,
			lost[i].found, access.State(lost[i].node).values[lost[i].index],
			isBack);
	}

	r5_pci_set_aspm(access, port, true);
	for (Node* node = access.First(bus); node != NULL; node = access.Next(node))
		r5_pci_set_aspm(access, node, true);
}


#endif	/* _KERNEL_R5_PCI_EXTENDED_H */
