/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The aperture of an Intel card: agp_gart.cpp and intel_gart.cpp themselves,
 * on a page table that is plain memory. A second aperture is refused and
 * leaves the first one as it was; freeing memory touches its own entries only.
 */
#include <sanitizer/lsan_interface.h>
#include <errno.h>
#include <map>
#include <set>

#include <sys/mman.h>

#include "intel_host.h"
#include <vm/vm_page.h>

struct physical_entry {
	phys_addr_t	address;
	phys_size_t	size;
};
#define B_READ_AREA 1
#define B_WRITE_AREA 2
#define B_ANY_KERNEL_BLOCK_ADDRESS 5
#define B_WRITE_COMBINING_MEMORY 0x20000000
#define B_CONTIGUOUS 3
#define B_KEEP_LOADED 1
#define ROUNDUP(a, b) (((a) + ((b) - 1)) & ~((b) - 1))

static inline void debugger(const char* text) { panic("%s\n", text); }
static inline int32 atomic_or(int32* value, int32 bits) { return __atomic_fetch_or(value, bits, __ATOMIC_SEQ_CST); }
static inline int32 atomic_and(int32* value, int32 bits) { return __atomic_fetch_and(value, bits, __ATOMIC_SEQ_CST); }

static status_t get_memory_map(const void*, size_t, physical_entry*, int32);
static void* open_module_list(const char*);
static status_t read_next_module_name(void*, char*, size_t*);
static status_t close_module_list(void*);
struct area_info {
	void*	address;
	size_t	size;
};
static status_t get_area_info(area_id, area_info*) { return B_ERROR; }

#define modules agp_modules
#define sPCI agp_sPCI
#include "../distro/graphics/src/add-ons/kernel/bus_managers/agp_gart/agp_gart.cpp"
#undef modules
#undef sPCI
#undef get_pci_config
#undef set_pci_config
#undef TRACE
#undef ERROR
#define modules gart_modules
#include "../distro/graphics/src/add-ons/kernel/busses/agp_gart/intel_gart.cpp"
#undef modules


