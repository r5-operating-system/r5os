/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Stands in for the USB bus manager's usb_private.h and the kernel headers in
 * the host test of uhci.cpp: only what that file uses. uhci_test.cpp has the
 * functions.
 */
#ifndef USB_HOST_USB_PRIVATE_H
#define USB_HOST_USB_PRIVATE_H


#include <inttypes.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <new>


typedef int8_t int8;
typedef uint8_t uint8;
typedef int16_t int16;
typedef uint16_t uint16;
typedef int32_t int32;
typedef uint32_t uint32;
typedef int64_t int64;
typedef uint64_t uint64;
typedef int64_t bigtime_t;
typedef int32 status_t;
typedef int32 area_id;
typedef int32 sem_id;
typedef int32 thread_id;
typedef uintptr_t addr_t;
typedef uint64_t phys_addr_t;
typedef uint64_t generic_addr_t;
typedef uint64_t generic_size_t;
typedef uint32 usb_id;
typedef int32 spinlock;
typedef struct { int32 count; } mutex;

#define B_PRId32 PRId32
#define B_PRIu32 PRIu32
#define B_PRIx32 PRIx32
#define B_PRIu16 PRIu16
#define B_PRIdBIGTIME PRId64

enum {
	B_OK = 0, B_ERROR = -1, B_NO_MEMORY = -1000, B_BAD_VALUE, B_TIMED_OUT,
	B_CANCELED, B_UNSUPPORTED, B_IO_ERROR, B_DEV_PENDING, B_DEV_STALLED,
	B_DEV_CRC_ERROR, B_DEV_UNEXPECTED_PID, B_DEV_MULTIPLE_ERRORS,
	B_DEV_READ_ERROR, B_DEV_WRITE_ERROR, B_DEV_DATA_OVERRUN,
	B_DEV_DATA_UNDERRUN, B_DEV_RESOURCE_CONFLICT, B_DEV_FIFO_OVERRUN,
	B_DEV_FIFO_UNDERRUN, B_BAD_INDEX
};
enum {
	B_RELATIVE_TIMEOUT = 8, B_DO_NOT_RESCHEDULE = 2, B_SYSTEM_TIMEBASE = 0,
	B_URGENT_DISPLAY_PRIORITY = 20, B_NORMAL_PRIORITY = 10,
	B_UNHANDLED_INTERRUPT = 0, B_HANDLED_INTERRUPT = 1, B_INVOKE_SCHEDULER = 2
};

#define min_c(a, b) ((a) > (b) ? (b) : (a))
#define ASSERT_ALWAYS(x) do { if (!(x)) abort(); } while (0)
#define TRACE(x...)
#define TRACE_MODULE(x...)
#define TRACE_ERROR(x...) printf("uhci: " x)
#define TRACE_ALWAYS(x...)
#define TRACE_MODULE_ERROR(x...) printf("uhci: " x)
#define dprintf(x...) printf(x)
#define B_INITIALIZE_SPINLOCK(lock) (*(lock) = 0)

void mutex_init(mutex* lock, const char* name);
void mutex_destroy(mutex* lock);
status_t mutex_lock(mutex* lock);
void mutex_unlock(mutex* lock);
static inline void acquire_spinlock(spinlock*) {}
static inline void release_spinlock(spinlock*) {}
static inline int32 atomic_get(int32* value) { return *value; }
static inline int32 atomic_add(int32* value, int32 add)
	{ int32 old = *value; *value += add; return old; }

sem_id create_sem(int32 count, const char* name);
status_t delete_sem(sem_id id);
status_t acquire_sem(sem_id id);
status_t acquire_sem_etc(sem_id id, int32 count, uint32 flags, bigtime_t time);
status_t release_sem(sem_id id);
status_t release_sem_etc(sem_id id, int32 count, uint32 flags);
status_t get_sem_count(sem_id id, int32* count);
static inline status_t delete_area(area_id) { return B_OK; }
static inline thread_id spawn_kernel_thread(int32 (*)(void*), const char*,
	int32, void*) { return 1; }
static inline status_t resume_thread(thread_id) { return B_OK; }
static inline status_t wait_for_thread(thread_id, int32*) { return B_OK; }
static inline status_t install_io_interrupt_handler(int32, int32 (*)(void*),
	void*, uint32) { return B_OK; }
static inline status_t remove_io_interrupt_handler(int32, int32 (*)(void*),
	void*) { return B_OK; }
static inline bigtime_t system_time() { return 0; }
void snooze(bigtime_t time);
void snooze_until(bigtime_t time, int timebase);
static inline void spin(bigtime_t) {}


