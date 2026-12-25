/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	The accelerometer behind the AMD Sensor Fusion Hub, PCI 1022:15e4, as
	/dev/sensor/accelerometer/<n> (<accelerometer.h>). Written from
	docs/specs/AMD-SFH-SPEC.md only (clean room, docs/LICENSING.md).

	The hub is a small processor. Once it is told to, it writes the
	measurements into a page of memory, five times a second, until it is told
	to stop. So:

	It only runs while somebody has the device open. The first open starts it,
	the last close stops it, and so do a sleep and a shutdown. After a sleep
	the next read starts it again, so that a hub that is slow does not hold up
	the wake.

	The page is the hub's from the start until a stop that the hub answered. It
	is allocated once and always the same. It is only freed when the driver
	goes away and the hub does not have it; otherwise it is never freed. After
	every stop the device may not use memory any more (PCI bus mastering).

	Only the accelerometer is started. On the computer of the facts the
	gyroscope and the operating-mode sensor do not answer for ten seconds.

	The older protocol of the hub (V1) has no answers, and nobody has seen it
	run. It is only used with "v1 true" in the settings file amd_sfh.

	Locks: fGate lets nobody at the hub while the computer sleeps, and fLock
	lets one thread at a time at it, in this order. No thread waits for a
	measurement with either of them.
*/


#include <bus/PCI.h>
#include <device_manager.h>
#include <DMA.h>
#include <driver_settings.h>
#include <Drivers.h>
#include <KernelExport.h>
#include <PCI.h>

#include <stdio.h>
#include <string.h>

#include <new>

#include <AutoDeleterOS.h>
#include <kernel.h>
#include <lock.h>
#include <r5_accelerometer.h>
#include <r5_shutdown.h>
#include <r5_sleep_gate.h>
#include <smbios.h>
#include <util/AutoLock.h>

#include "AmdSfhHub.h"


#define AMD_SFH_DRIVER_NAME "drivers/sensor/amd_sfh/driver_v1"
#define AMD_SFH_DEVICE_NAME "drivers/sensor/amd_sfh/device_v1"

#define ACCELEROMETER_BASENAME "sensor/accelerometer/%" B_PRId32
#define ACCELEROMETER_PATHID_GENERATOR "accelerometer/path_id"
	// shared by all drivers of accelerometers

#define INFO(x...) dprintf("amd_sfh: " x)


static const uint16 kVendorAMD = 0x1022;
static const uint16 kDeviceSfh = 0x15e4;
	// 1022:164a is a newer hub with other registers and commands

static const uint32 kRegistersBar = 2;

static const bigtime_t kStartLimit = 1000000;
	// for the answer to a start (normally 2 ms), and from the start for the
	// first measurement (one period of 200 ms)
static const bigtime_t kStopLimit = 250000;
	// Normally 1 ms. Nothing interrupts this wait: it is also done for a
	// program that is killed.
static const bigtime_t kRetryInterval = 10000000;
	// So long after a failed start the next open gets the same error at once.
	// Otherwise many of them would wait for each other.
static const bigtime_t kFirstValueInterval = 10000;
static const bigtime_t kShutdownLockLimit = 2000000;


// Computers that are an exception (facts, 8.1)
enum {
	kNotSupported	= 0x01,
	kWrongSensors	= 0x02
		// the hub does not say which sensors it has: an accelerometer and a
		// magnetometer
};

static const struct {
	const char*	vendor;
	const char*	product;
	uint32		flags;
} kExceptions[] = {
	// Chromebooks do not set the hub up at all.
	{ "Google", NULL, kNotSupported },
	// Its hub only works when it may interrupt, and this driver does not
	// handle interrupts.
	{ "HP", "HP ProBook x360 435 G7", kNotSupported },
	{ NULL, "HP ENVY x360 Convertible 13-ag0xxx", kWrongSensors },
	{ NULL, "HP ENVY x360 Convertible 15-cp0xxx", kWrongSensors }
};


static device_manager_info* sDeviceManager;


class AmdSfhDevice {
public:
								AmdSfhDevice(device_node* node);
								~AmdSfhDevice();

			status_t			Init();
			status_t			Publish();

			status_t			Open();
			void				Close();
			status_t			ReadRaw(r5_accelerometer_raw& raw);

			void				Suspend();
			status_t			Resume();
			void				Shutdown();

