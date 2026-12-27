/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Stands in for the USB bus manager's usb_private.h and the kernel headers in
 * the host tests of uhci.cpp, ohci.cpp and ehci.cpp. The kernel part is that
 * of the UHCI test in the folder above; a pipe and a transfer can do more here:
 * bulk, both directions, fragments.
 */
#ifndef USB_HOST_FRAGMENTS_USB_PRIVATE_H
#define USB_HOST_FRAGMENTS_USB_PRIVATE_H


#define Pipe UHCITestPipe
#define Transfer UHCITestTransfer
#define BusManager UHCITestBusManager
#include "../usb_private.h"
#undef Pipe
#undef Transfer
#undef BusManager

#include <vector>


#undef TRACE_ERROR
static int sErrorLines;
#define TRACE_ERROR(x...) sErrorLines++
#define max_c(a, b) ((a) > (b) ? (a) : (b))
#define B_PAGE_SIZE 4096
#define B_ANY_KERNEL_BLOCK_ADDRESS 0
#define B_KERNEL_READ_AREA 0
#define B_KERNEL_WRITE_AREA 0
#define PCI_base_registers 0x10
#define PCI_address_memory_32_mask 0xfffffff0
#define PCI_usb_ohci 0x10
#define PCI_usb_ehci 0x20
#define PCI_command_int_disable 0x400
#define B_DEVICE_VENDOR_ID "vendor"
#define B_DEVICE_ID "device"
#define B_UINT16_TYPE 2
#define B_URGENT_PRIORITY 110
#define B_SAFEMODE_DRIVER_SETTINGS "safemode"
#define B_NOT_SUPPORTED B_UNSUPPORTED
#define B_PRIxPHYSADDR PRIx64
#define USB_SPEED_HIGHSPEED ((usb_speed)2)
#define PORT_STATUS_HIGH_SPEED 0x400
#define _PACKED __attribute__((packed))
#define B_HAIKU_64_BIT 1
#define STATIC_ASSERT(x) static_assert(x, #x)
#define panic(x...) do { printf(x); abort(); } while (0)
#define USB_DELAY_BUS_RESET 0

enum {
	B_DEV_TOO_LATE = -900, B_DEV_BAD_PID, B_DEV_TIMEOUT,
	USB_CHANGE_PIPE_POLICY_CHANGED = 100,
	PORT_SUSPEND = 2, PORT_STATUS_OVER_CURRENT = 8
};

area_id map_physical_memory(const char* name, phys_addr_t address, size_t size,
	uint32 flags, uint32 protection, void** _virtual);
void controller_spin();
typedef int32 cpu_status;
static inline cpu_status disable_interrupts() { return 0; }
static inline void restore_interrupts(cpu_status) {}
static inline void* load_driver_settings(const char*) { return NULL; }
static inline status_t unload_driver_settings(void*) { return B_OK; }
static inline bool get_driver_boolean_parameter(void*, const char*, bool, bool)
	{ return false; }
#define spin(time) controller_spin()


class MutexLocker {
public:
				MutexLocker(mutex* lock) : fLock(lock) { mutex_lock(fLock); }
				~MutexLocker() { Unlock(); }
	void		Unlock()
					{ if (fLock != NULL) mutex_unlock(fLock); fLock = NULL; }
private:
	mutex*		fLock;
};


// Only EHCI has high speed devices.
#ifndef PIPE_SPEED
#define PIPE_SPEED USB_SPEED_FULLSPEED
#endif


class Pipe : public Object {
public:
	enum pipeDirection { In, Out, Default };

				Pipe(int8 address, pipeDirection direction,
						uint32 type = USB_OBJECT_BULK_PIPE)
					: fAddress(address), fDirection(direction), fType(type),
						fToggle(false), fCookie(NULL) {}
	uint32		Type() const { return fType; }
	int8		DeviceAddress() const { return fAddress; }
	uint8		EndpointAddress() const { return 1; }
	usb_speed	Speed() const { return PIPE_SPEED; }
	uint8		MaxBurst() const { return 0; }
	int8		HubAddress() const { return 0; }
	uint8		HubPort() const { return 0; }
	size_t		MaxPacketSize() const { return 64; }
	pipeDirection Direction() const { return fDirection; }
	uint8		Interval() const { return 1; }
	bool		DataToggle() const { return fToggle; }
	void		SetDataToggle(bool toggle) { fToggle = toggle; }
	void*		ControllerCookie() const { return fCookie; }
	void		SetControllerCookie(void* cookie) { fCookie = cookie; }

private:
	int8		fAddress;
	pipeDirection fDirection;
	uint32		fType;
	bool		fToggle;
	void*		fCookie;
};


