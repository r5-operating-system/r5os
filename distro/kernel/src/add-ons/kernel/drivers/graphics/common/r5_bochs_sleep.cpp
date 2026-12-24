/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */

/*!	The vesa and framebuffer drivers draw in the mode that the firmware has
	set, and nobody sets that mode again after a sleep. For the display of QEMU
	and Bochs that is easy: its mode is a handful of registers. Any other card
	gets no hook here, so the PCI bus manager refuses the sleep and names it.

	The registers are in the memory of BAR 2 (QEMU, docs/specs/standard-vga):
	the VGA ports 0x3c0 to 0x3df at 0x400, the mode ("DISPI") at 0x500. The
	picture itself stays: the video memory of a virtual machine is not lost.
*/


#include "r5_bochs_sleep.h"

#include <KernelExport.h>
#include <PCI.h>

#include <r5_sleep.h>


#define BOCHS_VENDOR_ID			0x1234
#define BOCHS_DEVICE_ID			0x1111
#define BOCHS_REGISTER_BAR		2
#define BOCHS_REGISTER_SIZE		0x600

#define BOCHS_VGA_PORTS			0x400
#define VGA_ATTRIBUTE			0x00	// port 0x3c0
#define VGA_PALETTE_READ		0x07	// port 0x3c7
#define VGA_PALETTE_WRITE		0x08	// port 0x3c8
#define VGA_PALETTE_DATA		0x09	// port 0x3c9
#define VGA_STATUS				0x1a	// port 0x3da
#define VGA_ATTRIBUTE_SCREEN_ON	0x20

#define BOCHS_DISPI				0x500
#define DISPI_ID				0
#define DISPI_X_RESOLUTION		1
#define DISPI_ENABLE			4
#define DISPI_BANK				5
#define DISPI_REGISTER_COUNT	10
	// 6 to 9: width and height of the memory, and the offsets in it
#define DISPI_ENABLED			0x01
#define DISPI_NO_CLEAR			0x80

#define DISPI_ID_MASK			0xfff0
#define DISPI_ID_VALUE			0xb0c0

#define MAX_BOCHS_CARDS			4
#define PALETTE_SIZE			(256 * 3)


struct bochs_card {
	area_id				area;
	volatile uint8*		registers;
	uint16				mode[DISPI_REGISTER_COUNT];
	uint8				palette[PALETTE_SIZE];
};


static bochs_card sCards[MAX_BOCHS_CARDS];
static int32 sCardCount;


static volatile uint16&
dispi(bochs_card* card, uint32 index)
{
	return *(volatile uint16*)(card->registers + BOCHS_DISPI + index * 2);
}


static volatile uint8&
vga(bochs_card* card, uint32 port)
{
	return card->registers[BOCHS_VGA_PORTS + port];
}


static status_t
bochs_sleep_hook(void* cookie, bool resume)
{
	bochs_card* card = (bochs_card*)cookie;

	if (!resume) {
		for (uint32 i = 0; i < DISPI_REGISTER_COUNT; i++)
			card->mode[i] = dispi(card, i);
		vga(card, VGA_PALETTE_READ) = 0;
		for (uint32 i = 0; i < PALETTE_SIZE; i++)
			card->palette[i] = vga(card, VGA_PALETTE_DATA);

		if ((card->mode[DISPI_ENABLE] & DISPI_ENABLED) == 0) {
			dprintf("bochs display: in a mode that cannot be set again, not "
				"sleeping\n");
			return B_NOT_SUPPORTED;
		}
		return B_OK;
	}

	if ((dispi(card, DISPI_ID) & DISPI_ID_MASK) != DISPI_ID_VALUE)
		return B_DEVICE_NOT_FOUND;

	// The resolution can only be set while the mode is off. Turning it on
	// sets the size of the memory and the offsets, so those come last.
	dispi(card, DISPI_ENABLE) = 0;
	for (uint32 i = DISPI_X_RESOLUTION; i < DISPI_ENABLE; i++)
		dispi(card, i) = card->mode[i];
	dispi(card, DISPI_ENABLE) = card->mode[DISPI_ENABLE] | DISPI_NO_CLEAR;
	for (uint32 i = DISPI_BANK; i < DISPI_REGISTER_COUNT; i++)
		dispi(card, i) = card->mode[i];

	vga(card, VGA_PALETTE_WRITE) = 0;
	for (uint32 i = 0; i < PALETTE_SIZE; i++)
		vga(card, VGA_PALETTE_DATA) = card->palette[i];

	// Reading the status makes the attribute port expect an index. The
	// screen is dark until this bit is set.
	uint8 status = vga(card, VGA_STATUS);
	(void)status;
	vga(card, VGA_ATTRIBUTE) = VGA_ATTRIBUTE_SCREEN_ON;

	return (dispi(card, DISPI_ENABLE) & DISPI_ENABLED) != 0 ? B_OK : B_ERROR;
}


void
r5_bochs_sleep_init()
{
	pci_module_info* pci;
	if (get_module(B_PCI_MODULE_NAME, (module_info**)&pci) != B_OK)
		return;

	pci_info info;
	for (int32 index = 0; sCardCount < MAX_BOCHS_CARDS
			&& pci->get_nth_pci_info(index, &info) == B_OK; index++) {
		if (info.class_base != PCI_display || info.vendor_id != BOCHS_VENDOR_ID
			|| info.device_id != BOCHS_DEVICE_ID
			|| info.u.h0.base_registers[BOCHS_REGISTER_BAR] == 0
			|| info.u.h0.base_register_sizes[BOCHS_REGISTER_BAR]
				< BOCHS_REGISTER_SIZE) {
			continue;
		}

		bochs_card* card = &sCards[sCardCount];
		card->area = map_physical_memory("bochs display registers",
			info.u.h0.base_registers[BOCHS_REGISTER_BAR], B_PAGE_SIZE,
			B_ANY_KERNEL_ADDRESS, B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA,
			(void**)&card->registers);
		if (card->area < 0)
			continue;

		r5_sleep_pci_device device = { info.bus, info.device, info.function };
		if ((dispi(card, DISPI_ID) & DISPI_ID_MASK) != DISPI_ID_VALUE
			|| r5_register_sleep_hook("bochs display", &device,
				&bochs_sleep_hook, card) != B_OK) {
			delete_area(card->area);
			continue;
		}
		sCardCount++;
	}

	put_module(B_PCI_MODULE_NAME);
}


void
r5_bochs_sleep_uninit()
{
	while (sCardCount > 0) {
		bochs_card* card = &sCards[--sCardCount];
		r5_unregister_sleep_hook(&bochs_sleep_hook, card);
		delete_area(card->area);
	}
}