	// for AmdSfhHub
			uint32				Read(uint32 offset);
			void				Write(uint32 offset, uint32 value);
			void				WriteAddress(uint32 offset, uint64 address);
			void				AllowMemory(bool allow);
			status_t			Wait(bigtime_t time, bool canInterrupt);
			bigtime_t			Now();

private:
			status_t			_MapRegisters();
			status_t			_AllocatePage();
			void				_FreePage();
			status_t			_EnsureRunning();
			void				_Stop(const char* reason);
			status_t			_Failed(status_t status, const char* what);

private:
			device_node*		fNode;
			pci_device_module_info* fPCI;
			pci_device*			fPCIDevice;

			area_id				fRegistersArea;
			volatile uint8*		fRegisters;

			area_id				fPageArea;
			volatile uint32*	fPage;
			uint64				fPageAddress;	// for the hub
			dma_module_info*	fDMA;
			dma_device			fDMADevice;
			bool				fPageMapped;

			AmdSfhHub<AmdSfhDevice> fHub;
			R5SleepGate			fGate;
			mutex				fLock;
			int32				fPathID;
			bool				fHasShutdownHook;
			int32				fShutDown;		// atomic

	// with fLock
			int32				fOpenCount;
			bool				fRunning;
			bigtime_t			fStarted;
			bigtime_t			fFailedAt;		// 0: the last start worked
			status_t			fFailure;
			bool				fFailureLogged;
			bool				fStopLogged;
			bool				fValueLogged;
};


static bool
is_v1_allowed()
{
	bool allowed = false;
	void* settings = load_driver_settings("amd_sfh");
	if (settings != NULL) {
		allowed = get_driver_boolean_parameter(settings, "v1", false, true);
		unload_driver_settings(settings);
	}
	return allowed;
}


static void
amd_sfh_shutdown_hook(bool /*reboot*/, void* cookie)
{
	((AmdSfhDevice*)cookie)->Shutdown();
}


//	#pragma mark - setting up


AmdSfhDevice::AmdSfhDevice(device_node* node)
	:
	fNode(node),
	fPCI(NULL),
	fPCIDevice(NULL),
	fRegistersArea(-1),
	fRegisters(NULL),
	fPageArea(-1),
	fPage(NULL),
	fPageAddress(0),
	fDMA(NULL),
	fDMADevice(NULL),
	fPageMapped(false),
	fHub(*this),
	fPathID(-1),
	fHasShutdownHook(false),
	fShutDown(0),
	fOpenCount(0),
	fRunning(false),
	fStarted(0),
	fFailedAt(0),
	fFailure(B_OK),
	fFailureLogged(false),
	fStopLogged(false),
	fValueLogged(false)
{
	fGate.Init("amd_sfh sleep");
	mutex_init(&fLock, "amd_sfh");
}


/*!	Nobody has the device open, so the hub was stopped. */
AmdSfhDevice::~AmdSfhDevice()
{
	if (fHasShutdownHook)
		r5_unregister_shutdown_hook(&amd_sfh_shutdown_hook, this);

	_FreePage();
	if (fRegistersArea >= 0)
		delete_area(fRegistersArea);
	if (fPathID >= 0)
		sDeviceManager->free_id(ACCELEROMETER_PATHID_GENERATOR, fPathID);

	mutex_destroy(&fLock);
	fGate.Uninit();
}


