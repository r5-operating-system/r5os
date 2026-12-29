/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A made-up card for the tests: a PCI bus with a port, a graphics card behind
 * it and an old device, the registers of the card, its interrupt, and an
 * IOMMU. Strict: an interrupt may not wait, an address that was not mapped
 * does not exist for the card, and what is unmapped must have been mapped.
 */


#define _GNU_SOURCE
#include <errno.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include <lx/haiku.h>
#include <r5_layer_haiku.h>

#include "test.h"

#define PAGE		4096ul
#define REGISTERS	0x6000000000ull
#define REGISTERS_SIZE	0x10000ul
#define WINDOW		0x4000000000ull
#define WINDOW_SIZE	0x100000ul
#define ROM			0xfe000000ull
#define ROM_SIZE	0x10000ul
#define VECTOR		44

enum { PORT, CARD, SOUND, OLD, DEVICES };

static const struct {
	int bus, device, function;
	unsigned int ids, class_and_revision, header, express;
} kDevices[DEVICES] = {
	{ 0, 1, 0, 0x19018086, 0x06040005, 0x810000, 0x0042 },
	{ 1, 0, 0, 0x12348086, 0x03000003, 0x800000, 0x0012 },
	{ 1, 0, 1, 0x56788086, 0x04030003, 0x800000, 0x0012 },
	{ 0, 2, 0, 0x11111234, 0x03000001, 0x000000, 0 },
};

static unsigned char sConfig[DEVICES][4096];
static int sCardMemory = -1;
static pthread_mutex_t sConfigLock = PTHREAD_MUTEX_INITIALIZER;


static unsigned int
get(int device, int offset, int size)
{
	unsigned int value = 0;
	memcpy(&value, &sConfig[device][offset], size);
	return value;
}


static void
set(int device, int offset, int size, unsigned int value)
{
	memcpy(&sConfig[device][offset], &value, size);
}


/* what the system set, and a reset clears */
static void
set_up(int device)
{
	set(device, 0x04, 2, 0x0006);
	set(device, 0x3c, 1, 11);
	if (device == CARD) {
		set(device, 0x10, 4, (unsigned int)REGISTERS | 0x4);
		set(device, 0x14, 4, REGISTERS >> 32);
		set(device, 0x18, 4, (unsigned int)WINDOW | 0xc);
		set(device, 0x1c, 4, WINDOW >> 32);
		set(device, 0x30, 4, ROM);
		set(device, 0x68, 2, 0x5020);	/* payload 256, reads of 4096 */
		set(device, 0x70, 2, 0x0040);
	}
	if (device == PORT)
		sConfig[device][0x19] = sConfig[device][0x1a] = 1;
}


void
host_card_plug(void)
{
	int i;
	unsigned short* rom;

	memset(sConfig, 0, sizeof(sConfig));
	for (i = 0; i < DEVICES; i++) {
		set(i, 0x00, 4, kDevices[i].ids);
		set(i, 0x08, 4, kDevices[i].class_and_revision);
		set(i, 0x0c, 4, kDevices[i].header);
		if (kDevices[i].express != 0) {
			/* power, interrupt, express; then the long list from 0x100 */
			set(i, 0x06, 2, 0x0010);
			set(i, 0x34, 1, 0x40);
			set(i, 0x40, 4, 0x00035001);
			set(i, 0x50, 4, 0x00806005);
			set(i, 0x60, 4, 0x10 | kDevices[i].express << 16);
			/* the card can do 16 lanes of 16 GT/s, the port 8 of 8 GT/s */
			set(i, 0x6c, 4, i == PORT ? 0x83 : 0x104);
			set(i, 0x72, 2, i == PORT ? 0x83 : 0x84);
			set(i, 0x8c, 4, i == PORT ? 0x0e : 0x1e);
			set(i, 0x100, 4, 0x14010001);
			set(i, 0x140, 4, 0x00010018);
		}
		set_up(i);
	}
	set(CARD, 0x2c, 4, 0x22128086);
	if (sCardMemory < 0) {
		sCardMemory = memfd_create("card", 0);
		if (ftruncate(sCardMemory, REGISTERS_SIZE + WINDOW_SIZE + ROM_SIZE) != 0)
			abort();
	}
	rom = mmap(NULL, ROM_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, sCardMemory,
		REGISTERS_SIZE + WINDOW_SIZE);
	rom[0] = 0xaa55;
	munmap(rom, ROM_SIZE);
}


