/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * An XHCI controller that does not answer (#6123). The driver's functions are
 * the real ones (functions.inc). The controller is a model with the command
 * ring, the event ring and one endpoint, and the time is the test's own, so
 * "just after the limit" is exact. A transfer with the memory of the caller is
 * on the endpoint: after its callback, the controller must not write there.
 * It is one thread: what two CPUs do at the same time is not tested.
 */


#include "xhci_host.h"

#include <algorithm>
#include <functional>
#include <map>
#include <string>
#include <vector>

#undef TRACE_ERROR
static std::string sLog;
#define TRACE_ERROR(x...) \
	do { \
		char line[512]; \
		snprintf(line, sizeof(line), x); \
		sLog += line; \
	} while (0)

#define memory_read_barrier()
static void other_threads();
#define memory_write_barrier() other_threads()
	// where another thread and the controller can come in between
#define B_PRIxPHYSADDR PRIx64
#define B_PRIX32 PRIX32
#define B_PRIu8 PRIu8
#define PCI_command_int_disable 0x400
#ifndef B_BAD_SEM_ID
#define B_BAD_SEM_ID -910
#endif
#define ASSERT(x) ASSERT_ALWAYS(x)
#define panic(x...) do { printf(x); abort(); } while (0)

// as in USB3.h and usb_private.h
enum { USB_SPEED_HIGHSPEED = 2, USB_SPEED_SUPERSPEED = 4 };
enum {
	PORT_SUSPEND = 2, PORT_BH_PORT_RESET = 28, C_PORT_LINK_STATE = 25,
	C_PORT_BH_PORT_RESET = 29, PORT_STATUS_OVER_CURRENT = 8,
	PORT_STATUS_HIGH_SPEED = 0x400, PORT_STATUS_SS_POWER = 0x200,
	PORT_CHANGE_LINK_STATE = 0x40, PORT_CHANGE_BH_PORT_RESET = 0x20
};


static inline int64
atomic_get_and_set64(int64* value, int64 set)
{
	int64 old = *value;
	*value = set;
	return old;
}


static inline int32 atomic_set(int32* value, int32 set)
{
	int32 old = *value;
	*value = set;
	return old;
}


static inline int64 atomic_get64(int64* value) { return *value; }
static inline int64
atomic_add64(int64* value, int64 add)
{
	const int64 old = *value;
	*value += add;
	return old;
}
static inline void atomic_set64(int64* value, int64 set) { *value = set; }


static inline int64
atomic_test_and_set64(int64* value, int64 set, int64 test)
{
	int64 old = *value;
	if (old == test)
		*value = set;
	return old;
}


static bigtime_t sNow;
// The computer stands still for a minute before this many reads of the clock.
static int sReadsUntilPause;
static inline bigtime_t
system_time()
{
	if (sReadsUntilPause > 0 && --sReadsUntilPause == 0)
		sNow += 60000000;
	return sNow;
}


class Stack {
public:
	void		TriggerExplore() { explores++; }
	int			explores = 0;
};


class Pipe {
public:
	int8		EndpointAddress() const { return 1; }
	void*		ControllerCookie() const { return fCookie; }

	void*		fCookie = NULL;
};


struct Request {
	int			callbacks = 0;
	status_t	status = 0;
	bool		tooEarly = false;
		// the controller could still use the memory
};


static bool transfer_runs();


class Transfer {
public:
				Transfer(Request* request) : fRequest(request) {}
	Pipe*		TransferPipe() const { return NULL; }
	bool		IsFragmented() const { return false; }
	int64		QueuedAfter() const { return fQueuedAfter; }
	void		SetQueuedAfter(int64 cancels) { fQueuedAfter = cancels; }
	void		Finished(uint32 status, size_t)
				{
					fRequest->callbacks++;
					fRequest->status = status;
					fRequest->tooEarly = transfer_runs();
				}
private:
	Request*	fRequest;
	int64		fQueuedAfter = -1;
};


struct xhci_device;
#define XHCI_ENDPOINT_RING_SIZE (XHCI_MAX_TRANSFERS * 2)
#include "structs.inc"

struct xhci_device {
	uint8			slot;
	area_id			trb_area;
	addr_t			trb_addr;
	area_id			input_ctx_area;
	addr_t			input_ctx_addr;
	area_id			device_ctx_area;
	addr_t			device_ctx_addr;
	DoublyLinkedList<xhci_td> kept_tds;
	struct xhci_device_ctx* device_ctx;
	xhci_endpoint	endpoints[XHCI_MAX_ENDPOINTS - 1];
};


/*!	What the functions of the driver need of its class. */
class XHCI {
public:
	status_t	CancelQueuedTransfers(Pipe* pipe, bool force);
	status_t	GetPortStatus(uint8 index, usb_port_status* status);
	status_t	SetPortFeature(uint8 index, uint16 feature);
	status_t	ClearPortFeature(uint8 index, uint16 feature);
	void		_RebuildRingLocked(xhci_endpoint* endpoint,
					DoublyLinkedList<xhci_td>& unused);
	bool		_IsRingUnknown(xhci_endpoint* endpoint);
	void		_RingIfAllowed(xhci_endpoint* endpoint);
	void		_ReleaseDoorbell(xhci_endpoint* endpoint, bool ring);
	status_t	_RestartRing(xhci_endpoint* endpoint,
					MutexLocker& endpointLocker,
					DoublyLinkedList<xhci_td>& tdList,
					xhci_tries& tries);
	status_t	_StopForRestart(xhci_endpoint* endpoint,
					xhci_tries& tries);
	xhci_tries	_Tries(xhci_endpoint* endpoint, bool patient);
	bool		_IsLastTry(xhci_endpoint* endpoint, xhci_tries& tries,
					int32 i);
	void		_PauseTries(xhci_endpoint* endpoint);
	void		_RepairEndpoint(xhci_endpoint* endpoint);
	int32		_TakeTransfers(xhci_endpoint* endpoint, Transfer** transfers);
	void		_EndTransfers(Transfer** transfers, int32 count,
					status_t status, bool force = false);
	void		_WaitForFinished(Pipe* pipe);
	void		_FreeDescriptors(DoublyLinkedList<xhci_td>& tdList,
					bool force = false);
	status_t	_WaitForCommand(bigtime_t timeout);
	bool		_FindCommandEvent(uint32* result);
	void		_SkipOldEvents();
	void		_KeepDescriptors(DoublyLinkedList<xhci_td>& tdList);
	void		CleanupDevice(xhci_device* device);
	status_t	DisableSlot(uint8 slot);
	status_t	_AbortCommand();
	status_t	_DoEndpointCommand(xhci_trb* trb);
	void		_StopForGood(const char* reason);
	bool		_HasCallersMemory(xhci_endpoint* endpoint);
	bool		_StopIfInUse(xhci_endpoint* endpoint);
	void		_RecoverHaltedEndpoint(xhci_endpoint* endpoint, xhci_td* td);
	void		RecoverHaltedEndpoint(xhci_endpoint* endpoint);
	uint8		_GetEndpointState(xhci_endpoint* endpoint);
	void		ProcessEvents();
	void		HandleCmdComplete(xhci_trb* trb);
	void		QueueCommand(xhci_trb* trb, bool wait);
	status_t	DoCommand(xhci_trb* trb);
	void		Ring(uint8 slot, uint8 endpoint);
	status_t	Noop();
	status_t	SetAddress(uint64 inputContext, bool bsr, uint8 slot);
	status_t	ResetEndpoint(bool preserve, xhci_endpoint* endpoint);
	status_t	StopEndpoint(bool suspend, xhci_endpoint* endpoint);
	status_t	SetTRDequeue(uint64 dequeue, uint16 stream, uint8 endpoint,
					uint8 slot);
	status_t	_LinkDescriptorForPipe(xhci_td* descriptor,
					xhci_endpoint* endpoint);
	status_t	_LinkDescriptorLocked(xhci_td* descriptor,
					xhci_endpoint* endpoint);
	void		_WriteRingEntries(xhci_td* td, xhci_endpoint* endpoint);
	status_t	_UnlinkDescriptorForPipe(xhci_td* descriptor,
					xhci_endpoint* endpoint);
	status_t	WaitOpBits(uint32 reg, uint32 mask, uint32 expected,
					bigtime_t timeout = 250000);

	// not those of the driver
	bool		Lock() { return mutex_lock(&fLock) == B_OK; }
	void		Unlock() { mutex_unlock(&fLock); }
	void		WriteOpReg(uint32 reg, uint32 value);
	uint32		ReadOpReg(uint32 reg);
	void		WriteRunReg32(uint32, uint32) {}
	void		WriteDoorReg32(uint32 reg, uint32 value);
	uint32		ReadDoorReg32(uint32) { return 0; }
	uint32		_ReadContext(uint32* p) { return *p; }
	uint64		_ReadContext(uint64* p) { return *p; }
	void		FreeDescriptor(xhci_td* td)
					{ delete[] td->trbs; delete td; freed++; }
	void		_FreeDMAArea(area_id, phys_addr_t) { freed++; }
	void		HandleTransferComplete(xhci_trb*) {}

	xhci_device	fDevices[2] = {};
	mutex		fLock = {};
	uint8		fSlotCount = 1;
	uint8		fPortCount = 2;
	usb_speed	fPortSpeeds[XHCI_MAX_PORTS] = {};
	bool		fPortLost[XHCI_MAX_PORTS] = {};
	bool		fStuckWarmResetChange[XHCI_MAX_PORTS] = {};
	bool		fAsleep = false;
	volatile bool fDead = false;
	xhci_erst_element* fErst;
	xhci_trb*	fEventRing;
	xhci_trb*	fCmdRing;
	uint64		fCmdAddr = 0;
	uint32		fCmdResult[2] = {};
	sem_id		fCmdCompSem = 0;
	sem_id		fEventSem = 1;
	mutex		fEventLock = {};
	uint16		fEventIdx = 0;
	uint16		fCmdIdx = 0;
	uint8		fEventCcs = 1;
	uint8		fCmdCcs = 1;
	int32		fEventPosition = 1 << 16;
	uint16		fCmdEventIdx = 0;
	uint8		fCmdEventCcs = 1;
	bigtime_t	fCommandTime = 0;
	struct { uint64 baseAddress[256]; }* fDcba;
	mutex		fFinishedLock = {};
	DoublyLinkedList<xhci_td> fFinishedList;
	thread_id	fFinishThread = 2;
	Pipe*		fFinishingPipe = NULL;
	int64		fTakenCount = 0;
	int64		fDoneCount = 0;
	bool		fStopThreads = false;
	int			freed = 0;
	pci_info*	fPCIInfo;
	pci_device_module_info* fPci;
	pci_device*	fDevice = NULL;
	Stack*		fStack;
};


// #pragma mark - the controller


static const bigtime_t kNever = INT64_MAX / 4;
static const bigtime_t kSecond = 1000000;
static const uint64 kRingsSize
	= (XHCI_MAX_EVENTS + XHCI_MAX_COMMANDS) * sizeof(xhci_trb);


struct Controller {
	// what the test chooses
	std::map<int, bigtime_t> delays;
		// by type of command, kNever for no answer
	bigtime_t	abortDelay = 100;
	bigtime_t	haltDelay = 100;
	bool		interrupts = true;
	bool		eventThreadStuck = false;
	bigtime_t	stuckUntil = kNever;
	bool		gone = false;
		// every register is all ones
	bigtime_t	between = 0;
		// how long a thread is away at a barrier
	int			disableResult = COMP_SUCCESS;
	std::function<int(int type, int result)> refuse;
		// may give another result to a command for the endpoint, before that
		// does something
	bigtime_t	actAt = kNever;
	std::function<void()> act;

	XHCI		driver;
	Stack		stack;
	pci_info	info = {};
	pci_device_module_info pci = {};
	std::remove_pointer<decltype(XHCI::fDcba)>::type dcba = {};
	xhci_erst_element erst = {};
	xhci_trb*	rings;
	xhci_device_ctx context = {};
	xhci_device& testDevice = driver.fDevices[1];
	uint16		pciCommand = PCI_command_master | PCI_command_memory;

	uint32		command = CMD_RUN;
	uint32		crcrLow = 0;
	bigtime_t	haltAt = kNever;
	bool		halted = false;

	xhci_trb*	next;
	uint8		cycle = 1;
	bool		running = false;
	xhci_trb*	current = NULL;
	bigtime_t	answerAt = kNever;
	bigtime_t	abortedAt = kNever;
	bool		stopping = false;
	std::vector<int> executed;

	int			eventIndex = 0;
	uint8		eventCycle = 1;
	int			sems[2] = {};

	Pipe		pipe;
	xhci_trb	ring[XHCI_ENDPOINT_RING_SIZE] = {};

	Controller();
	~Controller() { free(rings); }

	bool		UsesMemory() const
					{ return !halted && !gone
						&& (pciCommand & PCI_command_master) != 0; }
	bool		TransferRuns()
					{ return UsesMemory() && EndpointState()
						== ENDPOINT_STATE_RUNNING; }
	uint32&		Endpoint() { return context.endpoints[0].dwendpoint0; }
	uint32		EndpointState() { return Endpoint() & 7; }

	void		Event(int code, xhci_trb* about);
	void		Fetch();
	void		Answer();
	void		Step();
	void		RunUntil(bigtime_t time);
	status_t	Queue(Request& request, bool callersMemory = true);
	int			EndpointCommand(int type);
};


static Controller* sIt;
static bool transfer_runs() { return sIt->TransferRuns(); }


Controller::Controller()
{
	sIt = this;
	sNow = 0;
	sLog = "";
	rings = (xhci_trb*)aligned_alloc(64, (kRingsSize + 63) / 64 * 64);
	memset(rings, 0, kRingsSize);
	erst.rs_addr = (addr_t)rings;
	driver.fErst = &erst;
	driver.fEventRing = rings;
	driver.fCmdRing = next = rings + XHCI_MAX_EVENTS;
	driver.fCmdRing[XHCI_MAX_COMMANDS - 1].address = (addr_t)driver.fCmdRing;
	driver.fPCIInfo = &info;
	driver.fDcba = &dcba;
	driver.fStack = &stack;
	pci.read_pci_config = [](pci_device*, uint16, uint8) -> uint32
		{ return sIt->gone ? 0xffff : sIt->pciCommand; };
	pci.write_pci_config = [](pci_device*, uint16, uint8, uint32 value)
		{ sIt->pciCommand = value; };
	driver.fPci = &pci;

	xhci_device& device = testDevice;
	device = xhci_device();
	device.slot = 1;
	device.device_ctx = &context;
	xhci_endpoint* endpoint = &device.endpoints[0];
	endpoint->device = &device;
	endpoint->trbs = ring;
	endpoint->trb_addr = (addr_t)ring;
	pipe.fCookie = endpoint;
	Endpoint() = ENDPOINT_STATE_STOPPED;
}


void
Controller::Event(int code, xhci_trb* about)
{
	if (!UsesMemory())
		return;
	xhci_trb& event = rings[eventIndex];
	event.address = (addr_t)about;
	event.status = (uint32)code << 24;
	event.flags = TRB_3_TYPE(TRB_TYPE_COMMAND_COMPLETION) | eventCycle;
	if (++eventIndex == XHCI_MAX_EVENTS) {
		eventIndex = 0;
		eventCycle ^= 1;
	}
	if (interrupts)
		sems[1]++;
}


/*!	Starts with the next command, if there is one. */
void
Controller::Fetch()
{
	if (!running || current != NULL || halted || gone)
		return;
	while (TRB_3_TYPE_GET(next->flags) == TRB_TYPE_LINK
		&& (next->flags & 1) == cycle) {
		if ((next->flags & TRB_3_TC_BIT) != 0)
			cycle ^= 1;
		next = (xhci_trb*)next->address;
	}
	if ((next->flags & 1) != cycle)
		return;

	current = next++;
	const int type = TRB_3_TYPE_GET(current->flags);
	executed.push_back(type);
	const bigtime_t delay = delays.count(type) != 0 ? delays[type] : 10;
	answerAt = delay == kNever ? kNever : sNow + delay;
}


/*!	What the specification says about the state of an endpoint and the commands
	for it (XHCI 1.2, 4.6.8 to 4.6.10 and 4.8.3).
*/
int
Controller::EndpointCommand(int type)
{
	const uint32 state = EndpointState();
	uint32 next = ENDPOINT_STATE_STOPPED;
	bool allowed;
	if (type == TRB_TYPE_STOP_ENDPOINT)
		allowed = state == ENDPOINT_STATE_RUNNING;
	else if (type == TRB_TYPE_RESET_ENDPOINT)
		allowed = state == ENDPOINT_STATE_HALTED;
	else if (type == TRB_TYPE_SET_TR_DEQUEUE) {
		allowed = state == ENDPOINT_STATE_STOPPED
			|| state == ENDPOINT_STATE_ERROR;
	} else
		return COMP_SUCCESS;

	int result = allowed ? COMP_SUCCESS : COMP_CONTEXT_STATE;
	if (refuse)
		result = refuse(type, result);
	if (result == COMP_SUCCESS)
		Endpoint() = next;
	return result;
}


void
Controller::Answer()
{
	const int type = TRB_3_TYPE_GET(current->flags);
	Event(type == TRB_TYPE_DISABLE_SLOT ? disableResult : EndpointCommand(type),
		current);
	current = NULL;
	answerAt = kNever;
}


/*!	What happens at this moment, and then the event thread. */
void
Controller::Step()
{
	if (sNow >= haltAt) {
		halted = true;
		haltAt = kNever;
		running = false;
		current = NULL;
		answerAt = abortedAt = kNever;
	}
	if (sNow >= abortedAt) {
		if (current != NULL)
			Event(COMP_COMMAND_ABORTED, current);
		current = NULL;
		answerAt = abortedAt = kNever;
		Event(COMP_COMMAND_RING_STOPPED, next);
		running = false;
	}
	if (sNow >= answerAt)
		Answer();
	Fetch();
	if (sNow >= actAt) {
		actAt = kNever;
		act();
	}
	if (sNow >= stuckUntil) {
		eventThreadStuck = false;
		stuckUntil = kNever;
		sems[1]++;
	}
	while (sems[1] > 0 && !eventThreadStuck) {
		sems[1] = 0;
		driver.ProcessEvents();
	}
}


void
Controller::RunUntil(bigtime_t time)
{
	Step();
	while (sNow < time) {
		sNow = std::min({ time, haltAt, answerAt, abortedAt, stuckUntil,
			actAt });
		Step();
		if (sems[0] > 0)
			return;
	}
}


uint32
XHCI::ReadOpReg(uint32 reg)
{
	if (sIt->gone)
		return 0xffffffff;
	switch (reg) {
		case XHCI_CMD:
			return sIt->command;
		case XHCI_STS:
			return sIt->halted ? STS_HCH : 0;
		case XHCI_CRCR_LO:
			return sIt->running ? CRCR_CRR : 0;
	}
	// a port with a device
	return PS_CCS | PS_PED | PS_PP;
}


void
XHCI::WriteOpReg(uint32 reg, uint32 value)
{
	Controller& it = *sIt;
	if (reg == XHCI_CMD) {
		it.command = value;
		if ((value & CMD_RUN) == 0 && !it.halted && it.haltDelay != kNever)
			it.haltAt = sNow + it.haltDelay;
	} else if (reg == XHCI_CRCR_LO) {
		it.crcrLow = value;
	} else if (reg == XHCI_CRCR_HI) {
		if (it.running) {
			// (the address does not count now)
			if ((it.crcrLow & CRCR_CA) != 0 && it.abortDelay != kNever)
				it.abortedAt = sNow + it.abortDelay;
		} else {
			// 64 byte steps, as the lower bits mean something else
			it.next = (xhci_trb*)(((uint64)value << 32)
				| (it.crcrLow & ~(uint32)0x3f));
			it.cycle = it.crcrLow & CRCR_RCS;
		}
	}
}


void
XHCI::WriteDoorReg32(uint32 reg, uint32)
{
	if (reg == XHCI_DOORBELL(0)) {
		sIt->running = !sIt->halted;
		return;
	}
	if (!sIt->halted)
		sIt->Endpoint() = ENDPOINT_STATE_RUNNING;
}


static void
other_threads()
{
	static bool sInside;
	if (sInside || sIt->between == 0)
		return;
	sInside = true;
	const bigtime_t end = sNow + sIt->between;
	while (sNow < end) {
		const int answers = sIt->sems[0];
		sIt->sems[0] = 0;
			// (so that it does not stop for one)
		sIt->RunUntil(end);
		sIt->sems[0] += answers;
	}
	sInside = false;
}


// #pragma mark - kernel


static bigtime_t sStandStill;
	// once, this time passes and the controller gets none of it
static bigtime_t sAway;
	// once, a short wait takes this long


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


void mutex_unlock(mutex* lock) { lock->count = 0; }


status_t
acquire_sem_etc(sem_id id, int32 count, uint32, bigtime_t timeout)
{
	Controller& it = *sIt;
	if (it.sems[id] < count && timeout > 0) {
		if (sStandStill != 0) {
			// the controller goes on where it was
			sNow += sStandStill;
			for (bigtime_t* time : { &it.answerAt, &it.haltAt, &it.abortedAt })
				if (*time != kNever)
					*time += sStandStill;
			sStandStill = 0;
			return B_TIMED_OUT;
		}
		it.RunUntil(sNow + timeout);
	}
	if (it.sems[id] < count)
		return B_TIMED_OUT;
	it.sems[id] -= count;
	return B_OK;
}


status_t
acquire_sem(sem_id id)
{
	return acquire_sem_etc(id, 1, 0, kSecond);
}


status_t
release_sem_etc(sem_id id, int32 count, uint32)
{
	sIt->sems[id] += count;
	return B_OK;
}


status_t release_sem(sem_id id) { return release_sem_etc(id, 1, 0); }


status_t
get_sem_count(sem_id id, int32* count)
{
	*count = sIt->sems[id];
	return B_OK;
}


void
snooze(bigtime_t time)
{
	const bigtime_t end = sNow + time + sAway;
	sAway = 0;
	while (sNow < end)
		sIt->RunUntil(end);
}


static thread_id find_thread(const char*) { return 1; }


#include "constants.inc"
#include "functions.inc"


// #pragma mark - tests


static int sFailures;


static void
check(bool ok, const char* what)
{
	printf("%s: %s\n", ok ? "ok" : "FAIL", what);
	if (!ok) {
		printf("    (%.3f s) %s\n", sNow / 1e6, sLog.c_str());
		sFailures++;
	}
}


static generic_io_vec sVecs;


/*!	One transfer, with the memory of the caller or with a buffer of the driver. */
status_t
Controller::Queue(Request& request, bool callersMemory)
{
	xhci_td* td = new xhci_td();
	td->trbs = new xhci_trb[2]();
	td->trb_addr = (addr_t)td->trbs;
	td->trb_count = 2;
	td->trb_used = 1;
	td->transfer = new Transfer(&request);
	if (callersMemory)
		td->dma_vecs = &sVecs;
	status_t status = driver._LinkDescriptorForPipe(td,
		(xhci_endpoint*)pipe.fCookie);
	if (status != B_OK) {
		delete td->transfer;
		driver.FreeDescriptor(td);
	}
	return status;
}


static bool
logged(const char* text)
{
	return sLog.find(text) != std::string::npos;
}


/*!	A cancel with a controller that needs \a delay for a command of \a type. */
static bool
cancel(Controller& it, int type, bigtime_t delay)
{
	it.delays[type] = delay;
	Request request;
	if (it.Queue(request) != B_OK || !it.TransferRuns())
		return false;
	it.driver.CancelQueuedTransfers(&it.pipe, false);
	return request.callbacks == 1 && request.status == B_CANCELED
		&& !request.tooEarly;
}


typedef std::function<int(int type, int result)> refusal;


/*!	A cancel while the controller answers in another way than it should, or while
	something else happens. Whether the controller was stopped has to be \a stop.
*/
static void
refused(const char* what, bool stop, refusal refuse, bool callersMemory = true,
	std::function<void(Controller&)> prepare = nullptr)
{
	Controller it;
	Request request;
	bool ok = it.Queue(request, callersMemory) == B_OK && it.TransferRuns();
	it.refuse = refuse;
	if (prepare)
		prepare(it);
	it.driver.CancelQueuedTransfers(&it.pipe, false);
	ok = ok && request.callbacks == 1 && request.status == B_CANCELED
		&& it.driver.fDead == stop && it.UsesMemory() == !stop
		&& (!callersMemory || !request.tooEarly)
		&& it.driver.fLock.count == 0 && sNow < 3 * kSecond
		&& logged("controller stopped") == stop;
	check(ok, what);
	while (xhci_td* td = it.testDevice.endpoints[0].td_list.RemoveHead())
		it.driver.FreeDescriptor(td);
}


/*!	The controller does not stop an endpoint, or refuses its new start. */
static void
test_refusals()
{
	const int kStop = TRB_TYPE_STOP_ENDPOINT, kStart = TRB_TYPE_SET_TR_DEQUEUE,
		kReset = TRB_TYPE_RESET_ENDPOINT;
	static int sCount;
	const auto set = [](uint32 state) { sIt->Endpoint() = state; };

	printf("-- it may go on\n");
	refused("the endpoint stops by itself just before the stop", false,
		[=](int type, int result) {
			if (type != kStop)
				return result;
			set(ENDPOINT_STATE_STOPPED);
			return COMP_CONTEXT_STATE;
		});
	refused("it halts just before the stop", false,
		[=](int type, int result) {
			if (type != kStop)
				return result;
			set(ENDPOINT_STATE_HALTED);
			return COMP_CONTEXT_STATE;
		});
	refused("it gets an error just before the stop", false,
		[=](int type, int result) {
			if (type != kStop)
				return result;
			set(ENDPOINT_STATE_ERROR);
			return COMP_CONTEXT_STATE;
		});
	refused("it is disabled just before the stop", false,
		[=](int type, int result) {
			if (type == kStop)
				set(ENDPOINT_STATE_DISABLED);
			return COMP_CONTEXT_STATE;
		});
	refused("it is halted already", false, nullptr, true,
		[=](Controller&) { set(ENDPOINT_STATE_HALTED); });
	refused("it has an error already", false, nullptr, true,
		[=](Controller&) { set(ENDPOINT_STATE_ERROR); });

	sCount = 0;
	refused("it runs again before the new start, three times", false,
		[=](int type, int result) {
			if (type != kStart || sCount++ >= 3)
				return result;
			set(ENDPOINT_STATE_RUNNING);
			return COMP_CONTEXT_STATE;
		});
	sCount = 0;
	refused("it halts before the new start", false,
		[=](int type, int result) {
			if (type != kStart || sCount++ > 0)
				return result;
			set(ENDPOINT_STATE_HALTED);
			return COMP_CONTEXT_STATE;
		});
	refused("it says that it is stopped, and starts 5 ms later", false,
		[=](int type, int result) {
			return type == kStart && sNow < 5000 ? COMP_CONTEXT_STATE : result;
		}, true, [=](Controller& it) {
			set(ENDPOINT_STATE_STOPPED);
			it.actAt = 5000;
			it.act = [=] { set(ENDPOINT_STATE_RUNNING); };
		});
	refused("it refuses to stop for 80 ms", false,
		[=](int type, int result) {
			return type == kStop && sNow < 80000 ? COMP_CONTEXT_STATE : result;
		});
	refused("it refuses the new start for 80 ms", false,
		[=](int type, int result) {
			return type == kStart && sNow < 80000 ? COMP_TRB : result;
		});

	for (int code : { COMP_SLOT_NOT_ENABLED, COMP_ENDPOINT_NOT_ENABLED }) {
		refused(code == COMP_SLOT_NOT_ENABLED ? "the slot is not enabled"
				: "the endpoint is not enabled", false,
			[=](int, int) {
				set(ENDPOINT_STATE_DISABLED);
				return code;
			});
		refused("the same, only at the new start", false,
			[=](int type, int result) {
				return type == kStart ? code : result;
			});
	}
	refused("the controller was reset for a sleep", false,
		[](int, int) { return COMP_CONTEXT_STATE; }, true,
		[=](Controller& it) {
			it.testDevice.endpoints[0].asleep = true;
			set(ENDPOINT_STATE_STOPPED);
		});
	refused("it is halted, and refuses the reset", false,
		[=](int type, int result) {
			if (type == kStop)
				set(ENDPOINT_STATE_HALTED);
			return COMP_CONTEXT_STATE;
		});
	refused("it refuses to stop, with a buffer of the driver", false,
		[](int, int) { return COMP_CONTEXT_STATE; }, false);
	check(logged("could not restart the ring") && logged("code 19, state 1")
			&& std::count(sLog.begin(), sLog.end(), '\n') == 1,
		"that is one line in the log");
	refused("it refuses the new start for good, and stays stopped", false,
		[=](int type, int result) {
			return type == kStart ? COMP_TRB : result;
		});
	check(logged("(completion code 5, state 3)"),
		"the code and the state are in the log");
	refused("the same after an error", false,
		[=](int type, int result) {
			return type == kStart ? COMP_TRB : result;
		}, true, [=](Controller&) { set(ENDPOINT_STATE_ERROR); });
	refused("it refuses the new start, with a buffer of the driver", false,
		[=](int type, int result) {
			return type == kStart ? COMP_TRB : result;
		}, false);

	for (int mode = 0; mode < 4; mode++) {
		// One refusal, by a controller that is slow. After that it is quick.
		const int slowType = mode < 2 ? kStop : kStart;
		static const char* const kWhat[] = {
			"one refusal to stop, after 2.1 s",
			"one refusal to stop, after 4.9 s",
			"one refusal of the new start, after 2.1 s",
			"one refusal of the new start, after 4.9 s"
		};
		Controller it;
		Request request;
		it.Queue(request);
		it.delays[slowType] = mode % 2 == 0 ? 2100000 : 4900000;
		sCount = 0;
		it.refuse = [=](int type, int result) {
			if (type != slowType || sCount++ > 0)
				return result;
			sIt->delays.clear();
			set(ENDPOINT_STATE_RUNNING);
			return COMP_CONTEXT_STATE;
		};
		it.driver.CancelQueuedTransfers(&it.pipe, false);
		check(sCount == 2 && !it.driver.fDead && request.callbacks == 1
				&& !request.tooEarly
				&& !it.testDevice.endpoints[0].needs_restart,
			kWhat[mode]);
	}
	{
		// Whenever the computer stands still, between any two reads.
		bool ok = true;
		for (int reads = 1; reads <= 10; reads++) {
			Controller it;
			Request request;
			it.Queue(request);
			sReadsUntilPause = reads;
			it.driver.CancelQueuedTransfers(&it.pipe, false);
			sReadsUntilPause = 0;
			ok = ok && !it.driver.fDead && request.callbacks == 1
				&& it.testDevice.endpoints[0].tries_time < kSecond;
		}
		check(ok, "a minute between two reads of the clock does not count");
	}

	printf("-- it has to be stopped\n");
	refused("it refuses to stop", true,
		[=](int type, int result) {
			return type == kStop ? COMP_CONTEXT_STATE : result;
		});
	check(logged("endpoint 0 of slot 1 does not stop (completion code 19, "
			"state 1)") && !logged("does not answer")
			&& !logged("unsuccessful command"),
		"one line has the code and the state");
	refused("it runs again before each new start", true,
		[=](int type, int result) {
			if (type != kStart)
				return result;
			set(ENDPOINT_STATE_RUNNING);
			return COMP_CONTEXT_STATE;
		});

	{
		// Every refusal takes almost as long as the controller may take.
		Controller it;
		Request request;
		it.Queue(request);
		it.delays[kStop] = it.delays[kStart] = 4900000;
		it.refuse = [](int, int) { return COMP_CONTEXT_STATE; };
		it.driver.CancelQueuedTransfers(&it.pipe, false);
		check(it.driver.fDead && request.callbacks == 1 && !request.tooEarly
				&& sNow < 20 * kSecond,
			"a refusal takes 4.9 s each time: it ends within 20 s");
	}
	{
		// The most that a cancel can take: it runs again before each new start.
		Controller it;
		Request request;
		it.Queue(request);
		it.delays[kStop] = it.delays[kStart] = 4900000;
		it.refuse = [=](int type, int result) {
			if (type != kStart)
				return result;
			set(ENDPOINT_STATE_RUNNING);
			return COMP_CONTEXT_STATE;
		};
		it.driver.CancelQueuedTransfers(&it.pipe, false);
		check(it.driver.fDead && request.callbacks == 1 && !request.tooEarly
				&& sNow > 19 * kSecond && sNow < 20 * kSecond,
			"the same when only the new start is refused");
	}
	{
		// 0.6 s for each refusal, without the limit that is 14 s.
		Controller it;
		Request request;
		it.Queue(request);
		it.delays[kStop] = it.delays[kStart] = 600000;
		it.refuse = [](int, int) { return COMP_CONTEXT_STATE; };
		it.driver.CancelQueuedTransfers(&it.pipe, false);
		check(it.driver.fDead && !request.tooEarly && sNow > 2 * kSecond
				&& sNow < 4 * kSecond,
			"a refusal takes 0.6 s each time: it ends after 2 to 4 s");
	}

	printf("-- after a refusal\n");
	{
		Controller it;
		Request first, second, third;
		xhci_endpoint& endpoint = it.testDevice.endpoints[0];
		it.Queue(first);
		it.refuse = [=](int type, int result) {
			return type == kStart ? COMP_TRB : result;
		};
		const auto silent = [&] {
			return it.EndpointState() == ENDPOINT_STATE_STOPPED
				&& !it.driver.fDead && endpoint.needs_restart
				&& endpoint.doorbell_holds == 0;
		};
		it.driver.CancelQueuedTransfers(&it.pipe, false);
		check(silent() && first.callbacks == 1, "it stays stopped");

		const bigtime_t before = sNow;
		const size_t commands = it.executed.size();
		check(it.Queue(second) != B_OK && silent(),
			"a new transfer does not start it");
		check(it.executed.size() - commands <= 3 && sNow - before < 5000,
			"that is refused without a long wait");
		endpoint.doorbell_holds++;
		it.driver._ReleaseDoorbell(&endpoint, true);
		check(silent(), "nor does a released doorbell");
		it.driver.CancelQueuedTransfers(&it.pipe, false);
		check(silent(), "nor another cancel");

		it.refuse = nullptr;
		check(it.Queue(third) == B_OK && it.TransferRuns()
				&& !endpoint.needs_restart && endpoint.td_list.Head()
					== endpoint.td_list.Tail(),
			"it works again when the controller accepts the start");
		it.driver.CancelQueuedTransfers(&it.pipe, false);
		check(third.callbacks == 1 && !it.driver.fDead, "and stops as usual");
	}
	for (int mode = 0; mode < 3; mode++) {
		// After a refusal the endpoint starts late all the same.
		Controller it;
		Request first, second;
		xhci_endpoint& endpoint = it.testDevice.endpoints[0];
		it.Queue(first, mode != 2);
		it.refuse = [=](int type, int result) {
			return type == kStart ? COMP_TRB : result;
		};
		it.driver.CancelQueuedTransfers(&it.pipe, false);
		set(ENDPOINT_STATE_RUNNING);
		const bigtime_t until = mode == 0 ? sNow + 50000 : kNever;
		it.refuse = [=](int type, int result) {
			return type == kStop && sNow < until ? COMP_CONTEXT_STATE : result;
		};
		const bigtime_t before = sNow;
		const status_t status = it.Queue(second);
		if (mode == 0) {
			check(status == B_OK && !it.driver.fDead && it.TransferRuns(),
				"it started late, and stops within 0.1 s: it goes on");
		} else if (mode == 1) {
			check(status != B_OK && it.driver.fDead,
				"it started late, and does not stop: the controller is stopped");
		} else {
			check(status != B_OK && !it.driver.fDead && sNow - before < 5000,
				"the same with a buffer of the driver: it goes on");
		}
		it.refuse = nullptr;
		it.driver.CancelQueuedTransfers(&it.pipe, false);
		while (xhci_td* td = endpoint.td_list.RemoveHead())
			it.driver.FreeDescriptor(td);
	}

	{
		// Two threads cancel. This one has the transfer, and the other one is
		// still busy with the controller.
		Controller it;
		Request request;
		it.Queue(request);
		xhci_endpoint& endpoint = it.testDevice.endpoints[0];
		endpoint.restarting = true;
		bigtime_t endedAt = 0;
		it.actAt = 50000;
		it.act = [&] {
			endedAt = request.callbacks == 0 ? sNow : 0;
			endpoint.restarting = false;
		};
		it.driver.CancelQueuedTransfers(&it.pipe, false);
		check(endedAt == 50000 && request.callbacks == 1 && !it.driver.fDead,
			"a transfer does not end while another thread restarts the ring");
	}

	// After an error of the first transfer, with a second one on the ring.
	for (int mode = 0; mode < 5; mode++) {
		Controller it;
		Request first, second;
		it.Queue(first);
		it.Queue(second, mode != 4);
		xhci_endpoint& endpoint = it.testDevice.endpoints[0];
		xhci_td* td = endpoint.td_list.Head();
		it.driver._UnlinkDescriptorForPipe(td, &endpoint);
		it.Endpoint() = ENDPOINT_STATE_HALTED;
		sCount = 0;
		it.refuse = [=](int type, int result) {
			if (type == kStart && (mode >= 2 || (mode == 1 && sCount++ < 2)))
				return COMP_TRB;
			return result;
		};
		it.driver._RecoverHaltedEndpoint(&endpoint, td);
		static const char* const kWhat[] = {
			"a halted endpoint goes on with the next transfer",
			"its new start is refused twice: the controller goes on",
			"its new start is refused: the controller goes on",
			"the same in the other way to recover",
			"it is refused with a buffer of the driver: it goes on"
		};
		if (mode == 3) {
			// (a fresh one, as mode 2 did it the first way)
			Controller other;
			Request third;
			other.Queue(third);
			other.Endpoint() = ENDPOINT_STATE_HALTED;
			other.refuse = it.refuse;
			other.driver.RecoverHaltedEndpoint(&other.testDevice.endpoints[0]);
			check(!other.driver.fDead && third.callbacks == 1
				&& !third.tooEarly && other.EndpointState()
					== ENDPOINT_STATE_STOPPED, kWhat[mode]);
			other.refuse = nullptr;
			other.driver.CancelQueuedTransfers(&other.pipe, false);
			sIt = &it;
		} else {
			check(!it.driver.fDead
					&& second.callbacks == (mode == 0 ? 0 : 1)
					&& (mode == 4 || mode == 0 || !second.tooEarly)
					&& (mode != 0 || it.TransferRuns()),
				kWhat[mode]);
		}
		it.refuse = nullptr;
		it.driver.CancelQueuedTransfers(&it.pipe, false);
		delete td->transfer;
		it.driver.FreeDescriptor(td);
	}
}


int
main()
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	test_refusals();
	printf("-- it does not answer\n");

	{
		Controller it;
		check(cancel(it, TRB_TYPE_STOP_ENDPOINT, 10) && !it.driver.fDead
				&& sLog.empty(),
			"a controller that works: a cancel says nothing");
	}
	{
		Controller it;
		check(cancel(it, TRB_TYPE_STOP_ENDPOINT, kNever)
				&& it.driver.fDead && it.halted
				&& (it.pciCommand & PCI_command_master) == 0,
			"silent at a stop: the transfer ends after the controller");
		check(sNow >= 5 * kSecond && sNow < 6 * kSecond,
			"that takes 5 seconds, not twice that");
		check(logged("does not answer any more")
				&& logged("All USB devices on it are gone")
				&& it.stack.explores == 1,
			"it says so, and the stack looks at the ports");

		usb_port_status first, second;
		it.driver.GetPortStatus(0, &first);
		it.driver.ClearPortFeature(0, C_PORT_CONNECTION);
		it.driver.GetPortStatus(0, &second);
		check(first.status == 0 && first.change == PORT_STATUS_CONNECTION
				&& second.status == 0 && second.change == 0,
			"a port is unplugged once, and stays empty");

		const bigtime_t before = sNow;
		Request request;
		check(it.Queue(request) == B_DEV_NOT_READY
				&& it.driver.Noop() == B_DEV_NOT_READY
				&& it.driver.StopEndpoint(false,
					(xhci_endpoint*)it.pipe.fCookie) == B_OK
				&& it.driver.SetPortFeature(0, PORT_RESET) != B_OK
				&& sNow == before,
			"after that nothing waits for the controller");
	}
	{
		Controller it;
		check(cancel(it, TRB_TYPE_SET_TR_DEQUEUE, kNever) && it.driver.fDead
				&& it.halted && sNow < 6 * kSecond,
			"silent at a new ring start: the same");
	}
	{
		Controller it;
		check(cancel(it, TRB_TYPE_STOP_ENDPOINT, 4900000) && !it.driver.fDead
				&& it.UsesMemory(),
			"an answer after 4.9 s is in time");
		Request request;
		it.delays.clear();
		check(it.Queue(request) == B_OK && it.TransferRuns(),
			"and the endpoint goes on");
		it.driver.CancelQueuedTransfers(&it.pipe, false);
	}
	{
		Controller it;
		check(cancel(it, TRB_TYPE_SET_TR_DEQUEUE, 4900000)
				&& !it.driver.fDead,
			"the same for a new ring start");
	}
	{
		// The answer comes while the controller halts.
		Controller it;
		it.haltDelay = 16000;
		const bool canceled = cancel(it, TRB_TYPE_STOP_ENDPOINT, 5000100);
		snooze(kSecond);
		check(canceled && it.driver.fDead && it.halted && it.sems[0] == 0,
			"an answer just after 5 s comes too late, and does no harm");
	}
	{
		Controller it;
		it.haltDelay = kNever;
		check(cancel(it, TRB_TYPE_STOP_ENDPOINT, kNever) && it.driver.fDead
				&& !it.halted && !it.UsesMemory(),
			"it does not halt either: it loses its access to memory");
	}
	{
		Controller it;
		Request request;
		it.Queue(request);
		it.gone = true;
		it.driver.CancelQueuedTransfers(&it.pipe, false);
		check(request.callbacks == 1 && !request.tooEarly && it.driver.fDead
				&& !logged("still has access"),
			"a controller that is gone (all ones)");
	}
	{
		Controller it;
		it.interrupts = false;
		check(cancel(it, TRB_TYPE_STOP_ENDPOINT, 2 * kSecond)
				&& !it.driver.fDead && sNow < 3 * kSecond,
			"an answer without an interrupt is seen");
	}
	{
		Controller it;
		it.eventThreadStuck = true;
		check(cancel(it, TRB_TYPE_STOP_ENDPOINT, 1000) && !it.driver.fDead
				&& sNow < kSecond,
			"an answer is seen when the event thread is stuck");
		it.eventThreadStuck = false;
		snooze(1000);
		check(it.sems[0] == 0 && it.driver.Noop() == B_OK,
			"and it is not used twice");
	}
	{
		Controller it;
		sStandStill = 60 * kSecond;
		check(cancel(it, TRB_TYPE_STOP_ENDPOINT, 100000) && !it.driver.fDead,
			"the computer stood still for a minute: not the controller's fault");
	}
	{
		// A device that never accepts its address. Each round leaves another
		// place on the command ring, all the way around several times.
		Controller it;
		it.delays[TRB_TYPE_ADDRESS_DEVICE] = kNever;
		bool ok = true;
		for (int i = 0; ok && i < 40; i++) {
			ok = it.driver.SetAddress(0, false, 1) == B_TIMED_OUT;
			for (int j = 0; ok && j < i % 7; j++)
				ok = it.driver.Noop() == B_OK;
			it.executed.clear();
			ok = ok && cancel(it, TRB_TYPE_STOP_ENDPOINT, 10)
				&& it.executed == std::vector<int>({ TRB_TYPE_STOP_ENDPOINT,
					TRB_TYPE_SET_TR_DEQUEUE });
		}
		check(ok && !it.driver.fDead,
			"a stuck command is taken back, and a stop works after it");
	}
	{
		// The answer to that one comes just as it is taken back.
		bool ok = true;
		for (bigtime_t late = 799000; ok && late < 801500; late += 50) {
			Controller it;
			for (int i = 0; ok && i < 20; i++) {
				it.delays[TRB_TYPE_ADDRESS_DEVICE] = late;
				it.abortDelay = 1000;
				it.driver.SetAddress(0, false, 1);
				it.executed.clear();
				ok = it.driver.Noop() == B_OK && it.executed
					== std::vector<int>({ TRB_TYPE_CMD_NOOP });
			}
			ok = ok && !it.driver.fDead;
		}
		check(ok, "its late answer is not taken for one to the next command");
	}
	{
		// It is done while the driver takes it back, and the controller goes on.
		// The next command must get its own answer.
		bool ok = true;
		for (bigtime_t late = 800000; ok && late < 800040; late++) {
			for (int before = 0; ok && before < 5; before++) {
				Controller it;
				for (int i = 0; i < before; i++)
					it.driver.Noop();
				it.delays[TRB_TYPE_ADDRESS_DEVICE] = late;
				it.delays[TRB_TYPE_DISABLE_SLOT] = 300;
				it.between = 5;
				it.driver.SetAddress(0, false, 1);
				ok = it.sems[0] == 0;
				it.between = 0;
				const bigtime_t start = sNow;
				ok = ok && it.driver.DisableSlot(1) == B_OK
					&& sNow - start >= 300 && !it.driver.fDead;
			}
		}
		check(ok, "nor is one to the commands that fill up the ring");
	}
	{
		// The event thread is stuck for more than a lap of the command ring, so
		// old answers to a command at the same place are still there.
		Controller it;
		it.eventThreadStuck = true;
		it.delays[TRB_TYPE_CMD_NOOP] = 60000;
		bool ok = true;
		for (int i = 0; ok && i < 40; i++) {
			const bigtime_t start = sNow;
			ok = it.driver.Noop() == B_OK && sNow - start >= 60000;
		}
		check(ok, "an old answer is not taken for a new one");
	}
	{
		// The same, and the thread goes on while the next command runs.
		bool ok = true;
		for (int before = 0; ok && before < 40; before++) {
			Controller it;
			it.eventThreadStuck = true;
			it.delays[TRB_TYPE_CMD_NOOP] = 100;
			for (int i = 0; ok && i < before; i++)
				ok = it.driver.Noop() == B_OK;
			it.delays[TRB_TYPE_CMD_NOOP] = 60000;
			it.stuckUntil = sNow + 10000;
			const bigtime_t start = sNow;
			ok = ok && it.driver.Noop() == B_OK && sNow - start == 60000
				&& !it.eventThreadStuck && sLog.empty();
		}
		check(ok, "nor when the event thread goes on");
	}
	for (int mode = 0; mode < 4; mode++) {
		// (0: done, 1: no answer, 2: refused, 3: there was no such slot)
		Controller it;
		xhci_device& device = it.testDevice;
		Request request;
		it.Queue(request);
		device.kept_tds.TakeFrom(&device.endpoints[0].td_list);
		device.trb_addr = device.input_ctx_addr = device.device_ctx_addr = 64;
		it.dcba.baseAddress[1] = 64;
		if (mode == 1)
			it.delays[TRB_TYPE_DISABLE_SLOT] = kNever;
		it.disableResult = mode == 2 ? COMP_TRB
			: mode == 3 ? COMP_SLOT_NOT_ENABLED : COMP_SUCCESS;
		const bool kept = mode == 1 || mode == 2;
		static xhci_td* sKept[4];
			// (so that it is no leak for the sanitizer)
		sKept[mode] = kept ? device.kept_tds.Head() : NULL;
		it.driver.CleanupDevice(&device);
		static const char* const kWhat[] = {
			"a slot is disabled: its memory is free",
			"a slot is not disabled in time: its memory is kept",
			"the controller refuses to disable a slot: the same",
			"a slot that was not enabled: its memory is free"
		};
		check(!it.driver.fDead && request.callbacks == 1 && device.slot == 0
				&& it.driver.freed == (kept ? 0 : 4)
				&& it.dcba.baseAddress[1] == (kept ? 64 : 0)
				&& logged("its memory is kept") == kept,
			kWhat[mode]);
	}
	{
		// This thread, or the computer, is away while a register changes.
		Controller it;
		it.haltDelay = 5000;
		it.driver.WriteOpReg(XHCI_CMD, 0);
		sAway = 60 * kSecond;
		check(it.driver.WaitOpBits(XHCI_STS, STS_HCH, STS_HCH) == B_OK,
			"a register that is right after a long pause is right");
		const bigtime_t start = sNow;
		check(it.driver.WaitOpBits(XHCI_STS, STS_HCH, 0) != B_OK
				&& sNow - start >= 250000 && sNow - start < 300000,
			"one that stays wrong is given up in time");
	}
	{
		Controller it;
		it.abortDelay = 4900000;
		it.delays[TRB_TYPE_ADDRESS_DEVICE] = kNever;
		check(it.driver.SetAddress(0, false, 1) == B_TIMED_OUT
				&& !it.driver.fDead && it.driver.Noop() == B_OK,
			"taking it back after 4.9 s is in time");
	}
	{
		Controller it;
		it.abortDelay = kNever;
		it.delays[TRB_TYPE_ADDRESS_DEVICE] = kNever;
		Request request;
		it.Queue(request);
		it.driver.SetAddress(0, false, 1);
		const bool dead = it.driver.fDead && it.halted;
		it.driver.CancelQueuedTransfers(&it.pipe, false);
		check(dead && request.callbacks == 1 && !request.tooEarly
				&& sNow < 7 * kSecond,
			"silent when it is taken back: the controller is stopped");
	}

	return sFailures == 0 ? 0 : 1;
}
