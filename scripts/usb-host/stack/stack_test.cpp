/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host test of the USB bus manager when a device goes away, or changes its
 * endpoints, while other threads use it (#6167). It runs the real files on
 * threads, with a controller that waits at the places where a thread can be
 * interrupted. Each test is a process of its own: a panic ends it.
 */


#include "usb_private.h"

#include <r5_sleep.h>

#include "HIDDevice.h"
#include "DeviceList.h"
#include "HIDReport.h"
#include "JoystickProtocolHandler.h"
#include "ProtocolHandler.h"
#include "QuirkyDevices.h"

#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <list>
#include <vector>


extern Stack* gUSBStack;
extern usb_module_info gModuleInfoV3;
static usb_module_info* const sUSB = &gModuleInfoV3;

// of usb_hid
extern usb_module_info* gUSBModule;
extern DeviceList* gDeviceList;
extern "C" status_t usb_hid_device_added(usb_device device, void** cookie);
extern "C" status_t usb_hid_device_removed(void* cookie);
extern "C" device_hooks* find_device(const char* name);
usb_hid_quirky_device gQuirkyDevices[1];
int32 gQuirkyDeviceCount = 0;

static const bigtime_t kMillisecond = 1000;


// #pragma mark - kernel


struct semaphore {
	int32			count;
	int32			waiting;
	bool			deleted;
	pthread_cond_t	released;
};

static pthread_mutex_t sSemLock = PTHREAD_MUTEX_INITIALIZER;
static std::vector<semaphore*> sSems;


void
panic(const char* format, ...)
{
	va_list args;
	va_start(args, format);
	printf("  PANIC: ");
	vprintf(format, args);
	va_end(args);
	printf("\n");
	fflush(stdout);
	_exit(2);
}


static bigtime_t
real_time()
{
	timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	return (bigtime_t)now.tv_sec * 1000000 + now.tv_nsec / 1000;
}


static volatile bigtime_t sStoodStill;
	// the computer did for so long, and nothing got that time


bigtime_t
system_time()
{
	return real_time() + sStoodStill;
}


void
snooze(bigtime_t time)
{
	usleep(time);
}


sem_id
create_sem(int32 count, const char*)
{
	semaphore* sem = new semaphore;
	sem->count = count;
	sem->waiting = 0;
	sem->deleted = false;
	pthread_condattr_t attributes;
	pthread_condattr_init(&attributes);
	pthread_condattr_setclock(&attributes, CLOCK_MONOTONIC);
	pthread_cond_init(&sem->released, &attributes);

	pthread_mutex_lock(&sSemLock);
	sSems.push_back(sem);
	sem_id id = sSems.size();
	pthread_mutex_unlock(&sSemLock);
	return id;
}


status_t
delete_sem(sem_id id)
{
	pthread_mutex_lock(&sSemLock);
	sSems[id - 1]->deleted = true;
	pthread_cond_broadcast(&sSems[id - 1]->released);
	pthread_mutex_unlock(&sSemLock);
	return B_OK;
}


status_t
acquire_sem_etc(sem_id id, int32 count, uint32 flags, bigtime_t timeout)
{
	bigtime_t until = real_time() + timeout;
	timespec time = { until / 1000000, (until % 1000000) * 1000 };
	status_t status = B_OK;

	pthread_mutex_lock(&sSemLock);
	semaphore* sem = sSems[id - 1];
	while (!sem->deleted && sem->count < count && status == B_OK) {
		sem->waiting++;
		if ((flags & B_RELATIVE_TIMEOUT) == 0)
			pthread_cond_wait(&sem->released, &sSemLock);
		else if (pthread_cond_timedwait(&sem->released, &sSemLock, &time)
				== ETIMEDOUT)
			status = B_TIMED_OUT;
		sem->waiting--;
	}
	if (sem->deleted)
		status = B_BAD_SEM_ID;
	else if (sem->count >= count) {
		sem->count -= count;
		status = B_OK;
	}
	pthread_mutex_unlock(&sSemLock);
	return status;
}


status_t
acquire_sem(sem_id id)
{
	return acquire_sem_etc(id, 1, 0, 0);
}


status_t
release_sem_etc(sem_id id, int32 count, uint32 flags)
{
	pthread_mutex_lock(&sSemLock);
	semaphore* sem = sSems[id - 1];
	if ((flags & B_RELEASE_IF_WAITING_ONLY) == 0 || sem->waiting > 0) {
		sem->count += count;
		pthread_cond_broadcast(&sem->released);
	}
	pthread_mutex_unlock(&sSemLock);
	return B_OK;
}


status_t
release_sem(sem_id id)
{
	return release_sem_etc(id, 1, 0);
}


status_t
get_sem_count(sem_id id, int32* count)
{
	*count = sSems[id - 1]->count;
	return B_OK;
}


static pthread_mutex_t sMutexLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t sMutexReleased = PTHREAD_COND_INITIALIZER;


void
mutex_init(mutex* lock, const char*)
{
	lock->next = lock->serving = 0;
}


void
mutex_destroy(mutex*)
{
}


status_t
mutex_lock(mutex* lock)
{
	pthread_mutex_lock(&sMutexLock);
	uint32 ticket = lock->next++;
	while (lock->serving != ticket)
		pthread_cond_wait(&sMutexReleased, &sMutexLock);
	pthread_mutex_unlock(&sMutexLock);
	return B_OK;
}


void
mutex_unlock(mutex* lock)
{
	pthread_mutex_lock(&sMutexLock);
	lock->serving++;
	pthread_cond_broadcast(&sMutexReleased);
	pthread_mutex_unlock(&sMutexLock);
}


// What HIDReport uses, with one lock for all.
static pthread_mutex_t sConditionLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t sConditionNotified = PTHREAD_COND_INITIALIZER;
static bigtime_t sBeforeWaiting;
	// a reader takes this long before it can be woken


void
ConditionVariable::Add(ConditionVariableEntry* entry)
{
	snooze(sBeforeWaiting);
	pthread_mutex_lock(&sConditionLock);
	entry->variable = this;
	entry->round = round;
	pthread_mutex_unlock(&sConditionLock);
}


int32
ConditionVariable::NotifyAll(status_t)
{
	pthread_mutex_lock(&sConditionLock);
	round++;
	pthread_cond_broadcast(&sConditionNotified);
	pthread_mutex_unlock(&sConditionLock);
	return 1;
}


status_t
ConditionVariableEntry::Wait(uint32, bigtime_t)
{
	pthread_mutex_lock(&sConditionLock);
	while (variable->round == round)
		pthread_cond_wait(&sConditionNotified, &sConditionLock);
	pthread_mutex_unlock(&sConditionLock);
	return B_OK;
}


struct kernel_thread {
	int32	(*function)(void*);
	void*	data;
	bool	runs;
};

static kernel_thread sThreads[64];
static int32 sThreadCount = 2;
static int32 sRunningThreads;
static thread_local thread_id tThread = 2;


thread_id
spawn_kernel_thread(int32 (*function)(void*), const char* name, int32,
	void* data)
{
	if (strcmp(name, "joystick update") != 0)
		return 1;
	thread_id id = atomic_add(&sThreadCount, 1) + 1;
	sThreads[id] = { function, data, true };
	atomic_add(&sRunningThreads, 1);
	return id;
}


static void*
run_thread(void* id)
{
	tThread = (thread_id)(addr_t)id;
	sThreads[tThread].function(sThreads[tThread].data);
	sThreads[tThread].runs = false;
	atomic_add(&sRunningThreads, -1);
	return NULL;
}


status_t
resume_thread(thread_id id)
{
	pthread_t thread;
	if (id > 2)
		pthread_create(&thread, NULL, &run_thread, (void*)(addr_t)id);
	return B_OK;
}


status_t
wait_for_thread_etc(thread_id id, uint32, bigtime_t timeout, int32*)
{
	const bigtime_t until = system_time() + timeout;
	while (atomic_get((int32*)&sRunningThreads) > 0 && sThreads[id].runs) {
		if (system_time() > until)
			return B_TIMED_OUT;
		snooze(kMillisecond);
	}
	return B_OK;
}


thread_id
find_thread(const char*)
{
	return tThread;
}


extern "C" status_t r5_register_sleep_check(r5_sleep_check, void*)
	{ return B_OK; }
extern "C" status_t r5_unregister_sleep_check(r5_sleep_check, void*)
	{ return B_OK; }
extern "C" void r5_sleep_refuse(char*, size_t, const char*, ...) {}


// #pragma mark - controller


static const uint8 kDeviceDescriptor[] = {
	18, 1, 0x10, 0x01, 0, 0, 0, 64, 0x25, 0x05, 0xa1, 0xa4, 0, 1, 0, 0, 0, 1
};

#define ENDPOINTS \
	7, 5, 0x81, 2, 64, 0, 0,	/* bulk in */ \
	7, 5, 0x02, 2, 64, 0, 0		/* bulk out */

static const uint8 kConfiguration[] = {
	9, 2, 9 + 2 * (9 + 14), 0, 1, 1, 0, 0x80, 50,
	9, 4, 0, 0, 2, 10, 0, 0, 0,
	ENDPOINTS,
	9, 4, 0, 1, 2, 10, 0, 0, 0,
	ENDPOINTS
};


// a mouse, with the report of the boot protocol
static const uint8 kReportDescriptor[] = {
	0x05, 0x01, 0x09, 0x02, 0xa1, 0x01, 0x09, 0x01, 0xa1, 0x00, 0x05, 0x09,
	0x19, 0x01, 0x29, 0x08, 0x15, 0x00, 0x25, 0x01, 0x95, 0x08, 0x75, 0x01,
	0x81, 0x02, 0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x15, 0x81, 0x25, 0x7f,
	0x75, 0x08, 0x95, 0x02, 0x81, 0x06, 0xc0, 0xc0
};

static const uint8 kMouseConfiguration[] = {
	9, 2, 9 + 9 + 9 + 7, 0, 1, 1, 0, 0x80, 50,
	9, 4, 0, 0, 1, 3, 0, 0, 0,
	9, 0x21, 0x11, 0x01, 0, 1, 0x22, sizeof(kReportDescriptor), 0,
	7, 5, 0x81, 3, 8, 0, 10
};


/*!	It answers control requests and keeps every other transfer until that is
	cancelled. The cancel is what the real controllers do.
*/
class Controller : public BusManager {
public:
	Controller(Stack* stack)
		: BusManager(stack, NULL), mouse(false), stalls(false),
			refuses(false), refused(0), cancels(0),
			finishTakes(0), answerAfter(0), beforeAdding(0),
			afterAdding(0), whileCanceling(0), whileRemoving(0)
	{
		mutex_init(&fListLock, "transfers");
		pthread_t thread;
		pthread_create(&thread, NULL, &_Finisher, this);
	}

	virtual status_t SubmitTransfer(Transfer* transfer)
	{
		if (refuses && transfer->RequestData() == NULL) {
			atomic_add(&refused, 1);
			return B_NO_MEMORY;
		}
		snooze(beforeAdding);
		mutex_lock(&fListLock);
		fTransfers.push_back({ transfer, system_time() + answerAfter });
		mutex_unlock(&fListLock);
		snooze(afterAdding);
		return B_OK;
	}

	virtual status_t CancelQueuedTransfers(Pipe* pipe, bool force)
	{
		std::list<entry> canceled;
		atomic_add(&cancels, 1);
		mutex_lock(&fListLock);
		std::list<entry>::iterator it = fTransfers.begin();
		while (it != fTransfers.end()) {
			std::list<entry>::iterator next = std::next(it);
			if (it->transfer->TransferPipe() == pipe)
				canceled.splice(canceled.end(), fTransfers, it);
			it = next;
		}
		mutex_unlock(&fListLock);
		snooze(whileCanceling);
		for (entry& canceledEntry : canceled) {
			if (!force)
				canceledEntry.transfer->Finished(B_CANCELED, 0);
			delete canceledEntry.transfer;
		}
		return B_OK;
	}

	virtual status_t NotifyPipeChange(Pipe* pipe, usb_change change)
	{
		if (change == USB_CHANGE_DESTROYED)
			snooze(whileRemoving);
		return B_OK;
	}

	virtual Device* AllocateDevice(Hub* parent, int8 hubAddress, uint8 hubPort,
		usb_speed speed)
	{
		usb_device_descriptor descriptor;
		memcpy(&descriptor, kDeviceDescriptor, sizeof(descriptor));
		return new Device(parent, hubAddress, hubPort, descriptor, 3, speed, 1);
	}

	virtual const char* TypeName() const { return "test"; }

	int32 CountTransfers()
	{
		mutex_lock(&fListLock);
		int32 count = fTransfers.size();
		mutex_unlock(&fListLock);
		return count;
	}

	bool		mouse;
	bool		stalls;
		// the next transfer that is no request ends with a stall
	bool		refuses;
		// no transfer can be queued, except a request
	int32		refused;
	int32		cancels;
	bigtime_t	finishTakes;
	bigtime_t	answerAfter;
	bigtime_t	beforeAdding;
	bigtime_t	afterAdding;
	bigtime_t	whileCanceling;
	bigtime_t	whileRemoving;
	bool		hub = false;
		// devices say that they are one
	bool		portConnected = false;
	bool		portChanged = false;
	bool		portReset = false;
	bool		portUnstable = false;
		// its connection changes all the time
	bool		portLostAtClear = false;
		// the device goes, and that is no change any more

private:
	struct entry { Transfer* transfer; bigtime_t due; };

	static void* _Finisher(void* self)
	{
		while (true) {
			((Controller*)self)->_Answer();
			snooze(200);
		}
		return NULL;
	}

	void _Answer()
	{
		Transfer* transfer = NULL;
		mutex_lock(&fListLock);
		std::list<entry>::iterator it = fTransfers.begin();
		for (; it != fTransfers.end(); it++) {
			if (it->transfer->RequestData() == NULL ? stalls
				: it->due <= system_time()) {
				transfer = it->transfer;
				fTransfers.erase(it);
				break;
			}
		}
		mutex_unlock(&fListLock);
		if (transfer == NULL)
			return;

		usb_request_data* request = transfer->RequestData();
		size_t length = 0;
		if (request != NULL && _AnswerForHub(request, transfer, length)) {
			transfer->Finished(B_OK, length);
			delete transfer;
			return;
		}
		if (request == NULL) {
			// It is off the list: a cancel does not find it.
			stalls = false;
			snooze(finishTakes);
			transfer->Finished(B_DEV_STALLED, 0);
			delete transfer;
			return;
		}
		if (request->Request == USB_REQUEST_GET_DESCRIPTOR) {
			const uint8* descriptor
				= mouse ? kMouseConfiguration : kConfiguration;
			length = mouse
				? sizeof(kMouseConfiguration) : sizeof(kConfiguration);
			if (request->Value >> 8 == USB_DESCRIPTOR_DEVICE) {
				descriptor = kDeviceDescriptor;
				length = sizeof(kDeviceDescriptor);
			} else if (request->Value >> 8 == 0x22) {
				descriptor = kReportDescriptor;
				length = sizeof(kReportDescriptor);
			}
			length = min_c(request->Length, length);
			memcpy(transfer->Data(), descriptor, length);
			if (hub && descriptor == kDeviceDescriptor && length > 4)
				((uint8*)transfer->Data())[4] = USB_HUB_DEVICE_CLASS;
		}
		transfer->Finished(B_OK, length);
		delete transfer;
	}

	/*!	A hub with one port. */
	bool _AnswerForHub(usb_request_data* request, Transfer* transfer,
		size_t& length)
	{
		if ((request->RequestType & USB_REQTYPE_CLASS) == 0)
			return false;
		if (request->Request == USB_REQUEST_GET_DESCRIPTOR) {
			usb_hub_descriptor descriptor = {};
			descriptor.length = 9;
			descriptor.descriptor_type = USB_DESCRIPTOR_HUB;
			descriptor.num_ports = 1;
			length = min_c(request->Length, sizeof(descriptor));
			memcpy(transfer->Data(), &descriptor, length);
		} else if (request->Request == USB_REQUEST_GET_STATUS) {
			usb_port_status status = {};
			status.status = portConnected
				? PORT_STATUS_CONNECTION | PORT_STATUS_ENABLE : 0;
			status.change = (portChanged || portUnstable ? PORT_STATUS_CONNECTION : 0)
				| (portReset ? PORT_STATUS_RESET : 0);
			length = min_c(request->Length, sizeof(status));
			memcpy(transfer->Data(), &status, length);
		} else if (request->Request == USB_REQUEST_SET_FEATURE) {
			if (request->Value == PORT_RESET)
				portReset = true;
		} else if (request->Request == USB_REQUEST_CLEAR_FEATURE) {
			if (request->Value == C_PORT_RESET)
				portReset = false;
			if (request->Value == C_PORT_CONNECTION) {
				portChanged = false;
				if (portLostAtClear)
					portConnected = false;
			}
		}
		return true;
	}

	mutex		fListLock;
	std::list<entry> fTransfers;
};


static Controller* sController;


// #pragma mark - driver


/*!	One thread of a driver, as ECMDevice::Read(): it queues a transfer and
	waits for the callback, without a timeout.
*/
struct Worker {
	Worker(void (*function)(Worker&), Device* device)
		: function(function), device(device), id(device->USBID()),
			done(create_sem(0, "done")), returned(false), callbacks(0),
			status(B_OK), took(0)
	{
		const usb_interface_info* active
			= device->Configuration()->interface[0].active;
		in = active->endpoint[0].handle;
		out = active->endpoint[1].handle;
		pthread_create(&thread, NULL, &_Run, this);
	}

	static void* _Run(void* self)
	{
		Worker& worker = *(Worker*)self;
		bigtime_t start = system_time();
		worker.function(worker);
		worker.took = system_time() - start;
		worker.returned = true;
		return NULL;
	}

	static void Callback(void* cookie, status_t status, void*, size_t)
	{
		Worker* worker = (Worker*)cookie;
		worker->status = status;
		atomic_add(&worker->callbacks, 1);
		release_sem(worker->done);
	}

	bool IsDone(bigtime_t timeout = 1000 * kMillisecond)
	{
		bigtime_t until = system_time() + timeout;
		while (!returned && system_time() < until)
			snooze(kMillisecond);
		return returned;
	}

	void		(*function)(Worker&);
	Device*		device;
	usb_device	id;
	usb_pipe	in;
	usb_pipe	out;
	sem_id		done;
	volatile bool returned;
	int32		callbacks;
	status_t	status;
	bigtime_t	took;
	uint8		buffer[64];
	pthread_t	thread;
};


static void
read_bulk(Worker& worker)
{
	status_t status = sUSB->queue_bulk(worker.in, worker.buffer, 64,
		Worker::Callback, &worker);
	if (status == B_OK)
		acquire_sem(worker.done);
	else
		worker.status = status;
}


static void
get_string(Worker& worker)
{
	size_t length;
	worker.status = sUSB->get_descriptor(worker.id, USB_DESCRIPTOR_DEVICE, 0, 0,
		worker.buffer, 18, &length);
}


static void
clear_halt(Worker& worker)
{
	worker.status = sUSB->clear_feature(worker.in, USB_FEATURE_ENDPOINT_HALT);
}


static void
set_alternate(Worker& worker)
{
	worker.status = sUSB->set_alt_interface(worker.id,
		&worker.device->ConfigurationAt(0)->interface[0].alt[1]);
}


static void
cancel_bulk(Worker& worker)
{
	worker.status = sUSB->cancel_queued_transfers(worker.in);
}


static Device*
plug_in()
{
	usb_device_descriptor descriptor;
	memcpy(&descriptor, kDeviceDescriptor, sizeof(descriptor));
	Device* device = new Device(sController->RootObject(), 0, 0, descriptor, 2,
		USB_SPEED_FULLSPEED, 0);
	if (device->InitCheck() != B_OK) {
		printf("  the device does not start\n");
		_exit(1);
	}
	return device;
}


/*!	What Stack::Explore() does with a device that is gone. Nearly every driver
	cancels its transfers when it is told, and \a removed comes after that.
*/
static void
pull_out(Device* device, void (*removed)(Device*) = NULL,
	bool driverCancels = true)
{
	const usb_interface_info* active
		= device->Configuration()->interface[0].active;
	std::vector<usb_pipe> pipes;
	for (size_t i = 0; i < active->endpoint_count; i++)
		pipes.push_back(active->endpoint[i].handle);

	change_item* change = NULL;
	device->Changed(&change, false);
	delete change;
	for (size_t i = 0; driverCancels && i < pipes.size(); i++)
		sUSB->cancel_queued_transfers(pipes[i]);
	if (removed != NULL)
		removed(device);
	delete device;
}


static bool
expect(bool ok, const char* what)
{
	if (!ok)
		printf("  not true: %s\n", what);
	return ok;
}


// #pragma mark - tests


static bool
idle_device()
{
	pull_out(plug_in());
	return expect(sController->CountTransfers() == 0, "no transfer is left");
}


static bool
waiting_reader()
{
	Device* device = plug_in();
	Worker reader(read_bulk, device);
	snooze(50 * kMillisecond);
	pull_out(device);
	return expect(reader.IsDone(), "the reader goes on")
		&& expect(reader.status == B_CANCELED, "with B_CANCELED");
}


/*!	The first packet after a stall has number 0, also when the driver clears the
	stall with a request of its own.
*/
static bool
toggle_after_stall()
{
	Device* device = plug_in();
	const usb_interface_info* active
		= device->Configuration()->interface[0].active;
	const usb_pipe handle = active->endpoint[0].handle;
	{
		BReference<Object> object(gUSBStack->GetObject(handle), true);
		((Pipe*)object.Get())->SetDataToggle(true);
	}
	sController->stalls = true;
	Worker reader(read_bulk, device);
	snooze(100 * kMillisecond);
	bool toggle;
	{
		BReference<Object> object(gUSBStack->GetObject(handle), true);
		toggle = ((Pipe*)object.Get())->DataToggle();
	}
	pull_out(device);
	return expect(reader.status == B_DEV_STALLED, "the reader sees the stall")
		&& expect(!toggle, "the next packet has number 0");
}


/*!	The driver leaves its transfer where it is (wacom, with the tablet open). */
static bool
driver_does_not_cancel()
{
	Device* device = plug_in();
	Worker reader(read_bulk, device);
	snooze(50 * kMillisecond);
	pull_out(device, NULL, false);
	return expect(reader.IsDone(), "the reader goes on")
		&& expect(reader.callbacks == 1, "after one callback");
}


/*!	The reader was let into the endpoint, and is held up before its transfer
	is on the controller's list, until after the last cancel.
*/
static bool
transfer_after_cancel()
{
	Device* device = plug_in();
	sController->beforeAdding = 200 * kMillisecond;
	Worker reader(read_bulk, device);
	snooze(50 * kMillisecond);
	pull_out(device);
	return expect(reader.IsDone(), "the reader goes on")
		&& expect(sController->CountTransfers() == 0, "no transfer is left");
}


static Worker* sLateReader;


/*!	The driver has cancelled its transfers. One more comes, and the end of the
	endpoint throws that away without a callback.
*/
static bool
transfer_after_removed_hook()
{
	Device* device = plug_in();
	pull_out(device, [](Device* device) {
		sLateReader = new Worker(read_bulk, device);
		snooze(50 * kMillisecond);
	});
	return expect(sLateReader->IsDone(), "the reader goes on");
}


static bool
waiting_request()
{
	Device* device = plug_in();
	sController->answerAfter = 60000 * kMillisecond;
	Worker request(get_string, device);
	snooze(50 * kMillisecond);
	pull_out(device);
	return expect(request.IsDone(), "the request ends")
		&& expect(request.status != B_OK, "with an error");
}


/*!	The request is on the list, and its thread does not wait yet. */
static bool
request_not_waiting_yet()
{
	Device* device = plug_in();
	sController->answerAfter = 60000 * kMillisecond;
	sController->afterAdding = 200 * kMillisecond;
	Worker request(get_string, device);
	snooze(50 * kMillisecond);
	pull_out(device);
	return expect(request.IsDone(), "the request ends")
		&& expect(request.status != B_OK, "with an error");
}


static bool
request_after_cancel()
{
	Device* device = plug_in();
	sController->answerAfter = 60000 * kMillisecond;
	sController->beforeAdding = 200 * kMillisecond;
	Worker request(get_string, device);
	snooze(50 * kMillisecond);
	pull_out(device);
	return expect(request.IsDone(), "the request ends")
		&& expect(request.status != B_OK, "with an error");
}


static bool
clear_halt_while_pulled_out()
{
	Device* device = plug_in();
	sController->answerAfter = 60000 * kMillisecond;
	Worker first(clear_halt, device);
	Worker second(clear_halt, device);
	snooze(50 * kMillisecond);
	pull_out(device);
	return expect(first.IsDone() && second.IsDone(), "both requests end");
}


/*!	Nothing is pulled out: the device only answers slowly. One thread clears a
	halt while another changes the endpoints.
*/
static bool
clear_halt_while_changing()
{
	Device* device = plug_in();
	sController->answerAfter = 1800 * kMillisecond;
	Worker change(set_alternate, device);
	snooze(50 * kMillisecond);
	Worker halt(clear_halt, device);
	bool ok = expect(change.IsDone(5000 * kMillisecond), "the change ends")
		&& expect(change.status == B_OK, "without an error")
		&& expect(halt.IsDone(5000 * kMillisecond), "the request ends");
	sController->answerAfter = 0;
	pull_out(device);
	return ok;
}


static bool
reader_while_changing()
{
	Device* device = plug_in();
	Worker reader(read_bulk, device);
	snooze(50 * kMillisecond);
	Worker change(set_alternate, device);
	bool ok = expect(change.IsDone(), "the change ends")
		&& expect(change.status == B_OK, "without an error")
		&& expect(reader.IsDone(), "the reader goes on");

	// the new endpoints work
	Worker again(read_bulk, device);
	snooze(50 * kMillisecond);
	ok &= expect(sController->CountTransfers() == 1, "a new transfer is queued");
	pull_out(device);
	return ok && expect(again.IsDone(), "the second reader goes on");
}


/*!	A thread is at work on the endpoints when the device goes. */
static bool
change_while_pulled_out()
{
	Device* device = plug_in();
	sController->whileRemoving = 200 * kMillisecond;
	Worker change(set_alternate, device);
	snooze(50 * kMillisecond);
	pull_out(device);
	return expect(change.IsDone(), "the change ends");
}


/*!	usb_disk and usb_raw cancel a transfer that takes too long. */
static bool
slow_cancel()
{
	Device* device = plug_in();
	Worker reader(read_bulk, device);
	snooze(50 * kMillisecond);
	sController->whileCanceling = 1800 * kMillisecond;
	Worker cancel(cancel_bulk, device);
	snooze(50 * kMillisecond);
	sController->whileCanceling = 0;
	pull_out(device);
	return expect(reader.IsDone(), "the reader goes on");
}


/*!	0 stands for an endpoint that is not there. So no object gets that ID, also
	not after more than a thousand of them.
*/
static bool
no_object_has_id_0()
{
	bool ok = true;
	for (int i = 0; ok && i < 300; i++) {
		Device* device = plug_in();
		ok = expect(gUSBStack->GetObject(0) == NULL, "ID 0 is free");
		if (ok)
			pull_out(device);
	}
	return ok;
}


/*!	The transfer is done just before the device goes, and the controller's
	thread is slow with it. The callback must come before the driver is told: a
	driver frees what the callback uses then.
*/
static Worker* sSlowReader;


static void
late_removed(Device*)
{
	sSlowReader->status = sSlowReader->callbacks == 1 ? B_OK : B_ERROR;
}


static bool
late_callback()
{
	Device* device = plug_in();
	sController->finishTakes = 300 * kMillisecond;
	Worker reader(read_bulk, device);
	sSlowReader = &reader;
	snooze(20 * kMillisecond);
	sController->stalls = true;
	snooze(20 * kMillisecond);
	pull_out(device, late_removed);
	return expect(reader.status == B_OK,
			"the callback came before the driver was told")
		&& expect(reader.IsDone(), "the reader goes on");
}


// the next pause of a driver ends with a signal
static int32 sInterruptPause;


status_t
snooze_etc(bigtime_t time, int, uint32)
{
	snooze(time);
	return atomic_get_and_set(&sInterruptPause, 0) != 0 ? B_INTERRUPTED : B_OK;
}


/*!	usb_hid with the loop of JoystickProtocolHandler::_Update(), which the mouse
	and the keyboard have, too. */
struct HIDReader {
	HIDReader(Device* device)
		: hid(device->USBID(), device->Configuration(), 0, -1), returned(false),
			interrupted(0), busy(0)
	{
		if (hid.InitCheck() != B_OK) {
			printf("  usb_hid does not start\n");
			_exit(1);
		}
		pthread_create(&thread, NULL, &_Run, this);
	}

	static void* _Run(void* self)
	{
		HIDReader& reader = *(HIDReader*)self;
		HIDReport* report
			= reader.hid.Parser().ReportAt(HID_REPORT_TYPE_INPUT, 0);
		while (true) {
			status_t status = report->WaitForReport(B_INFINITE_TIMEOUT);
			if (status == B_OK)
				report->DoneProcessing();
			else if (reader.hid.IsRemoved())
				break;
			else if (status == B_INTERRUPTED) {
				// its program gets the signal and does not come back
				atomic_add(&reader.interrupted, 1);
				return NULL;
			} else if (status == B_BUSY)
				atomic_add(&reader.busy, 1);
		}
		reader.returned = true;
		return NULL;
	}

	HIDDevice	hid;
	volatile bool returned;
	int32		interrupted;
	int32		busy;
		// how many times a reader was told to try again
	pthread_t	thread;
};

static HIDReader* sHIDReader;


/*!	The hook of usb_hid. The reader has had time to queue again. */
static void
hid_removed(Device*)
{
	snooze(50 * kMillisecond);
	sHIDReader->hid.Removed();
}


static bool
pull_out_mouse(bool stall)
{
	sController->mouse = true;
	Device* device = plug_in();
	sHIDReader = new HIDReader(device);
	snooze(20 * kMillisecond);
	if (stall) {
		sController->finishTakes = 40 * kMillisecond;
		sController->stalls = true;
		snooze(20 * kMillisecond);
	}
	pull_out(device, hid_removed, false);
	bigtime_t until = system_time() + 1000 * kMillisecond;
	while (!sHIDReader->returned && system_time() < until)
		snooze(kMillisecond);
	return expect(sHIDReader->returned, "the reader of the mouse ends");
}


static bool
mouse_pulled_out()
{
	return pull_out_mouse(false);
}


static bool
stalled_mouse_pulled_out()
{
	return pull_out_mouse(true);
}


/*!	For half a second no transfer can be queued. A second reader waits, as for
	a device with two kinds of reports. Both have to go on afterwards, and must
	not have used the CPU all the time.
*/
static bool
mouse_transfer_refused()
{
	sController->mouse = true;
	Device* device = plug_in();
	sHIDReader = new HIDReader(device);
	snooze(20 * kMillisecond);
	sController->refuses = true;
	sController->stalls = true;
	snooze(30 * kMillisecond);
	pthread_t second;
	pthread_create(&second, NULL, &HIDReader::_Run, sHIDReader);
	snooze(500 * kMillisecond);
	const int32 refused = sController->refused;
	sController->refuses = false;
	snooze(300 * kMillisecond);
	printf("  %d attempts in half a second\n", (int)refused);
	// each failed attempt also wakes the reader that did not make it
	return expect(refused > 1 && refused < 20, "the reader pauses")
		&& expect(sHIDReader->busy > refused, "the other reader is woken")
		&& expect(sController->CountTransfers() == 1, "a transfer waits again");
}


/*!	The reader that tried to queue a transfer gets a signal and goes away. The
	other one, that waited for that transfer, has to queue one.
*/
static bool
mouse_reader_interrupted()
{
	sController->mouse = true;
	Device* device = plug_in();
	sHIDReader = new HIDReader(device);
	snooze(20 * kMillisecond);
	sController->refuses = true;
	sController->stalls = true;
	snooze(30 * kMillisecond);
	pthread_t second;
	pthread_create(&second, NULL, &HIDReader::_Run, sHIDReader);
	snooze(20 * kMillisecond);
	sController->refuses = false;
	atomic_set(&sInterruptPause, 1);
	snooze(300 * kMillisecond);
	return expect(sHIDReader->interrupted == 1, "one reader is interrupted")
		&& expect(sController->CountTransfers() == 1,
			"the other one queues a transfer");
}


/*!	Another program opens and closes the mouse again and again while the reader
	waits (#6233).
*/
static bool
mouse_closed_by_another()
{
	sController->mouse = true;
	Device* device = plug_in();
	sHIDReader = new HIDReader(device);
	HIDDevice& hid = sHIDReader->hid;
	hid.Open(NULL, 0);
	snooze(20 * kMillisecond);
	const int32 cancels = sController->cancels;
	for (int i = 0; i < 50; i++) {
		hid.Open(NULL, 0);
		hid.Close(NULL);
	}
	const bool goesOn = expect(sController->cancels == cancels
			&& sController->CountTransfers() == 1,
		"the transfer of the reader goes on");
	hid.Close(NULL);
	return expect(sController->cancels == cancels + 1,
		"the last one cancels it") && goesOn;
}


// #pragma mark - usb_hid as a whole


ProtocolHandler::ProtocolHandler(HIDDevice* device, const char* path, size_t)
	:
	fStatus(B_OK),
	fDevice(device),
	fBasePath(path),
	fPublishPath(NULL),
	fRingBuffer(NULL),
	fNextHandler(NULL)
{
}


ProtocolHandler::~ProtocolHandler()
{
	free(fPublishPath);
}


status_t
ProtocolHandler::Open(uint32 flags, uint32*)
{
	return fDevice->Open(this, flags);
}


status_t
ProtocolHandler::Close(uint32* cookie)
{
	atomic_or((int32*)cookie, PROTOCOL_HANDLER_COOKIE_FLAG_CLOSED);
	return fDevice->Close(this);
}


void ProtocolHandler::SetPublishPath(char* path) { fPublishPath = path; }
void ProtocolHandler::SetNextHandler(ProtocolHandler* next)
	{ fNextHandler = next; }
status_t ProtocolHandler::Read(uint32*, off_t, void*, size_t*)
	{ return B_ERROR; }
status_t ProtocolHandler::Write(uint32*, off_t, const void*, size_t*)
	{ return B_ERROR; }
status_t ProtocolHandler::Control(uint32*, uint32, void*, size_t)
	{ return B_ERROR; }
status_t ProtocolHandler::IOGetDeviceName(const char*, void*, size_t)
	{ return B_OK; }


static int32 sDeletedHandlers;
static bool sUsedAfterDelete;


/*!	Reads like the mouse, and takes its time to leave. */
struct SlowHandler : ProtocolHandler {
	SlowHandler(HIDDevice& device)
		: ProtocolHandler(&device, "input/slow/", 0) {}

	virtual ~SlowHandler() { atomic_add(&sDeletedHandlers, 1); }

	virtual status_t Control(uint32* cookie, uint32, void*, size_t)
	{
		HIDReport* report = Device()->Parser().ReportAt(HID_REPORT_TYPE_INPUT,
			0);
		while (true) {
			status_t status = report->WaitForReport(B_INFINITE_TIMEOUT,
				(int32*)cookie, PROTOCOL_HANDLER_COOKIE_FLAG_CLOSED, 0);
			if (status == B_OK)
				report->DoneProcessing();
			if ((atomic_get((int32*)cookie)
					& PROTOCOL_HANDLER_COOKIE_FLAG_CLOSED) != 0) {
				break;
			}
		}
		snooze(100 * kMillisecond);
		if (atomic_get(&sDeletedHandlers) != 0)
			sUsedAfterDelete = true;
		return B_CANCELED;
	}
};


void
ProtocolHandler::AddHandlers(HIDDevice& device, ProtocolHandler*& list, uint32&)
{
	if (gDeviceList == NULL)
		return;
	list = new SlowHandler(device);
	ProtocolHandler* joystick = new JoystickProtocolHandler(
		*device.Parser().ReportAt(HID_REPORT_TYPE_INPUT, 0));
	joystick->SetNextHandler(list);
	list = joystick;
}


struct Handle {
	Handle(const char* name)
		: hooks(find_device(name)), cookie(NULL), returned(true)
	{
		if (hooks == NULL || (hooks->open)(name, 0, &cookie) != B_OK) {
			printf("  %s does not open\n", name);
			_exit(1);
		}
	}

	void Read()
	{
		returned = false;
		pthread_t thread;
		pthread_create(&thread, NULL, &_Run, this);
	}

	static void* _Run(void* self)
	{
		Handle& handle = *(Handle*)self;
		handle.hooks->control(handle.cookie, 0, NULL, 0);
		handle.returned = true;
		return NULL;
	}

	bool HasReturned()
	{
		const bigtime_t until = system_time() + 1000 * kMillisecond;
		while (!returned && system_time() < until)
			snooze(kMillisecond);
		return returned;
	}

	void Close() { hooks->close(cookie); }
	void Free() { hooks->free(cookie); }

	device_hooks*	hooks;
	void*			cookie;
	volatile bool	returned;
};


static const char* const kSlow = "input/slow/0";
static const char* const kJoystick = "joystick/usb/0";
static void* sHIDCookie;


static Device*
plug_in_hid()
{
	gDeviceList = new DeviceList;
	sController->mouse = true;
	Device* device = plug_in();
	if (usb_hid_device_added(device->USBID(), &sHIDCookie) != B_OK) {
		printf("  usb_hid does not take the device\n");
		_exit(1);
	}
	return device;
}


static void
hid_driver_removed(Device*)
{
	usb_hid_device_removed(sHIDCookie);
}


/*!	The last handle is closed, and the device goes while a thread is still on
	its way out (#6228).
*/
static bool
pulled_out_after_close()
{
	Device* device = plug_in_hid();
	Handle handle(kSlow);
	handle.Read();
	snooze(20 * kMillisecond);
	handle.Close();
	pull_out(device, hid_driver_removed, false);
	bool ok = expect(handle.HasReturned(), "the reader ends")
		&& expect(!sUsedAfterDelete, "the device is there until then");
	handle.Free();
	return expect(sDeletedHandlers == 1, "the free hook deletes it") && ok;
}


/*!	The device goes first, and another handle is freed while a thread is still
	on its way out (#6228).
*/
static bool
freed_while_another_reads()
{
	Device* device = plug_in_hid();
	Handle handle(kSlow);
	Handle other(kSlow);
	handle.Read();
	snooze(20 * kMillisecond);
	pull_out(device, hid_driver_removed, false);
	handle.Close();
	other.Close();
	other.Free();
	bool ok = expect(handle.HasReturned(), "the reader ends")
		&& expect(!sUsedAfterDelete, "the device is there until then");
	handle.Free();
	return expect(sDeletedHandlers == 1, "the last free deletes it") && ok;
}


/*!	A handle is closed while its reader is about to wait. The device is open
	elsewhere, so there is no cancel.
*/
static bool
closed_before_the_wait()
{
	Device* device = plug_in_hid();
	Handle handle(kSlow);
	Handle other(kSlow);
	sBeforeWaiting = 50 * kMillisecond;
	handle.Read();
	snooze(20 * kMillisecond);
	handle.Close();
	if (!expect(handle.HasReturned(), "the reader ends")
		|| !expect(sController->cancels == 0, "nothing was canceled")) {
		return false;
	}
	handle.Free();
	other.Close();
	other.Free();
	pull_out(device, hid_driver_removed, false);
	return expect(sDeletedHandlers == 1, "the device is deleted");
}


/*!	A joystick is opened and closed while the device is open elsewhere. */
static bool
joystick_opened_and_closed()
{
	Device* device = plug_in_hid();
	Handle other(kSlow);
	int32 most = 0;
	for (int i = 0; i < 8; i++) {
		// half of them are closed before the thread waits
		sBeforeWaiting = i % 2 * 30 * kMillisecond;
		Handle joystick(kJoystick);
		snooze(10 * kMillisecond);
		most = max_c(most, atomic_get(&sRunningThreads));
		joystick.Close();
		joystick.Free();
	}
	snooze(200 * kMillisecond);
	if (!expect(most > 0, "the joystick has a thread")
		|| !expect(sRunningThreads == 0, "all its threads are gone")) {
		return false;
	}
	pull_out(device, hid_driver_removed, false);
	other.Close();
	other.Free();
	return expect(sDeletedHandlers == 1, "the device is deleted");
}


/*!	What Stack::Explore() does, for one hub. */
static void
explore(Hub* hub)
{
	change_item* change = NULL;
	hub->Explore(&change);
	while (change != NULL) {
		change_item* next = change->link;
		if (!change->added)
			delete change->device;
		delete change;
		change = next;
	}
}


static Hub*
plug_in_hub()
{
	usb_device_descriptor descriptor;
	memcpy(&descriptor, kDeviceDescriptor, sizeof(descriptor));
	descriptor.device_class = USB_HUB_DEVICE_CLASS;
	sController->hub = true;
	Hub* hub = new Hub(sController->RootObject(), 0, 0, descriptor, 2,
		USB_SPEED_HIGHSPEED, 1);
	if (hub->InitCheck() != B_OK) {
		printf("  the hub does not start\n");
		_exit(1);
	}
	sController->hub = false;
	return hub;
}


/*!	A device that is put back goes away for good while its port waits until it
	is stable, or without a change at all. The port then only says "empty"
	(#6123).
*/
static bool
lost_without_a_change()
{
	Hub* hub = plug_in_hub();
	sController->portConnected = sController->portChanged = true;
	explore(hub);
	Device* device = hub->ChildAt(0);
	if (!expect(device != NULL, "the device is found"))
		return false;
	explore(hub);
	if (!expect(hub->ChildAt(0) == device, "it stays"))
		return false;

	sController->portChanged = sController->portLostAtClear = true;
	explore(hub);
	explore(hub);
	if (!expect(hub->ChildAt(0) == NULL, "it is taken away"))
		return false;

	sController->portLostAtClear = false;
	sController->portConnected = sController->portChanged = true;
	explore(hub);
	if (!expect(hub->ChildAt(0) != NULL, "another one is found"))
		return false;
	sController->portConnected = false;
	explore(hub);
	return expect(hub->ChildAt(0) == NULL, "that one is taken away too");
}


/*!	A device is swapped for one that does not come up. */
static bool
swapped_for_a_bad_one()
{
	Hub* hub = plug_in_hub();
	sController->portConnected = sController->portChanged = true;
	explore(hub);
	if (!expect(hub->ChildAt(0) != NULL, "the device is found"))
		return false;

	sController->portUnstable = true;
	explore(hub);
	if (!expect(hub->ChildAt(0) == NULL, "the old one is taken away"))
		return false;
	sController->portUnstable = false;
	explore(hub);
	return expect(hub->ChildAt(0) != NULL, "the new one is found later");
}


static void*
stand_still(void*)
{
	snooze(100 * kMillisecond);
	sStoodStill = 60000 * kMillisecond;
	return NULL;
}


/*!	The computer stands still for a minute while a cancel is under way. */
static bool
close_stood_still()
{
	Device* device = plug_in();
	Worker reader(read_bulk, device);
	snooze(50 * kMillisecond);
	sController->whileCanceling = 300 * kMillisecond;
	Worker canceler(cancel_bulk, device);
	snooze(50 * kMillisecond);
	pthread_t thread;
	pthread_create(&thread, NULL, &stand_still, NULL);

	// Close() has to wait for the cancel
	const bigtime_t start = real_time();
	BReference<Object> object(gUSBStack->GetObject(reader.in), true);
	PatientWait wait(Pipe::kCloseTimeout);
	((Pipe*)object.Get())->Close(wait);
	return expect(real_time() - start > 200 * kMillisecond,
		"it waits for the other thread");
}


/*!	The same, while somebody still uses an object that is deleted. */
static bool
delete_stood_still()
{
	Pipe* pipe = new ControlPipe(sController->RootObject());
	pipe->InitCommon(0, 0, USB_SPEED_FULLSPEED, Pipe::Default, 8, 0, 0, 0);
	pipe->AcquireReference();
	pthread_t thread;
	pthread_create(&thread, NULL, &stand_still, NULL);
	pthread_create(&thread, NULL, [](void* pipe) -> void* {
			snooze(300 * kMillisecond);
			((Pipe*)pipe)->ReleaseReference();
			return NULL;
		}, pipe);
	const bigtime_t start = real_time();
	delete pipe;
	return expect(real_time() - start > 200 * kMillisecond, "it waits");
}


static const struct {
	const char* name;
	bool (*function)();
} kTests[] = {
	{ "a device that nobody uses", idle_device },
	{ "a reader waits", waiting_reader },
	{ "the number of a packet after a stall", toggle_after_stall },
	{ "a reader waits, and its driver does not cancel",
		driver_does_not_cancel },
	{ "a transfer comes after the last cancel", transfer_after_cancel },
	{ "a transfer comes after the driver was told",
		transfer_after_removed_hook },
	{ "a control request waits", waiting_request },
	{ "a control request does not wait yet", request_not_waiting_yet },
	{ "a control request comes after the last cancel", request_after_cancel },
	{ "two threads clear a halt", clear_halt_while_pulled_out },
	{ "a halt is cleared while the endpoints change",
		clear_halt_while_changing },
	{ "a reader waits while the endpoints change", reader_while_changing },
	{ "the endpoints change while the device goes", change_while_pulled_out },
	{ "another thread is slow to cancel", slow_cancel },
	{ "ID 0 is never given to an object", no_object_has_id_0 },
	{ "a callback is late", late_callback },
	{ "a mouse is pulled out", mouse_pulled_out },
	{ "a mouse is pulled out after a stall", stalled_mouse_pulled_out },
	{ "a transfer of a mouse cannot be queued", mouse_transfer_refused },
	{ "the reader that tries it gets a signal", mouse_reader_interrupted },
	{ "another program closes the mouse", mouse_closed_by_another },
	{ "a mouse is pulled out while a closed handle still reads",
		pulled_out_after_close },
	{ "a handle is freed while a closed one still reads",
		freed_while_another_reads },
	{ "a handle is closed before its reader waits", closed_before_the_wait },
	{ "a joystick is opened and closed", joystick_opened_and_closed },
	{ "a device is lost without a change of its port", lost_without_a_change },
	{ "a device is swapped for one that does not come up",
		swapped_for_a_bad_one },
	{ "the computer stands still while an endpoint closes",
		close_stood_still },
	{ "the computer stands still while an object is deleted",
		delete_stood_still }
};


int
main()
{
	setvbuf(stdout, NULL, _IONBF, 0);
	int failed = 0;
	for (size_t i = 0; i < B_COUNT_OF(kTests); i++) {
		pid_t child = fork();
		if (child == 0) {
			alarm(12);
			gUSBStack = new Stack;
			gUSBModule = &gModuleInfoV3;
			sController = new Controller(gUSBStack);
			_exit(kTests[i].function() ? 0 : 1);
		}
		int status;
		waitpid(child, &status, 0);
		if (WIFSIGNALED(status)) {
			printf("  %s\n", WTERMSIG(status) == SIGALRM
				? "it hangs" : strsignal(WTERMSIG(status)));
		}
		bool ok = status == 0;
		printf("%s: %s\n", ok ? "ok" : "FAIL", kTests[i].name);
		if (!ok)
			failed++;
	}
	printf("%d of %d tests failed\n", failed, (int)B_COUNT_OF(kTests));
	return failed == 0 ? 0 : 1;
}
