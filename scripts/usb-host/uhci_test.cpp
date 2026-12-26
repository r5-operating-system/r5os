/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host test of the transfer lists of uhci.cpp (#5885, #6167). It runs the real file
 * against a small model of the controller, which walks the schedule by its
 * physical addresses as QEMU does. The "other CPU" runs at a chosen release
 * of a lock: there a cancel and the finisher come in between.
 */


// The threads are not started: the test calls their functions itself.
#define private public
#include "uhci.cpp"
#undef private

#include <sys/mman.h>

#include <map>
#include <set>


static UHCI* sUHCI;
static uint16 sFrame;
static bool sSnoozeRunsFrames;
static int32 sSems[8];
static int32 sSemCount;
static int sFailures;

static mutex* sHookLock;
static int sHookCountdown;
static void (*sHook)();

// The memory the controller sees. As in PhysicalMemoryAllocator, which goes
// round its pool, a freed chunk is not handed out again soon: reuse_memory()
// does that.
static uint8* sMemory;
static const size_t kMemorySize = 4 * 1024 * 1024;
static size_t sMemoryUsed = 4096;
static std::map<uint32, size_t> sFreed;


struct Device {
	Device(int8 address)
		: pipe(address, 1, 8), scheduled(false), pending(0), received(0) {}

	Pipe	pipe;
	uint8	buffer[8];
	bool	scheduled;
	int		pending;
	int		received;
};

static Device sTablet(1);
static Device sKeyboard(2);
static Device sSecondKeyboard(3);


// #pragma mark - kernel


void
mutex_init(mutex* lock, const char*)
{
	lock->count = 0;
}


void
mutex_destroy(mutex*)
{
}


status_t
mutex_lock(mutex* lock)
{
	if (lock->count != 0) {
		printf("FAIL: a lock is taken twice\n");
		exit(1);
	}
	lock->count = 1;
	return B_OK;
}


void
mutex_unlock(mutex* lock)
{
	lock->count = 0;
	if (lock == sHookLock && sHook != NULL && --sHookCountdown == 0) {
		void (*hook)() = sHook;
		sHook = NULL;
		hook();
	}
}


sem_id
create_sem(int32 count, const char*)
{
	sSems[++sSemCount] = count;
	return sSemCount;
}


status_t
delete_sem(sem_id)
{
	return B_OK;
}


status_t
acquire_sem(sem_id id)
{
	if (sSems[id] > 0) {
		sSems[id]--;
		return B_OK;
	}

	// nothing left to do: leave the thread function
	sUHCI->fStopThreads = true;
	return B_ERROR;
}


status_t
acquire_sem_etc(sem_id id, int32 count, uint32, bigtime_t)
{
	sSems[id] -= count;
	return B_OK;
}


status_t
release_sem(sem_id id)
{
	return release_sem_etc(id, 1, 0);
}


status_t
release_sem_etc(sem_id id, int32 count, uint32)
{
	sSems[id] += count;
	return B_OK;
}


status_t
get_sem_count(sem_id id, int32* count)
{
	*count = sSems[id];
	return B_OK;
}


void
snooze(bigtime_t)
{
	// Nothing else runs meanwhile, so what is waited for never comes.
	if (sSnoozeRunsFrames)
		sFrame = (sFrame + 1) & 0x7ff;
	static int sSnoozes;
	if (++sSnoozes > 100000) {
		printf("FAIL: waits for ever\n");
		exit(1);
	}
}


void
snooze_until(bigtime_t, int)
{
	sFrame = (sFrame + 1) & 0x7ff;
}


// #pragma mark - memory


static size_t
chunk_size(size_t size)
{
	size_t chunk = 8;
	while (chunk < size)
		chunk *= 2;
	return chunk;
}


status_t
Stack::AllocateChunk(void** logical, phys_addr_t* physical, size_t size)
{
	size = chunk_size(size);
	sMemoryUsed = (sMemoryUsed + size - 1) & ~(size - 1);
	uint32 address = (uint32)(addr_t)sMemory + sMemoryUsed;
	sMemoryUsed += size;
	if (sMemoryUsed > kMemorySize)
		return B_NO_MEMORY;

	*logical = (void*)(addr_t)address;
	*physical = address;
	return B_OK;
}


status_t
Stack::FreeChunk(void* logical, phys_addr_t, size_t size)
{
	sFreed[(uint32)(addr_t)logical] = size;
	return B_OK;
}


area_id
Stack::AllocateArea(void** logical, phys_addr_t* physical, size_t, const char*)
{
	*logical = sMemory;
	*physical = (addr_t)sMemory;
	return 1;
}


// #pragma mark - controller


static uint16
read_io_16(pci_device*, addr_t reg)
{
	return (reg & 0x1f) == UHCI_FRNUM ? sFrame : 0;
}


static uint32
read_config(pci_device*, uint16, uint8)
{
	return 0x1000;
}


static uint8 read_io_8(pci_device*, addr_t) { return 0; }
static uint32 read_io_32(pci_device*, addr_t) { return 0; }
static void write_io_8(pci_device*, addr_t, uint8) {}
static void write_io_16(pci_device*, addr_t, uint16) {}
static void write_io_32(pci_device*, addr_t, uint32) {}
static void write_config(pci_device*, uint16, uint8, uint32) {}
static uint32 msi_count(pci_device*) { return 0; }


/*!	One frame. Returns how many freed chunks the schedule runs through. */
static int
run_frame()
{
	int freed = 0;
	bool interrupt = false;
	std::set<uint32> seen;
	uint32 link = *(uint32*)sMemory;
	uint32 after = 0;
		// where to go on after a transfer descriptor

	while ((link & TD_TERMINATE) == 0) {
		uint32 address = link & TD_LINK_MASK;
		if (address < (addr_t)sMemory
			|| address >= (addr_t)sMemory + kMemorySize) {
			// Not a descriptor. What QEMU reads there is not active, and it
			// goes on with the next queue head.
			if (link == after)
				break;
			link = after;
			continue;
		}
		if (sFreed.count(address) != 0)
			freed++;

		if ((link & QH_NEXT_IS_QH) != 0) {
			if (!seen.insert(address).second)
				break;
			uhci_qh* head = (uhci_qh*)(addr_t)address;
			after = head->link_phy;
			link = (head->element_phy & QH_TERMINATE) != 0
				? after : head->element_phy;
			continue;
		}

		uhci_td* descriptor = (uhci_td*)(addr_t)address;
		if (address == (sUHCI->fQueues[4]->fStrayDescriptor->this_phy))
			break;
		if ((descriptor->status & TD_STATUS_ACTIVE) != 0) {
			int8 device = (descriptor->token >> TD_TOKEN_DEVADDR_SHIFT) & 0x7f;
			Device* source = device == 1 ? &sTablet
				: device == 2 ? &sKeyboard : &sSecondKeyboard;
			if (source->pending > 0) {
				source->pending--;
				memset(descriptor->buffer_log, 1, 8);
				descriptor->status = (descriptor->status
					& ~(TD_STATUS_ACTIVE | TD_STATUS_ACTLEN_MASK)) | 7;
				interrupt = true;
			}
		} else if ((descriptor->status & TD_CONTROL_IOC) != 0)
			interrupt = true;
		link = after;
	}

	sFrame = (sFrame + 1) & 0x7ff;
	if (interrupt)
		release_sem(sUHCI->fFinishTransfersSem);
	return freed;
}


static void
run_threads()
{
	sUHCI->fStopThreads = false;
	sUHCI->FinishTransfers();
	sUHCI->fStopThreads = false;
	sUHCI->Cleanup();
}


UHCIRootHub::UHCIRootHub(Object*, int8)
{
}


status_t
UHCIRootHub::ProcessTransfer(UHCI*, Transfer*)
{
	return B_ERROR;
}


// #pragma mark - usb_hid


static void
transfer_done(void* cookie, status_t status, void*, size_t)
{
	Device* device = (Device*)cookie;
	device->scheduled = false;
	if (status == B_OK)
		device->received++;
}


/*!	What MaybeScheduleTransfer() does for the reader of the device. */
static void
schedule(Device& device)
{
	if (device.scheduled)
		return;
	device.scheduled = true;
	Transfer* transfer = new Transfer(&device.pipe, device.buffer, 8,
		transfer_done, &device);
	if (sUHCI->SubmitTransfer(transfer) != B_OK) {
		printf("FAIL: submitting\n");
		exit(1);
	}
}


/*!	The keyboard is closed on another CPU, and the threads run. */
static void
close_keyboard()
{
	sUHCI->CancelQueuedTransfers(&sKeyboard.pipe, false);
	run_threads();
}


/*!	Every freed chunk is used again, by an owner that clears it. */
static void
reuse_memory()
{
	std::map<uint32, size_t>::iterator it = sFreed.begin();
	for (; it != sFreed.end(); it++)
		memset((void*)(addr_t)it->first, 0, it->second);
}


static void
end_status(void* cookie, status_t status, void*, size_t)
{
	*(status_t*)cookie = status;
}


/*!	The keyboard sends the first of two fragments. Returns the transfer's
	status, 1 while it has none.
*/
static status_t*
send_first_fragment()
{
	static uint8 sBuffer[16];
	static status_t sStatus;
	sStatus = 1;
	Transfer* transfer = new Transfer(&sKeyboard.pipe, sBuffer, 16, end_status,
		&sStatus, 8);
	if (sUHCI->SubmitTransfer(transfer) != B_OK) {
		printf("FAIL: submitting\n");
		exit(1);
	}
	sKeyboard.pending = 1;
	for (int frame = 0; frame < 4 && sKeyboard.pending > 0; frame++)
		run_frame();
	return &sStatus;
}


/*!	What usb_audio has queued: transfers of four packets. */
struct Stream {
	Stream() : pipe(4, 1, 8, USB_OBJECT_ISO_PIPE) {}

	void Queue(int index)
	{
		status[index] = 1;
		data[index] = {};
		for (int i = 0; i < 4; i++)
			packets[index][i].request_length = 8;
		data[index].packet_descriptors = packets[index];
		data[index].packet_count = 4;
		data[index].flags = USB_ISO_ASAP;
		Transfer* transfer = new Transfer(&pipe, buffer, 32, end_status,
			&status[index]);
		transfer->SetIsochronous(&data[index]);
		if (sUHCI->SubmitTransfer(transfer) != B_OK) {
			printf("FAIL: submitting\n");
			exit(1);
		}
	}

	void RunFinisher()
	{
		sSnoozeRunsFrames = true;
		sUHCI->fStopThreads = false;
		sUHCI->FinishIsochronousTransfers();
		sSnoozeRunsFrames = false;
	}

	Pipe						pipe;
	uint8						buffer[32];
	status_t					status[2];
	usb_iso_packet_descriptor	packets[2][4];
	usb_isochronous_data		data[2];
};


static void
check(bool ok, const char* what)
{
	printf("%s: %s\n", ok ? "ok" : "FAIL", what);
	if (!ok)
		sFailures++;
}


/*!	The devices send \a count reports, one at a time. */
static void
send_reports(int count, int& freed, bool second = false)
{
	for (int i = 0; i < count; i++) {
		sTablet.pending++;
		sKeyboard.pending++;
		if (second)
			sSecondKeyboard.pending++;
		for (int frame = 0; frame < 4; frame++) {
			freed += run_frame();
			run_threads();
			schedule(sTablet);
			schedule(sKeyboard);
			if (second)
				schedule(sSecondKeyboard);
		}
	}
}


int
main()
{
	setvbuf(stdout, NULL, _IOLBF, 0);

	sMemory = (uint8*)mmap(NULL, kMemorySize, PROT_READ | PROT_WRITE,
		MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
	if (sMemory == MAP_FAILED)
		return 1;

	static pci_info info = {};
	info.u.h0.interrupt_line = 11;
	static pci_device_module_info pci = {};
	pci.read_io_8 = read_io_8;
	pci.read_io_32 = read_io_32;
	pci.write_io_8 = write_io_8;
	pci.read_io_16 = read_io_16;
	pci.write_io_16 = write_io_16;
	pci.write_io_32 = write_io_32;
	pci.read_pci_config = read_config;
	pci.write_pci_config = write_config;
	pci.get_msi_count = msi_count;

	Stack stack;
	sUHCI = new UHCI(&info, &pci, NULL, &stack, NULL);
	if (sUHCI->InitCheck() != B_OK) {
		printf("FAIL: no controller\n");
		return 1;
	}

	int freed = 0;
	schedule(sTablet);
	schedule(sKeyboard);
	send_reports(20, freed);
	check(sTablet.received == 20 && sKeyboard.received == 20,
		"both devices work");

	// closing while the transfer waits for the device
	close_keyboard();
	schedule(sKeyboard);
	sTablet.received = sKeyboard.received = 0;
	send_reports(20, freed);
	check(sTablet.received == 20 && sKeyboard.received == 20 && freed == 0,
		"closed while waiting: both devices work");

	// Closing at the moment the reader queues its next transfer: the other CPU
	// gets the lock of the list as soon as it is free.
	close_keyboard();
	sHookLock = &sUHCI->fLock;
	sHookCountdown = 1;
	sHook = close_keyboard;
	schedule(sKeyboard);
	schedule(sKeyboard);
		// the reader that opened it again
	freed = run_frame();
	reuse_memory();

	// a second keyboard is plugged in
	schedule(sSecondKeyboard);
	sTablet.received = sKeyboard.received = 0;
	send_reports(50, freed, true);
	printf("reports of 50: tablet %d, keyboard %d, second keyboard %d; "
		"%d times through freed memory\n", sTablet.received,
		sKeyboard.received, sSecondKeyboard.received, freed);
	check(sTablet.received == 50 && sKeyboard.received == 50
			&& sSecondKeyboard.received == 50 && freed == 0,
		"closed while queueing: all devices work");

	// A transfer in two fragments, cancelled when the second one waits.
	close_keyboard();
	const int transfers = Transfer::sCount;
	status_t* status = send_first_fragment();
	run_threads();
	check(*status == 1 && Transfer::sCount == transfers + 1,
		"the second fragment waits");
	close_keyboard();
	check(*status == B_CANCELED && Transfer::sCount == transfers,
		"a transfer is cancelled between two fragments");

	// The controller refuses the second fragment.
	status = send_first_fragment();
	sUHCI->fHostControllerHalted = true;
	run_threads();
	sUHCI->fHostControllerHalted = false;
	check(*status == B_ERROR && Transfer::sCount == transfers,
		"a transfer is gone when its second fragment is refused");

	// isochronous transfers: done, cancelled, and cancelled before a halt
	static Stream stream;
	stream.Queue(0);
	stream.RunFinisher();
	check(stream.status[0] == B_OK && Transfer::sCount == transfers,
		"an isochronous transfer is done");

	stream.Queue(0);
	stream.Queue(1);
	sUHCI->CancelQueuedTransfers(&stream.pipe, false);
	check(stream.status[0] == B_CANCELED && stream.status[1] == B_CANCELED
			&& Transfer::sCount == transfers,
		"the cancel ends isochronous transfers, with the callbacks");
	stream.RunFinisher();
	check(sUHCI->fFirstIsochronousTransfer == NULL
			&& sUHCI->fLinkedIsoTDs == 0,
		"their descriptors are freed afterwards");

	stream.Queue(0);
	sUHCI->CancelQueuedTransfers(&stream.pipe, false);
	sUHCI->fHostControllerHalted = true;
	sUHCI->CancelQueuedTransfers(&stream.pipe, true);
	check(sUHCI->fFirstIsochronousTransfer == NULL
			&& Transfer::sCount == transfers,
		"nothing is left when the controller halts after a cancel");

	return sFailures == 0 ? 0 : 1;
}
