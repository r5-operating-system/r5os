/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	What AMD and Intel have of their own for S0ix (docs/POWER.md, section 6).

	AMD: the power controller (PMC). It has to hear that the system is ready;
	without that message the processor does not go into S0i3. It also says how
	long it was there, and what kept it out. The chipset keeps the times of the
	last entry and exit. The rules are in r5_amd_pmc.h.

	Intel: two counters that the firmware's LPIT table names. Nothing has to be
	told: the chipset goes into its deepest state by itself.

	Every value has its source in docs/design/SLEEP-S0IX-DIFF.md. The way to the
	registers of the PMC, the log and the chipset's times follow arch_s2idle.cpp
	of air/OS (airos-works/haiku, jmgasper, MIT).
*/


#include "r5_s0ix_vendor.h"

#include <stdlib.h>
#include <string.h>

#include <KernelExport.h>
#include <PCI.h>

#include <cpu.h>
#include <interrupts.h>
#include <lock.h>
#include <smp.h>
#include <util/AutoLock.h>
#include <vm/vm.h>
#include <arch/int.h>
#include <arch/x86/arch_cpu.h>
#include <arch/x86/r5_msr.h>

#include <r5_amd_pmc.h>
#include <r5_sleep_tables.h>


#define INFO(x...) dprintf("sleep: " x)


static mutex sInitLock = MUTEX_INITIALIZER("r5 s0ix vendor");
static bool sInitialized;


//	#pragma mark - AMD, the power controller


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// The registers of the system management network, through the host bridge
static const uint16 kSMNIndex = 0x60;
static const uint16 kSMNData = 0x64;
static const uint32 kSMNPMCBaseLow = 0x13b102e8;
static const uint32 kSMNPMCBaseHigh = 0x13b102ec;

// When the last S0i3 began and ended, counted 48 times per microsecond
static const phys_addr_t kChipsetPower = 0xfed81000;
static const uint32 kChipsetEntry = 0x130;
static const uint32 kChipsetExit = 0x138;

static const bigtime_t kPMCLimit = 1000000;
static const bigtime_t kS0i3Pause = 2500000;
	// After an S0i3 the processor needs this long before the next one.
// SPDX-SnippetEnd


struct pmc_registers {
	volatile uint8*	base;

	uint32 Read(uint32 offset)
	{
		return *(volatile uint32*)(base + offset);
	}

	void Write(uint32 offset, uint32 value)
	{
		*(volatile uint32*)(base + offset) = value;
	}

	bool Wait(bigtime_t* _waited)
	{
		if (*_waited >= kPMCLimit)
			return false;
		spin(50);
		*_waited += 50;
		return true;
	}
};


static pmc_registers sPMC;
static const r5_pmc_variant* sPMCVariant;
	// NULL without a PMC, and after it did not answer
static uint32 sPMCVersion;
static uint32 sPMCActive;
static volatile r5_pmc_log* sPMCLog;
static volatile uint8* sChipset;
static uint64 sLastEntry;
static bigtime_t sTimeInS0i3;
	// by the chipset's times, all the times of this sleep together


/*!	A controller that does not answer is left alone until the next start: each
	message costs a second then.
*/
static status_t
send_pmc(uint32 message, uint32 argument, uint32* _answer = NULL)
{
	if (sPMCVariant == NULL)
		return B_NO_INIT;
	status_t status = r5_pmc_send(sPMC, *sPMCVariant, message, argument,
		_answer);
	if (status != B_OK) {
		INFO("AMD PMC: message %" B_PRIu32 " (%#" B_PRIx32 "): %s, answer %#"
			B_PRIx32 "\n", message, argument, strerror(status),
			sPMC.Read(kR5PMCResponse));
	}
	if (status == B_BUSY || status == B_TIMED_OUT) {
		INFO("AMD PMC: not used any more until the next start\n");
		sPMCVariant = NULL;
	}
	return status;
}


