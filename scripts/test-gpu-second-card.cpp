/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * In a computer with cards of two makers: for which one the driver that also runs
 * the screens is on without a setting (gpu-driver/Tested.cpp). The PCI bus and the
 * picture of the firmware are made up. Run by scripts/quality/host-tests.py.
 */

// the stub knows no picture of the firmware
#define get_boot_item host_get_boot_item
#include "intel_host.h"
#undef get_boot_item
static void* get_boot_item(const char* name, size_t* _size);

#include "../distro/graphics/gpu-driver/Tested.cpp"

#include <vector>


static const uint64 kOnIntel = 0xe0000000;
static const uint64 kOnAmd = 0x7c00000000;

static std::vector<pci_info> sCards;
static frame_buffer_boot_info sPicture;
static bool sHasPicture;
static int sFailed;
static int sCases;

#define CHECK(condition) \
	do { \
		sCases++; \
		if (!(condition)) { \
			sFailed++; \
			fprintf(stderr, "fail second card line %d: %s\n", __LINE__, #condition); \
		} \
	} while (0)


static const gpu_driver_screen kScreen = {};

static gpu_driver_maker
maker(uint16 vendor, const gpu_driver_screen* screen)
{
	gpu_driver_maker maker = {};
	maker.name = "made up";
	maker.vendor = vendor;
	maker.by_table = true;
	maker.screen = screen;
	return maker;
}

#ifdef TEST_INTEL
const gpu_driver_maker kMaker = maker(0x8086, NULL);
#else
const gpu_driver_maker kMaker = maker(0x1002, &kScreen);
#endif


static void*
get_boot_item(const char* name, size_t*)
{
	return sHasPicture && strcmp(name, FRAME_BUFFER_BOOT_INFO) == 0
		? &sPicture : NULL;
}


// no file of settings: the card decides
void*
load_driver_settings(const char*)
{
	return NULL;
}


extern "C" void
dprintf(const char*, ...)
{
}


static long
nth_card(long index, pci_info* info)
{
	if (index >= (long)sCards.size())
		return B_ENTRY_NOT_FOUND;
	*info = sCards[index];
	return B_OK;
}


extern "C" status_t
get_module(const char*, module_info** _info)
{
	static pci_module_info pci = {};
	pci.get_nth_pci_info = nth_card;
	*_info = (module_info*)&pci;
	return B_OK;
}


extern "C" status_t
put_module(const char*)
{
	return B_OK;
}


static void
add(uint16 vendor, uint16 device, uint64 memory, uint8 classBase = PCI_display)
{
	pci_info info = {};
	info.vendor_id = vendor;
	info.device_id = device;
	info.class_base = classBase;
	info.class_sub = PCI_vga;
	// the registers first, and then 256 MB of 64 bits
	info.u.h0.base_registers[0] = 0xd0000000;
	info.u.h0.base_register_sizes[0] = 0x80000;
	info.u.h0.base_register_flags[2] = PCI_address_type_64;
	info.u.h0.base_registers[2] = (uint32)memory;
	info.u.h0.base_registers[3] = memory >> 32;
	info.u.h0.base_register_sizes[2] = 0x10000000;
	sCards.push_back(info);
}


static bool
is_on(uint64 picture)
{
	sHasPicture = picture != 0;
	sPicture.physical_frame_buffer = picture;
	return gpu_driver_is_wanted();
}


int
main()
{
	// only this maker's card
	add(0x1002, 0x6660, kOnAmd);
	add(0x8086, 0x9b41, kOnIntel);
#ifdef TEST_INTEL
	// intel_extreme has the screen: nothing changes for a card of Intel
	CHECK(is_on(kOnIntel) && is_on(kOnAmd) && is_on(0) && is_on(0x12340000));
#else
	// a laptop with a small AMD chip, and a computer with the screen on the AMD card
	CHECK(!is_on(kOnIntel) && !is_on(kOnIntel + 0x0fffffff));
	CHECK(is_on(kOnAmd) && is_on(kOnAmd + 0x1000));
	// without a picture, or with it in no card: as if there is one card
	CHECK(is_on(0) && is_on(0x12340000) && is_on(kOnIntel + 0x10000000));
	// a third card, of a maker that R5 has no driver for
	add(0x10de, 0x2204, 0x6000000000);
	CHECK(!is_on(0x6000000000) && is_on(kOnAmd));

	// something that is no graphics card does not count
	sCards.clear();
	add(0x1002, 0x6660, kOnAmd);
	add(0x8086, 0x1234, kOnIntel, PCI_bridge);
	CHECK(is_on(kOnIntel));
	// two of AMD, with the picture on the one that this driver does not know
	sCards.clear();
	add(0x1002, 0x9440, kOnIntel);
	add(0x1002, 0x15e7, kOnAmd);
	CHECK(is_on(kOnIntel));
	// no card for this driver
	sCards.clear();
	add(0x1002, 0x9440, kOnAmd);
	CHECK(!is_on(kOnAmd) && !is_on(0));
#endif
	printf("second card: %d cases, %d failed\n", sCases, sFailed);
	return sFailed == 0 ? 0 : 1;
}