/*!	Runs while the computer starts: it reads one register, and waits for
	nothing.
*/
status_t
AmdSfhDevice::Init()
{
	uint32 exception = 0;
	smbios_module_info* smbios;
	if (get_module(SMBIOS_MODULE_NAME, (module_info**)&smbios) == B_OK) {
		for (size_t i = 0; i < B_COUNT_OF(kExceptions); i++) {
			if (smbios->match_vendor_product(kExceptions[i].vendor,
					kExceptions[i].product)) {
				exception |= kExceptions[i].flags;
			}
		}
		put_module(SMBIOS_MODULE_NAME);
	}
	if ((exception & kNotSupported) != 0) {
		INFO("the sensors of this computer are not supported\n");
		return B_NOT_SUPPORTED;
	}

	device_node* parent = sDeviceManager->get_parent_node(fNode);
	status_t status = sDeviceManager->get_driver(parent,
		(driver_module_info**)&fPCI, (void**)&fPCIDevice);
	sDeviceManager->put_node(parent);
	if (status != B_OK)
		return status;

	status = _MapRegisters();
	if (status != B_OK) {
		INFO("cannot use the registers: %s\n", strerror(status));
		return status;
	}

	status = fHub.Init();
	if (status != B_OK) {
		INFO("the hub does not answer\n");
		return status;
	}

	const uint32 sensors = sfh_sensors(fHub.Capabilities());
	INFO("protocol V%d, sensors %#" B_PRIx32 " (register %#" B_PRIx32 ")%s\n",
		fHub.IsV2() ? 2 : 1, sensors, fHub.Capabilities(),
		(exception & kWrongSensors) != 0
			? ", known to have an accelerometer" : "");
	if ((exception & kWrongSensors) == 0
		&& (sensors & (1 << kSfhAccelerometer)) == 0) {
		INFO("no accelerometer\n");
		return B_DEVICE_NOT_FOUND;
	}
	if (!fHub.IsV2()) {
		if (!is_v1_allowed()) {
			INFO("not used: protocol V1 has never been tested, \"v1 true\" in "
				"the settings file amd_sfh turns it on\n");
			return B_NOT_SUPPORTED;
		}
		INFO("protocol V1 is on in the settings; it has never been tested\n");
	}

	fHasShutdownHook
		= r5_register_shutdown_hook(&amd_sfh_shutdown_hook, this) == B_OK;
	if (!fHasShutdownHook) {
		// Without it the hub could go on writing after a restart.
		INFO("no place for a shutdown hook, not used\n");
		return B_NO_MEMORY;
	}
	return B_OK;
}


status_t
AmdSfhDevice::_MapRegisters()
{
	pci_info info;
	fPCI->get_pci_info(fPCIDevice, &info);

	const uint8 flags = info.u.h0.base_register_flags[kRegistersBar];
	phys_addr_t address = info.u.h0.base_registers[kRegistersBar];
	uint64 size = info.u.h0.base_register_sizes[kRegistersBar];
	if ((flags & PCI_address_space) != 0)
		return B_BAD_TYPE;
	if ((flags & PCI_address_type) == PCI_address_type_64) {
		address |= (uint64)info.u.h0.base_registers[kRegistersBar + 1] << 32;
		size |= (uint64)info.u.h0.base_register_sizes[kRegistersBar + 1] << 32;
	}
	if (address == 0 || size < kSfhMinRegistersSize)
		return B_BAD_VALUE;

	fPCI->set_powerstate(fPCIDevice, PCI_pm_state_d0);

	// No interrupts: the commands tell the hub so too, and nobody would handle
	// one. Bus mastering is only on while the hub runs, so it goes off here if
	// the firmware or an earlier system left it on.
	uint16 command = fPCI->read_pci_config(fPCIDevice, PCI_command, 2);
	command &= ~PCI_command_master;
	command |= PCI_command_memory | PCI_command_int_disable;
	fPCI->write_pci_config(fPCIDevice, PCI_command, 2, command);

	void* registers;
	fRegistersArea = map_physical_memory("amd_sfh registers", address,
		kSfhMinRegistersSize, B_ANY_KERNEL_ADDRESS,
		B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA, &registers);
	if (fRegistersArea < 0)
		return fRegistersArea;
	fRegisters = (volatile uint8*)registers;
	return B_OK;
}


status_t
AmdSfhDevice::Publish()
{
	const int32 id = sDeviceManager->create_id(ACCELEROMETER_PATHID_GENERATOR);
	if (id < 0)
		return id;
	fPathID = id;

	char path[B_DEV_NAME_LENGTH];
	snprintf(path, sizeof(path), ACCELEROMETER_BASENAME, id);
	status_t status = sDeviceManager->publish_device(fNode, path,
		AMD_SFH_DEVICE_NAME);
	if (status == B_OK)
		INFO("accelerometer at /dev/%s\n", path);
	return status;
}


