/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Large transfers on XHCI (#6220): nothing may come in between two fragments.
 * The functions that queue, finish and cancel a transfer are those of the
 * driver (functions.inc). The ring and the commands are not: here the
 * controller finishes the first transfer of the list when the test says so. It
 * is one thread: what two CPUs do at the same time is not tested.
 */


#include "xhci_host.h"


static bigtime_t sTime;
static inline bigtime_t system_time() { return sTime; }
static const bigtime_t kControllerTimeout = 5000000;
void snooze(bigtime_t time);
thread_id find_thread(const char* name);


class Pipe {
public:
	enum pipeDirection { In, Out, Default };

	uint32		Type() const { return USB_OBJECT_BULK_PIPE; }
	int8		EndpointAddress() const { return 1; }
	pipeDirection Direction() const { return Out; }
	void*		ControllerCookie() const { return fCookie; }

	void*		fCookie = NULL;
};


static int sTransfers;


class Transfer {
public:
	static const size_t kFragment = 96 * 4096;

				Transfer(Pipe* pipe, size_t length, usb_callback_func callback,
						void* cookie)
					: fPipe(pipe), fLength(length),
						fFragmented(length > kFragment), fCallback(callback),
						fCookie(cookie) { sTransfers++; }
				~Transfer() { sTransfers--; }
	Pipe*		TransferPipe() const { return fPipe; }
	usb_isochronous_data* IsochronousData() const { return NULL; }
	generic_io_vec* Vector() { return NULL; }
	size_t		VectorCount() const { return 1; }
	bool		IsPhysical() const { return false; }
	bool		IsFragmented() const { return fFragmented; }
	size_t		FragmentLength() const { return min_c(fLength, kFragment); }
	void		AdvanceByFragment(size_t length)
					{ fLength -= FragmentLength(); fActualLength += length; }
	status_t	PrepareKernelAccess() { return B_OK; }
	int64		QueuedAfter() const { return fQueuedAfter; }
	void		SetQueuedAfter(int64 cancels) { fQueuedAfter = cancels; }
	void		Finished(uint32 status, size_t length)
					{ fCallback(fCookie, status, NULL,
						fActualLength + length); }

private:
	Pipe*		fPipe;
	size_t		fLength;
	bool		fFragmented;
	size_t		fActualLength = 0;
	int64		fQueuedAfter = -1;
	usb_callback_func fCallback;
	void*		fCookie;
};


struct xhci_device;
#define XHCI_ENDPOINT_RING_SIZE (XHCI_MAX_TRANSFERS * 2)
#include "structs.inc"

struct xhci_device {
	uint8			slot;
	struct xhci_device_ctx* device_ctx;
	xhci_endpoint	endpoints[XHCI_MAX_ENDPOINTS - 1];
};


/*!	What the functions of the driver need of its class. */
class XHCI {
public:
	XHCI()
	{
		mutex_init(&fFinishedLock, "finished");
		fFinishTransfersSem = 1;
	}

	status_t	SubmitTransfer(Transfer* transfer);
	status_t	CancelQueuedTransfers(Pipe* pipe, bool force);
	void		HandleTransferComplete(xhci_trb* trb);
	void		FinishTransfers();
	int32		_TakeTransfers(xhci_endpoint* endpoint, Transfer** transfers);
	void		_EndTransfers(Transfer** transfers, int32 count,
					status_t status, bool force = false);
	void		_WaitForFinished(Pipe* pipe);
	void		_FreeDescriptors(DoublyLinkedList<xhci_td>& tdList,
					bool force = false);
	status_t	_LinkDescriptorForPipe(xhci_td* descriptor,
					xhci_endpoint* endpoint);
	status_t	_LinkDescriptorLocked(xhci_td* descriptor,
					xhci_endpoint* endpoint);
	status_t	_UnlinkDescriptorForPipe(xhci_td* descriptor,
					xhci_endpoint* endpoint);

	// not those of the driver
	void		_RepairEndpoint(xhci_endpoint*) {}
	void		_RingIfAllowed(xhci_endpoint*) {}
	void		_ReleaseDoorbell(xhci_endpoint* endpoint, bool)
					{ endpoint->doorbell_holds--; }
	void		_WriteRingEntries(xhci_td* td, xhci_endpoint*)
					{ td->on_ring = true; }
	void		_ClearRingEntries(xhci_endpoint*, uint8, uint8) {}
	xhci_tries	_Tries(xhci_endpoint*, bool) { return xhci_tries(); }
	status_t	_StopForRestart(xhci_endpoint*, xhci_tries&)
					{ return B_OK; }
	status_t	_RestartRing(xhci_endpoint* endpoint, MutexLocker&,
					DoublyLinkedList<xhci_td>& tdList, xhci_tries&)
				{
					while (xhci_td* td = endpoint->td_list.Head()) {
						_UnlinkDescriptorForPipe(td, endpoint);
						tdList.Add(td);
					}
					return B_OK;
				}
	uint32		_ReadContext(uint32*) { return 0; }
	uint64		_ReadContext(uint64*) { return 0; }
	void		FreeDescriptor(xhci_td* td) { delete[] td->trbs; delete td; }
	size_t		ReadDescriptor(xhci_td*, generic_io_vec*, size_t, bool, size_t)
					{ return 0; }
	void		RecoverHaltedEndpoint(xhci_endpoint*) {}
	void		_RecoverHaltedEndpoint(xhci_endpoint*, xhci_td*) {}

	uint8		fSlotCount = 1;
	xhci_device	fDevices[2] = {};
	mutex		fFinishedLock;
	DoublyLinkedList<xhci_td> fFinishedList;
	sem_id		fFinishTransfersSem;
	thread_id	fFinishThread = 2;
	Pipe*		fFinishingPipe = NULL;
	int64		fTakenCount = 0;
	int64		fDoneCount = 0;
	bool		fStopThreads = false;
	bool		fDead = false;
	bigtime_t	fLastTransferErrorLog = 0;
	uint32		fSuppressedTransferErrors = 0;
	uint8		fLastTransferErrorCode = 0;
};


#include "functions.inc"


// #pragma mark - kernel


static XHCI sController;
static int32 sSem;


void mutex_init(mutex* lock, const char*) { lock->count = 0; }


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
acquire_sem(sem_id)
{
	if (sSem > 0) {
		sSem--;
		return B_OK;
	}
	// nothing left to do: leave the thread function
	sController.fStopThreads = true;
	return B_ERROR;
}


status_t
acquire_sem_etc(sem_id, int32 count, uint32, bigtime_t)
{
	sSem -= count;
	return B_OK;
}


status_t
release_sem_etc(sem_id, int32 count, uint32)
{
	sSem += count;
	return B_OK;
}


status_t get_sem_count(sem_id, int32* count) { *count = sSem; return B_OK; }


// #pragma mark - tests


struct Request {
	int			callbacks = 0;
	status_t	status = 0;
	size_t		length = 0;
};


static const size_t kLarge = 1000 * 1000;
	// three fragments
static Pipe sPipe;
static xhci_endpoint* sEndpoint;
static int sFailures;
static bool sInFinisher;
static bool sFinisherIsStuck;
static int sSnoozes;
// runs once, when the next fragment is about to be queued: another thread
static void (*sHook)();
static Request sSmall;
static status_t sSmallStatus;


/*!	As SubmitNormalRequest(), with one TRB and without buffers. */
status_t
XHCI::SubmitTransfer(Transfer* transfer)
{
	void (*hook)() = sHook;
	if (transfer->QueuedAfter() >= 0 && hook != NULL) {
		sHook = NULL;
		hook();
	}

	xhci_td* td = new xhci_td();
	td->trbs = new xhci_trb[2]();
	td->trb_addr = (addr_t)td->trbs;
	td->trb_count = 1;
	td->trb_used = 1;
	td->trbs[0].status = TRB_2_BYTES(transfer->FragmentLength());
	td->trbs[0].flags = TRB_3_TYPE(TRB_TYPE_NORMAL);
	td->transfer = transfer;
	status_t status = _LinkDescriptorForPipe(td, sEndpoint);
	if (status != B_OK)
		FreeDescriptor(td);
	return status;
}


static void
transfer_done(void* cookie, status_t status, void*, size_t length)
{
	Request* request = (Request*)cookie;
	request->callbacks++;
	request->status = status;
	request->length = length;
}


static status_t
submit(size_t length, Request& request,
	usb_callback_func callback = transfer_done)
{
	Transfer* transfer = new Transfer(&sPipe, length, callback, &request);
	status_t status = sController.SubmitTransfer(transfer);
	if (status != B_OK)
		delete transfer;
	return status;
}


/*!	The controller is done with the first transfer of the list. */
static void
complete(uint8 code = COMP_SUCCESS, uint32 left = 0)
{
	xhci_td* td = sEndpoint->td_list.Head();
	if (td == NULL)
		return;
	xhci_trb event = {};
	event.address = td->trb_addr;
	event.status = ((uint32)code << 24) | TRB_2_REM(left);
		// the completion code is the highest byte
	event.flags = TRB_3_SLOT(1) | TRB_3_ENDPOINT(1);
	sController.HandleTransferComplete(&event);
}


static void
finish()
{
	sController.fStopThreads = false;
	sInFinisher = true;
	sController.FinishTransfers();
	sInFinisher = false;
	sController.fStopThreads = false;
}


thread_id find_thread(const char*) { return sInFinisher ? 2 : 1; }


/*!	Who sleeps lets the finish thread work. */
void
snooze(bigtime_t time)
{
	sTime += time;
	sSnoozes++;
	if (sInFinisher) {
		printf("FAIL: the finish thread waits for itself\n");
		exit(1);
	}
	if (!sFinisherIsStuck)
		finish();
}


static void
run_all()
{
	for (int i = 0; i < 6; i++) {
		complete();
		finish();
	}
}


static void
check(bool ok, const char* what)
{
	printf("%s: %s\n", ok ? "ok" : "FAIL", what);
	if (!ok)
		sFailures++;
}


static void
submit_small()
{
	sSmallStatus = submit(64, sSmall);
}


static void
submit_small_when_done(void* cookie, status_t status, void* data, size_t length)
{
	transfer_done(cookie, status, data, length);
	submit_small();
}


static void
cancel_when_done(void* cookie, status_t status, void* data, size_t length)
{
	transfer_done(cookie, status, data, length);
	sController.CancelQueuedTransfers(&sPipe, false);
}


static void
cancel_and_submit_small()
{
	sController.CancelQueuedTransfers(&sPipe, false);
	submit_small();
}


int
main()
{
	setvbuf(stdout, NULL, _IOLBF, 0);

	xhci_trb ring[XHCI_ENDPOINT_RING_SIZE] = {};
	xhci_device& device = sController.fDevices[1];
	device.slot = 1;
	device.device_ctx = new xhci_device_ctx();
	sEndpoint = &device.endpoints[0];
	mutex_init(&sEndpoint->lock, "endpoint");
	sEndpoint->device = &device;
	sEndpoint->trbs = ring;
	sEndpoint->trb_addr = (addr_t)ring;
	sPipe.fCookie = sEndpoint;

	{
		Request request;
		submit(kLarge, request);
		run_all();
		check(request.callbacks == 1 && request.status == B_OK
				&& request.length == kLarge,
			"a large transfer goes out completely");
	}
	{
		Request request;
		sSmall = Request();
		submit(kLarge, request);
		submit_small();
		check(sSmallStatus == B_DEV_RESOURCE_CONFLICT,
			"nothing is queued behind a large transfer");
		run_all();
	}
	{
		// The controller is done with the first fragment, and the finisher
		// has not started yet.
		Request request;
		sSmall = Request();
		submit(kLarge, request);
		complete();
		submit_small();
		run_all();
		check(sSmallStatus == B_DEV_RESOURCE_CONFLICT && sSmall.callbacks == 0
				&& request.callbacks == 1 && request.status == B_OK
				&& request.length == kLarge,
			"nothing comes in between before the finisher starts");
	}
	{
		Request request;
		sSmall = Request();
		submit(kLarge, request);
		sHook = submit_small;
		run_all();
		check(sHook == NULL && sSmallStatus == B_DEV_RESOURCE_CONFLICT
				&& sSmall.callbacks == 0 && request.callbacks == 1
				&& request.status == B_OK && request.length == kLarge,
			"nothing comes in between while it is finished");
	}
	{
		Request request;
		sSmall = Request();
		submit(kLarge, request, submit_small_when_done);
		run_all();
		check(request.callbacks == 1 && sSmallStatus == B_OK
				&& sSmall.callbacks == 1,
			"the callback of a large transfer queues the next one");
	}
	{
		Request request;
		sSmall = Request();
		submit(kLarge, request, submit_small_when_done);
		complete(COMP_SHORT_PACKET, 100);
		finish();
		check(request.callbacks == 1 && request.status == B_OK
				&& request.length == Transfer::kFragment - 100
				&& sSmallStatus == B_OK,
			"a short packet ends a large transfer");
		run_all();
	}
	{
		Request request;
		sSmall = Request();
		submit(kLarge, request, submit_small_when_done);
		complete(COMP_STALL, 100);
		finish();
		check(request.callbacks == 1 && request.status == B_DEV_STALLED
				&& sSmallStatus == B_OK,
			"an error ends a large transfer");
		run_all();
	}
	{
		// canceled while it is not on the list: the pipe is free at once
		Request request;
		sSmall = Request();
		submit(kLarge, request);
		sHook = cancel_and_submit_small;
		run_all();
		check(sHook == NULL && request.callbacks == 1
				&& request.status == B_CANCELED && sSmallStatus == B_OK
				&& sSmall.callbacks == 1 && sSmall.status == B_OK,
			"after a cancel between two fragments the next one goes in");
	}
	{
		// the same, and the next one is large as well
		static Request next;
		Request request;
		submit(kLarge, request);
		complete();
		sController.CancelQueuedTransfers(&sPipe, false);
		const status_t status = submit(kLarge, next);
		complete();
		run_all();
		check(request.callbacks == 1 && request.status == B_CANCELED
				&& status == B_OK && next.callbacks == 1
				&& next.status == B_OK && next.length == kLarge,
			"also when that one is large");
	}
	{
		// and when it is still on the list
		static Request next;
		Request request;
		submit(kLarge, request);
		complete();
		sController.CancelQueuedTransfers(&sPipe, false);
		const status_t status = submit(kLarge, next);
		finish();
		const bool canceled = request.callbacks == 1
			&& request.status == B_CANCELED && next.callbacks == 0;
		run_all();
		check(canceled && request.callbacks == 1 && status == B_OK
				&& next.callbacks == 1 && next.status == B_OK
				&& next.length == kLarge,
			"the canceled one ends as canceled while that one waits");
	}
	{
		// (#6188) done by the controller, but the callback has not run yet
		Request first, second;
		submit(64, first);
		submit(64, second);
		complete();
		sController.CancelQueuedTransfers(&sPipe, false);
		check(first.callbacks == 1 && first.status == B_OK
				&& second.callbacks == 1 && second.status == B_CANCELED,
			"no callback comes after a cancel");
		run_all();
	}
	{
		Request request;
		submit(64, request, cancel_when_done);
		run_all();
		check(request.callbacks == 1, "a callback can cancel");
	}
	{
		// another endpoint of the same device
		Request request;
		submit(64, request);
		complete();
		xhci_endpoint& other = device.endpoints[1];
		mutex_init(&other.lock, "other endpoint");
		other.device = &device;
		other.trbs = ring;
		Pipe otherPipe;
		otherPipe.fCookie = &other;
		sSnoozes = 0;
		sController.CancelQueuedTransfers(&otherPipe, false);
		check(sSnoozes == 0 && request.callbacks == 0,
			"a cancel does not wait for another endpoint");
		run_all();
	}
	{
		Request request;
		submit(64, request);
		complete();
		sFinisherIsStuck = true;
		const bigtime_t start = sTime;
		sController.CancelQueuedTransfers(&sPipe, false);
		sFinisherIsStuck = false;
		check(sTime - start >= kControllerTimeout
				&& sTime - start < 2 * kControllerTimeout,
			"a cancel does not wait forever");
		run_all();
	}
	check(sTransfers == 0 && sEndpoint->td_list.IsEmpty()
			&& sEndpoint->used == 0,
		"no transfer is left");

	return sFailures == 0 ? 0 : 1;
}
