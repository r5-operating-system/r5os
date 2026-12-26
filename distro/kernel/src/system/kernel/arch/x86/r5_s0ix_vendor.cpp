/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	What AMD and Intel have of their own for S0ix (docs/POWER.md, section 6).

	AMD: the power controller (PMC). It has to hear that the system is ready;
	without that message the processor does not go into S0i3. It also writes a
	log of the sleep. The rules are in r5_amd_pmc.h.

	Intel: two counters that the firmware's LPIT table names. Nothing has to be
	told: the chipset goes into its deepest state by itself.

	Every value has its source in docs/design/SLEEP-S0IX-DIFF.md.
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
#include <vm/vm_page.h>
#include <arch/int.h>
#include <arch/x86/arch_cpu.h>
#include <arch/x86/r5_amd_smn.h>
#include <arch/x86/r5_msr.h>

#include <r5_amd_pmc.h>
#include <r5_sleep_tables.h>


#define INFO(x...) dprintf("sleep: " x)


static mutex sInitLock = MUTEX_INITIALIZER("r5 s0ix vendor");
static bool sInitialized;
static pci_module_info* sPCI;
	// Taken before the first sleep and kept: get_module() waits for a lock that
	// a thread can hold while it waits for a disk, and in a sleep the disks sleep.


//	#pragma mark - AMD, the power controller


spinlock gR5AMDSMNLock = B_SPINLOCK_INITIALIZER;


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
		if (*_waited >= kR5PMCLimit)
			return false;
		spin(kR5PMCInterval);
		*_waited += kR5PMCInterval;
		return true;
	}
};


static r5_pmc_controller<pmc_registers> sPMC;
static uint32 sPMCVersion;
static volatile uint8* sPMCLog;


static status_t
log_pmc(uint32 message, uint32 argument, status_t status)
{
	if (status != B_OK && status != B_NO_INIT) {
		INFO("AMD PMC: message %" B_PRIu32 " (%#" B_PRIx32 "): %s, answer %#"
			B_PRIx32 "%s\n", message, argument, strerror(status),
			sPMC.registers.Read(kR5PMCResponse), sPMC.silent
				? "; not used any more until the next start" : "");
	}
	return status;
}


static status_t
send_pmc(uint32 message, uint32 argument, uint32* _answer = NULL)
{
	return log_pmc(message, argument, sPMC.Send(message, argument, _answer));
}


/*!	The page table also has entries for the holes between the memory. */
static bool
is_ram(phys_addr_t address)
{
	vm_page* page = vm_lookup_page(address / B_PAGE_SIZE);
	return page != NULL && page->State() != PAGE_STATE_UNUSED;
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
	uint32 blocks;
	uint32 low;
	uint32 high;
	if (send_pmc(R5_PMC_BLOCKS, 0, &blocks) != B_OK
		|| send_pmc(R5_PMC_LOG_ADDRESS_LOW, 0, &low) != B_OK
		|| send_pmc(R5_PMC_LOG_ADDRESS_HIGH, 0, &high) != B_OK) {
		INFO("AMD PMC: no log\n");
		return;
	}
	const uint64 address = ((uint64)high << 32) | low;
	// It is cleared before every sleep, so it must not be somebody's memory.
	if (!r5_pmc_address_ok(address, kR5PMCLogSize, &is_ram)) {
		INFO("AMD PMC: its log cannot be at %#" B_PRIx64 "\n", address);
		return;
	}
	const phys_addr_t page = ROUNDDOWN(address, B_PAGE_SIZE);
	volatile uint8* mapped = map_registers("r5 amd pmc log", page,
		ROUNDUP(address + kR5PMCLogSize - page, B_PAGE_SIZE));
	if (mapped != NULL)
		sPMCLog = mapped + (address - page);
	INFO("AMD PMC: log at %#" B_PRIx64 ", blocks %#" B_PRIx32 "%s\n",
		address, blocks, mapped != NULL ? "" : ", not mapped");
}


static uint32
read_smn(pci_module_info* pci, uint32 address)
{
	InterruptsSpinLocker _(gR5AMDSMNLock);
	pci->write_pci_config(0, 0, 0, kR5AMDSMNIndex, 4, address);
	return pci->read_pci_config(0, 0, 0, kR5AMDSMNData, 4);
}