struct generic_io_vec {
	generic_addr_t	base;
	generic_size_t	length;
};

static inline status_t
generic_memcpy(generic_addr_t to, bool, generic_addr_t from, bool, size_t size)
{
	memcpy((void*)to, (void*)from, size);
	return B_OK;
}


// #pragma mark - device manager and PCI


struct module_info { const char* name; uint32 flags; void* ops; };
struct module_dependency { const char* name; module_info** module; };
struct device_node;
struct device_attr {
	const char* name;
	uint32 type;
	union { const char* string; uint32 ui32; uint16 ui16; } value;
};
struct driver_module_info {
	module_info info;
	float (*supports_device)(device_node*);
	status_t (*register_device)(device_node*);
	status_t (*init_driver)(device_node*, void**);
	void (*uninit_driver)(void*);
	status_t (*register_child_devices)(void*);
	status_t (*rescan_child_devices)(void*);
	void (*device_removed)(void*);
};
struct usb_bus_interface { driver_module_info info; };
struct device_manager_info {
	device_node* (*get_parent_node)(device_node*);
	device_node* (*get_root_node)();
	status_t (*find_child_node)(device_node*, const device_attr*, device_node**);
	void (*put_node)(device_node*);
	status_t (*get_driver)(device_node*, driver_module_info**, void**);
	status_t (*register_node)(device_node*, const char*, const device_attr*,
		const void*, device_node**);
	status_t (*get_attr_string)(device_node*, const char*, const char**, bool);
	status_t (*get_attr_uint16)(device_node*, const char*, uint16*, bool);
};
#define B_DEVICE_PRETTY_NAME "name"
#define B_DEVICE_FIXED_CHILD "child"
#define B_DEVICE_BUS "bus"
#define B_DEVICE_SUB_TYPE "subtype"
#define B_DEVICE_TYPE "type"
#define B_DEVICE_INTERFACE "interface"
#define B_STRING_TYPE 1
#define B_DEVICE_MANAGER_MODULE_NAME "dm"
#define USB_FOR_CONTROLLER_MODULE_NAME "usb"

struct pci_info {
	uint16 vendor_id, device_id;
	uint8 bus, device, function, revision;
	struct { struct {
		uint32 base_registers[6], base_register_sizes[6];
		uint8 interrupt_line;
	} h0; } u;
};
struct pci_device;
struct pci_device_module_info {
	uint8 (*read_io_8)(pci_device*, addr_t);
	uint16 (*read_io_16)(pci_device*, addr_t);
	uint32 (*read_io_32)(pci_device*, addr_t);
	void (*write_io_8)(pci_device*, addr_t, uint8);
	void (*write_io_16)(pci_device*, addr_t, uint16);
	void (*write_io_32)(pci_device*, addr_t, uint32);
	uint32 (*read_pci_config)(pci_device*, uint16, uint8);
	void (*write_pci_config)(pci_device*, uint16, uint8, uint32);
	uint32 (*get_msi_count)(pci_device*);
	status_t (*configure_msi)(pci_device*, uint32, uint32*);
	status_t (*unconfigure_msi)(pci_device*);
	status_t (*enable_msi)(pci_device*);
	status_t (*disable_msi)(pci_device*);
	void (*get_pci_info)(pci_device*, pci_info*);
};
enum {
	PCI_command = 4, PCI_command_io = 1, PCI_command_memory = 2,
	PCI_command_master = 4, PCI_memory_base = 0x20, PCI_serial_bus = 12, PCI_usb = 3, PCI_usb_uhci = 0
};
#define PCI_address_io_mask 0xfffffffc


// #pragma mark - USB


enum {
	USB_REQTYPE_DEVICE_IN = 0x80
};
struct usb_request_data {
	uint8 RequestType, Request;
	uint16 Value, Index, Length;
};
struct usb_iso_packet_descriptor {
	size_t request_length, actual_length;
	status_t status;
};
struct usb_isochronous_data {
	usb_iso_packet_descriptor* packet_descriptors;
	uint32 packet_count;
	uint32* starting_frame_number;
	uint32 flags;
};
#define USB_ISO_ASAP 1
struct usb_port_status { uint16 status, change; };
enum {
	PORT_RESET = 4, PORT_ENABLE = 1, PORT_POWER = 8, C_PORT_CONNECTION = 16,
	C_PORT_ENABLE, C_PORT_SUSPEND, C_PORT_OVER_CURRENT, C_PORT_RESET,
	PORT_STATUS_CONNECTION = 1, PORT_STATUS_ENABLE = 2,
	PORT_STATUS_SUSPEND = 4, PORT_STATUS_RESET = 0x10,
	PORT_STATUS_POWER = 0x100, PORT_STATUS_LOW_SPEED = 0x200
};
enum {
	USB_OBJECT_PIPE = 1, USB_OBJECT_CONTROL_PIPE = 2,
	USB_OBJECT_INTERRUPT_PIPE = 4, USB_OBJECT_BULK_PIPE = 8,
	USB_OBJECT_ISO_PIPE = 16
};
enum usb_speed { USB_SPEED_LOWSPEED, USB_SPEED_FULLSPEED };
enum usb_change { USB_CHANGE_CREATED, USB_CHANGE_DESTROYED };
typedef void (*usb_callback_func)(void*, status_t, void*, size_t);