/*!	The hub gets a page of its own, so that nothing else is in reach when it
	writes more than it said. Below 4 GB, as in the facts.
*/
status_t
AmdSfhDevice::_AllocatePage()
{
	if (fPage != NULL)
		return B_OK;

	void* page;
	area_id area = create_area("amd_sfh page", &page, B_ANY_KERNEL_ADDRESS,
		B_PAGE_SIZE, B_32_BIT_CONTIGUOUS,
		B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA);
	if (area < 0)
		return area;
	AreaDeleter areaDeleter(area);
	memset(page, 0, B_PAGE_SIZE);

	physical_entry entry;
	status_t status = get_memory_map(page, B_PAGE_SIZE, &entry, 1);
	if (status != B_OK)
		return status;
	uint64 address = entry.address;

	// The IOMMU, when there is one. Without the module a device uses physical
	// addresses.
	if (fDMA == NULL
		&& get_module(B_DMA_MODULE_NAME, (module_info**)&fDMA) != B_OK) {
		fDMA = NULL;
	}
	if (fDMA != NULL && fDMADevice == NULL) {
		if (fDMA->get_node_device(fNode, &fDMADevice) == B_OK) {
			// An error leaves the device in pass-through, still working.
			fDMA->request_translation(fDMADevice, "amd_sfh");
		} else
			fDMADevice = NULL;
	}
	if (fDMADevice != NULL) {
		generic_addr_t deviceAddress;
		status = fDMA->map_physical(fDMADevice, entry.address, B_PAGE_SIZE,
			B_DMA_IO | B_READ_DEVICE, &deviceAddress);
		if (status != B_OK)
			return status;
		address = deviceAddress;
		fPageMapped = true;
	}

	fPageArea = areaDeleter.Detach();
	fPage = (volatile uint32*)page;
	fPageAddress = address;
	return B_OK;
}


void
AmdSfhDevice::_FreePage()
{
	if (fHub.MayWrite()) {
		INFO("the hub never said that it stopped: the page at %#" B_PRIx64
			" is not freed\n", fPageAddress);
		return;
	}

	if (fPageMapped)
		fDMA->unmap_physical(fDMADevice, fPageAddress, B_PAGE_SIZE);
	if (fDMADevice != NULL)
		fDMA->put_device(fDMADevice);
	if (fDMA != NULL)
		put_module(B_DMA_MODULE_NAME);
	if (fPageArea >= 0)
		delete_area(fPageArea);
}


//	#pragma mark - for the hub


uint32
AmdSfhDevice::Read(uint32 offset)
{
	return *(volatile uint32*)(fRegisters + offset);
}


void
AmdSfhDevice::Write(uint32 offset, uint32 value)
{
	*(volatile uint32*)(fRegisters + offset) = value;
}


/*!	One write of 64 bits, as in the recording; kSfhAddress is only aligned to
	32 bits, which x86 allows. What was written to the page before is there
	before the hub hears of it.
*/
void
AmdSfhDevice::WriteAddress(uint32 offset, uint64 address)
{
	memory_write_barrier();
	*(volatile uint64*)(fRegisters + offset) = address;
}


void
AmdSfhDevice::AllowMemory(bool allow)
{
	uint16 command = fPCI->read_pci_config(fPCIDevice, PCI_command, 2);
	if (command == 0xffff)
		return;
	if (allow && atomic_get(&fShutDown) == 0)
		command |= PCI_command_master | PCI_command_memory;
	else
		command &= ~PCI_command_master;
	fPCI->write_pci_config(fPCIDevice, PCI_command, 2,
		command | PCI_command_int_disable);
	// a read, so that the write has arrived
	fPCI->read_pci_config(fPCIDevice, PCI_command, 2);

	// Shutdown() may have turned it off in between, without the lock.
	if (allow && atomic_get(&fShutDown) != 0)
		AllowMemory(false);
}


status_t
AmdSfhDevice::Wait(bigtime_t time, bool canInterrupt)
{
	return snooze_etc(time, B_SYSTEM_TIMEBASE,
		B_RELATIVE_TIMEOUT | (canInterrupt ? B_CAN_INTERRUPT : 0));
}


bigtime_t
AmdSfhDevice::Now()
{
	return system_time();
}


//	#pragma mark - running


/*!	A start, or a hub that runs, did not work out. Writes that to the syslog
	once, until the hub works again.
*/
status_t
AmdSfhDevice::_Failed(status_t status, const char* what)
{
	if (!fFailureLogged) {
		INFO("%s: %s (answer register %#" B_PRIx32 ")\n", what,
			strerror(status), Read(kSfhAnswer));
		fFailureLogged = true;
	}
	return status;
}


