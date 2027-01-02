/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * intel_extreme shares its card with another drawing driver: the real driver
 * sources (driver.cpp, device.cpp, intel_extreme.cpp, power.cpp,
 * intel_share.cpp) on a model of one card, scripts/intel-host/driver_model.h.
 *
 * Proven here: what is on after every order of open, acquire, release and
 * close, from one thread and from several; that the last one out turns the
 * card off once; that a hook is never called after it was taken away; every
 * refusal; that no interrupt is left that comes back for ever.
 * Not proven: anything about a real card, its timing or the picture. The
 * model has no page table: it counts how often intel_gart would write one.
 */
#include "driver_model.h"

#include "../distro/graphics/src/add-ons/kernel/drivers/graphics/intel_extreme/power.cpp"
#undef TRACE
#undef ERROR
#undef CALLED
#include "../distro/graphics/src/add-ons/kernel/drivers/graphics/intel_extreme/intel_extreme.cpp"
#undef TRACE
#undef ERROR
#undef CALLED
#define malloc(size) model_malloc(size)
#define strdup(string) model_strdup(string)
#define free(memory) model_free_memory(memory)
#include "../distro/graphics/src/add-ons/kernel/drivers/graphics/intel_extreme/driver.cpp"
#undef malloc
#undef strdup
#undef free
#undef TRACE
#undef ERROR
#undef CALLED
#include "../distro/graphics/src/add-ons/kernel/drivers/graphics/intel_extreme/device.cpp"
#include "../distro/graphics/src/add-ons/kernel/drivers/graphics/intel_extreme/intel_share.cpp"

#include <atomic>
#include <thread>

const char* gRevision = "r5-10000";
const char* gSemaphore = NULL;
#include <vector>


static int sFailures = 0;
static const char* sCase = "";