/* the card forgets what it was told */
void
host_card_reset(void)
{
	pthread_mutex_lock(&sConfigLock);
	set(CARD, 0x04, 2, 0);
	memset(&sConfig[CARD][0x10], 0, 24);
	set(CARD, 0x30, 4, 0);
	set(CARD, 0x3c, 1, 0);
	set(CARD, 0x52, 2, 0x0080);
	memset(&sConfig[CARD][0x54], 0, 12);
	set(CARD, 0x68, 2, 0x2010);
	set(CARD, 0x70, 2, 0);
	/* it has seen an error, which a restore must not wipe out */
	sConfig[CARD][0x07] |= 0x80;
	pthread_mutex_unlock(&sConfigLock);
}


/* the card waits for something it asked from memory */
void
host_card_busy(bool busy)
{
	set(CARD, 0x6a, 2, busy ? 0x20 : 0);
}


static int
find(int bus, int device, int function)
{
	int i;

	for (i = 0; i < DEVICES; i++) {
		if (kDevices[i].bus == bus && kDevices[i].device == device
			&& kDevices[i].function == function)
			return i;
	}
	host_fail("config space of a device that is not there");
	return OLD;
}


int
lx_haiku_pci_get_nth(int index, struct lx_haiku_pci_info* info)
{
	if (index >= DEVICES)
		return -ENOENT;
	memset(info, 0, sizeof(*info));
	info->bus = kDevices[index].bus;
	info->device = kDevices[index].device;
	info->function = kDevices[index].function;
	info->vendor_id = get(index, 0x00, 2);
	info->device_id = get(index, 0x02, 2);
	info->subsystem_vendor_id = get(index, 0x2c, 2);
	info->subsystem_id = get(index, 0x2e, 2);
	info->revision = get(index, 0x08, 1);
	info->class_api = get(index, 0x09, 1);
	info->class_sub = get(index, 0x0a, 1);
	info->class_base = get(index, 0x0b, 1);
	info->header_type = get(index, 0x0e, 1);
	info->interrupt_line = 11;
	if (index == CARD) {
		info->bar_address[0] = REGISTERS;
		info->bar_size[0] = REGISTERS_SIZE;
		info->bar_flags[0] = 2;
		info->bar_address[2] = WINDOW;
		info->bar_size[2] = WINDOW_SIZE;
		info->bar_flags[2] = 2 | 4;
	}
	return 0;
}


unsigned int
lx_haiku_pci_read(int bus, int device, int function, int offset, int size)
{
	int which = find(bus, device, function);
	unsigned int value;

	if (offset < 0 || offset + size > 4096 || offset % size != 0) {
		host_fail("read outside config space");
		return ~0u;
	}
	pthread_mutex_lock(&sConfigLock);
	value = get(which, offset, size);
	pthread_mutex_unlock(&sConfigLock);
	return value;
}


static bool sNoRom;


void
host_card_rom(bool there)
{
	sNoRom = !there;
}


void
lx_haiku_pci_write(int bus, int device, int function, int offset, int size,
	unsigned int value)
{
	int which = find(bus, device, function);

	if (offset < 0 || offset + size > 4096 || offset % size != 0) {
		host_fail("write outside config space");
		return;
	}
	pthread_mutex_lock(&sConfigLock);
	if (offset <= 0x06 && offset + size > 0x06) {
		/* a 1 in the status clears that bit */
		unsigned int status = value >> (0x06 - offset) * 8 & 0xf900;
		set(which, 0x06, 2, get(which, 0x06, 2) & ~status);
		size = 0x06 - offset;
	}
	if (offset == 0x30 && size == 4)
		value &= ~(unsigned int)(ROM_SIZE - 1) | 1;
	if (offset == 0x30 && sNoRom && value == ~(unsigned int)(ROM_SIZE - 1))
		value = 0;
	if (size > 0)
		set(which, offset, size, value);
	if (which == CARD && offset == 0x04 && (value & 0x2) != 0
		&& (get(CARD, 0x10, 4) != ((unsigned int)REGISTERS | 0x4)
			|| get(CARD, 0x14, 4) != REGISTERS >> 32))
		host_fail("registers switched on before their address");
	if (which == CARD && offset == 0x52 && (value & 1) != 0
		&& get(CARD, 0x54, 4) == 0)
		host_fail("interrupt switched on before its message");
	pthread_mutex_unlock(&sConfigLock);
}


