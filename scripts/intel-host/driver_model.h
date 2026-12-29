/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * One Intel card on the host: PCI, aperture, interrupt registers, and the
 * parts of intel_extreme that a test of its sharing does not need. It takes
 * the place of the driver's driver.h, whose read32() and write32() go to
 * real memory. Included once, before the driver's own sources.
 */
#ifndef INTEL_DRIVER_MODEL_H
#define INTEL_DRIVER_MODEL_H

#include <map>
#include <mutex>
#include <set>
#include <shared_mutex>
#include <string>

#include "intel_host.h"
#include <PCI.h>
#include <AGP.h>

/* the driver's driver.h */
#define DRIVER_H
#include "intel_extreme_private.h"

extern char* gDeviceNames[];
extern intel_info* gDeviceInfo[];
extern pci_module_info* gPCI;
extern agp_gart_module_info* gGART;
extern mutex gLock;

static const uint64 kModelAperture = 256ull << 20;
static const uint64 kModelBar = 16ull << 20;
static const addr_t kModelRegisters = 0x1000000000;
static uint8 sModelMemory[128 << 20] __attribute__((aligned(B_PAGE_SIZE)));
static const addr_t kModelApertureBase = (addr_t)sModelMemory;
static const uint32 kModelStolenPages = 16;

struct intel_model {
	std::recursive_mutex	lock;
	std::map<uint32, uint32> registers;
	uint16		deviceID = 0x9b41;
	uint16		pchID = 0x0280;
	uint16		gmch = 3 << 6;
	uint64		aperture = kModelAperture;

	/* what is on now, and how often it was turned on */
	int			mapped = 0, maps = 0;
	int			registerAreas = 0;
	int			handlers = 0, installs = 0;
	int			msi = 0;
	bool		canMsi = true;
	int			gtAtInstall = 0;	/* a GT bank reports when the handler comes */
	int			allocations = 0;	/* of driver.cpp */
	int			allocationsLeft = -1;	/* then one fails; -1: none does */
	int			sems = 0;
	std::set<addr_t>	memory;
	size_t		leftAtUnmap = 0;
	bool		apertureFails = false, registersFail = false;
	bool		handlerFails = false, sharedFails = false;
	int			wrong = 0;			/* a use of what is off */

	int			modules = 0;
	bool		ringWanted = false;
	int			fences = 0;
	int			released = 0;		/* vblank semaphore */
	bool		trace = false;

	interrupt_handler	handler = NULL;
	void*		handlerData = NULL;
	std::shared_mutex	handlerLock;	/* removal waits for running handlers */
	bool		gen11 = false;
};

static intel_model gModel;

#define MODEL_LOCK std::lock_guard<std::recursive_mutex> _guard(gModel.lock)
#define MODEL_TRACE(x...) do { if (gModel.trace) printf(x); } while (0)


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


/* ---- registers: IMR, IIR, IER of every bank, and who reports it ---- */

struct model_bank {
	uint32	imr;		/* IIR at + 4, IER at + 8 */
	uint32	master;		/* its bit in 0x44200, or 0x190010 for the last */
	bool	gt;
};
static const model_bank kModelBanks[] = {
	{0x44304, 1u << 0, true}, {0x44314, 1u << 2, true},
	{0x44324, 1u << 4, true}, {0x44334, 1u << 6, true},
	{0x44404, 1u << 16, false}, {0x44414, 1u << 17, false},
	{0x44424, 1u << 18, false}, {0x44434, 1u << 19, false},
	{0x44444, 1u << 20, false},
	{0x44464, 1u << 22, false}, {0x44474, 1u << 21, false},
	{0x444e4, 1u << 30, false}, {0xc4004, 1u << 23, false},
};
static const uint32 kGuMiscImr = 0x444f4;


/* Panel self refresh of an Ice Lake, behind bit 19 of DE_MISC. Whether the
 * hardware reports it again while its own bit is set is not known; the model
 * takes the worst case. */
static const uint32 kPsrImr = 0x64834;


static inline bool
model_is_ice_lake()
{
	return (gModel.deviceID & 0xff00) == 0x8a00;
}


static uint32
model_pending(uint32 imr)
{
	if (imr == 0x44464 && model_is_ice_lake()
		&& (gModel.registers[kPsrImr + 4] & ~gModel.registers[kPsrImr]) != 0)
		gModel.registers[imr + 4] |= (1u << 19) & ~gModel.registers[imr];
	return gModel.registers[imr + 4] & gModel.registers[imr + 8];
}