class BusManager;


class Stack {
public:
	status_t	AllocateChunk(void** logical, phys_addr_t* physical,
					size_t size);
	status_t	FreeChunk(void* logical, phys_addr_t physical, size_t size);
	void		TriggerExplore() {}
	area_id		AllocateArea(void** logical, phys_addr_t* physical,
					size_t size, const char* name);
};

struct usb_for_controller_interface {
	module_info info;
	status_t (*get_stack)(void**);
};


class Object {
};


class Hub {
public:
	status_t	InitCheck() { return B_OK; }
	void		RegisterNode(device_node*) {}
};


class Pipe : public Object {
public:
	enum pipeDirection { In, Out, Default };

				Pipe(int8 address, uint8 endpoint, size_t packetSize,
						uint32 type = USB_OBJECT_INTERRUPT_PIPE)
					: fType(type), fAddress(address), fEndpoint(endpoint),
						fPacketSize(packetSize), fToggle(false) {}
	uint32		Type() const { return fType; }
	int8		DeviceAddress() const { return fAddress; }
	uint8		EndpointAddress() const { return fEndpoint; }
	usb_speed	Speed() const { return USB_SPEED_FULLSPEED; }
	size_t		MaxPacketSize() const { return fPacketSize; }
	pipeDirection Direction() const { return In; }
	uint8		Interval() const { return 1; }
	bool		DataToggle() const { return fToggle; }
	void		SetDataToggle(bool toggle) { fToggle = toggle; }

private:
	uint32		fType;
	int8		fAddress;
	uint8		fEndpoint;
	size_t		fPacketSize;
	bool		fToggle;
};


class Transfer {
public:
				Transfer(Pipe* pipe, void* data, size_t length,
						usb_callback_func callback, void* cookie,
						size_t fragment = 0)
					: fPipe(pipe), fCallback(callback), fCookie(cookie),
						fFragment(fragment)
					{ fVector.base = (addr_t)data; fVector.length = length;
						sCount++; }
				~Transfer() { sCount--; }
	Pipe*		TransferPipe() const { return fPipe; }
	usb_request_data* RequestData() const { return NULL; }
	usb_isochronous_data* IsochronousData() const { return fIsochronous; }
	void		SetIsochronous(usb_isochronous_data* data)
					{ fIsochronous = data; }
	generic_io_vec* Vector() { return &fVector; }
	size_t		VectorCount() const { return 1; }
	size_t		DataLength() const { return fVector.length; }
	uint16		Bandwidth() const { return 0; }
	bool		IsPhysical() const { return false; }
	bool		IsFragmented() const { return fFragment != 0; }
	void		AdvanceByFragment(size_t size)
					{ fVector.base += size; fVector.length -= size; }
	size_t		FragmentLength() const
					{ return fFragment != 0 && fFragment < fVector.length
						? fFragment : fVector.length; }
	status_t	InitKernelAccess() { return B_OK; }
	status_t	PrepareKernelAccess() { return B_OK; }
	void		SetCallback(usb_callback_func callback, void* cookie)
					{ fCallback = callback; fCookie = cookie; }
	void*		CallbackCookie() const { return fCookie; }
	Transfer*	Next() const { return fNext; }
	void		SetNext(Transfer* next) { fNext = next; }
	void		Finished(uint32 status, size_t length)
					{ fCallback(fCookie, status, (void*)fVector.base, length); }

	static inline int sCount = 0;

private:
	Pipe*		fPipe;
	generic_io_vec fVector;
	usb_callback_func fCallback;
	void*		fCookie;
	size_t		fFragment;
	usb_isochronous_data* fIsochronous = NULL;
	Transfer*	fNext = NULL;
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
	virtual status_t StartDebugTransfer(Transfer*) { return B_ERROR; }
	virtual status_t CheckDebugTransfer(Transfer*) { return B_ERROR; }
	virtual void CancelDebugTransfer(Transfer*) {}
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


#endif	// USB_HOST_USB_PRIVATE_H
