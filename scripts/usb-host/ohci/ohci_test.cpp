/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host test of the transfers of ohci.cpp (#5893). It runs the real file against
 * a small model of the controller, and memory can be used up at a chosen moment.
 * It is one thread: what two CPUs do at the same time is not tested.
 */


// The threads are not started: the test calls their functions itself.
#define private public
#include "ohci.cpp"
#undef private

#include <sys/mman.h>
#include <unistd.h>


static OHCI* sOHCI;
static uint32 sRegisters[1024];
static int32 sSems[8];
static int32 sSemCount;
static int sFailures;
int gTransfers;
void (*gPrepareHook)();

static bool sLowMemory;
static bool sNoMalloc;

static uint8* sMemory;
static const size_t kMemorySize = 64 * 1024 * 1024;
static size_t sMemoryUsed = 4096;

// what the device has received or is going to send
static std::vector<uint8> sReceived;
static std::vector<uint8> sToSend;
static size_t sSent;


struct Request {
	Request() : callbacks(0), status(0), length(0) {}

	int			callbacks;
	status_t	status;
	size_t		length;
};


// #pragma mark - kernel


extern "C" void* __libc_malloc(size_t size);


void*
malloc(size_t size)
{
	return sNoMalloc ? NULL : __libc_malloc(size);
}


void mutex_init(mutex* lock, const char*) { lock->count = 0; }
void mutex_destroy(mutex*) {}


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
}


sem_id
create_sem(int32 count, const char*)
{
	sSems[++sSemCount] = count;
	return sSemCount;
}


status_t delete_sem(sem_id) { return B_OK; }


status_t
acquire_sem(sem_id id)
{
	if (sSems[id] > 0) {
		sSems[id]--;
		return B_OK;
	}

	// nothing left to do: leave the thread function
	sOHCI->fStopFinishThread = true;
	return B_ERROR;
}


status_t
acquire_sem_etc(sem_id id, int32 count, uint32, bigtime_t)
{
	sSems[id] -= count;
	return B_OK;
}


status_t
release_sem_etc(sem_id id, int32 count, uint32)
{
	sSems[id] += count;
	return B_OK;
}


status_t release_sem(sem_id id) { return release_sem_etc(id, 1, 0); }


status_t
get_sem_count(sem_id id, int32* count)
{
	*count = sSems[id];
	return B_OK;
}


static void run_controller();


void
snooze(bigtime_t)
{
	// The controller goes on while a cancel waits for it.
	if (sOHCI != NULL && sOHCI->fHcca != NULL)
		run_controller();
}


void
controller_spin()
{
	sRegisters[OHCI_COMMAND_STATUS / 4] &= ~OHCI_HOST_CONTROLLER_RESET;
}


area_id
map_physical_memory(const char*, phys_addr_t, size_t, uint32, uint32,
	void** _virtual)
{
	*_virtual = sRegisters;
	return 1;
}


// #pragma mark - memory


status_t
Stack::AllocateChunk(void** logical, phys_addr_t* physical, size_t size)
{
	sMemoryUsed = (sMemoryUsed + 31) & ~(size_t)31;
	if (sLowMemory || sMemoryUsed + size > kMemorySize)
		return B_NO_MEMORY;

	*logical = sMemory + sMemoryUsed;
	*physical = (addr_t)*logical;
	sMemoryUsed += size;
	return B_OK;
}