static void
init_pmc()
{
	pci_module_info* pci = sPCI;
	if (gCPU[0].arch.vendor != VENDOR_AMD || pci == NULL)
		return;
	const uint16 vendor = pci->read_pci_config(0, 0, 0, PCI_vendor_id, 2);
	const uint16 id = pci->read_pci_config(0, 0, 0, PCI_device_id, 2);
	const r5_pmc_variant* variant = r5_find_pmc(vendor, id);
	uint32 low = 0;
	uint32 high = 0;
	bool same = false;
	if (variant != NULL) {
		low = read_smn(pci, kR5PMCBaseLow);
		high = read_smn(pci, kR5PMCBaseHigh);
		// Twice: the firmware can use the two registers, too, and it does not
		// know the lock.
		same = low == read_smn(pci, kR5PMCBaseLow)
			&& high == read_smn(pci, kR5PMCBaseHigh);
	}
	if (variant == NULL) {
		INFO("AMD PMC: not known for %04x:%04x, S0ix goes without it\n",
			vendor, id);
		return;
	}
	const phys_addr_t base = r5_pmc_base(low, high);
	if (!same || low == 0xffffffff || (low & 0xfff00000) == 0
		|| !r5_pmc_address_ok(base, B_PAGE_SIZE, &is_ram)) {
		INFO("AMD PMC: cannot be at %#" B_PRIxPHYSADDR "%s, S0ix goes without "
			"it\n", base, same ? "" : " (two different answers)");
		return;
	}

	volatile uint8* mapped = map_registers("r5 amd pmc", base, B_PAGE_SIZE);
	if (mapped == NULL)
		return;
	sPMC.registers.base = mapped;
	// It keeps the answer to the last message. Where nothing sensible is, it is
	// not the PMC and must not be written.
	const uint32 response = sPMC.registers.Read(kR5PMCResponse);
	if (response == 0 || response == 0xffffffff) {
		INFO("AMD PMC: nothing at %#" B_PRIxPHYSADDR " (%#" B_PRIx32 ")\n",
			base, response);
		return;
	}
	sPMC.variant = variant;
	init_pmc_log();
	send_pmc(R5_PMC_VERSION, 0, &sPMCVersion);
	INFO("AMD PMC: %04x at %#" B_PRIxPHYSADDR ", version %#" B_PRIx32
		", idle mask %#" B_PRIx32 "\n", id, base, sPMCVersion,
		sPMC.registers.Read(variant->idle_mask));
}


/*!	What the controller wrote about the sleep, as it is. */
static void
print_pmc_log()
{
	static uint32 log[kR5PMCLogSize / 4];
	for (size_t i = 0; i < B_COUNT_OF(log); i++)
		log[i] = ((volatile uint32*)sPMCLog)[i];
	size_t place = 0;
	while (place < sizeof(log)) {
		char text[200];
		place = r5_pmc_format_log(log, sizeof(log), place, text, sizeof(text));
		INFO("AMD PMC: log%s\n", text[0] != '\0' ? text : " empty");
	}
}


//	#pragma mark - AMD, the alarm through the GPIO controller


// The PMC's alarm of the clock comes as an interrupt of the GPIO controller, on
// a pin that the firmware has set up (seen in our recording: pin 44). There is
// one register for each pin (docs/GPIO.md). These values are also in FreeBSD's
// sys/dev/amdgpio/amdgpio.h.
static const uint32 kPinInterruptEnable = 1u << 11;
static const uint32 kPinStatus = (1u << 28) | (1u << 29);
	// interrupt and wake, each cleared by writing it
static const int32 kMaxPinSignals = 8;
	// how often one pin may signal in a sleep
static const int32 kMaxPinInterrupts = 64;
	// how often the controller may without a pin that explains it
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
static int32 sUnexplained;
static int32 sLastPin;
static uint8 sPinSignals[kMaxPins];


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