static uint32
model_master8()
{
	uint32 bits = gModel.registers[0x44200] & 0x80000000;
	for (const model_bank& bank : kModelBanks) {
		if (gModel.gen11 && bank.gt)
			continue;
		if (model_pending(bank.imr) != 0)
			bits |= bank.master;
	}
	return bits;
}


static uint32
model_master11()
{
	uint32 bits = gModel.registers[0x190010] & 0x80000000;
	if (gModel.registers[0x190018] != 0)
		bits |= 1;
	if (gModel.registers[0x19001c] != 0)
		bits |= 2;
	if ((model_master8() & 0x80000000) != 0 && (model_master8() & 0x7fffffff) != 0)
		bits |= 1 << 16;
	if (model_pending(kGuMiscImr) != 0)
		bits |= 1 << 29;
	return bits;
}


/* a test that has more of the card than this file: around each access */
static void (*sModelBeforeRead)(uint32 reg) = NULL;
static void (*sModelAfterWrite)(uint32 reg, uint32 value, uint32 before) = NULL;


static uint32
model_read(uint32 reg)
{
	MODEL_LOCK;
	if (sModelBeforeRead != NULL)
		sModelBeforeRead(reg);
	if (gModel.registerAreas == 0)
		gModel.wrong++;
	if (reg == 0x44200)
		return model_master8();
	if (reg == 0x190010)
		return model_master11();
	return gModel.registers[reg];
}


static bool
model_is_identity(uint32 reg)
{
	for (const model_bank& bank : kModelBanks) {
		if (reg == bank.imr + 4)
			return true;
	}
	if (reg == kPsrImr + 4)
		return model_is_ice_lake();
	return reg == kGuMiscImr + 4 || reg == 0x190018 || reg == 0x19001c;
}


/* how often the master went on with a GT bank still reporting */
static int sGtAtMasterOn = 0;


static void
model_write(uint32 reg, uint32 value)
{
	MODEL_LOCK;
	if (value >> 31 != 0 && ((reg == 0x44200 && (model_master8() & 0x7f) != 0)
			|| (reg == 0x190010 && (model_master11() & 3) != 0)))
		sGtAtMasterOn++;
	if (gModel.registerAreas == 0)
		gModel.wrong++;
	MODEL_TRACE("W %06x %08x\n", reg, value);
	const uint32 before = gModel.registers[reg];
	if (model_is_identity(reg))
		gModel.registers[reg] &= ~value;
	else
		gModel.registers[reg] = value;
	if (sModelAfterWrite != NULL)
		sModelAfterWrite(reg, value, before);
}


/* An event of the hardware: latched only when the mask lets it through. */
static void
model_event(uint32 imr, uint32 bits)
{
	MODEL_LOCK;
	gModel.registers[imr + 4] |= bits & ~gModel.registers[imr];
}


static bool
model_wants_interrupt()
{
	MODEL_LOCK;
	uint32 master = gModel.gen11 ? model_master11() : model_master8();
	return (master & 0x80000000) != 0 && (master & 0x7fffffff) != 0;
}


/* The CPU: runs the handler as long as the card asks for it. False: it was
 * still asking after many rounds, which freezes a real computer. */
static bool
model_run_interrupts()
{
	for (int round = 0; round < 50; round++) {
		if (!model_wants_interrupt())
			return true;
		std::shared_lock<std::shared_mutex> running(gModel.handlerLock);
		if (gModel.handler == NULL)
			return true;
		gModel.handler(gModel.handlerData);
	}
	return !model_wants_interrupt();
}


static inline uint32
read32(intel_info& info, uint32 reg)
{
	return model_read(info.register_blocks[REGISTER_BLOCK(reg)]
		+ REGISTER_REGISTER(reg));
}


static inline void
write32(intel_info& info, uint32 reg, uint32 value)
{
	model_write(info.register_blocks[REGISTER_BLOCK(reg)]
		+ REGISTER_REGISTER(reg), value);
}


static inline uint16 read16(intel_info& info, uint32 reg) { return read32(info, reg); }


/* ---- PCI ---- */