/*!	With fGate and fLock. Waits for at most kStartLimit and kStopLimit. */
status_t
AmdSfhDevice::_EnsureRunning()
{
	if (atomic_get(&fShutDown) != 0)
		return B_DEV_NOT_READY;
	if (fRunning)
		return B_OK;
	if (fFailedAt != 0 && system_time() - fFailedAt < kRetryInterval)
		return fFailure;

	status_t status = _AllocatePage();
	if (status != B_OK)
		return _Failed(status, "no memory for the hub");

	sfh_clear_page(fPage);
	fStarted = system_time();
	status = fHub.Start(fPageAddress, kStartLimit, kStopLimit);
	if (status == B_OK) {
		fRunning = true;
		fFailedAt = 0;
		return B_OK;
	}

	if (status == B_INTERRUPTED)
		return status;
	fFailedAt = system_time();
	fFailure = status;
	return _Failed(status, "the accelerometer did not start");
}


/*!	With fLock. Waits for at most kStopLimit. */
void
AmdSfhDevice::_Stop(const char* reason)
{
	fRunning = false;
	if (!fHub.MayWrite())
		return;
	status_t status = fHub.Stop(kStopLimit);
	if (status == B_OK)
		fStopLogged = false;
	else if (fHub.IsV2() && !fStopLogged) {
		fStopLogged = true;
		INFO("%s: not certain that the hub stopped (%s, answer register %#"
			B_PRIx32 "). Its page is kept.\n", reason, strerror(status),
			Read(kSfhAnswer));
	}
}


status_t
AmdSfhDevice::Open()
{
	R5SleepGateLocker gateLocker(fGate);
	MutexLocker locker(fLock);

	status_t status = _EnsureRunning();
	if (status == B_OK)
		fOpenCount++;
	return status;
}


/*!	Called when nobody uses the descriptor any more, so no read is under way
	when it was the last one.
*/
void
AmdSfhDevice::Close()
{
	R5SleepGateLocker gateLocker(fGate);
	MutexLocker locker(fLock);

	if (--fOpenCount == 0)
		_Stop("close");
}


/*!	The last measurement. Right after a start it waits for the first one. */
status_t
AmdSfhDevice::ReadRaw(r5_accelerometer_raw& raw)
{
	while (true) {
		{
			R5SleepGateLocker gateLocker(fGate);
			MutexLocker locker(fLock);

			// After a sleep the hub has to be started again.
			status_t status = _EnsureRunning();
			if (status != B_OK)
				return status;

			if (!fHub.IsThere()) {
				_Failed(B_DEV_NOT_READY, "the hub is gone");
				_Stop("read");
				fFailedAt = system_time();
				fFailure = B_DEV_NOT_READY;
				return B_DEV_NOT_READY;
			}

			const bool isLate = system_time() - fStarted > kStartLimit;
			int32 values[3];
			if (sfh_read_page(fPage, values)) {
				raw.time = system_time();
				raw.x = values[0];
				raw.y = values[1];
				raw.z = values[2];
				raw.per_g = kSfhRawPerG;
				if (!fValueLogged || fFailureLogged) {
					INFO("first measurement after %" B_PRIdBIGTIME " ms: %"
						B_PRId32 " %" B_PRId32 " %" B_PRId32 "\n",
						(raw.time - fStarted) / 1000, raw.x, raw.y, raw.z);
					fValueLogged = true;
					fFailureLogged = false;
				}
				return B_OK;
			}
			if (isLate) {
				return _Failed(B_TIMED_OUT, "the hub started, but gives no "
					"measurement");
			}
		}

		status_t status = Wait(kFirstValueInterval, true);
		if (status != B_OK)
			return status;
	}
}


//	#pragma mark - sleep and shutdown


void
AmdSfhDevice::Suspend()
{
	fGate.Close();
	MutexLocker locker(fLock);
	_Stop("sleep");
}


/*!	The PCI bus manager has put the configuration back. The hub itself is
	started by the next read, or not at all when nobody has the device open.
*/
status_t
AmdSfhDevice::Resume()
{
	status_t status = B_OK;
	{
		MutexLocker locker(fLock);
		fFailedAt = 0;
		if (!fHub.IsThere())
			status = B_DEV_NOT_READY;
	}
	fGate.Open();
	return status;
}


