/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The transfers of the UHCI, OHCI and EHCI drivers on the host (#5893): what
 * the three tests share. Each runs the real driver against a small model of its
 * controller, and memory can be used up at a chosen moment. It is one thread:
 * what two CPUs do at the same time is not tested.
 *
 * Before this is included, Controller is the class of the driver. The test has
 * the functions that are declared here.
 */
#ifndef USB_HOST_FRAGMENT_TEST_H
#define USB_HOST_FRAGMENT_TEST_H


#include <sys/mman.h>
#include <unistd.h>


static Controller* sController;
static uint32 sRegisters[1024];
static uint16 sFrame;
static int32 sSems[8];
static int32 sSemCount;
static int sFailures;
int gTransfers;
void (*gPrepareHook)();
bool gNoAccess;

static bool sLowMemory;
static bool sNoMalloc;

static uint8* sMemory;
static const size_t kMemorySize = 64 * 1024 * 1024;
static size_t sMemoryUsed = 4096;

// what the device has received or is going to send; it waits when it has
// nothing left
static std::vector<uint8> sReceived;
static std::vector<uint8> sToSend;
static size_t sSent;


// Runs all transfers as far as the device goes along.
static void run_controller();
// Runs the threads of the driver until they have nothing to do.
static void run_finisher();
static void set_stopped(bool stopped);
static void init_registers(pci_info& info, pci_device_module_info& pci);
static void controller_was_reset();
// The controller writes the status of the descriptor that it had read.
static void write_status_back();
// what only one of the drivers has: the test of that driver sets it
extern void (*gExtraTests)();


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
	set_stopped(true);
	return B_ERROR;
}


// for a test that has to know how long the driver waits, or that does something
// meanwhile
static void (*sSnoozeHook)(bigtime_t);

// how many times EHCI does not answer its doorbell
static int sSilentDoorbells;