/* #pragma mark - interrupts */


static pthread_mutex_t sHookLock = PTHREAD_MUTEX_INITIALIZER;
static void (*sHook)(void*);
static void* sHookData;


int
lx_haiku_pci_enable_msi(int bus, int device, int function)
{
	int which = find(bus, device, function);

	if (get(which, 0x50, 1) != 0x05)
		return -ENODEV;
	set(which, 0x54, 4, 0xfee00000);
	set(which, 0x5c, 2, VECTOR);
	set(which, 0x52, 2, 0x0081);
	return VECTOR;
}


void
lx_haiku_pci_disable_msi(int bus, int device, int function)
{
	if (sHook != NULL)
		host_fail("MSI off while there is a handler");
	set(find(bus, device, function), 0x52, 2, 0x0080);
}


void*
lx_haiku_install_interrupt(unsigned int vector, void (*hook)(void*), void* data)
{
	pthread_mutex_lock(&sHookLock);
	if (vector != VECTOR || sHook != NULL) {
		pthread_mutex_unlock(&sHookLock);
		return NULL;
	}
	sHook = hook;
	sHookData = data;
	pthread_mutex_unlock(&sHookLock);
	return &sHook;
}


void
lx_haiku_remove_interrupt(void* handle)
{
	/* as Haiku: when this returns, the hook is not running */
	pthread_mutex_lock(&sHookLock);
	if (handle != &sHook || sHook == NULL)
		host_fail("removed an interrupt that is not there");
	sHook = NULL;
	pthread_mutex_unlock(&sHookLock);
}


bool
host_card_interrupt(void)
{
	bool sent = false;

	pthread_mutex_lock(&sHookLock);
	if (sHook != NULL && get(CARD, 0x5c, 2) == VECTOR
		&& (get(CARD, 0x52, 2) & 1) != 0) {
		gHostInterrupt = 1;
		sHook(sHookData);
		gHostInterrupt = 0;
		sent = true;
	}
	pthread_mutex_unlock(&sHookLock);
	return sent;
}


/* #pragma mark - registers */


/* the address is that of the first page */
static struct { char* address; unsigned long size; int type; } sMaps[16];


void*
lx_haiku_map_physical(unsigned long long physical, unsigned long size, int type)
{
	unsigned long long offset;
	void* address;
	int i;

	if (physical >= REGISTERS && physical + size <= REGISTERS + REGISTERS_SIZE)
		offset = physical - REGISTERS;
	else if (physical >= WINDOW && physical + size <= WINDOW + WINDOW_SIZE)
		offset = physical - WINDOW + REGISTERS_SIZE;
	else if (physical >= ROM && physical + size <= ROM + ROM_SIZE)
		offset = physical - ROM + REGISTERS_SIZE + WINDOW_SIZE;
	else
		return NULL;
	size = (offset % PAGE + size + PAGE - 1) / PAGE * PAGE;
	offset = offset / PAGE * PAGE;
	address = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, sCardMemory,
		offset);
	for (i = 0; sMaps[i].address != NULL; i++)
		;
	sMaps[i].address = address;
	sMaps[i].size = size;
	sMaps[i].type = type;
	return (char*)address + physical % PAGE;
}


void
lx_haiku_unmap_physical(void* address)
{
	char* first = (char*)((unsigned long)address / PAGE * PAGE);
	int i;

	for (i = 0; i < 16; i++) {
		if (sMaps[i].address == first && address != NULL) {
			munmap(first, sMaps[i].size);
			sMaps[i].address = NULL;
			return;
		}
	}
	host_fail("unmapped registers that were not mapped");
}


/* -1: not a mapping */
int
host_map_type(const void* address)
{
	int i;

	for (i = 0; i < 16; i++) {
		if (sMaps[i].address != NULL && (const char*)address >= sMaps[i].address
			&& (const char*)address < sMaps[i].address + sMaps[i].size)
			return sMaps[i].type;
	}
	return -1;
}