static volatile uint8*
map_registers(const char* name, phys_addr_t address, size_t size)
{
	void* mapped;
	area_id area = map_physical_memory(name, address, size,
		B_ANY_KERNEL_ADDRESS, B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA,
		&mapped);
	return area >= 0 ? (volatile uint8*)mapped : NULL;
}


static void
init_pmc_log()
{
	uint32 low;
	uint32 high;
	if (send_pmc(R5_PMC_BLOCKS, 0, &sPMCActive) != B_OK
		|| send_pmc(R5_PMC_LOG_ADDRESS_LOW, 0, &low) != B_OK
		|| send_pmc(R5_PMC_LOG_ADDRESS_HIGH, 0, &high) != B_OK
		|| (low | high) == 0) {
		INFO("AMD PMC: no log\n");
		return;
	}
	const phys_addr_t address = ((phys_addr_t)high << 32) | low;
	const phys_addr_t page = ROUNDDOWN(address, B_PAGE_SIZE);
	volatile uint8* mapped = map_registers("r5 amd pmc log", page,
		ROUNDUP(address + sizeof(r5_pmc_log) - page, B_PAGE_SIZE));
	if (mapped != NULL)
		sPMCLog = (volatile r5_pmc_log*)(mapped + (address - page));
	INFO("AMD PMC: log at %#" B_PRIxPHYSADDR ", blocks %#" B_PRIx32 "%s\n",
		address, sPMCActive, mapped != NULL ? "" : ", not mapped");
}


static void
init_pmc()
{
	pci_module_info* pci;
	if (gCPU[0].arch.vendor != VENDOR_AMD
		|| get_module(B_PCI_MODULE_NAME, (module_info**)&pci) != B_OK) {
		return;
	}
	const uint16 vendor = pci->read_pci_config(0, 0, 0, PCI_vendor_id, 2);
	const uint16 id = pci->read_pci_config(0, 0, 0, PCI_device_id, 2);
	const r5_pmc_variant* variant = r5_find_pmc(vendor, id);
	phys_addr_t base = 0;
	if (variant != NULL) {
		cpu_status state = disable_interrupts();
		pci->write_pci_config(0, 0, 0, kSMNIndex, 4, kSMNPMCBaseLow);
		const uint32 low = pci->read_pci_config(0, 0, 0, kSMNData, 4);
		pci->write_pci_config(0, 0, 0, kSMNIndex, 4, kSMNPMCBaseHigh);
		const uint32 high = pci->read_pci_config(0, 0, 0, kSMNData, 4);
		restore_interrupts(state);
		if (low != 0xffffffff && (low & 0xfff00000) != 0)
			base = r5_pmc_base(low, high);
	}
	put_module(B_PCI_MODULE_NAME);
	if (base == 0) {
		INFO("AMD PMC: not known for %04x:%04x, S0ix goes without it\n",
			vendor, id);
		return;
	}

	sPMC.base = map_registers("r5 amd pmc", base, B_PAGE_SIZE);
	if (sPMC.base == NULL)
		return;
	// It keeps the answer to the last message. Where nothing sensible is, it is
	// not the PMC and must not be written.
	const uint32 response = sPMC.Read(kR5PMCResponse);
	if (response == 0 || response == 0xffffffff) {
		INFO("AMD PMC: nothing at %#" B_PRIxPHYSADDR " (%#" B_PRIx32 ")\n",
			base, response);
		return;
	}
	sPMCVariant = variant;
	sChipset = map_registers("r5 amd chipset power", kChipsetPower,
		B_PAGE_SIZE);
	init_pmc_log();
	send_pmc(R5_PMC_VERSION, 0, &sPMCVersion);
	INFO("AMD PMC: %04x at %#" B_PRIxPHYSADDR ", version %#" B_PRIx32
		", idle mask %#" B_PRIx32 "\n", id, base, sPMCVersion,
		sPMC.Read(variant->idle_mask));
}