static long
model_nth_pci(long index, pci_info* info)
{
	memset(info, 0, sizeof(*info));
	info->vendor_id = 0x8086;
	if (index == 0) {
		info->class_base = PCI_bridge;
		info->class_sub = PCI_isa;
		info->device_id = gModel.pchID;
		return B_OK;
	}
	if (index != 1)
		return B_ENTRY_NOT_FOUND;
	info->class_base = PCI_display;
	info->class_sub = PCI_vga;
	info->device = 2;
	info->revision = 2;
	info->u.h0.interrupt_pin = 1;
	info->u.h0.interrupt_line = 11;
	info->device_id = gModel.deviceID;
	info->u.h0.base_registers[0] = 0xc0000000;
	info->u.h0.base_registers[1] = 0x60;
	info->u.h0.base_register_sizes[0] = kModelBar;
	info->u.h0.base_register_flags[0] = PCI_address_type_64;
	info->u.h0.base_registers[2] = 0xa0000000;
	info->u.h0.base_register_sizes[2] = (uint32)gModel.aperture;
	info->u.h0.base_register_sizes[3] = gModel.aperture >> 32;
	info->u.h0.base_register_flags[2] = PCI_address_type_64;
	return B_OK;
}


static uint32
model_read_config(uint8, uint8, uint8, uint16 offset, uint8)
{
	return offset == 0x50 ? gModel.gmch : 0;
}


static void
model_write_config(uint8, uint8, uint8, uint16 offset, uint8, uint32 value)
{
	MODEL_TRACE("PCI %x %x\n", offset, value);
}


static inline uint32
get_pci_config(pci_info* info, uint8 offset, uint8 size)
{
	return gPCI->read_pci_config(info->bus, info->device, info->function,
		offset, size);
}


static inline void
set_pci_config(pci_info* info, uint8 offset, uint8 size, uint32 value)
{
	gPCI->write_pci_config(info->bus, info->device, info->function, offset,
		size, value);
}


static status_t model_power(uint8, uint8, uint8, uint8) { MODEL_TRACE("D0\n"); return B_OK; }
static uint32 model_msi_count(uint8, uint8, uint8) { return gModel.canMsi; }


static status_t
model_configure_msi(uint8, uint8, uint8, uint32, uint32* vector)
{
	*vector = 40;
	MODEL_TRACE("MSI on\n");
	return gModel.msi++ == 0 ? B_OK : B_ERROR;
}


static status_t
model_unconfigure_msi(uint8, uint8, uint8)
{
	MODEL_TRACE("MSI off\n");
	gModel.msi--;
	return B_OK;
}


static status_t model_msi_ok(uint8, uint8, uint8) { return B_OK; }


/* ---- aperture ---- */

static aperture_id
model_map_aperture(uint8, uint8, uint8, size_t, addr_t* _base)
{
	MODEL_LOCK;
	if (gModel.apertureFails)
		return B_ERROR;
	MODEL_TRACE("aperture on\n");
	gModel.mapped++;
	gModel.maps++;
	*_base = kModelApertureBase;
	return 7;
}


static status_t
model_unmap_aperture(aperture_id)
{
	MODEL_LOCK;
	MODEL_TRACE("aperture off\n");
	gModel.leftAtUnmap += gModel.memory.size();
	gModel.memory.clear();
	gModel.mapped--;
	return B_OK;
}


static status_t
model_aperture_info(aperture_id, aperture_info* info)
{
	info->physical_base = 0xa0000000;
	info->base = kModelApertureBase;
	info->size = gModel.aperture;
	info->reserved_size = kModelStolenPages * B_PAGE_SIZE;
	return B_OK;
}


static status_t
model_allocate(aperture_id, size_t size, size_t, uint32, addr_t* _base,
	phys_addr_t* _physical)
{
	MODEL_LOCK;
	if (gModel.mapped != 1)
		gModel.wrong++;
	addr_t base = kModelApertureBase;
	while (gModel.memory.count(base) != 0)
		base += 1 << 20;
	if (base + size > kModelApertureBase + sizeof(sModelMemory))
		return B_NO_MEMORY;
	gModel.memory.insert(base);
	MODEL_TRACE("allocate %lx\n", (long)size);
	*_base = base;
	if (_physical != NULL)
		*_physical = 0x10000000;
	return B_OK;
}


static status_t
model_free(aperture_id, addr_t base)
{
	MODEL_LOCK;
	if (gModel.mapped != 1)
		gModel.wrong++;
	return gModel.memory.erase(base) == 1 ? B_OK : B_BAD_VALUE;
}


static pci_module_info
model_pci()
{
	pci_module_info pci = {};
	pci.get_nth_pci_info = model_nth_pci;
	pci.read_pci_config = model_read_config;
	pci.write_pci_config = model_write_config;
	pci.set_powerstate = model_power;
	pci.get_msi_count = model_msi_count;
	pci.configure_msi = model_configure_msi;
	pci.unconfigure_msi = model_unconfigure_msi;
	pci.enable_msi = model_msi_ok;
	pci.disable_msi = model_msi_ok;
	return pci;
}