int
host_maps(void)
{
	int count = 0;
	int i;

	for (i = 0; i < 16; i++)
		count += sMaps[i].address != NULL;
	return count;
}


/* #pragma mark - the IOMMU */


#define MAPPINGS	1024
#define TOP			0x80000000ull

static struct mapping {
	unsigned long long address, physical;
	unsigned long size;
	bool writes;
} sMappings[MAPPINGS];
static pthread_mutex_t sMappingLock = PTHREAD_MUTEX_INITIALIZER;
static int sMode;
static int sAllowed = -1;
static int sHandles;


void
host_dma_mode(int mode)
{
	sMode = mode;
}


/* after "count" mappings the next one fails; -1: never */
void
host_dma_allow(int count)
{
	sAllowed = count;
}


int
host_dma_left(void)
{
	int count = 0;
	int i;

	for (i = 0; i < MAPPINGS; i++)
		count += sMappings[i].size != 0;
	return count + sHandles;
}


int
lx_haiku_dma_open(int bus, int device, int function, void** _handle, int* _mode)
{
	*_handle = (void*)&kDevices[find(bus, device, function)];
	*_mode = sMode;
	sHandles++;
	return 0;
}


void
lx_haiku_dma_close(void* handle)
{
	sHandles--;
}


int
lx_haiku_dma_map(void* handle, unsigned long long physical, unsigned long size,
	int device_writes, unsigned long long* _address)
{
	unsigned long offset = physical % PAGE;
	unsigned long whole = (offset + size + PAGE - 1) / PAGE * PAGE;
	unsigned long long align = PAGE;
	unsigned long long address;
	int slot = -1;
	int i;

	if (sMode != LX_HAIKU_DMA_TRANSLATED)
		host_fail("mapped without an IOMMU that translates");
	if (gHostInterrupt)
		host_fail("mapped in an interrupt");
	while (align < whole)
		align *= 2;
	pthread_mutex_lock(&sMappingLock);
	for (i = 0; i < MAPPINGS && slot < 0; i++) {
		if (sMappings[i].size == 0)
			slot = i;
	}
	if (sAllowed == 0 || slot < 0) {
		pthread_mutex_unlock(&sMappingLock);
		return -ENOMEM;
	}
	if (sAllowed > 0)
		sAllowed--;
	/* the first hole from the top */
	for (address = TOP - align; address != 0; address -= align) {
		for (i = 0; i < MAPPINGS; i++) {
			unsigned long long start = sMappings[i].address / PAGE * PAGE;
			if (sMappings[i].size != 0 && start < address + whole
				&& sMappings[i].address + sMappings[i].size > address)
				break;
		}
		if (i == MAPPINGS)
			break;
	}
	if (address == 0) {
		pthread_mutex_unlock(&sMappingLock);
		return -ENOMEM;
	}
	sMappings[slot] = (struct mapping){ address + offset, physical, size,
		device_writes != 0 };
	*_address = address + offset;
	pthread_mutex_unlock(&sMappingLock);
	return 0;
}


void
lx_haiku_dma_unmap(void* handle, unsigned long long address, unsigned long size)
{
	int i;

	pthread_mutex_lock(&sMappingLock);
	for (i = 0; i < MAPPINGS; i++) {
		if (sMappings[i].size == size && sMappings[i].address == address)
			break;
	}
	if (i < MAPPINGS && size != 0)
		sMappings[i].size = 0;
	else
		host_fail("unmapped memory that was not mapped like this");
	pthread_mutex_unlock(&sMappingLock);
}


/* what the card gets when it uses that address; NULL: a fault */
char*
host_card_sees(unsigned long long address, bool write)
{
	char* ram = (char*)lx_haiku_physical_map();
	int i;

	if (sMode != LX_HAIKU_DMA_TRANSLATED)
		return ram + address;
	for (i = 0; i < MAPPINGS; i++) {
		if (sMappings[i].size != 0 && address >= sMappings[i].address
			&& address < sMappings[i].address + sMappings[i].size)
			return write && !sMappings[i].writes ? NULL
				: ram + sMappings[i].physical + (address - sMappings[i].address);
	}
	return NULL;
}