/*!	Other threads still run. From here on none of them starts the hub. One that
	is starting it has the lock for at most kStartLimit and kStopLimit. When the
	lock does not come free all the same, the commands of two threads must not
	get mixed up: then the hub only loses its access to memory, which is what
	matters for what runs after this.
*/
void
AmdSfhDevice::Shutdown()
{
	atomic_set(&fShutDown, 1);

	bool locked = false;
	const bigtime_t end = system_time() + kShutdownLockLimit;
	while (!locked && system_time() < end) {
		locked = mutex_trylock(&fLock) == B_OK;
		if (!locked)
			snooze(10000);
	}

	if (!locked) {
		AllowMemory(false);
		INFO("shutdown: the driver is busy; the hub was not told to stop, but "
			"cannot use memory any more\n");
		return;
	}
	_Stop("shutdown");
	mutex_unlock(&fLock);
}


//	#pragma mark - device module


static status_t
amd_sfh_init_device(void* driverCookie, void** _cookie)
{
	*_cookie = driverCookie;
	return B_OK;
}


static void
amd_sfh_uninit_device(void* /*cookie*/)
{
}


static status_t
amd_sfh_open(void* cookie, const char* /*path*/, int /*flags*/, void** _cookie)
{
	*_cookie = cookie;
	return ((AmdSfhDevice*)cookie)->Open();
}


static status_t
amd_sfh_close(void* /*cookie*/)
{
	return B_OK;
}


static status_t
amd_sfh_free(void* cookie)
{
	((AmdSfhDevice*)cookie)->Close();
	return B_OK;
}