static uint64
chipset_time(uint32 offset)
{
	const uint32 low = *(volatile uint32*)(sChipset + offset);
	const uint32 high = *(volatile uint32*)(sChipset + offset + 4);
	return ((uint64)high << 32) | low;
}


//	#pragma mark - AMD, the alarm through the GPIO controller


// The PMC's alarm of the clock comes as an interrupt of the GPIO controller, on
// a pin that the firmware has set up (seen in our recording: pin 44). There is
// one register for each pin (docs/GPIO.md). These values are also in FreeBSD's
// sys/dev/amdgpio/amdgpio.h.
static const uint32 kPinInterruptEnable = 1u << 11;
static const uint32 kPinStatus = (1u << 28) | (1u << 29);
	// interrupt and wake, each cleared by writing it
static const int32 kMaxPinInterrupts = 64;
static const int32 kPinController = 63;
	// not a pin: the controller's own register
static const uint32 kPinEndOfInterrupt = 1u << 29;
static const int32 kMaxPins = 184;
	// Behind them come more registers of its own.

static volatile uint32* sPins;
static int32 sPinCount;
static r5_device_resources sPinResources;
static bool sPinsWatched;
static void (*sPinEvent)();
static int32 sPinInterrupts;
static int32 sLastPin;


static void
init_pins(acpi_module_info* acpi)
{
	char path[256];
	if (acpi->get_device("AMDI0030", 0, path, sizeof(path) - 5) != B_OK)
		return;
	strlcat(path, "._CRS", sizeof(path));
	acpi_data result = { ACPI_ALLOCATE_BUFFER, NULL };
	if (acpi->evaluate_method(NULL, path, NULL, &result) != B_OK)
		return;
	acpi_object_type* object = (acpi_object_type*)result.pointer;
	sPinResources.interrupt = -1;
	if (object != NULL && object->object_type == ACPI_TYPE_BUFFER) {
		r5_parse_resources((const uint8*)object->buffer.buffer,
			object->buffer.length, sPinResources);
	}
	free(result.pointer);
	if (sPinResources.interrupt < 0
		|| sPinResources.memory_size < sizeof(uint32)) {
		return;
	}
	const uint32 page = ROUNDDOWN(sPinResources.memory, B_PAGE_SIZE);
	const uint32 offset = sPinResources.memory - page;
	volatile uint8* mapped = map_registers("r5 amd pins", page,
		ROUNDUP(offset + sPinResources.memory_size, B_PAGE_SIZE));
	if (mapped == NULL)
		return;
	sPinCount = min_c((int32)(sPinResources.memory_size / 4), kMaxPins);
	sPins = (volatile uint32*)(mapped + offset);
}


/*!	Only while the computer rests, when no other driver uses the pins. */
static int32
pin_interrupt(void* /*data*/)
{
	int32 pin = -1;
	for (int32 i = 0; i < sPinCount; i++) {
		if (i == kPinController)
			continue;
		const uint32 value = sPins[i];
		if ((value & kPinStatus) == 0 || (value & kPinInterruptEnable) == 0)
			continue;
		sPins[i] = value;
		pin = i;
	}
	if (sPinCount > kPinController)
		sPins[kPinController] = sPins[kPinController] | kPinEndOfInterrupt;
	if (atomic_add(&sPinInterrupts, 1) >= kMaxPinInterrupts) {
		// One that nobody takes away. The alarm of the hardware clock is still
		// there.
		arch_int_disable_io_interrupt(sPinResources.interrupt);
	}
	if (pin < 0)
		return B_UNHANDLED_INTERRUPT;
	atomic_set(&sLastPin, pin);
	sPinEvent();
	return B_HANDLED_INTERRUPT;
}