static agp_gart_module_info
model_gart()
{
	agp_gart_module_info gart = {};
	gart.map_aperture = model_map_aperture;
	gart.unmap_aperture = model_unmap_aperture;
	gart.get_aperture_info = model_aperture_info;
	gart.allocate_memory = model_allocate;
	gart.free_memory = model_free;
	return gart;
}


extern "C" status_t
get_module(const char* name, module_info** _info)
{
	static pci_module_info pci = model_pci();
	static agp_gart_module_info gart = model_gart();
	__atomic_fetch_add(&gModel.modules, 1, __ATOMIC_SEQ_CST);
	*_info = strcmp(name, B_PCI_MODULE_NAME) == 0
		? (module_info*)&pci : (module_info*)&gart;
	return B_OK;
}


extern "C" status_t
put_module(const char*)
{
	__atomic_fetch_sub(&gModel.modules, 1, __ATOMIC_SEQ_CST);
	return B_OK;
}


/* ---- areas, semaphores, the interrupt vector ---- */

static std::map<area_id, void*> gAreas;
static area_id gNextArea = 100;


area_id
create_area(const char*, void** _address, uint32, size_t size, uint32, uint32)
{
	MODEL_LOCK;
	if (gModel.sharedFails)
		return B_NO_MEMORY;
	*_address = calloc(1, size);
	gAreas[gNextArea] = *_address;
	return gNextArea++;
}


area_id
map_physical_memory(const char* name, phys_addr_t, size_t, uint32, uint32,
	void** _address)
{
	MODEL_LOCK;
	if (strcmp(name, "intel extreme mmio") != 0) {
		/* only to flush a new frame buffer */
		*_address = NULL;
		gAreas[gNextArea] = NULL;
		return gNextArea++;
	}
	if (gModel.registersFail)
		return B_ERROR;
	gModel.registerAreas++;
	*_address = (void*)kModelRegisters;
	gAreas[gNextArea] = *_address;
	return gNextArea++;
}


status_t
delete_area(area_id area)
{
	MODEL_LOCK;
	auto found = gAreas.find(area);
	if (found == gAreas.end()) {
		gModel.wrong++;
		return B_BAD_VALUE;
	}
	if (found->second == (void*)kModelRegisters)
		gModel.registerAreas--;
	else
		free(found->second);
	gAreas.erase(found);
	return B_OK;
}


static std::map<sem_id, int32> gSems;
static sem_id gNextSem = 10;


sem_id
create_sem(int32, const char*)
{
	MODEL_LOCK;
	gSems[gNextSem] = -1;		/* one thread waits for the blank */
	gModel.sems++;
	return gNextSem++;
}


status_t
delete_sem(sem_id sem)
{
	MODEL_LOCK;
	if (gSems.erase(sem) == 0)
		return B_BAD_SEM_ID;
	gModel.sems--;
	return B_OK;
}


status_t acquire_sem(sem_id) { return B_OK; }
status_t release_sem(sem_id) { return B_OK; }
status_t set_sem_owner(sem_id, team_id) { return B_OK; }


status_t
get_sem_count(sem_id sem, int32* _count)
{
	MODEL_LOCK;
	auto found = gSems.find(sem);
	if (found == gSems.end())
		return B_BAD_SEM_ID;
	*_count = found->second;
	return B_OK;
}


status_t
release_sem_etc(sem_id, int32, uint32)
{
	MODEL_LOCK;
	gModel.released++;
	return B_OK;
}


status_t
install_io_interrupt_handler(int32, interrupt_handler handler, void* data, uint32)
{
	if (gModel.handlerFails)
		return B_ERROR;
	std::unique_lock<std::shared_mutex> alone(gModel.handlerLock);
	MODEL_TRACE("handler on\n");
	if ((gModel.gen11 ? model_master11() & 3 : model_master8() & 0x7f) != 0)
		gModel.gtAtInstall++;
	gModel.handler = handler;
	gModel.handlerData = data;
	gModel.handlers++;
	gModel.installs++;
	return B_OK;
}


status_t
remove_io_interrupt_handler(int32, interrupt_handler handler, void* data)
{
	/* One that was still running on another CPU ends now. The model does not
	 * have the interrupt registers from before Gen 8. */
	if (gModel.deviceID != 0x0166)
		handler(data);
	std::unique_lock<std::shared_mutex> alone(gModel.handlerLock);
	MODEL_TRACE("handler off\n");
	if (handler != gModel.handler || data != gModel.handlerData)
		gModel.wrong++;
	gModel.handler = NULL;
	gModel.handlers--;
	return B_OK;
}


void* load_driver_settings(const char*) { return &gModel; }