status_t
Stack::FreeChunk(void* logical, phys_addr_t, size_t size)
{
	// whoever still uses it finds out
	memset(logical, 0xdd, size);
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


static uint32 read_config(pci_device*, uint16, uint8) { return 0x1000; }
static void write_config(pci_device*, uint16, uint8, uint32) {}
static uint32 msi_count(pci_device*) { return 0; }


/*!	Runs one endpoint until it has nothing to do. */
static void
run_endpoint(ohci_endpoint_descriptor* endpoint)
{
	while ((endpoint->flags & OHCI_ENDPOINT_SKIP) == 0
		&& (endpoint->head_physical_descriptor & OHCI_ENDPOINT_HALTED) == 0
		&& (endpoint->head_physical_descriptor & OHCI_ENDPOINT_HEAD_MASK)
			!= endpoint->tail_physical_descriptor) {
		ohci_general_td* descriptor = (ohci_general_td*)(addr_t)
			(endpoint->head_physical_descriptor & OHCI_ENDPOINT_HEAD_MASK);
		size_t length = descriptor->buffer_physical == 0 ? 0
			: descriptor->last_physical_byte_address
				- descriptor->buffer_physical + 1;
		uint8* buffer = (uint8*)(addr_t)descriptor->buffer_physical;
		size_t done = length;
		if ((endpoint->flags & OHCI_ENDPOINT_DIRECTION_IN) != 0) {
			done = min_c(length, sToSend.size() - sSent);
			if (done == 0)
				return;
			memcpy(buffer, &sToSend[sSent], done);
			sSent += done;
		} else
			sReceived.insert(sReceived.end(), buffer, buffer + length);

		if (done == length)
			descriptor->buffer_physical = 0;
		else
			descriptor->buffer_physical += done;
		descriptor->flags &= ~OHCI_TD_CONDITION_CODE_MASK;
		endpoint->head_physical_descriptor
			= descriptor->next_physical_descriptor;
		release_sem(sOHCI->fFinishTransfersSem);
	}
}


static void
run_controller()
{
	for (ohci_endpoint_descriptor* endpoint = sOHCI->fDummyBulk;
			endpoint != NULL;
			endpoint = (ohci_endpoint_descriptor*)(addr_t)
				endpoint->next_physical_endpoint) {
		if (endpoint != sOHCI->fDummyBulk)
			run_endpoint(endpoint);
	}
}


static void
run_finisher()
{
	sOHCI->fStopFinishThread = false;
	sOHCI->_FinishTransfers();
	sOHCI->fStopFinishThread = false;
}


OHCIRootHub::OHCIRootHub(Object*, int8) {}
status_t OHCIRootHub::ProcessTransfer(OHCI*, Transfer*) { return B_ERROR; }


// #pragma mark - tests


static void
transfer_done(void* cookie, status_t status, void*, size_t length)
{
	Request* request = (Request*)cookie;
	request->callbacks++;
	request->status = status;
	request->length = length;
}


static status_t
submit(Pipe& pipe, std::vector<uint8>& data, Request& request)
{
	Transfer* transfer = new Transfer(&pipe, &data[0], data.size(),
		transfer_done, &request);
	status_t status = sOHCI->SubmitTransfer(transfer);
	if (status != B_OK)
		delete transfer;
	return status;
}


static void
check(bool ok, const char* what)
{
	printf("%s: %s\n", ok ? "ok" : "FAIL", what);
	if (!ok)
		sFailures++;
}


static Pipe sOut(1, Pipe::Out);
static Pipe sIn(1, Pipe::In);
static const size_t kLarge = 1000 * 1000;
	// three fragments


static std::vector<uint8>
pattern(size_t length)
{
	std::vector<uint8> data(length);
	for (size_t i = 0; i < length; i++)
		data[i] = (uint8)(i * 7 + i / 251);
	return data;
}


static void
run_all()
{
	for (int i = 0; i < 6; i++) {
		run_controller();
		run_finisher();
	}
}


static std::vector<uint8> sSmall(64, 0xee);
static Request sSmallRequest;
static status_t sSmallStatus;


static void
submit_small()
{
	sSmallStatus = submit(sOut, sSmall, sSmallRequest);
}


static void
submit_small_when_done(void* cookie, status_t status, void* data, size_t length)
{
	transfer_done(cookie, status, data, length);
	submit_small();
}


static void
cancel_out()
{
	sOHCI->CancelQueuedTransfers(&sOut, false);
}


int
main()
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	alarm(20);

	sMemory = (uint8*)mmap(NULL, kMemorySize, PROT_READ | PROT_WRITE,
		MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
	if (sMemory == MAP_FAILED)
		return 1;

	static pci_info info = {};
	info.u.h0.interrupt_line = 11;
	static pci_device_module_info pci = {};
	pci.read_pci_config = read_config;
	pci.write_pci_config = write_config;
	pci.get_msi_count = msi_count;
	sRegisters[OHCI_REVISION / 4] = 0x10;
	sRegisters[OHCI_RH_DESCRIPTOR_A / 4] = 2;

	Stack stack;
	OHCI* controller = new OHCI(&info, &pci, NULL, &stack, NULL);
	if (controller->InitCheck() != B_OK) {
		printf("FAIL: no controller\n");
		return 1;
	}
	sOHCI = controller;
	sOHCI->NotifyPipeChange(&sOut, USB_CHANGE_CREATED);
	sOHCI->NotifyPipeChange(&sIn, USB_CHANGE_CREATED);

	{
		std::vector<uint8> data = pattern(20000);
		Request request;
		submit(sOut, data, request);
		run_all();
		check(request.callbacks == 1 && request.status == B_OK
				&& request.length == data.size() && sReceived == data,
			"a small write");
	}
	{
		std::vector<uint8> data = pattern(kLarge);
		Request request;
		sReceived.clear();
		submit(sOut, data, request);
		run_all();
		check(request.callbacks == 1 && request.status == B_OK
				&& request.length == kLarge && sReceived == data,
			"a large write goes out completely");
	}
	{
		std::vector<uint8> data(kLarge);
		Request request;
		sToSend = pattern(kLarge);
		sSent = 0;
		submit(sIn, data, request);
		run_all();
		check(request.callbacks == 1 && request.status == B_OK
				&& request.length == kLarge && data == sToSend,
			"a large read comes in completely");
	}
	{
		// the last packet of the first fragment is short
		const size_t length = Transfer::kFragment - 100;
		std::vector<uint8> data(kLarge);
		Request request;
		sToSend = pattern(length);
		sSent = 0;
		submit(sIn, data, request);
		run_all();
		check(request.callbacks == 1 && request.status == B_OK
				&& request.length == length,
			"a short packet ends a large read");
		sOHCI->CancelQueuedTransfers(&sIn, false);
		run_finisher();
	}
	{
		std::vector<uint8> data = pattern(kLarge);
		Request request;
		submit(sOut, data, request);
		run_controller();
		sLowMemory = true;
		run_all();
		sLowMemory = false;
		check(request.callbacks == 1 && request.status != B_OK,
			"no memory for the next fragment: an error");
	}
	{
		// the first fragment is finished, the second one is queued
		std::vector<uint8> data = pattern(kLarge);
		Request request;
		submit(sOut, data, request);
		run_controller();
		run_finisher();
		cancel_out();
		run_all();
		check(request.callbacks == 1 && request.status == B_CANCELED,
			"canceled between two fragments");
	}
	{
		std::vector<uint8> data(64);
		Request requests[3];
		sToSend.clear();
		sSent = 0;
		for (int i = 0; i < 3; i++)
			submit(sIn, data, requests[i]);
		sNoMalloc = true;
		sOHCI->CancelQueuedTransfers(&sIn, false);
		sNoMalloc = false;
		run_finisher();
		check(requests[0].callbacks == 1 && requests[1].callbacks == 1
				&& requests[2].callbacks == 1,
			"a cancel without memory calls every callback");
	}
	{
		// Another thread queues a transfer while the finisher has taken the
		// large one off the list and has not sent its next fragment yet.
		std::vector<uint8> data = pattern(kLarge);
		Request request;
		sReceived.clear();
		sSmallRequest = Request();
		submit(sOut, data, request);
		gPrepareHook = submit_small;
		run_all();
		check(gPrepareHook == NULL && sSmallStatus == B_DEV_RESOURCE_CONFLICT
				&& sSmallRequest.callbacks == 0 && request.callbacks == 1
				&& request.status == B_OK && sReceived == data,
			"nothing comes in between two fragments");
	}
	{
		std::vector<uint8> data = pattern(kLarge);
		Request request;
		sReceived.clear();
		sSmallRequest = Request();
		sOHCI->SubmitTransfer(new Transfer(&sOut, &data[0], data.size(),
			submit_small_when_done, &request));
		run_all();
		check(request.callbacks == 1 && sSmallStatus == B_OK
				&& sSmallRequest.callbacks == 1
				&& sReceived.size() == kLarge + sSmall.size(),
			"the callback of a large write queues the next transfer");
	}
	check(gTransfers == 0 && sOHCI->fFirstTransfer == NULL,
		"no transfer is left");

	return sFailures == 0 ? 0 : 1;
}