/*!	Only while the computer rests, when no other driver uses the pins. So a pin
	whose device nobody serves now, such as a touchpad, is turned off for this
	sleep once it signalled a few times. The others go on.
*/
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
		const bool silence = ++sPinSignals[i] >= kMaxPinSignals;
		sPins[i] = silence ? value & ~kPinInterruptEnable : value;
		pin = i;
	}
	if (sPinCount > kPinController)
		sPins[kPinController] = sPins[kPinController] | kPinEndOfInterrupt;
	atomic_add(&sPinInterrupts, 1);
	if (pin < 0) {
		if (atomic_add(&sUnexplained, 1) + 1 == kMaxPinInterrupts) {
			// One that nobody takes away. The hardware clock and ACPI still
			// wake the computer.
			arch_int_disable_io_interrupt(sPinResources.interrupt);
		}
		return B_UNHANDLED_INTERRUPT;
	}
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
	atomic_set(&sUnexplained, 0);
	atomic_set(&sLastPin, -1);
	memset(sPinSignals, 0, sizeof(sPinSignals));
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


static void
unwatch_pins()
{
	if (atomic_get(&sUnexplained) >= kMaxPinInterrupts) {
		// Another driver can have a handler for it, too.
		arch_int_enable_io_interrupt(sPinResources.interrupt);
	}
	remove_io_interrupt_handler(sPinResources.interrupt, &pin_interrupt, NULL);
	for (int32 i = 0; i < sPinCount; i++) {
		if (sPinSignals[i] < kMaxPinSignals)
			continue;
		sPins[i] = (sPins[i] & ~kPinStatus) | kPinInterruptEnable;
		INFO("AMD: pin %" B_PRId32 " was turned off for this sleep\n", i);
	}
	INFO("AMD: %" B_PRId32 " interrupts of the GPIO controller, the last from "
		"pin %" B_PRId32 "\n", atomic_get(&sPinInterrupts),
		atomic_get(&sLastPin));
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
	pci_module_info* pci = sPCI;
	if (list == NULL || list->object_type != ACPI_TYPE_PACKAGE || pci == NULL)
		return;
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
	if (get_module(B_PCI_MODULE_NAME, (module_info**)&sPCI) != B_OK)
		sPCI = NULL;
	init_pmc();
	if (sPMC.variant != NULL)
		init_pins(acpi);
	init_counters(acpi);
}


void
r5_s0ix_vendor_enter(uint32 wakeAfter, void (*event)())
{
	sPinsWatched = false;
	if (sPMC.variant != NULL) {
		// Always: the firmware also reports the wake of a USB controller through
		// a pin.
		sPinsWatched = watch_pins(event);
		if (sPMCLog != NULL) {
			memset((void*)sPMCLog, 0, kR5PMCLogSize);
			send_pmc(R5_PMC_LOG_RESET, 0);
			send_pmc(R5_PMC_LOG_START, 0);
		}
		// Without the watch nobody would hear the PMC's alarm.
		const uint32 argument = r5_pmc_sleep_argument(*sPMC.variant,
			sPMCVersion, sPinsWatched ? wakeAfter : 0);
		status_t status = log_pmc(R5_PMC_READY_TO_SLEEP, argument,
			sPMC.Ready(argument));
		INFO("AMD PMC: ready to sleep%s: %s, idle mask %#" B_PRIx32 "\n",
			argument != 1 ? ", with the alarm of the clock" : "",
			strerror(status),
			sPMC.registers.Read(sPMC.variant->idle_mask));
	}

	if (sChipsetCounter.exists)
		sChipsetBefore = read_chipset_counter();
	if (sProcessorCounter.exists)
		read_processor_counter(&sProcessorBefore);
	sTimeBefore = system_time();
	sTSCBefore = read_tsc();
}


void
r5_s0ix_vendor_leave(r5_sleep_depth& depth)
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

	if (sPinsWatched)
		unwatch_pins();
	sPinsWatched = false;
	if (sPMC.variant == NULL)
		return;
	if (log_pmc(R5_PMC_READY_TO_SLEEP, 0, sPMC.TakeBack()) == B_OK
		&& sPMCLog != NULL && send_pmc(R5_PMC_LOG_WRITE, 0) == B_OK) {
		print_pmc_log();
	}
}