static bool
watch_pins(void (*event)())
{
	if (sPins == NULL)
		return false;
	sPinEvent = event;
	atomic_set(&sPinInterrupts, 0);
	atomic_set(&sLastPin, -1);
	// What came before does not count, and would hold the line down.
	for (int32 i = 0; i < sPinCount; i++) {
		const uint32 value = sPins[i];
		if (i != kPinController && (value & kPinStatus) != 0)
			sPins[i] = value;
	}
	if (sPinCount > kPinController)
		sPins[kPinController] = sPins[kPinController] | kPinEndOfInterrupt;
	arch_int_configure_io_interrupt(sPinResources.interrupt,
		sPinResources.level_triggered ? B_LEVEL_TRIGGERED : B_EDGE_TRIGGERED,
		sPinResources.low_active ? B_LOW_ACTIVE_POLARITY
			: B_HIGH_ACTIVE_POLARITY);
	status_t status = install_io_interrupt_handler(sPinResources.interrupt,
		&pin_interrupt, NULL, 0);
	if (status != B_OK) {
		INFO("AMD: no interrupt %" B_PRId32 " of the GPIO controller: %s\n",
			sPinResources.interrupt, strerror(status));
	}
	return status == B_OK;
}


//	#pragma mark - Intel, the counters of the firmware's table


static r5_residency_counter sProcessorCounter;
static r5_residency_counter sChipsetCounter;
static volatile uint32* sChipsetCounterMemory;
static uint64 sProcessorBefore;
static uint64 sChipsetBefore;
static uint64 sTSCBefore;
static bigtime_t sTimeBefore;


static uint64
read_tsc()
{
	uint32 low;
	uint32 high;
	asm volatile("lfence; rdtsc" : "=a" (low), "=d" (high));
	return ((uint64)high << 32) | low;
}


static bool
read_processor_counter(uint64* _value)
{
	return sProcessorCounter.exists && !sProcessorCounter.in_memory
		&& x86_read_msr_safe(sProcessorCounter.address, _value) == B_OK;
}


static uint64
read_chipset_counter()
{
	uint64 value = sChipsetCounterMemory[0];
	if (sChipsetCounter.bits == 64)
		value |= (uint64)sChipsetCounterMemory[1] << 32;
	return value;
}


static void
init_counters(acpi_module_info* acpi)
{
	void* table;
	if (gCPU[0].arch.vendor != VENDOR_INTEL
		|| acpi->get_table("LPIT", 0, &table) != B_OK) {
		return;
	}
	r5_parse_lpit((const uint8*)table,
		r5_table_value<uint32>((const uint8*)table + 4), sProcessorCounter,
		sChipsetCounter);

	uint64 value;
	if (!read_processor_counter(&value))
		sProcessorCounter.exists = false;
	if (sChipsetCounter.exists) {
		const phys_addr_t page = ROUNDDOWN(sChipsetCounter.address,
			(uint64)B_PAGE_SIZE);
		const uint32 offset = sChipsetCounter.address - page;
		volatile uint8* mapped = NULL;
		if (offset % 4 == 0 && offset + 8 <= B_PAGE_SIZE) {
			mapped = map_registers("r5 slp_s0 counter", page,
				B_PAGE_SIZE);
		}
		if (mapped != NULL)
			sChipsetCounterMemory = (volatile uint32*)(mapped + offset);
		else
			sChipsetCounter.exists = false;
	}
	INFO("counters of the firmware: processor %s %#" B_PRIx64 ", chipset %s %#"
		B_PRIx64 ", %" B_PRIu64 " per second\n",
		sProcessorCounter.exists ? "MSR" : "none", sProcessorCounter.address,
		sChipsetCounter.exists ? "at" : "none", sChipsetCounter.address,
		sChipsetCounter.frequency);
}


//	#pragma mark - the list of the firmware


// Function 1 of the LPS0 device names the devices that must sleep, and how
// deep, before the processor can reach its deepest state. AMD and Intel give it
// in different shapes; both were seen in our recordings.


struct device_wish {
	const char*	path;
	uint32		state;
		// 0 to 3, D0 to D3
};