/* ---- memory of driver.cpp, one allocation of which may fail ---- */

static bool
model_allocation_fails()
{
	if (gModel.allocationsLeft < 0)
		return false;
	return gModel.allocationsLeft-- == 0;
}


static void*
model_malloc(size_t size)
{
	if (model_allocation_fails())
		return NULL;
	gModel.allocations++;
	return malloc(size);
}


static char*
model_strdup(const char* string)
{
	if (model_allocation_fails())
		return NULL;
	gModel.allocations++;
	return strdup(string);
}


static void
model_free_memory(void* memory)
{
	if (memory != NULL)
		gModel.allocations--;
	free(memory);
}


/* ---- the rest of the driver ---- */

#include "intel_gpu.h"

static const intel_gpu_device kModelDevice = {
	0x9b41, 9, "Comet Lake GT2", 1, 0, true, 0, 24000000
};


const intel_gpu_device*
intel_gpu_find_device(uint16 id)
{
	return id == kModelDevice.device_id ? &kModelDevice : NULL;
}


int
intel_gpu_switch(void*, uint16 id, const char* name)
{
	return id == kModelDevice.device_id && gModel.ringWanted
		&& strcmp(name, "intel_kernel") != 0;
}


status_t
intel_gpu_fence_start(intel_info& info, bool)
{
	gModel.fences++;
	info.render_gpu = (intel_gpu*)calloc(1, sizeof(intel_gpu));
	return B_OK;
}


void
intel_gpu_fence_stop(intel_info& info)
{
	/* it resets the engine: the registers must be there, the handler gone */
	if (info.render_gpu != NULL && (gModel.registerAreas == 0 || gModel.handlers != 0))
		gModel.wrong++;
	free(info.render_gpu);
	info.render_gpu = NULL;
}


void intel_gpu_fence_release(intel_info&) {}
status_t intel_gpu_kernel_start(intel_info&) { return B_OK; }
void intel_gpu_kernel_stop(intel_info&) {}
int32 intel_gpu_handle_gt_interrupt(intel_gpu&, uint32) { return B_HANDLED_INTERRUPT; }
bool intel_gpu_owns_ggtt(const intel_info&, addr_t) { return false; }
void intel_gpu_flush_range(const void*, size_t) {}
void intel_display_watch_start(intel_info&) {}
void intel_display_watch_stop(intel_info&) {}
static bool sModelWatchPaused = false;
void intel_display_watch_pause(bool pause) { sModelWatchPaused = pause; }
bool parse_vbt_from_bios(struct intel_shared_info*) { return false; }
extern "C" void r5_gpu_init() {}
extern "C" void r5_gpu_set_level(uint32_t, int) {}
extern "C" int r5_gpu_switch_named(void*, const char*) { return 0; }
extern "C" void r5_gpu_uninit() {}
extern "C" void r5_gpu_set_sensors(int) {}

/* ---- the kernel's sleep ---- */

#include <r5_sleep.h>

static r5_sleep_hook sModelSleepHook = NULL;
static void* sModelSleepCookie = NULL;
static r5_sleep_check sModelSleepCheck = NULL;
static int sModelRestarts = 0;
static bool sModelHookFails = false;


extern "C" status_t
r5_register_sleep_hook(const char*, const r5_sleep_pci_device* device,
	r5_sleep_hook hook, void* cookie)
{
	if (sModelHookFails || sModelSleepHook != NULL || device->device != 2)
		return B_ERROR;
	sModelSleepHook = hook;
	sModelSleepCookie = cookie;
	return B_OK;
}


extern "C" status_t
r5_unregister_sleep_hook(r5_sleep_hook hook, void* cookie)
{
	if (sModelSleepHook != hook || sModelSleepCookie != cookie)
		gModel.wrong++;
	sModelSleepHook = NULL;
	return B_OK;
}


extern "C" status_t
r5_register_sleep_check(r5_sleep_check check, void*)
{
	sModelSleepCheck = check;
	return B_OK;
}


extern "C" status_t
r5_unregister_sleep_check(r5_sleep_check check, void*)
{
	if (sModelSleepCheck != check)
		gModel.wrong++;
	sModelSleepCheck = NULL;
	return B_OK;
}


extern "C" void
r5_sleep_refuse(char* reason, size_t size, const char* format, ...)
{
	va_list args;
	va_start(args, format);
	vsnprintf(reason, size, format, args);
	va_end(args);
}


extern "C" void r5_sleep_restart(const char*) { sModelRestarts++; }

device_hooks gR5GpuHooks;
device_hooks gR5GpuSensorHooks;

#endif
