/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The memory window through which PCI configuration is read (MMCONFIG, ECAM)
 * is itself set up by a register of the host bridge. After a sleep the
 * firmware sets it again. SeaBIOS, the BIOS of QEMU, tries to (pci_resume() in
 * src/fw/pciinit.c), but writes the register through the window that is gone,
 * so nothing arrives. The registers of the south bridge that it writes the
 * same way, with the address of the ACPI registers, are lost too.
 *
 * The I/O ports 0xcf8 and 0xcfc need no setup and reach the first 256 bytes of
 * each function. (Linux uses them for these all the time, raw_pci_read() in
 * arch/x86/pci/common.c, and never notices.) So after the wake the window is
 * compared with what it showed before the sleep. When it is right, as on a
 * computer whose firmware does its work, nothing is written. When it is not,
 * the registers below are written back through the ports.
 *
 * Without hardware, so that scripts/test-sleep-order.sh can test it. Access:
 *	uint32 ReadWindow(device, function, offset, size)
 *	uint32 ReadPorts(device, function, offset, size)
 *	void WritePorts(device, function, offset, size, value)
 * all for bus 0 of the first PCI segment.
 */
#ifndef _R5_PCI_WINDOW_H
#define _R5_PCI_WINDOW_H


#include <SupportDefs.h>


struct r5_chipset_register {
	uint8	device;
	uint8	function;
	uint16	id;
		// all of Intel (0x8086)
	uint8	offset;
	uint8	size;
};

#define R5_CHIPSET_VENDOR	0x8086

// The computer that QEMU calls "q35": what its reset clears and SeaBIOS or
// OVMF set at the start (QEMU, hw/pci-host/q35.c and hw/isa/lpc_ich9.c; Intel
// 316966 for the 82Q35, 316972 for the ICH9). In the order in which they are
// written.
static const r5_chipset_register kR5ChipsetRegisters[] = {
	{ 0, 0, 0x29c0, 0x64, 4 },		// PCIEXBAR, the window: upper half
	{ 0, 0, 0x29c0, 0x60, 4 },		// lower half, with the enable bit
	{ 31, 0, 0x2918, 0x60, 4 },		// interrupt routing, PIRQ A to D
	{ 31, 0, 0x2918, 0x68, 4 },		// PIRQ E to H
	{ 31, 0, 0x2918, 0xf0, 4 },		// RCBA, the chipset's own registers
	{ 31, 0, 0x2918, 0x40, 4 },		// PMBASE, the ACPI registers
	{ 31, 0, 0x2918, 0x44, 1 },		// ACPI_CTRL, turns them on
	{ 31, 3, 0x2930, 0x40, 1 }		// HOSTC, the SMBus
};

enum r5_pci_window_state {
	R5_PCI_WINDOW_KEPT,
		// it shows the same as before the sleep, or that is not known
	R5_PCI_WINDOW_RESTORED,
	R5_PCI_WINDOW_PORTS,
		// it stays away: the ports reach the first 256 bytes
	R5_PCI_WINDOW_LOST
		// no configuration at all
};


template<typename Access>
class R5PCIWindow {
public:
	R5PCIWindow(Access& access)
		:
		fAccess(access)
	{
	}

	/*!	Right before the sleep. */
	void Save()
	{
		fHostBridge = fAccess.ReadWindow(0, 0, 0, 4);
		fPortsWork = _IsAnswer(fHostBridge)
			&& fAccess.ReadPorts(0, 0, 0, 4) == fHostBridge;
		for (size_t i = 0; i < B_COUNT_OF(kR5ChipsetRegisters); i++) {
			const r5_chipset_register& entry = kR5ChipsetRegisters[i];
			fSaved[i] = fPortsWork && _IsThere(entry);
			if (fSaved[i]) {
				fValues[i] = fAccess.ReadPorts(entry.device, entry.function,
					entry.offset, entry.size);
			}
		}
	}

	/*!	Right after the wake, before anything reads the configuration of a
		device: ACPI's _WAK method does.
	*/
	r5_pci_window_state Restore()
	{
		if (!_IsAnswer(fHostBridge)
			|| fAccess.ReadWindow(0, 0, 0, 4) == fHostBridge) {
			return R5_PCI_WINDOW_KEPT;
		}
		if (!fPortsWork || fAccess.ReadPorts(0, 0, 0, 4) != fHostBridge)
			return R5_PCI_WINDOW_LOST;

		for (size_t i = 0; i < B_COUNT_OF(kR5ChipsetRegisters); i++) {
			const r5_chipset_register& entry = kR5ChipsetRegisters[i];
			if (fSaved[i] && _IsThere(entry)) {
				fAccess.WritePorts(entry.device, entry.function, entry.offset,
					entry.size, fValues[i]);
			}
		}
		return fAccess.ReadWindow(0, 0, 0, 4) == fHostBridge
			? R5_PCI_WINDOW_RESTORED : R5_PCI_WINDOW_PORTS;
	}

private:
	static bool _IsAnswer(uint32 id)
	{
		return (id & 0xffff) != 0 && (id & 0xffff) != 0xffff;
	}

	bool _IsThere(const r5_chipset_register& entry)
	{
		return fAccess.ReadPorts(entry.device, entry.function, 0, 4)
			== (((uint32)entry.id << 16) | R5_CHIPSET_VENDOR);
	}

private:
	Access&	fAccess;
	uint32	fHostBridge = 0;
	bool	fPortsWork = false;
	bool	fSaved[B_COUNT_OF(kR5ChipsetRegisters)] = {};
	uint32	fValues[B_COUNT_OF(kR5ChipsetRegisters)] = {};
};


#endif	/* _R5_PCI_WINDOW_H */