static bool
get_integer(const acpi_object_type& object, uint64* _value)
{
	if (object.object_type != ACPI_TYPE_INTEGER)
		return false;
	*_value = object.integer.integer;
	return true;
}


/*!	AMD: { enabled, path, function states, lowest device state }.
	Intel: { path, enabled, { revision, { state of the table, lowest device
	state, ... } } }.
*/
static bool
read_wish(const acpi_object_type& entry, device_wish& wish)
{
	if (entry.object_type != ACPI_TYPE_PACKAGE || entry.package.count < 3)
		return false;
	const acpi_object_type* fields = entry.package.objects;
	uint64 enabled;
	uint64 state;
	if (fields[0].object_type == ACPI_TYPE_STRING) {
		if (!get_integer(fields[1], &enabled)
			|| fields[2].object_type != ACPI_TYPE_PACKAGE
			|| fields[2].package.count < 2) {
			return false;
		}
		const acpi_object_type& inner = fields[2].package.objects[1];
		if (inner.object_type != ACPI_TYPE_PACKAGE || inner.package.count < 2
			|| !get_integer(inner.package.objects[1], &state)) {
			return false;
		}
		wish.path = fields[0].string.string;
	} else {
		if (entry.package.count < 4 || !get_integer(fields[0], &enabled)
			|| fields[1].object_type != ACPI_TYPE_STRING
			|| !get_integer(fields[3], &state)) {
			return false;
		}
		wish.path = fields[1].string.string;
	}
	wish.state = state;
	return enabled != 0 && state <= 3 && wish.path != NULL;
}


static bool
is_pci_root(acpi_module_info* acpi, const char* path)
{
	char* hid = NULL;
	char* cids[4] = {};
	if (acpi->get_device_info(path, &hid, cids, B_COUNT_OF(cids), NULL, NULL)
			!= B_OK) {
		return false;
	}
	bool found = hid != NULL
		&& (strcmp(hid, "PNP0A08") == 0 || strcmp(hid, "PNP0A03") == 0);
	free(hid);
	for (size_t i = 0; i < B_COUNT_OF(cids); i++) {
		found |= cids[i] != NULL && (strcmp(cids[i], "PNP0A08") == 0
			|| strcmp(cids[i], "PNP0A03") == 0);
		free(cids[i]);
	}
	return found;
}


static bool
evaluate_integer(acpi_module_info* acpi, const char* path, const char* name,
	uint64* _value)
{
	char full[264];
	snprintf(full, sizeof(full), "%s.%s", path, name);
	acpi_data result = { ACPI_ALLOCATE_BUFFER, NULL };
	if (acpi->evaluate_method(NULL, full, NULL, &result) != B_OK)
		return false;
	const bool ok = result.pointer != NULL
		&& get_integer(*(acpi_object_type*)result.pointer, _value);
	free(result.pointer);
	return ok;
}


/*!	Finds the PCI function of a device of the firmware, by the addresses on the
	way down from the root. False for what is not on PCI or not there.
*/
static bool
find_pci_function(acpi_module_info* acpi, pci_module_info* pci,
	const char* path, uint8& bus, uint8& device, uint8& function)
{
	char part[256];
	if (strlcpy(part, path, sizeof(part)) >= sizeof(part))
		return false;

	uint64 addresses[8];
	int32 depth = 0;
	while (!is_pci_root(acpi, part)) {
		char* end = strrchr(part, '.');
		if (end == NULL || depth == (int32)B_COUNT_OF(addresses)
			|| !evaluate_integer(acpi, part, "_ADR", &addresses[depth])) {
			return false;
		}
		depth++;
		*end = '\0';
	}
	if (depth == 0)
		return false;

	uint64 number;
	bus = evaluate_integer(acpi, part, "_BBN", &number) ? number : 0;
	while (true) {
		const uint64 address = addresses[--depth];
		device = address >> 16;
		function = address & 0xffff;
		if ((address >> 16) > 31 || (address & 0xffff) > 7
			|| pci->read_pci_config(bus, device, function, PCI_vendor_id, 2)
				== 0xffff) {
			return false;
		}
		if (depth == 0)
			return true;
		if ((pci->read_pci_config(bus, device, function, PCI_header_type, 1)
				& PCI_header_type_mask) != PCI_header_type_PCI_to_PCI_bridge) {
			return false;
				// something below a device, such as a port of USB
		}
		bus = pci->read_pci_config(bus, device, function, PCI_secondary_bus, 1);
	}
}