#define CHECK(x) \
	do { \
		if (!(x)) { \
			printf("FAIL %s: line %d: %s\n", sCase, __LINE__, #x); \
			sFailures++; \
		} \
	} while (0)

static const uint16 kGen8 = 0x1616, kGen9 = 0x9b41, kGen12 = 0x9a49;
static const uint16 kGen7 = 0x0166, kIceLake = 0x8a52;

static intel_share_module_info* sShare = (intel_share_module_info*)modules[0];


static void
new_card(uint16 id)
{
	gModel.registers.clear();
	gModel.deviceID = id;
	gModel.pchID = id == kGen12 ? 0xa082 : (id & 0xff00) == 0x8a00 ? 0x3482
		: id == kGen9 ? 0x0284 : 0x9cc3;
	gModel.gen11 = id == kGen12 || (id & 0xff00) == 0x8a00;
	gModel.gmch = 3 << 6;
	gModel.aperture = kModelAperture;
	gModel.apertureFails = gModel.registersFail = false;
	gModel.handlerFails = gModel.sharedFails = false;
	gModel.canMsi = true;
	gModel.gtAtInstall = 0;
	gModel.maps = gModel.installs = 0;
	gModel.leftAtUnmap = 0;
	gModel.wrong = 0;
	gModel.released = 0;
}


static bool
master_is_on()
{
	MODEL_LOCK;
	return (gModel.registers[gModel.gen11 ? 0x190010 : 0x44200] >> 31) != 0;
}


static void
check_off()
{
	CHECK(gModel.mapped == 0);
	CHECK(gModel.registerAreas == 0);
	CHECK(gModel.handlers == 0);
	CHECK(gModel.msi == 0);
	CHECK(gModel.sems == 0);
	CHECK(gModel.memory.empty());
	CHECK(gModel.leftAtUnmap == 0);
	CHECK(gAreas.empty());
	CHECK(gModel.wrong == 0);
	CHECK(!master_is_on());
}


static void
check_on()
{
	CHECK(gModel.mapped == 1);
	CHECK(gModel.registerAreas == 1);
	CHECK(gModel.handlers == 1);
	CHECK(gModel.msi == 1);
	CHECK(gModel.wrong == 0);
}


static status_t
open_screen(void** _cookie)
{
	return gDeviceHooks.open(gDeviceNames[0], 0, _cookie);
}


static void
close_screen(void* cookie)
{
	gDeviceHooks.close(cookie);
	gDeviceHooks.free(cookie);
}


static bool
start_driver(uint16 id)
{
	new_card(id);
	status_t status = init_driver();
	CHECK(status == B_OK);
	return status == B_OK;
}


static void
stop_driver()
{
	check_off();
	uninit_driver();
	CHECK(gModel.modules == 0);
	CHECK(gModel.allocations == 0);
}


/* ---- the other driver ---- */

struct other_driver {
	std::atomic<int>	calls{0};
	std::atomic<bool>	allowed{true};
	std::atomic<bool>	inside{false};
	std::atomic<bool>	hold{false};
	std::atomic<int>	late{0};
	std::atomic<uint32>	bits{0};
	bool				thread = false;		/* the rest is done elsewhere */
	int32				answer = B_HANDLED_INTERRUPT;
};


/* what the other driver does with its registers after an interrupt */
static void
clear_gt()
{
	if (gModel.gen11) {
		model_write(0x190018, ~0u);
		model_write(0x19001c, ~0u);
	} else {
		for (int bank = 0; bank < 4; bank++)
			model_write(0x44308 + bank * 0x10, ~0u);
	}
}


static int32
other_hook(void* cookie, uint32 bits)
{
	other_driver& other = *(other_driver*)cookie;
	other.inside = true;
	if (!other.allowed)
		other.late++;
	other.calls++;
	other.bits |= bits;
	while (other.hold)
		usleep(50);

	if (!other.thread) {
		clear_gt();
		if (sShare->interrupt_done(0) != B_OK)
			other.late++;
	}
	other.inside = false;
	return other.answer;
}


static void
gt_event()
{
	MODEL_LOCK;
	if (gModel.gen11)
		gModel.registers[0x190018] |= 1;
	else {
		gModel.registers[0x44304] = 0;
		gModel.registers[0x4430c] = ~0u;
		model_event(0x44304, 1);
	}
}


/* ---- cases ---- */

/* Runs a string of steps: o/c open and close, a/r acquire and release. */
static void
run_order(uint16 id, const std::string& steps)
{
	std::string name = std::to_string(id) + " " + steps;
	sCase = name.c_str();
	if (!start_driver(id))
		return;

	std::vector<void*> cookies;
	other_driver other;
	bool taken = false;
	bool oldRing = false;		/* the open screen runs its own ring */
	int expectedMaps = 0;
	for (char step : steps) {
		const bool wasOn = taken || !cookies.empty();
		const bool firstOpen = cookies.empty();
		std::map<uint32, uint32> gt;
		for (uint32 reg = 0x44300; reg < 0x44340; reg += 4)
			gt[reg] = gModel.registers[reg];
		for (uint32 reg = 0x190030; reg <= 0x190044; reg += 4)
			gt[reg] = gModel.registers[reg];

		void* cookie;
		intel_share_info info;
		switch (step) {
			case 'o':
				CHECK(open_screen(&cookie) == B_OK);
				cookies.push_back(cookie);
				if (firstOpen)
					oldRing = !taken;
				CHECK(gDeviceInfo[0]->legacy_ring == oldRing);
				if (firstOpen && taken) {
					CHECK(gDeviceInfo[0]->shared_info->primary_ring_buffer.size
						== 0);
				}
				break;
			case 'c':
				close_screen(cookies.back());
				cookies.pop_back();
				break;
			case 'a':
			{
				status_t status = sShare->acquire(0, &info);
				if (!cookies.empty() && oldRing) {
					CHECK(status == B_BUSY);
					break;
				}
				CHECK(status == B_OK);
				taken = true;
				CHECK(info.device_id == id && info.device == 2);
				CHECK(info.registers == kModelRegisters);
				CHECK(info.registers_size == kModelBar);
				CHECK(info.ggtt_screen_size == kModelAperture);
				CHECK(info.ggtt_size == 4096ull << 20);
				CHECK(sShare->set_interrupt_hook(0, other_hook, &other) == B_OK);
				/* the other driver turns its interrupts on */
				for (uint32 reg = 0x190030; reg <= 0x190044; reg += 4)
					gModel.registers[reg] = 0x12340000 | reg;
				gModel.registers[0x44304] = 0;
				gModel.registers[0x4430c] = 0x101;
				break;
			}
			case 'r':
				if (!taken) {
					CHECK(sShare->release(0) == B_NOT_ALLOWED);
					break;
				}
				CHECK(sShare->release(0) == B_OK);
				taken = false;
				/* nothing of the GT is left on */
				CHECK(gModel.registers[gModel.gen11 ? 0x190030 : 0x4430c] == 0);
				break;
		}
		if (taken && (step == 'o' || step == 'c')) {
			for (auto& entry : gt)
				CHECK(gModel.registers[entry.first] == entry.second);
		}

		const bool on = taken || !cookies.empty();
		if (on && !wasOn)
			expectedMaps++;
		CHECK(gModel.maps == expectedMaps);
		CHECK(gModel.installs == expectedMaps);
		if (!on) {
			check_off();
			continue;
		}
		check_on();
		CHECK(gModel.sems == (cookies.empty() ? 0 : 1));
		CHECK(gModel.memory.empty() == cookies.empty());
		if (cookies.empty()) {
			/* pipes A, B and C are quiet without a screen */
			for (uint32 reg = 0x4440c; reg <= 0x4442c; reg += 0x10)
				CHECK(gModel.registers[reg] == 0);
		}

		/* a blank reaches the screen, and only when there is one */
		int released = gModel.released;
		model_event(0x44404, 1);
		CHECK(model_run_interrupts());
		CHECK((gModel.released > released) == !cookies.empty());
		if (taken) {
			int calls = other.calls;
			gt_event();
			CHECK(model_run_interrupts());
			CHECK(other.calls == calls + 1);
		}
		/* an opregion event stays masked */
		model_event(kGuMiscImr, 1 << 27);
		CHECK(model_run_interrupts());
	}
	stop_driver();
}


static void
orders(uint16 id, std::string steps, int open, bool taken, bool oldRing,
	size_t length)
{
	if (steps.size() == length) {
		/* both ways out */
		std::string closes(open, 'c');
		run_order(id, steps + closes + (taken ? "r" : ""));
		if (taken && open > 0)
			run_order(id, steps + "r" + closes);
		return;
	}
	if (open < 2) {
		orders(id, steps + 'o', open + 1, taken, open == 0 ? !taken : oldRing,
			length);
	}
	if (open > 0)
		orders(id, steps + 'c', open - 1, taken, oldRing, length);
	if (!taken)
		orders(id, steps + 'a', open, open == 0 || !oldRing, oldRing, length);
	else
		orders(id, steps + 'r', open, false, oldRing, length);
}


static void
refused(const char* name, uint16 id, status_t expected, void (*change)() = NULL)
{
	sCase = name;
	if (!start_driver(id))
		return;
	if (change != NULL)
		change();
	intel_share_info info;
	status_t status = sShare->acquire(0, &info);
	if (status != expected)
		printf("     %s: status %d\n", name, status);
	CHECK(status == expected);
	CHECK(gModel.maps == 0 && gModel.registers.empty());
	CHECK(sShare->set_interrupt_hook(0, other_hook, NULL) == B_NOT_ALLOWED);
	CHECK(sShare->release(0) == B_NOT_ALLOWED);
	check_off();

	/* the screen does not notice */
	void* cookie;
	CHECK(open_screen(&cookie) == B_OK);
	CHECK(gDeviceInfo[0]->legacy_ring);
	check_on();
	close_screen(cookie);
	stop_driver();
}


static void
refusals()
{
	refused("Gen 7", kGen7, B_NOT_SUPPORTED);
	/* the driver's table has these rows switched off */
	refused("Cherryview", kGen8, B_NOT_SUPPORTED,
		[] { gDeviceInfo[0]->device_type = DeviceType(INTEL_MODEL_CHVM); });
	refused("table as small as the aperture", kGen9, B_NOT_SUPPORTED,
		[] { gModel.gmch = 1 << 6; gDeviceInfo[0]->pci->u.h0
			.base_register_sizes[2] = 1u << 30; });
	refused("no table", kGen9, B_NOT_SUPPORTED, [] { gModel.gmch = 0; });

	sCase = "arguments";
	if (start_driver(kGen9)) {
		intel_share_info info;
		CHECK(sShare->acquire(0, NULL) == B_BAD_VALUE);
		CHECK(sShare->acquire(1, &info) == B_BAD_INDEX);
		CHECK(sShare->acquire(~0u, &info) == B_BAD_INDEX);
		CHECK(sShare->release(1) == B_BAD_INDEX);
		CHECK(sShare->set_interrupt_hook(1, NULL, NULL) == B_BAD_INDEX);
		CHECK(sShare->acquire(0, &info) == B_OK);
		CHECK(sShare->acquire(0, &info) == B_BUSY);
		CHECK(gDeviceInfo[0]->card_users == 1);
		other_driver other;
		CHECK(sShare->set_interrupt_hook(0, other_hook, &other) == B_OK);
		CHECK(sShare->set_interrupt_hook(0, other_hook, &other) == B_BUSY);
		CHECK(sShare->set_interrupt_hook(0, NULL, NULL) == B_OK);
		CHECK(sShare->set_interrupt_hook(0, other_hook, &other) == B_OK);
		/* release takes a forgotten hook away */
		CHECK(sShare->release(0) == B_OK);
		CHECK(sShare->release(0) == B_NOT_ALLOWED);
		CHECK(gDeviceInfo[0]->gt_hook == NULL);
		stop_driver();
	}
}


/* A card that does not come up leaves nothing on, and works the next time. */
static void
broken_start(const char* name, bool intel_model::*what, bool screenFails)
{
	sCase = name;
	if (!start_driver(kGen9))
		return;
	gModel.*what = true;
	intel_share_info info;
	CHECK((sShare->acquire(0, &info) == B_OK) == (what == &intel_model::sharedFails));
	if (gDeviceInfo[0]->gt_taken)
		CHECK(sShare->release(0) == B_OK);
	check_off();
	void* cookie;
	status_t status = open_screen(&cookie);
	CHECK((status != B_OK) == screenFails);
	if (status == B_OK) {
		CHECK(gModel.sems == 0 && gModel.msi == 0);
		close_screen(cookie);
	}
	check_off();

	/* the screen fails while the other driver has the card */
	gModel.*what = false;
	CHECK(sShare->acquire(0, &info) == B_OK);
	gModel.*what = true;
	status = open_screen(&cookie);
	CHECK((status != B_OK) == (what == &intel_model::sharedFails));
	if (status == B_OK)
		close_screen(cookie);
	check_on();
	gModel.*what = false;
	CHECK(open_screen(&cookie) == B_OK);
	CHECK(sShare->release(0) == B_OK);
	check_on();
	close_screen(cookie);
	stop_driver();
}


static void
left_memory()
{
	sCase = "memory app_server left behind";
	if (!start_driver(kGen9))
		return;
	intel_share_info info;
	CHECK(sShare->acquire(0, &info) == B_OK);
	for (int start = 0; start < 3; start++) {
		void* cookie;
		CHECK(open_screen(&cookie) == B_OK);
		size_t before = gModel.memory.size();
		intel_allocate_graphics_memory memory = {};
		memory.magic = INTEL_PRIVATE_DATA_MAGIC;
		memory.size = 1 << 20;
		for (int i = 0; i < 3; i++) {
			CHECK(gDeviceHooks.control(cookie, INTEL_ALLOCATE_GRAPHICS_MEMORY,
				&memory, sizeof(memory)) == B_OK);
		}
		intel_free_graphics_memory gone = {};
		gone.magic = INTEL_PRIVATE_DATA_MAGIC;
		gone.buffer_base = memory.buffer_base;
		// of another program, of nobody, at a kernel address, and too short
		gHostTeam = 2;
		CHECK(gDeviceHooks.control(cookie, INTEL_FREE_GRAPHICS_MEMORY, &gone,
			sizeof(gone)) == B_NOT_ALLOWED);
		gHostTeam = 1;
		gone.buffer_base += B_PAGE_SIZE;
		CHECK(gDeviceHooks.control(cookie, INTEL_FREE_GRAPHICS_MEMORY, &gone,
			sizeof(gone)) == B_BAD_VALUE);
		gone.buffer_base -= B_PAGE_SIZE;
		CHECK(gDeviceHooks.control(cookie, INTEL_GET_PRIVATE_DATA,
			(void*)((addr_t)1 << 63), sizeof(intel_get_private_data))
			== B_BAD_ADDRESS);
		CHECK(gDeviceHooks.control(cookie, INTEL_FREE_GRAPHICS_MEMORY, &gone,
			sizeof(gone) - 1) == B_BAD_ADDRESS);
		CHECK(gModel.memory.size() == before + 3);
		// root may, also what another program left
		if (start == 2) {
			gHostTeam = 2;
			gHostUser = 0;
		}
		CHECK(gDeviceHooks.control(cookie, INTEL_FREE_GRAPHICS_MEMORY, &gone,
			sizeof(gone)) == B_OK);
		gHostTeam = 1;
		gHostUser = 1000;
		CHECK(gModel.memory.size() == before + 2);
		close_screen(cookie);
		CHECK(gModel.memory.empty());
	}
	CHECK(gModel.maps == 1);
	CHECK(sShare->release(0) == B_OK);
	stop_driver();
}


/* Everything the firmware may leave on. */
static void
firmware_leaves_all_on()
{
	MODEL_LOCK;
	for (const model_bank& bank : kModelBanks) {
		/* hot plug has a bank of its own from Gen 11 on, pipe D comes with
		 * Gen 12 */
		if (!gModel.gen11 && (bank.imr == 0x44474 || bank.imr == 0x44434))
			continue;
		if (gModel.gen11 && bank.gt)
			continue;
		if (model_is_ice_lake() && bank.imr == 0x44434)
			continue;
		gModel.registers[bank.imr + 8] = gModel.registers[bank.imr + 4] = ~0u;
	}
	gModel.registers[0x44200] = 1u << 31;
	if (gModel.gen11) {
		gModel.registers[kGuMiscImr + 8] = gModel.registers[kGuMiscImr + 4] = ~0u;
		for (uint32 reg = 0x190030; reg <= 0x190040; reg += 4)
			gModel.registers[reg] = ~0u;
		gModel.registers[0x190018] = gModel.registers[0x19001c] = ~0u;
		gModel.registers[0x190010] = 1u << 31;
	}
	if (model_is_ice_lake())
		gModel.registers[kPsrImr + 4] = ~0u;
}


static void
firmware_state(uint16 id)
{
	/* the screen alone, acquire() alone, and the screen after acquire() */
	for (int how = 0; how < 3; how++) {
		sCase = how == 0 ? "left by the firmware, screen"
			: how == 1 ? "left by the firmware, acquire"
			: "left by the firmware, acquire and screen";
		if (!start_driver(id))
			return;
		firmware_leaves_all_on();
		intel_share_info info;
		void* cookie = NULL;
		if (how != 0)
			CHECK(sShare->acquire(0, &info) == B_OK);
		if (how != 1)
			CHECK(open_screen(&cookie) == B_OK);
		/* from Gen 11 on the handler clears them for the screen alone */
		if (how != 0 || !gModel.gen11) {
			CHECK(gModel.gtAtInstall == 0);
			for (uint32 reg = 0x4430c; reg <= 0x4433c; reg += 0x10)
				CHECK(gModel.gen11 || gModel.registers[reg] == 0);
			for (uint32 reg = 0x190030; reg <= 0x190040; reg += 4)
				CHECK(gModel.registers[reg] == 0);
		}
		CHECK(master_is_on());
		CHECK(model_run_interrupts());
		if (gModel.gen11)
			CHECK(gModel.registers[0x4443c] == 0);
		if (how != 1) {
			int released = gModel.released;
			model_event(0x44404, 1);
			CHECK(model_run_interrupts());
			CHECK(gModel.released == released + 1);
			close_screen(cookie);
		}
		if (how != 0)
			CHECK(sShare->release(0) == B_OK);
		stop_driver();
	}
}


/* A level-triggered line that this card shares with another device, as
 * io_interrupt_handler() serves it: the card's handler first, and the next one
 * only when it says "unhandled". False: the line stays up. */
static bool
run_shared_line(bool& other)
{
	for (int round = 0; round < 50; round++) {
		if (!model_wants_interrupt() && !other)
			return true;
		if (gModel.handler(gModel.handlerData) == B_UNHANDLED_INTERRUPT)
			other = false;
	}
	return false;
}


static void
shared_line(uint16 id)
{
	sCase = "a line shared with another device";
	new_card(id);
	gModel.canMsi = false;
	CHECK(init_driver() == B_OK);
	intel_share_info info;
	void* cookie;
	CHECK(sShare->acquire(0, &info) == B_OK);
	CHECK(!info.use_msi && info.irq == 11);
	CHECK(open_screen(&cookie) == B_OK);
	CHECK(gModel.msi == 0 && gModel.handlers == 1);
	other_driver other;
	other.thread = true;
	CHECK(sShare->set_interrupt_hook(0, other_hook, &other) == B_OK);

	bool device = true;
	CHECK(run_shared_line(device) && other.calls == 0);

	/* while the other driver works on the GT, twice */
	gt_event();
	device = true;
	CHECK(run_shared_line(device) && other.calls == 1);
	CHECK(!master_is_on());
	device = true;
	CHECK(run_shared_line(device) && other.calls == 1);

	/* and with a blank at the same time, which the screen gets */
	int released = gModel.released;
	model_event(0x44404, 1);
	device = true;
	CHECK(run_shared_line(device));
	CHECK(gModel.released == released + 1 && !master_is_on());

	clear_gt();
	device = true;
	CHECK(run_shared_line(device));
	CHECK(sShare->interrupt_done(0) == B_OK);
	CHECK(master_is_on());
	gt_event();
	device = true;
	CHECK(run_shared_line(device) && other.calls == 2);
	CHECK(sShare->release(0) == B_OK);
	close_screen(cookie);
	stop_driver();
}


/* The module goes without release(): the hook may be gone from memory. */
static void
put_without_release(uint16 id)
{
	sCase = "module put away without release()";
	if (!start_driver(id))
		return;
	CHECK(modules[0]->std_ops(B_MODULE_INIT) == B_OK);
	intel_share_info info;
	void* cookie;
	CHECK(sShare->acquire(0, &info) == B_OK);
	CHECK(open_screen(&cookie) == B_OK);
	other_driver other;
	other.thread = true;
	CHECK(sShare->set_interrupt_hook(0, other_hook, &other) == B_OK);
	gt_event();
	CHECK(model_run_interrupts());
	CHECK(other.calls == 1 && !master_is_on());

	/* The kernel has the lock of the modules, which others wait for with
	 * gLock held: this must come back without it. */
	mutex_lock(&gLock);
	CHECK(modules[0]->std_ops(B_MODULE_UNINIT) != B_OK);
	mutex_unlock(&gLock);
	CHECK(master_is_on());
	gt_event();
	CHECK(model_run_interrupts());
	CHECK(other.calls == 1);
	/* the screen goes on, also after a new start of app_server */
	check_on();
	close_screen(cookie);
	CHECK(open_screen(&cookie) == B_OK);
	int released = gModel.released;
	model_event(0x44404, 1);
	CHECK(model_run_interrupts());
	CHECK(gModel.released == released + 1);
	check_on();
	close_screen(cookie);

	/* The kernel never unloads the image now, and nobody gets the module
	 * again. Here the test still can. */
	uninit_driver();
	CHECK(gDeviceNames[0] != NULL && gModel.modules == 2);
	CHECK(sShare->release(0) == B_OK);
	check_off();
	CHECK(modules[0]->std_ops(B_MODULE_UNINIT) == B_OK);
	CHECK(gModel.modules == 0 && gModel.allocations == 0);
}


static void
held_time()
{
	sCase = "how long the interrupt was held";
	if (!start_driver(kGen9))
		return;
	intel_share_info info;
	other_driver other;
	other.thread = true;
	for (int turn = 0; turn < 2; turn++) {
		CHECK(sShare->acquire(0, &info) == B_OK);
		CHECK(gDeviceInfo[0]->gt_held_longest == 0);
		CHECK(sShare->set_interrupt_hook(0, other_hook, &other) == B_OK);
		for (int time : {20000, 0}) {
			gt_event();
			CHECK(model_run_interrupts());
			usleep(time);
			clear_gt();
			CHECK(sShare->interrupt_done(0) == B_OK);
		}
		CHECK(gDeviceInfo[0]->gt_held_longest >= 20000);
		CHECK(gDeviceInfo[0]->gt_held_longest < 10000000);
		CHECK(sShare->release(0) == B_OK);
	}
	stop_driver();
}


/* No memory for the first, second and third piece of the first card. */
static void
no_memory()
{
	sCase = "no memory for the card";
	for (int piece = 0; piece < 3; piece++) {
		new_card(kGen9);
		gModel.allocationsLeft = piece;
		CHECK(init_driver() == ENODEV);
		gModel.allocationsLeft = -1;
		CHECK(gModel.allocations == 0 && gModel.modules == 0);
	}
	if (start_driver(kGen9))
		stop_driver();
}


static void
interrupts(uint16 id)
{
	sCase = id == kGen12 ? "interrupts Gen 12"
		: id == kIceLake ? "interrupts Ice Lake" : "interrupts Gen 9";
	if (!start_driver(id))
		return;
	intel_share_info info;
	CHECK(sShare->acquire(0, &info) == B_OK);
	CHECK(model_run_interrupts());
	other_driver other;
	other.answer = B_INVOKE_SCHEDULER;
	CHECK(sShare->set_interrupt_hook(0, other_hook, &other) == B_OK);
	gt_event();
	CHECK(gModel.handler(gModel.handlerData) == B_INVOKE_SCHEDULER);
	CHECK(other.calls == 1);
	/* the hook sees GT bits alone */
	CHECK((other.bits & ~(gModel.gen11 ? 3u : 0x7fu)) == 0 && other.bits != 0);
	CHECK(gModel.handler(gModel.handlerData) == B_UNHANDLED_INTERRUPT);
	CHECK(other.calls == 1);

	/* a screen's blank and the GT in one interrupt */
	void* cookie;
	CHECK(open_screen(&cookie) == B_OK);
	int released = gModel.released;
	model_event(0x44404, 1);
	gt_event();
	CHECK(model_run_interrupts());
	CHECK(other.calls == 2 && gModel.released == released + 1);

	CHECK(sShare->set_interrupt_hook(0, NULL, NULL) == B_OK);
	gt_event();
	CHECK(model_run_interrupts());
	CHECK(other.calls == 2);
	CHECK(sShare->release(0) == B_OK);
	model_event(0x44404, 1);
	CHECK(model_run_interrupts());
	CHECK(gModel.released == released + 2);
	close_screen(cookie);
	stop_driver();
}


static void
hook_leaves_while_it_runs(uint16 id, bool release)
{
	sCase = release ? "release during the hook" : "hook removed during the hook";
	if (!start_driver(id))
		return;
	intel_share_info info;
	CHECK(sShare->acquire(0, &info) == B_OK);
	other_driver other;
	other.hold = true;
	CHECK(sShare->set_interrupt_hook(0, other_hook, &other) == B_OK);
	gt_event();
	std::thread cpu([] { model_run_interrupts(); });
	while (!other.inside)
		usleep(50);
	std::atomic<bool> back{false};
	std::thread remover([&] {
		if (release)
			sShare->release(0);
		else
			sShare->set_interrupt_hook(0, NULL, NULL);
		CHECK(!other.inside);
		back = true;
	});
	usleep(20000);
	CHECK(!back);
	other.hold = false;
	remover.join();
	cpu.join();
	if (!release)
		CHECK(sShare->release(0) == B_OK);
	stop_driver();
}


static void
hook_storm(uint16 id)
{
	sCase = "hook on and off under interrupts";
	if (!start_driver(id))
		return;
	intel_share_info info;
	CHECK(sShare->acquire(0, &info) == B_OK);
	other_driver other;
	other.allowed = false;
	sLinger = true;
	std::atomic<bool> stop{false};
	std::vector<std::thread> cpus;
	for (int i = 0; i < 3; i++) {
		cpus.emplace_back([&] {
			while (!stop) {
				gt_event();
				std::shared_lock<std::shared_mutex> running(gModel.handlerLock);
				if (gModel.handler != NULL)
					gModel.handler(gModel.handlerData);
			}
		});
	}
	int turns = 0;
	while (turns < 2000 || other.calls == 0) {
		other.allowed = true;
		sShare->set_interrupt_hook(0, other_hook, &other);
		if ((turns & 7) == 0)
			usleep(10);
		sShare->set_interrupt_hook(0, NULL, NULL);
		other.allowed = false;
		if (++turns > 200000)
			break;
	}
	stop = true;
	for (std::thread& cpu : cpus)
		cpu.join();
	sLinger = false;
	CHECK(other.calls > 0);
	CHECK(other.late == 0);
	CHECK(sShare->release(0) == B_OK);
	stop_driver();
}


/* The other driver clears its registers later: the master waits for it. */
static void
held_master(uint16 id)
{
	sCase = "the master waits for interrupt_done()";
	if (!start_driver(id))
		return;
	intel_share_info info;
	CHECK(sShare->interrupt_done(1) == B_BAD_INDEX);
	CHECK(sShare->interrupt_done(0) == B_NOT_ALLOWED);
	CHECK(sShare->acquire(0, &info) == B_OK);
	other_driver other;
	other.thread = true;
	CHECK(sShare->set_interrupt_hook(0, other_hook, &other) == B_OK);
	CHECK(master_is_on());
	CHECK(sShare->interrupt_done(0) == B_NOT_ALLOWED);

	gt_event();
	CHECK(model_run_interrupts());
	CHECK(other.calls == 1 && !master_is_on());

	/* nothing puts it on: not a start of app_server, not an interrupt that
	 * was on its way, which still sees to the screen's part */
	void* cookie;
	gModel.registers[0x44200] = 0;
	CHECK(open_screen(&cookie) == B_OK);
	CHECK(!master_is_on());
	/* from Gen 11 on this one is the display's own, and it opens it */
	CHECK((gModel.registers[0x44200] >> 31) == (gModel.gen11 ? 1 : 0));
	int released = gModel.released;
	model_event(0x44404, 1);
	CHECK(model_run_interrupts());
	CHECK(gModel.released == released);
	gModel.handler(gModel.handlerData);
	CHECK(gModel.released == released + 1);
	CHECK(other.calls == 1 && !master_is_on());
	gModel.handler(gModel.handlerData);
	CHECK(other.calls == 1 && !master_is_on());
	close_screen(cookie);
	CHECK(!master_is_on());
	CHECK(open_screen(&cookie) == B_OK);

	model_event(0x44404, 1);
	clear_gt();
	CHECK(sShare->interrupt_done(0) == B_OK);
	CHECK(master_is_on());
	CHECK(model_run_interrupts());
	CHECK(gModel.released == released + 2 && other.calls == 1);
	model_write(gModel.gen11 ? 0x190010 : 0x44200, 0);
	CHECK(sShare->interrupt_done(0) == B_NOT_ALLOWED);
	CHECK(!master_is_on());
	model_write(gModel.gen11 ? 0x190010 : 0x44200, 1u << 31);

	/* a done that never comes, with the bits still set */
	gt_event();
	CHECK(model_run_interrupts());
	CHECK(other.calls == 2 && !master_is_on());
	CHECK(sShare->set_interrupt_hook(0, NULL, NULL) == B_OK);
	CHECK(master_is_on());
	CHECK(sShare->interrupt_done(0) == B_NOT_ALLOWED);
	CHECK(model_run_interrupts());

	CHECK(sShare->set_interrupt_hook(0, other_hook, &other) == B_OK);
	gt_event();
	CHECK(model_run_interrupts());
	CHECK(other.calls == 3 && !master_is_on());
	sGtAtMasterOn = 0;
	CHECK(sShare->release(0) == B_OK);
	CHECK(master_is_on() && sGtAtMasterOn == 0);
	CHECK(sShare->interrupt_done(0) == B_NOT_ALLOWED);
	model_event(0x44404, 1);
	CHECK(model_run_interrupts());
	CHECK(gModel.released == released + 3);
	close_screen(cookie);
	CHECK(!master_is_on());

	/* the last one out leaves the master off, with a done missing too */
	CHECK(sShare->acquire(0, &info) == B_OK);
	CHECK(sShare->set_interrupt_hook(0, other_hook, &other) == B_OK);
	gt_event();
	CHECK(model_run_interrupts());
	CHECK(sShare->release(0) == B_OK);
	CHECK(!master_is_on());
	stop_driver();
}


/* As i915 does it: a thread per card, one done for each call of the hook. */
static void
worker_thread(uint16 id)
{
	sCase = "interrupt_done() from a thread";
	if (!start_driver(id))
		return;
	intel_share_info info;
	void* cookie;
	CHECK(sShare->acquire(0, &info) == B_OK);
	CHECK(open_screen(&cookie) == B_OK);
	other_driver other;
	other.thread = true;
	CHECK(sShare->set_interrupt_hook(0, other_hook, &other) == B_OK);
	std::atomic<bool> stop{false};
	std::atomic<int> wrong{0}, dones{0};
	sLinger = true;
	std::thread worker([&] {
		while (!stop || dones != other.calls) {
			if (dones == other.calls) {
				usleep(5);
				continue;
			}
			/* a second call before the done is what may not happen */
			if (other.calls != dones + 1)
				wrong++;
			clear_gt();
			dones++;
			if (sShare->interrupt_done(0) != B_OK)
				wrong++;
		}
	});
	std::vector<std::thread> cpus;
	for (int i = 0; i < 3; i++) {
		cpus.emplace_back([&] {
			for (int turn = 0; turn < 1500; turn++) {
				gt_event();
				model_event(0x44404, 1);
				std::shared_lock<std::shared_mutex> running(gModel.handlerLock);
				gModel.handler(gModel.handlerData);
			}
		});
	}
	for (std::thread& cpu : cpus)
		cpu.join();
	stop = true;
	worker.join();
	sLinger = false;
	CHECK(wrong == 0);
	CHECK(other.calls > 10);
	CHECK(master_is_on());
	clear_gt();
	CHECK(sShare->set_interrupt_hook(0, NULL, NULL) == B_OK);
	CHECK(sShare->release(0) == B_OK);
	CHECK(model_run_interrupts());
	close_screen(cookie);
	CHECK(!master_is_on());
	stop_driver();
}


/* The hook goes first and the thread that it feeds stops after that. */
static void
hook_before_thread(uint16 id)
{
	sCase = "the hook goes while the thread still calls interrupt_done()";
	if (!start_driver(id))
		return;
	intel_share_info info;
	CHECK(sShare->acquire(0, &info) == B_OK);
	other_driver other;
	other.thread = true;
	std::atomic<int> wrong{0};
	for (int turn = 0; turn < 500; turn++) {
		if (sShare->set_interrupt_hook(0, other_hook, &other) != B_OK)
			wrong++;
		gt_event();
		if (!model_run_interrupts() || master_is_on())
			wrong++;
		std::atomic<bool> ready{false};
		std::thread worker([&] {
			ready = true;
			clear_gt();
			/* ends the interrupt, or comes too late for it */
			sShare->interrupt_done(0);
			if (sShare->interrupt_done(0) != B_NOT_ALLOWED)
				wrong++;
		});
		while (!ready)
			;
		if (sShare->set_interrupt_hook(0, NULL, NULL) != B_OK)
			wrong++;
		worker.join();
		if (!master_is_on())
			wrong++;
	}
	CHECK(wrong == 0);
	CHECK(other.calls == 500);
	CHECK(sShare->release(0) == B_OK);
	CHECK(!master_is_on());
	stop_driver();
}


static void
many_threads(uint16 id)
{
	sCase = "open, acquire, release and close from several threads";
	if (!start_driver(id))
		return;
	std::atomic<bool> stop{false};
	std::atomic<int> shared{0}, opened{0};
	std::vector<std::thread> threads;
	for (int i = 0; i < 3; i++) {
		threads.emplace_back([&] {
			for (int turn = 0; turn < 300; turn++) {
				void* cookie;
				if (open_screen(&cookie) != B_OK) {
					stop = true;
					continue;
				}
				opened++;
				intel_allocate_graphics_memory memory = {};
				memory.magic = INTEL_PRIVATE_DATA_MAGIC;
				memory.size = 4096;
				gDeviceHooks.control(cookie, INTEL_ALLOCATE_GRAPHICS_MEMORY,
					&memory, sizeof(memory));
				if ((turn & 3) == 0)
					usleep(20);
				close_screen(cookie);
				usleep(30);
			}
		});
	}
	for (int i = 0; i < 2; i++) {
		threads.emplace_back([&] {
			other_driver other;
			for (int turn = 0; turn < 600 || (shared == 0 && turn < 100000);
					turn++) {
				intel_share_info info;
				if (sShare->acquire(0, &info) != B_OK) {
					usleep(5);
					continue;
				}
				shared++;
				sShare->set_interrupt_hook(0, other_hook, &other);
				usleep(20);
				sShare->release(0);
			}
		});
	}
	std::atomic<bool> done{false};
	std::thread cpu([&] {
		while (!done) {
			model_event(0x44404, 1);
			model_run_interrupts();
			usleep(5);
		}
	});
	for (std::thread& thread : threads)
		thread.join();
	done = true;
	cpu.join();
	CHECK(!stop);
	CHECK(shared > 0 && opened == 900);
	CHECK(gModel.maps == gModel.installs);
	stop_driver();
}


/*	The mark of a start that showed nothing counts for the R5 that wrote it. */
static void
mark_of_the_screen()
{
	sCase = "the mark of Intel's own screen code";
	static const char* const kFolders[] = R5_FIRMWARE_FOLDERS;
	char file[] = "/tmp/r5-screen-mark-XXXXXX";
	int fd = mkstemp(file);
	CHECK(fd >= 0);
	// one that was not written to its end does not count either
	CHECK(!intel_screen_start_failed(file));
	char text[R5_START_MARK_SIZE];
	new_card(kGen9);
	r5_start_mark_text(text, gRevision, 0x8086, gModel.deviceID, kFolders, 2, "i915");
	CHECK(write(fd, text, strlen(text)) == (ssize_t)strlen(text));
	close(fd);
	CHECK(intel_screen_start_failed(file));
	const char* before = gRevision;
	gRevision = "a newer one";
	CHECK(!intel_screen_start_failed(file));
	gRevision = before;
	CHECK(intel_screen_start_failed(file));
	// the disk is in another computer now
	gModel.deviceID++;
	CHECK(!intel_screen_start_failed(file));
	gModel.deviceID--;
	CHECK(intel_screen_start_failed(file));
	unlink(file);
	CHECK(!intel_screen_start_failed(file));
	// a card that Intel's core refuses
	CHECK(intel_screen_give_up(file) == B_OK && intel_screen_start_failed(file));
	unlink(file);

	// in the start that failed nobody else gets the card
	CHECK(!intel_card_is_for_screen_driver());
	gSemaphore = "another one";
	CHECK(!intel_card_is_for_screen_driver());
	gSemaphore = INTEL_SCREEN_BEGUN;
	CHECK(!intel_maker_screen_is_wanted() && intel_card_is_for_screen_driver());
	gSemaphore = NULL;
}


static void
module_and_driver()
{
	sCase = "module and driver, either first";
	new_card(kGen9);
	for (int first = 0; first < 2; first++) {
		CHECK((first == 0 ? modules[0]->std_ops(B_MODULE_INIT)
			: init_driver()) == B_OK);
		intel_info* card = gDeviceInfo[0];
		CHECK((first == 1 ? modules[0]->std_ops(B_MODULE_INIT)
			: init_driver()) == B_OK);
		CHECK(card == gDeviceInfo[0]);
		if (first == 0)
			modules[0]->std_ops(B_MODULE_UNINIT);
		else
			uninit_driver();
		CHECK(card == gDeviceInfo[0]);
		CHECK(gModel.modules == 2);
		if (first == 1)
			modules[0]->std_ops(B_MODULE_UNINIT);
		else
			uninit_driver();
		CHECK(gModel.modules == 0);
	}
	CHECK(modules[1] == NULL);
	CHECK(strcmp(modules[0]->name, INTEL_EXTREME_SHARE_MODULE_NAME) == 0);
}


/* The driver finds all six and drives them as graphics version 11; no other
 * chip came along. */
static void
ice_lake_rows()
{
	sCase = "Ice Lake in the device table";
	int rows = 0;
	for (const supported_device& device : kSupportedDevices) {
		if ((device.device_id & 0xff00) != 0x8a00) {
			CHECK(intel_device_model(device.device_id, device.type)
				== device.type);
			continue;
		}
		rows++;
		if (!start_driver(device.device_id))
			continue;
		const DeviceType type = gDeviceInfo[0]->device_type;
		CHECK(type.InGroup(INTEL_GROUP_ICL) && type.Generation() == 11);
		CHECK(type.InFamily(INTEL_FAMILY_LAKE) && type.HasDDI());
		CHECK(type.IsMobile());
		stop_driver();
	}
	CHECK(rows == 6);
}


int
main()
{
	/* a test that hangs still shows what failed before */
	setvbuf(stdout, NULL, _IOLBF, 0);
	for (uint16 id : {kGen8, kGen9, kIceLake, kGen12}) {
		orders(id, "", 0, false, false, 6);
		hook_leaves_while_it_runs(id, false);
		hook_leaves_while_it_runs(id, true);
		hook_storm(id);
		held_master(id);
		worker_thread(id);
		hook_before_thread(id);
		many_threads(id);
		firmware_state(id);
		shared_line(id);
		put_without_release(id);
	}
	interrupts(kGen9);
	interrupts(kIceLake);
	interrupts(kGen12);
	ice_lake_rows();
	refusals();
	broken_start("no aperture", &intel_model::apertureFails, true);
	broken_start("no registers", &intel_model::registersFail, true);
	broken_start("no interrupt handler", &intel_model::handlerFails, false);
	broken_start("no shared area", &intel_model::sharedFails, true);
	left_memory();
	held_time();
	no_memory();
	module_and_driver();
	mark_of_the_screen();

	if (sFailures != 0) {
		printf("test-intel-share: %d checks failed\n", sFailures);
		return 1;
	}
	printf("test-intel-share: all passed\n");
	return 0;
}