status_t
acquire_sem_etc(sem_id id, int32 count, uint32, bigtime_t timeout)
{
	if (sSems[id] >= count) {
		sSems[id] -= count;
		return B_OK;
	}

	// The doorbell of EHCI: the controller goes around its list and answers.
	if (sSnoozeHook != NULL)
		sSnoozeHook(0);
	if (sSilentDoorbells > 0) {
		sSilentDoorbells--;
		return B_TIMED_OUT;
	}
	run_controller();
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


void
snooze(bigtime_t time)
{
	if (sSnoozeHook != NULL)
		sSnoozeHook(time);
	sFrame = (sFrame + 1) & 0x7ff;
	// The controller goes on while a cancel waits for it.
	if (sController != NULL)
		run_controller();
	else
		controller_was_reset();
}


void
snooze_until(bigtime_t, int)
{
	sFrame = (sFrame + 1) & 0x7ff;
}


void
controller_spin()
{
	controller_was_reset();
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


// #pragma mark - tests


static void
transfer_done(void* cookie, status_t status, void*, size_t length)
{
	Request* request = (Request*)cookie;
	request->callbacks++;
	request->status = status;
	request->length = length;
}


/*!	The device sends up to \a length bytes. 0: it has nothing now. */
static size_t
receive(uint8* buffer, size_t length)
{
	length = min_c(length, sToSend.size() - sSent);
	memcpy(buffer, sToSend.data() + sSent, length);
	sSent += length;
	return length;
}


// the number (0 or 1) that the device expects or gives the next packet
static bool sToggles[2];
static int sWrongToggles;
// the packet, counted from 1, that the device does not answer (UHCI and EHCI)
static int sFailPacket;
// the device refuses the next packet (UHCI and EHCI)
static bool sStallPacket;


/*!	The packets of a descriptor go over the bus, the first one with the number
	\a toggle. Returns the number of the next one.
*/
static bool
count_packets(bool in, bool toggle, size_t length)
{
	if (toggle != sToggles[in])
		sWrongToggles++;
	const size_t packets = length == 0 ? 1 : (length + 63) / 64;
	sToggles[in] ^= (packets & 1) != 0;
	return sToggles[in];
}


static size_t
send(const uint8* buffer, size_t length)
{
	sReceived.insert(sReceived.end(), buffer, buffer + length);
	return length;
}


static status_t
submit(Pipe& pipe, std::vector<uint8>& data, Request& request)
{
	Transfer* transfer = new Transfer(&pipe, &data[0], data.size(),
		transfer_done, &request);
	status_t status = sController->SubmitTransfer(transfer);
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
	sController->CancelQueuedTransfers(&sOut, false);
}


/*!	Two reads at once. The answer to the first one is short, and what comes
	after it is for the second one.
*/
static void
test_two_reads(size_t length, const char* what)
{
	std::vector<uint8> data(20000);
	std::vector<uint8> next(64);
	Request request;
	Request nextRequest;
	sToSend = pattern(length);
	sSent = 0;
	const int wrongToggles = sWrongToggles;
	submit(sIn, data, request);
	submit(sIn, next, nextRequest);
	run_all();
	const bool first = request.callbacks == 1 && request.status == B_OK
		&& request.length == length && nextRequest.callbacks == 0;
	sToSend.resize(length + 64, 0x5a);
	run_all();
	check(first && nextRequest.callbacks == 1 && nextRequest.status == B_OK
			&& nextRequest.length == 64 && next[63] == 0x5a
			&& sWrongToggles == wrongToggles,
		what);
	sController->CancelQueuedTransfers(&sIn, false);
	run_finisher();
}


/*!	A write fails at its third packet while another one waits. The device did
	get the first two.
*/
static void
test_error()
{
	std::vector<uint8> data = pattern(200);
	std::vector<uint8> next = pattern(64);
	Request request;
	Request nextRequest;
	sReceived.clear();
	const int wrongToggles = sWrongToggles;
	submit(sOut, next, request);
	run_all();
	request = Request();
	sFailPacket = 3;
	submit(sOut, data, request);
	submit(sOut, next, nextRequest);
	run_all();
	check(request.callbacks == 1 && request.status != B_OK
			&& nextRequest.callbacks == 1 && nextRequest.status == B_OK
			&& sReceived.size() == 64 + 128 + 64
			&& sWrongToggles == wrongToggles,
		"a write after one that failed");
}


/*!	Reads that are canceled just after the controller has asked the device, which
	had nothing. That is what happens with a keyboard when one of the programs
	that have it open closes it (#6233). Then the keys come, one by one.
*/
static void
test_cancel_while_reading()
{
	const int kCancels = 5;
	std::vector<uint8> data(64);
	Request canceled[kCancels];
	Request request;
	const int wrongToggles = sWrongToggles;
	sToSend.clear();
	sSent = 0;
	for (int i = 0; i < kCancels; i++) {
		submit(sIn, data, canceled[i]);
		run_controller();
		sController->CancelQueuedTransfers(&sIn, false);
		write_status_back();
		run_finisher();
	}
	submit(sIn, data, request);
	run_all();
	sToSend = pattern(64);
	run_all();
	bool ok = true;
	for (int i = 0; i < kCancels; i++)
		ok &= canceled[i].callbacks == 1 && canceled[i].status == B_CANCELED;
	check(ok && request.callbacks == 1 && request.status == B_OK
			&& memcmp(&data[0], &sToSend[0], 64) == 0
			&& sWrongToggles == wrongToggles,
		"the first packet after five cancels comes in");
	sController->CancelQueuedTransfers(&sIn, false);
	run_finisher();

	// it comes before the finisher has cleaned up
	Request first;
	Request second;
	sToSend.clear();
	sSent = 0;
	submit(sIn, data, first);
	run_controller();
	sController->CancelQueuedTransfers(&sIn, false);
	submit(sIn, data, second);
	sToSend = pattern(64);
	run_all();
	check(first.callbacks == 1 && first.status == B_CANCELED
			&& second.callbacks == 1 && second.status == B_OK,
		"a packet right after a cancel comes in");
	sController->CancelQueuedTransfers(&sIn, false);
	run_finisher();
}


/*!	One packet of a read has come in when it is canceled. */
static void
test_toggle_after_cancel()
{
	std::vector<uint8> data(128);
	std::vector<uint8> next(64);
	Request request;
	Request nextRequest;
	const int wrongToggles = sWrongToggles;
	sToSend = pattern(64);
	sSent = 0;
	submit(sIn, data, request);
	run_controller();
	sController->CancelQueuedTransfers(&sIn, false);
	submit(sIn, next, nextRequest);
	sToSend.resize(128, 0x5a);
	run_all();
	check(request.callbacks == 1 && nextRequest.callbacks == 1
			&& nextRequest.status == B_OK && next[63] == 0x5a
			&& sWrongToggles == wrongToggles,
		"the packet after a cancel has the right number");
	sWrongToggles = wrongToggles;
	sToggles[1] = sIn.DataToggle();
	sController->CancelQueuedTransfers(&sIn, false);
	run_finisher();
}


static std::vector<uint8> sDuring(64);
static Request sDuringRequest;


static void
submit_during(bigtime_t)
{
	sSnoozeHook = NULL;
	submit(sIn, sDuring, sDuringRequest);
}


/*!	Another thread queues a read while a cancel waits for the controller. */
static void
test_submit_during_cancel()
{
	std::vector<uint8> data(64);
	Request request;
	sToSend.clear();
	sSent = 0;
	submit(sIn, data, request);
	run_controller();
	sSnoozeHook = submit_during;
	sController->CancelQueuedTransfers(&sIn, false);
	const bool submitted = sSnoozeHook == NULL;
	sSnoozeHook = NULL;
	sToSend = pattern(64);
	run_all();
	check(submitted && request.callbacks == 1 && request.status == B_CANCELED
			&& sDuringRequest.callbacks == 1 && sDuringRequest.status == B_OK,
		"a read that is queued during a cancel goes on");
	sController->CancelQueuedTransfers(&sIn, false);
	run_finisher();
}


static void
clear_stall_when_done(void* cookie, status_t status, void* data, size_t length)
{
	transfer_done(cookie, status, data, length);
	sIn.SetDataToggle(false);
	sToggles[1] = false;
}


/*!	The device refuses a read while another one waits, and the driver clears the
	stall in its callback.
*/
static void
test_stall()
{
	std::vector<uint8> data(64);
	std::vector<uint8> next(64);
	Request request;
	Request nextRequest;
	const int wrongToggles = sWrongToggles;
	sToSend = pattern(64);
	sSent = 0;
	if (!sIn.DataToggle()) {
		submit(sIn, data, request);
		run_all();
		request = Request();
		sToSend = pattern(64);
		sSent = 0;
	}
	sStallPacket = true;
	sController->SubmitTransfer(new Transfer(&sIn, &data[0], data.size(),
		clear_stall_when_done, &request));
	submit(sIn, next, nextRequest);
	run_all();
	check(request.callbacks == 1 && request.status == B_DEV_STALLED
			&& nextRequest.callbacks == 1 && nextRequest.status == B_OK
			&& sWrongToggles == wrongToggles,
		"a read that waits behind a stall starts after the callback");
	sWrongToggles = wrongToggles;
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
	init_registers(info, pci);

	Stack stack;
	Controller* controller = new Controller(&info, &pci, NULL, &stack, NULL);
	if (controller->InitCheck() != B_OK) {
		printf("FAIL: no controller\n");
		return 1;
	}
	sController = controller;
	sController->NotifyPipeChange(&sOut, USB_CHANGE_CREATED);
	sController->NotifyPipeChange(&sIn, USB_CHANGE_CREATED);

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
	}
	{
		// The short one had an odd number of packets.
		std::vector<uint8> data(64);
		Request request;
		sToSend = pattern(64);
		sSent = 0;
		submit(sIn, data, request);
		run_all();
		check(request.callbacks == 1 && request.length == 64
				&& data == sToSend,
			"the next read after it");
		sController->CancelQueuedTransfers(&sIn, false);
		run_finisher();
	}
	{
		// The device has less than was asked for, and sends it.
		std::vector<uint8> data(20000);
		std::vector<uint8> next(64);
		Request request;
		Request nextRequest;
		sToSend = pattern(100);
		sSent = 0;
		submit(sIn, data, request);
		run_all();
		check(request.callbacks == 1 && request.status == B_OK
				&& request.length == 100
				&& memcmp(&data[0], &sToSend[0], 100) == 0,
			"a short answer ends a read");
		sToSend.resize(164, 0x5a);
		submit(sIn, next, nextRequest);
		run_all();
		check(nextRequest.callbacks == 1 && nextRequest.status == B_OK
				&& nextRequest.length == 64 && next[63] == 0x5a,
			"the next read gets what comes after it");
		sController->CancelQueuedTransfers(&sIn, false);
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
		sController->CancelQueuedTransfers(&sIn, false);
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
		sController->SubmitTransfer(new Transfer(&sOut, &data[0], data.size(),
			submit_small_when_done, &request));
		run_all();
		check(request.callbacks == 1 && sSmallStatus == B_OK
				&& sSmallRequest.callbacks == 1
				&& sReceived.size() == kLarge + sSmall.size(),
			"the callback of a large write queues the next transfer");
	}
	{
		// two writes at once, the first one with one packet
		std::vector<uint8> data = pattern(10);
		std::vector<uint8> next = pattern(20000);
		std::vector<uint8> last = pattern(64);
		Request requests[3];
		sReceived.clear();
		const int wrongToggles = sWrongToggles;
		submit(sOut, data, requests[0]);
		submit(sOut, next, requests[1]);
		submit(sOut, last, requests[2]);
		run_all();
		std::vector<uint8> all = data;
		all.insert(all.end(), next.begin(), next.end());
		all.insert(all.end(), last.begin(), last.end());
		check(requests[0].callbacks == 1 && requests[1].callbacks == 1
				&& requests[2].callbacks == 1 && requests[1].status == B_OK
				&& requests[1].length == next.size() && sReceived == all
				&& sWrongToggles == wrongToggles,
			"three writes at once");
	}
	{
		std::vector<uint8> data(64);
		std::vector<uint8> next(64);
		Request request;
		Request nextRequest;
		sToSend = pattern(128);
		sSent = 0;
		const int wrongToggles = sWrongToggles;
		submit(sIn, data, request);
		submit(sIn, next, nextRequest);
		run_all();
		check(request.callbacks == 1 && nextRequest.callbacks == 1
				&& memcmp(data.data(), sToSend.data(), 64) == 0
				&& memcmp(next.data(), sToSend.data() + 64, 64) == 0
				&& sWrongToggles == wrongToggles,
			"two reads at once");
	}
	{
		// a large one waits for a small one, and nothing may follow it
		std::vector<uint8> data = pattern(kLarge);
		Request request;
		sReceived.clear();
		sSmallRequest = Request();
		submit_small();
		submit(sOut, data, request);
		Request refused;
		const status_t status = submit(sOut, sSmall, refused);
		run_all();
		check(sSmallRequest.callbacks == 1 && request.callbacks == 1
				&& request.status == B_OK && request.length == kLarge
				&& sReceived.size() == kLarge + sSmall.size()
				&& status == B_DEV_RESOURCE_CONFLICT,
			"a large write waits for a small one");
	}
	{
		// one of them waits when they are canceled, and another one follows
		std::vector<uint8> data(64);
		std::vector<uint8> next(64);
		Request requests[4];
		sToSend.clear();
		sSent = 0;
		submit(sIn, data, requests[0]);
		submit(sIn, data, requests[1]);
		run_controller();
		sController->CancelQueuedTransfers(&sIn, false);
		submit(sIn, data, requests[2]);
		submit(sIn, next, requests[3]);
		sToSend = pattern(128);
		run_all();
		check(requests[0].callbacks == 1 && requests[1].callbacks == 1
				&& requests[1].status == B_CANCELED
				&& requests[2].callbacks == 1 && requests[2].status == B_OK
				&& requests[3].callbacks == 1 && requests[3].status == B_OK
				&& memcmp(next.data(), sToSend.data() + 64, 64) == 0,
			"two reads after a cancel of two");
	}
	{
		// the buffer cannot be reached when the next fragment is due
		std::vector<uint8> data = pattern(kLarge);
		Request request;
		sReceived.clear();
		submit(sOut, data, request);
		run_controller();
		gNoAccess = true;
		run_all();
		gNoAccess = false;
		check(request.callbacks == 1 && request.status == B_NO_MEMORY
				&& sReceived.size() == Transfer::kFragment,
			"no access to the next fragment: an error");
	}
	{
		std::vector<uint8> data(64);
		std::vector<uint8> next(64);
		Request request;
		Request nextRequest;
		sToSend = pattern(64);
		sSent = 0;
		submit(sIn, data, request);
		run_controller();
		gNoAccess = true;
		run_finisher();
		gNoAccess = false;
		sToSend.resize(128, 0x5a);
		submit(sIn, next, nextRequest);
		run_all();
		check(request.callbacks == 1 && request.status == B_NO_MEMORY
				&& nextRequest.callbacks == 1 && nextRequest.status == B_OK
				&& next[63] == 0x5a,
			"no access to what was read: an error");
	}
	test_two_reads(10, "two reads, one packet for the first");
	test_two_reads(100, "two reads, two packets for the first");
	test_two_reads(8192 + 10, "two reads, the first one ends further on");
	test_cancel_while_reading();
	test_toggle_after_cancel();
	if (gExtraTests != NULL)
		gExtraTests();
	check(sWrongToggles == 0, "every packet has the right number");
	check(gTransfers == 0 && sController->fFirstTransfer == NULL,
		"no transfer is left");

	return sFailures == 0 ? 0 : 1;
}


#endif	// USB_HOST_FRAGMENT_TEST_H