void
r5_s0ix_check_devices(acpi_module_info* acpi, const acpi_object_type* list,
	r5_sleep_depth& depth)
{
	pci_module_info* pci;
	if (list == NULL || list->object_type != ACPI_TYPE_PACKAGE
		|| get_module(B_PCI_MODULE_NAME, (module_info**)&pci) != B_OK) {
		return;
	}
	// Intel's list is the package itself. AMD's has a revision and the number
	// of entries first.
	uint32 count = list->package.count;
	const acpi_object_type* entries = list->package.objects;
	if (count == 3 && entries[0].object_type == ACPI_TYPE_INTEGER
		&& entries[2].object_type == ACPI_TYPE_PACKAGE) {
		count = entries[2].package.count;
		entries = entries[2].package.objects;
	}

	int32 checked = 0;
	int32 awake = 0;
	for (uint32 i = 0; i < count; i++) {
		device_wish wish;
		uint8 bus;
		uint8 device;
		uint8 function;
		uint8 offset;
		if (!read_wish(entries[i], wish)
			|| !find_pci_function(acpi, pci, wish.path, bus, device, function)
			|| pci->find_pci_capability(bus, device, function, PCI_cap_id_pm,
				&offset) != B_OK) {
			continue;
		}
		const uint32 state = pci->read_pci_config(bus, device, function,
			offset + PCI_pm_status, 2) & PCI_pm_mask;
		checked++;
		if (state >= wish.state)
			continue;
		awake++;
		INFO("S0ix: %s (%02x:%02x.%x) is in D%" B_PRIu32 ", the firmware wants "
			"D%" B_PRIu32 "\n", wish.path, bus, device, function, state,
			wish.state);
		// The last two names say enough: "GP17.XHC0".
		const char* name = strrchr(wish.path, '.');
		while (name != NULL && name > wish.path && name[-1] != '.')
			name--;
		r5_add_blocker(depth, name != NULL ? name : wish.path);
	}
	put_module(B_PCI_MODULE_NAME);
	INFO("S0ix: %" B_PRId32 " of the %" B_PRId32 " PCI devices in the "
		"firmware's list are too awake\n", awake, checked);
}


//	#pragma mark - for r5_s2idle.cpp


void
r5_s0ix_vendor_init(acpi_module_info* acpi)
{
	MutexLocker _(sInitLock);
	if (sInitialized)
		return;
	sInitialized = true;
	init_pmc();
	if (sPMCVariant != NULL)
		init_pins(acpi);
	init_counters(acpi);
}


void
r5_s0ix_vendor_enter(uint32 wakeAfter, void (*event)())
{
	sTimeInS0i3 = 0;
	sPinsWatched = false;
	if (sPMCVariant != NULL) {
		const uint32 argument = r5_pmc_sleep_argument(*sPMCVariant,
			sPMCVersion, wakeAfter);
		if (argument != 1)
			sPinsWatched = watch_pins(event);
		if (sPMCLog != NULL) {
			memset((void*)sPMCLog, 0, sizeof(r5_pmc_log));
			send_pmc(R5_PMC_LOG_RESET, 0);
			send_pmc(R5_PMC_LOG_START, 0);
		}
		if (sChipset != NULL)
			sLastEntry = chipset_time(kChipsetEntry);
		// (without the interrupt nobody would hear the PMC's alarm)
		status_t status = send_pmc(R5_PMC_READY_TO_SLEEP,
			sPinsWatched ? argument : 1);
		INFO("AMD PMC: ready to sleep%s: %s, idle mask %#" B_PRIx32 "\n",
			sPinsWatched ? ", with the alarm of the clock" : "",
			strerror(status), sPMCVariant != NULL
				? sPMC.Read(sPMCVariant->idle_mask) : 0);
	}

	if (sChipsetCounter.exists)
		sChipsetBefore = read_chipset_counter();
	if (sProcessorCounter.exists)
		read_processor_counter(&sProcessorBefore);
	sTimeBefore = system_time();
	sTSCBefore = read_tsc();
}