static void
get_sample(const r5_accelerometer_raw& raw, accelerometer_sample& sample)
{
	sample.time = raw.time;
	sample.x = sfh_to_mg(raw.x);
	sample.y = sfh_to_mg(raw.y);
	sample.z = sfh_to_mg(raw.z);
	sample._reserved = 0;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Akakor
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// The hooks of kionix_accel.cpp (air/OS 184d47e7ada), so that every
// accelerometer reads the same.
static status_t
amd_sfh_read(void* cookie, off_t position, void* buffer, size_t* _length)
{
	const size_t space = *_length;
	*_length = 0;
	if (position != 0 || space == 0)
		return B_OK;

	r5_accelerometer_raw raw;
	status_t status = ((AmdSfhDevice*)cookie)->ReadRaw(raw);
	if (status != B_OK)
		return status;
	accelerometer_sample sample;
	get_sample(raw, sample);

	char line[64];
	snprintf(line, sizeof(line), "%" B_PRId32 " %" B_PRId32 " %" B_PRId32 "\n",
		sample.x, sample.y, sample.z);

	const size_t length = min_c(strlen(line), space);
	if (user_memcpy(buffer, line, length) != B_OK)
		return B_BAD_ADDRESS;
	*_length = length;
	return B_OK;
}


static status_t
amd_sfh_write(void* /*cookie*/, off_t /*position*/, const void* /*buffer*/,
	size_t* _length)
{
	*_length = 0;
	return B_NOT_ALLOWED;
}


/*!	Whether the caller's buffer can hold \a size. A plain ioctl() gives no
	length, which is 0 here.
*/
static inline bool
is_length_valid(size_t length, size_t size)
{
	return length == 0 || length >= size;
}


static status_t
amd_sfh_control(void* cookie, uint32 op, void* buffer, size_t length)
{
	switch (op) {
		case ACCELEROMETER_GET_INFO:
		{
			accelerometer_info info;
			if (!is_length_valid(length, sizeof(info)))
				return B_BAD_VALUE;
			if (!IS_USER_ADDRESS(buffer))
				return B_BAD_ADDRESS;
			memset(&info, 0, sizeof(info));
			info.version = ACCELEROMETER_API_VERSION;
			info.location = ACCELEROMETER_LOCATION_DISPLAY;
			strlcpy(info.name, "AMD Sensor Fusion Hub", sizeof(info.name));
			info.range = 0;
				// not known (<r5_accelerometer.h>)
			info.resolution = 1000000 / kSfhRawPerG;
			return user_memcpy(buffer, &info, sizeof(info));
		}

		case ACCELEROMETER_GET_SAMPLE:
		case R5_ACCELEROMETER_GET_RAW:
		{
			const size_t size = op == R5_ACCELEROMETER_GET_RAW
				? sizeof(r5_accelerometer_raw) : sizeof(accelerometer_sample);
			if (!is_length_valid(length, size))
				return B_BAD_VALUE;
			if (!IS_USER_ADDRESS(buffer))
				return B_BAD_ADDRESS;
			r5_accelerometer_raw raw;
			memset(&raw, 0, sizeof(raw));
			status_t status = ((AmdSfhDevice*)cookie)->ReadRaw(raw);
			if (status != B_OK)
				return status;
			if (op == R5_ACCELEROMETER_GET_RAW)
				return user_memcpy(buffer, &raw, sizeof(raw));

			accelerometer_sample sample;
			get_sample(raw, sample);
			return user_memcpy(buffer, &sample, sizeof(sample));
		}
	}

	return B_DEV_INVALID_IOCTL;
}
// SPDX-SnippetEnd


//	#pragma mark - driver module


static float
amd_sfh_supports_device(device_node* parent)
{
	const char* bus;
	uint16 vendorID;
	uint16 deviceID;
	if (sDeviceManager->get_attr_string(parent, B_DEVICE_BUS, &bus, false)
			!= B_OK
		|| sDeviceManager->get_attr_uint16(parent, B_DEVICE_VENDOR_ID,
			&vendorID, false) != B_OK
		|| sDeviceManager->get_attr_uint16(parent, B_DEVICE_ID, &deviceID,
			false) != B_OK) {
		return -1;
	}

	if (strcmp(bus, "pci") != 0 || vendorID != kVendorAMD
		|| deviceID != kDeviceSfh) {
		return 0.0;
	}
	return 0.8;
}


static status_t
amd_sfh_register_device(device_node* node)
{
	// The driver stays, also while nobody has the device open: it remembers
	// whether the hub still has its page.
	device_attr attrs[] = {
		{ B_DEVICE_PRETTY_NAME, B_STRING_TYPE,
			{ .string = "AMD Sensor Fusion Hub" }},
		{ B_DEVICE_FLAGS, B_UINT32_TYPE, { .ui32 = B_KEEP_DRIVER_LOADED }},
		{ NULL }
	};

	return sDeviceManager->register_node(node, AMD_SFH_DRIVER_NAME, attrs, NULL,
		NULL);
}


static status_t
amd_sfh_init_driver(device_node* node, void** _driverCookie)
{
	AmdSfhDevice* device = new(std::nothrow) AmdSfhDevice(node);
	if (device == NULL)
		return B_NO_MEMORY;

	status_t status = device->Init();
	if (status != B_OK) {
		delete device;
		return status;
	}
	*_driverCookie = device;
	return B_OK;
}


static void
amd_sfh_uninit_driver(void* driverCookie)
{
	delete (AmdSfhDevice*)driverCookie;
}


static status_t
amd_sfh_register_child_devices(void* driverCookie)
{
	return ((AmdSfhDevice*)driverCookie)->Publish();
}


static status_t
amd_sfh_suspend(void* driverCookie, int32 /*state*/)
{
	((AmdSfhDevice*)driverCookie)->Suspend();
	return B_OK;
}


static status_t
amd_sfh_resume(void* driverCookie)
{
	return ((AmdSfhDevice*)driverCookie)->Resume();
}


module_dependency module_dependencies[] = {
	{ B_DEVICE_MANAGER_MODULE_NAME, (module_info**)&sDeviceManager },
	{}
};


driver_module_info amd_sfh_driver_module = {
	{
		AMD_SFH_DRIVER_NAME,
		0,
		NULL
	},

	amd_sfh_supports_device,
	amd_sfh_register_device,
	amd_sfh_init_driver,
	amd_sfh_uninit_driver,
	amd_sfh_register_child_devices,
	NULL,	// rescan
	NULL,	// removed
	amd_sfh_suspend,
	amd_sfh_resume
};


struct device_module_info amd_sfh_device_module = {
	{
		AMD_SFH_DEVICE_NAME,
		0,
		NULL
	},

	amd_sfh_init_device,
	amd_sfh_uninit_device,
	NULL,	// removed

	amd_sfh_open,
	amd_sfh_close,
	amd_sfh_free,
	amd_sfh_read,
	amd_sfh_write,
	NULL,	// io
	amd_sfh_control,
	NULL,	// select
	NULL	// deselect
};


module_info* modules[] = {
	(module_info*)&amd_sfh_driver_module,
	(module_info*)&amd_sfh_device_module,
	NULL
};