extern int gTransfers;
extern void (*gPrepareHook)();
	// runs once, when a transfer is prepared: another thread
extern bool gNoAccess;
	// the kernel cannot map the buffer of a transfer


class Transfer {
public:
	static const size_t kFragment = 96 * B_PAGE_SIZE;

				Transfer(Pipe* pipe, void* data, size_t length,
						usb_callback_func callback, void* cookie)
					: fPipe(pipe), fData(data), fFragmented(length > kFragment),
						fActualLength(0), fCallback(callback), fCookie(cookie),
						fRequest(NULL), fNext(NULL)
					{ fVector.base = (addr_t)data; fVector.length = length;
						gTransfers++; }
				~Transfer() { gTransfers--; }
	Pipe*		TransferPipe() const { return fPipe; }
	usb_request_data* RequestData() const { return fRequest; }
	void		SetRequestData(usb_request_data* request)
					{ fRequest = request; }
	usb_isochronous_data* IsochronousData() const { return NULL; }
	generic_io_vec* Vector() { return &fVector; }
	size_t		VectorCount() const { return 1; }
	size_t		DataLength() const { return fVector.length; }
	uint16		Bandwidth() const { return 0; }
	bool		IsPhysical() const { return false; }
	bool		IsFragmented() const { return fFragmented; }
	size_t		FragmentLength() const
					{ return min_c(fVector.length, kFragment); }
	void		AdvanceByFragment(size_t length)
					{ size_t step = FragmentLength(); fVector.base += step;
						fVector.length -= step; fActualLength += length; }
	status_t	InitKernelAccess() { return B_OK; }
	status_t	PrepareKernelAccess()
					{ void (*hook)() = gPrepareHook; gPrepareHook = NULL;
						if (hook != NULL) hook();
						return gNoAccess ? B_NO_MEMORY : B_OK; }
	void		SetCallback(usb_callback_func callback, void* cookie)
					{ fCallback = callback; fCookie = cookie; }
	void*		CallbackCookie() const { return fCookie; }
	Transfer*	Next() const { return fNext; }
	void		SetNext(Transfer* next) { fNext = next; }
	void		Finished(uint32 status, size_t length)
					{ fCallback(fCookie, status, fData,
						fActualLength + length); }

private:
	Pipe*		fPipe;
	void*		fData;
	generic_io_vec fVector;
	bool		fFragmented;
	size_t		fActualLength;
	usb_callback_func fCallback;
	void*		fCookie;
	usb_request_data* fRequest;
	Transfer*	fNext;
};


class BusManager {
public:
				BusManager(Stack*, device_node*) : fInitOK(true)
					{ mutex_init(&fLock, "bus"); }
	virtual		~BusManager() {}

	virtual status_t InitCheck() { return fInitOK ? B_OK : B_ERROR; }
	bool		Lock() { return mutex_lock(&fLock) == B_OK; }
	void		Unlock() { mutex_unlock(&fLock); }
	int8		AllocateAddress() { return 127; }
	virtual status_t Start() { return B_OK; }
	virtual status_t SubmitTransfer(Transfer*) { return B_ERROR; }
	virtual status_t CancelQueuedTransfers(Pipe*, bool) { return B_ERROR; }
	virtual status_t NotifyPipeChange(Pipe*, usb_change) { return B_ERROR; }
	Object*		RootObject() { return NULL; }
	void		SetRootHub(Hub*) {}
	device_node* Node() { return NULL; }
	virtual const char* TypeName() const = 0;

	mutex		fLock;

protected:
	bool		fInitOK;
};


#endif	// USB_HOST_FRAGMENTS_USB_PRIVATE_H