static int sFailures = 0;
#define CHECK(x) \
	do { \
		if (!(x)) { \
			printf("FAIL line %d: %s\n", __LINE__, #x); \
			sFailures++; \
		} \
	} while (0)

static const size_t kBar = 16 << 20;
static const size_t kAperture = 256 << 20;
static const phys_addr_t kRegisters = 0xc0000000, kApertureBase = 0xa0000000;
static const phys_addr_t kScratch = 0x7777000;

static uint8* sBar;
static uint8* sAperture;
static std::map<area_id, void*> sAreas;	/* memory to free, or NULL */
static area_id sNextArea = 1;
static int sModules = 0;
static int sPages = 0;


extern "C" void
dprintf(const char* format, ...)
{
	if (getenv("INTEL_HOST_LOG") == NULL)
		return;
	va_list args;
	va_start(args, format);
	vfprintf(stderr, format, args);
	va_end(args);
}


static status_t
get_memory_map(const void*, size_t size, physical_entry* entry, int32)
{
	entry->address = kScratch;
	entry->size = size;
	return B_OK;
}


area_id
create_area(const char*, void** _address, uint32, size_t size, uint32, uint32)
{
	*_address = calloc(1, size);
	sAreas[sNextArea] = *_address;
	return sNextArea++;
}


area_id
map_physical_memory(const char*, phys_addr_t address, size_t, uint32, uint32,
	void** _address)
{
	if (address >= kRegisters && address < kRegisters + kBar)
		*_address = sBar + (address - kRegisters);
	else if (address == kApertureBase)
		*_address = sAperture;
	else
		return B_BAD_VALUE;
	sAreas[sNextArea] = NULL;
	return sNextArea++;
}


status_t
delete_area(area_id area)
{
	CHECK(sAreas.count(area) == 1);
	free(sAreas[area]);
	sAreas.erase(area);
	return B_OK;
}


vm_page*
vm_page_allocate_page_run(uint32, uint64 count,
	const physical_address_restrictions*, int)
{
	static vm_page pages[4096];
	static size_t next = 0;
	vm_page* run = pages + next;
	next += count;
	if (next > 4096)
		abort();
	for (uint64 i = 0; i < count; i++) {
		run[i].physical_page_number = 0x1000 + (run - pages) + i;
		run[i].used = true;
	}
	sPages += count;
	return run;
}


void
vm_page_free(void*, vm_page* page)
{
	CHECK(page->used);
	page->used = false;
	sPages--;
}


sem_id create_sem(int32, const char*) { return 1; }
status_t delete_sem(sem_id) { return B_OK; }
status_t acquire_sem(sem_id) { return B_OK; }
status_t release_sem(sem_id) { return B_OK; }


static uint16 sBridgeID = 0x9b61, sDisplayID = 0x9b41;


static long
nth_pci(long index, pci_info* info)
{
	memset(info, 0, sizeof(*info));
	info->vendor_id = 0x8086;
	if (index == 0) {
		info->class_base = PCI_bridge;
		info->class_sub = PCI_host;
		info->device_id = sBridgeID;
		return B_OK;
	}
	if (index != 1)
		return B_ENTRY_NOT_FOUND;
	info->class_base = PCI_display;
	info->device = 2;
	info->device_id = sDisplayID;
	info->u.h0.base_registers[0] = kRegisters;
	info->u.h0.base_register_sizes[0] = kBar;
	info->u.h0.base_registers[2] = kApertureBase;
	info->u.h0.base_register_sizes[2] = kAperture;
	return B_OK;
}


static uint32
read_config(uint8, uint8, uint8, uint16 offset, uint8)
{
	/* 8 MB of entries, 32 MB stolen */
	return offset == 0x50 ? (3 << 6) | (1 << 8) : 0;
}


static void write_config(uint8, uint8, uint8, uint16, uint8, uint32) {}


extern "C" status_t
get_module(const char* name, module_info** _info)
{
	static pci_module_info pci = {};
	pci.get_nth_pci_info = nth_pci;
	pci.read_pci_config = read_config;
	pci.write_pci_config = write_config;
	sModules++;
	*_info = strcmp(name, B_PCI_MODULE_NAME) == 0
		? (module_info*)&pci : gart_modules[0];
	return B_OK;
}


extern "C" status_t put_module(const char*) { sModules--; return B_OK; }


static void*
open_module_list(const char*)
{
	return calloc(1, 1);
}


static status_t
read_next_module_name(void* cookie, char* name, size_t*)
{
	if ((*(char*)cookie)++ != 0)
		return B_ENTRY_NOT_FOUND;
	strcpy(name, gart_modules[0]->name);
	return B_OK;
}


static status_t close_module_list(void* cookie) { free(cookie); return B_OK; }


static uint64
entry(size_t index)
{
	return ((uint64*)(sBar + kBar / 2))[index];
}


static uint64
entry_of(addr_t address, size_t page = 0)
{
	return entry((address - (addr_t)sAperture) / B_PAGE_SIZE + page);
}


int
main()
{
	const uint64 kEmpty = kScratch | 1;
	sBar = (uint8*)calloc(1, kBar);
	sAperture = (uint8*)mmap(NULL, kAperture, PROT_READ | PROT_WRITE,
		MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
	get_module(B_PCI_MODULE_NAME, (module_info**)&agp_sPCI);
	init_lock(&sLock, "agp_gart");
	new(&sApertureHashTable) ApertureHashTable();
	CHECK(sApertureHashTable.Init() == B_OK);
	CHECK(gart_modules[0]->std_ops(B_MODULE_INIT) == B_OK);

	addr_t base = 0;
	aperture_id first = map_aperture(0, 2, 0, 0, &base);
	CHECK(first >= 0 && base == (addr_t)sAperture);
	aperture_info info = {};
	CHECK(get_aperture_info(first, &info) == B_OK);
	const size_t reserved = info.reserved_size;
	CHECK(reserved > 0 && reserved < kAperture);

	/* one piece that starts in the reserved part, and its neighbour */
	addr_t across = 0, neighbour = 0;
	CHECK(allocate_memory(first, reserved + 4 * B_PAGE_SIZE, 0, 0, &across,
		NULL) == B_OK);
	CHECK(allocate_memory(first, 8 * B_PAGE_SIZE, 0, B_APERTURE_NON_RESERVED,
		&neighbour, NULL) == B_OK);
	if (across == 0 || neighbour == 0)
		return 1;
	CHECK(across == base && neighbour == across + reserved + 4 * B_PAGE_SIZE);
	uint64 own[8];
	for (int i = 0; i < 8; i++) {
		own[i] = entry_of(neighbour, i);
		CHECK(own[i] != kEmpty && (own[i] & 1) != 0);
	}

	/* a second aperture is refused, and the first one does not notice */
	const size_t areas = sAreas.size();
	const int modules = sModules;
	const intel_info before = sInfo;
	const uint64 beyond = entry_of(neighbour, 8);
	addr_t other = 0;
	CHECK(map_aperture(0, 2, 0, 0, &other) == B_BUSY);
	CHECK(other == 0 && sAreas.size() == areas && sModules == modules);
	CHECK(memcmp(&before, &sInfo, sizeof(sInfo)) == 0);
	for (int i = 0; i < 8; i++)
		CHECK(entry_of(neighbour, i) == own[i]);
	CHECK(entry_of(neighbour, 8) == beyond && beyond == kEmpty);

	/* freeing the first piece leaves the neighbour alone */
	CHECK(free_memory(first, across) == B_OK);
	for (int i = 0; i < 4; i++)
		CHECK(entry_of(across + reserved, i) == kEmpty);
	for (int i = 0; i < 8; i++)
		CHECK(entry_of(neighbour, i) == own[i]);
	CHECK(sPages == 8);

	/* after the first one is gone, it works again */
	CHECK(unmap_aperture(first) == B_OK);
	CHECK(sPages == 0 && sAreas.empty());
	aperture_id again = map_aperture(0, 2, 0, 0, &base);
	CHECK(again >= 0 && again != first);
	CHECK(unmap_aperture(again) == B_OK);
	CHECK(sAreas.empty());

	gart_modules[0]->std_ops(B_MODULE_UNINIT);

	/* the six Ice Lakes are graphics version 11 here too */
	int iceLakes = 0;
	for (const supported_device& device : kSupportedDevices) {
		if ((device.display_id & 0xff00) != 0x8a00)
			continue;
		iceLakes++;
		sBridgeID = device.bridge_id;
		sDisplayID = device.display_id;
		/* rows with the same bridge: Haiku's intel_init() loses the type of
		 * each one it tries before the right one, 4 bytes at a start */
		__lsan_disable();
		CHECK(gart_modules[0]->std_ops(B_MODULE_INIT) == B_OK);
		__lsan_enable();
		CHECK(sInfo.type->InGroup(INTEL_GROUP_ICL));
		CHECK(sInfo.type->Generation() == 11);
		gart_modules[0]->std_ops(B_MODULE_UNINIT);
	}
	CHECK(iceLakes == 6);

	munmap(sAperture, kAperture);
	free(sBar);
	if (sFailures != 0) {
		printf("test-intel-gart: %d checks failed\n", sFailures);
		return 1;
	}
	printf("test-intel-gart: all passed\n");
	return 0;
}