bigtime_t
r5_s0ix_vendor_after_event()
{
	if (sChipset == NULL)
		return 0;
	const uint64 entry = chipset_time(kChipsetEntry);
	const uint64 exit = chipset_time(kChipsetExit);
	if (entry == sLastEntry)
		return 0;
	sLastEntry = entry;
	if (exit > entry)
		sTimeInS0i3 += (exit - entry) / 48;
	return kS0i3Pause;
}


void
r5_s0ix_vendor_leave(bigtime_t slept, r5_sleep_depth& depth)
{
	const bigtime_t passed = system_time() - sTimeBefore;
	const uint64 ticks = read_tsc() - sTSCBefore;
	uint64 value;
	if (sProcessorCounter.exists && read_processor_counter(&value)
		&& passed > 0) {
		depth.processors = r5_residency_time(sProcessorCounter,
			sProcessorBefore, value, ticks / passed * 1000000);
	}
	if (sChipsetCounter.exists) {
		depth.name = "SLP_S0";
		depth.deepest = r5_residency_time(sChipsetCounter, sChipsetBefore,
			read_chipset_counter(), 0);
	}

	if (sPinsWatched) {
		const int32 count = atomic_get_and_set(&sPinInterrupts, 0);
		if (count > kMaxPinInterrupts) {
			// Another driver can have a handler for it, too.
			arch_int_enable_io_interrupt(sPinResources.interrupt);
		}
		remove_io_interrupt_handler(sPinResources.interrupt, &pin_interrupt,
			NULL);
		sPinsWatched = false;
		INFO("AMD: %" B_PRId32 " interrupts of the GPIO controller, the last "
			"from pin %" B_PRId32 "\n", count,
			atomic_get(&sLastPin));
	}
	if (sPMC.base == NULL)
		return;
	depth.name = "S0i3";
	if (send_pmc(R5_PMC_READY_TO_SLEEP, 0) == B_OK && sPMCLog != NULL
		&& send_pmc(R5_PMC_LOG_WRITE, 0) == B_OK) {
		r5_pmc_log log;
		memcpy(&log, (const void*)sPMCLog, sizeof(log));
		const int32 model = (gCPU[0].arch.extended_model << 4)
			| gCPU[0].arch.model;
		const bool other = sPMCVariant->message == 0x938 && model == 0x70;
		r5_pmc_read_log(log, sPMCActive,
			other ? kR5PMCBlocks1AhModel70h : kR5PMCBlocks,
			other ? B_COUNT_OF(kR5PMCBlocks1AhModel70h)
				: sPMCVariant->block_count, slept, depth);
		INFO("AMD PMC: status %" B_PRIu32 ", %" B_PRIu64 " us into S0i3, %"
			B_PRIu64 " us in it, %" B_PRIu64 " us out of it\n",
			log.s0i3_last_entry_status, log.time_entering_s0i3_last,
			log.time_in_s0i3_last, log.time_to_resume_last);
	}
	if (sTimeInS0i3 > 0) {
		INFO("AMD: %" B_PRId64 " ms in S0i3 by the chipset's times\n",
			sTimeInS0i3 / 1000);
		// The log only has the last time; it can have been there more often.
		if (sTimeInS0i3 > depth.deepest && sTimeInS0i3 <= slept + 2000000)
			depth.deepest = sTimeInS0i3;
	}
}
