/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Removes network interfaces while multicast groups, routes and other callers
 * still know them (#6621). Started by scripts/test-net-remove.sh, which links
 * R5's real interfaces.cpp, datalink.cpp, routes.cpp, IPv4, IPv6, ARP and
 * NDP with the small replacements in this file. It runs on Linux.
 *
 * - Freed memory is filled with 0xdf and never used again. A pointer that is
 *   read from it cannot be followed, and what is written to it is found at the
 *   end.
 * - The thread that deletes interfaces is not there: finish_removal() does its
 *   work. At every put of a device the test looks at what is locked, and
 *   whether it is "in" the thread that hands out the packets: that one would
 *   wait for itself, or for a thread that waits for the lock.
 * - There is one thread. A lock that is taken twice is a deadlock, and the
 *   order in which locks are taken is checked for the multicast locks.
 * - Two threads at once are not tested here.
 */


#include <net/if.h>
#include <net/if_dl.h>
#include <net/if_types.h>
#include <netinet/in.h>
#include <netinet6/in6.h>
#include <string.h>
#include <sys/sockio.h>

#include <new>

#include <net_datalink.h>
#include <net_datalink_protocol.h>
#include <net_device.h>
#include <net_protocol.h>
#include <net_socket.h>
#include <net_stack.h>

#include <generic_syscall.h>

#include "device_interfaces.h"
#include "domains.h"
#include "interfaces.h"
#include "routes.h"
#include "stack_private.h"


// Not in code from before it was needed.
void delete_removed_interfaces() __attribute__((weak));

extern "C" int printf(const char* format, ...);
extern "C" int snprintf(char* buffer, size_t size, const char* format, ...);
extern "C" void* malloc(size_t size);
extern "C" void exit(int status);
extern "C" int fflush(void* stream);

extern net_protocol_module_info gIPv4Module;
extern net_protocol_module_info gIPv6Module;
extern net_datalink_protocol_module_info gIPv6DataLinkModule;
extern net_datalink_protocol_module_info gDatalinkInterfaceProtocolModule;
extern net_datalink_module_info gNetDatalinkModule;
extern module_dependency ipv4_dependencies[];
extern module_dependency ipv6_dependencies[];
extern module_dependency ndp_dependencies[];
extern module_dependency arp_dependencies[];
extern module_info* arp_modules[];

net_stack_interface_module_info gNetStackInterfaceModule;

static int sFailures;


static void
check(bool condition, const char* what)
{
	printf("%s %s\n", condition ? "PASS" : "FAIL", what);
	fflush(NULL);
	if (!condition)
		sFailures++;
}


static void
fatal(const char* what, const char* name)
{
	printf("FAIL %s: %s\n", what, name);
	fflush(NULL);
	exit(1);
}


// #pragma mark - memory


struct Block {
	Block*	next;
	size_t	size;
	bool	freed;
	uint8	data[] __attribute__((aligned(16)));
};

static Block* sBlocks;


extern "C" void*
test_malloc(size_t size)
{
	Block* block = (Block*)malloc(sizeof(Block) + size);
	block->next = sBlocks;
	block->size = size;
	block->freed = false;
	memset(block->data, 0xa5, size);
	sBlocks = block;
	return block->data;
}


extern "C" void
test_free(void* address)
{
	if (address == NULL)
		return;

	Block* block = (Block*)((uint8*)address - offsetof(Block, data));
	if (block->freed)
		fatal("freed twice", "a block of memory");
	block->freed = true;
	memset(block->data, 0xdf, block->size);
}


extern "C" void*
test_realloc(void* address, size_t size)
{
	void* target = test_malloc(size);
	if (address != NULL) {
		Block* block = (Block*)((uint8*)address - offsetof(Block, data));
		memcpy(target, address, block->size < size ? block->size : size);
		test_free(address);
	}
	return target;
}


static bool
freed_memory_is_untouched()
{
	for (Block* block = sBlocks; block != NULL; block = block->next) {
		for (size_t i = 0; block->freed && i < block->size; i++) {
			if (block->data[i] != 0xdf)
				return false;
		}
	}
	return true;
}


const std::nothrow_t std::nothrow = std::nothrow_t();

void* operator new(size_t size) { return test_malloc(size); }
void* operator new[](size_t size) { return test_malloc(size); }
void* operator new(size_t size, const std::nothrow_t&) noexcept
	{ return test_malloc(size); }
void* operator new[](size_t size, const std::nothrow_t&) noexcept
	{ return test_malloc(size); }
void operator delete(void* address) noexcept { test_free(address); }
void operator delete(void* address, size_t) noexcept { test_free(address); }
void operator delete[](void* address) noexcept { test_free(address); }
void operator delete[](void* address, size_t) noexcept { test_free(address); }
extern "C" void __cxa_pure_virtual() { fatal("called", "a pure virtual"); }


// #pragma mark - locks


struct Lock {
	const void*	address;
	const char*	name;
	bool		recursive;
	bool		alive;
	int32		held;
};

static Lock sLocks[4096];
static int32 sLockCount;
static bool sAfter[4096][4096];
	// [a][b]: b was taken while a was held


static int32
find_lock(const void* address)
{
	for (int32 i = sLockCount - 1; i >= 0; i--) {
		if (sLocks[i].address == address)
			return i;
	}
	fatal("not a lock", "unknown address");
	return -1;
}


static void
add_lock(const void* address, const char* name, bool recursive)
{
	if (sLockCount == 4096)
		fatal("too many locks", name);
	char* copy = (char*)malloc(strlen(name) + 1);
	strcpy(copy, name);
	sLocks[sLockCount++] = (Lock){address, copy, recursive, true, 0};
	// sLocks keeps the copy until the program ends.
	// cppcheck-suppress memleak
}


static void
take_lock(const void* address)
{
	int32 index = find_lock(address);
	Lock& lock = sLocks[index];
	if (!lock.alive)
		fatal("taken after it was destroyed", lock.name);
	if (lock.held > 0 && !lock.recursive)
		fatal("deadlock, taken twice", lock.name);
	if (lock.held++ > 0)
		return;
	for (int32 i = 0; i < sLockCount; i++) {
		if (sLocks[i].held > 0 && i != index)
			sAfter[i][index] = true;
	}
}


static void
leave_lock(const void* address)
{
	Lock& lock = sLocks[find_lock(address)];
	if (lock.held-- <= 0)
		fatal("unlocked, but not locked", lock.name);
}


static void
destroy_lock(const void* address)
{
	Lock& lock = sLocks[find_lock(address)];
	if (lock.held > 0)
		fatal("destroyed while it is held", lock.name);
	lock.alive = false;
}


static const char*
held_lock()
{
	for (int32 i = 0; i < sLockCount; i++) {
		if (sLocks[i].held > 0
			&& strcmp(sLocks[i].name, "net delete interfaces") != 0)
			return sLocks[i].name;
	}
	return NULL;
}


static bool
reaches(int32 from, int32 to, bool* seen)
{
	for (int32 i = 0; i < sLockCount; i++) {
		if (!sAfter[from][i] || seen[i])
			continue;
		if (i == to)
			return true;
		seen[i] = true;
		if (reaches(i, to, seen))
			return true;
	}
	return false;
}


static bool
lock_order_is_right(const char* name)
{
	bool right = true;
	for (int32 i = 0; i < sLockCount; i++) {
		static bool seen[4096];
		memset(seen, 0, sizeof(seen));
		if (strcmp(sLocks[i].name, name) != 0 || !reaches(i, i, seen))
			continue;
		right = false;
		for (int32 j = 0; j < sLockCount; j++) {
			if (sAfter[i][j])
				printf("INFO then %s\n", sLocks[j].name);
			if (sAfter[j][i])
				printf("INFO first %s\n", sLocks[j].name);
		}
	}
	return right;
}


extern "C" {


void mutex_init(mutex* lock, const char* name) { add_lock(lock, name, false); }
void mutex_init_etc(mutex* lock, const char* name, uint32)
	{ add_lock(lock, name, false); }
void mutex_destroy(mutex* lock) { destroy_lock(lock); }
status_t mutex_lock(mutex* lock) { take_lock(lock); return B_OK; }
void mutex_unlock(mutex* lock) { leave_lock(lock); }
void recursive_lock_init(recursive_lock* lock, const char* name)
	{ add_lock(lock, name, true); }
void recursive_lock_destroy(recursive_lock* lock) { destroy_lock(lock); }
status_t recursive_lock_lock(recursive_lock* lock)
	{ take_lock(lock); return B_OK; }
void recursive_lock_unlock(recursive_lock* lock) { leave_lock(lock); }


// #pragma mark - other parts of the kernel


uid_t test_geteuid() { return 0; }
void test_debugger(const char* text) { fatal("debugger", text); }
void panic(const char* text, ...) { fatal("panic", text); }
bigtime_t system_time() { static bigtime_t sTime; return ++sTime; }
thread_id find_thread(const char*) { return 1; }
thread_id spawn_kernel_thread(thread_func, const char*, int32, void*)
	{ return 2; }
status_t resume_thread(thread_id) { return B_OK; }
sem_id create_sem(int32, const char*) { return 3; }
status_t release_sem_etc(sem_id, int32, uint32) { return B_OK; }
void dprintf(const char*, ...) {}
void kprintf(const char*, ...) {}
int add_debugger_command(const char*, debugger_command_hook, const char*)
	{ return 0; }
int remove_debugger_command(const char*, debugger_command_hook) { return 0; }
status_t get_module(const char*, module_info**) { return B_OK; }
status_t put_module(const char*) { return B_OK; }
status_t register_generic_syscall(const char*, syscall_hook, uint32, uint32)
	{ return B_OK; }
status_t unregister_generic_syscall(const char*, uint32) { return B_OK; }
unsigned int secure_random_value() { return 4; }


status_t
user_memcpy(void* to, const void* from, size_t size)
{
	memcpy(to, from, size);
	return B_OK;
}


void
list_init(struct list* list)
{
	list->link.next = list->link.prev = &list->link;
	list->offset = 0;
}


void
list_add_item(struct list* list, void* item)
{
	list_link* link = (list_link*)item;
	link->next = &list->link;
	link->prev = list->link.prev;
	list->link.prev->next = link;
	list->link.prev = link;
}


void
list_remove_item(struct list*, void* item)
{
	list_link* link = (list_link*)item;
	link->next->prev = link->prev;
	link->prev->next = link->next;
}


void*
list_get_next_item(struct list* list, void* item)
{
	list_link* link = item == NULL ? list->link.next : ((list_link*)item)->next;
	return link == &list->link ? NULL : link;
}


}	// extern "C"


status_t notify_interface_added(net_interface*) { return B_OK; }
status_t notify_interface_changed(net_interface*, uint32, uint32)
	{ return B_OK; }

static int32 sRemovedNotes;

status_t
notify_interface_removed(net_interface*)
{
	sRemovedNotes++;
	return B_OK;
}


// #pragma mark - devices


static const int kGroups = 64;

struct Device : net_device {
	bool		present;
	sockaddr_dl	groups[kGroups];
	int32		groupCount;
	int32		handlers[8];
	int32		handlerCount;
};

static const int32 kDevices = 64;
static net_device_interface* sDevices[kDevices];
static int32 sDevicesGone;
static bool sInConsumer;
static const char* sWrongPut;
static net_device_module_info sDeviceModule;


static status_t
device_add_multicast(net_device* _device, const sockaddr* address)
{
	Device* device = static_cast<Device*>(_device);
	if ((device->flags & IFF_UP) == 0)
		return B_FILE_ERROR;
	if (device->groupCount == kGroups)
		return B_NO_MEMORY;
	device->groups[device->groupCount++] = *(const sockaddr_dl*)address;
	return B_OK;
}


static status_t
device_remove_multicast(net_device* _device, const sockaddr* _address)
{
	const sockaddr_dl* address = (const sockaddr_dl*)_address;
	Device* device = static_cast<Device*>(_device);
	if ((device->flags & IFF_UP) == 0)
		return B_FILE_ERROR;
	for (int32 i = 0; i < device->groupCount; i++) {
		if (memcmp(LLADDR(&device->groups[i]), LLADDR(address), 6) != 0)
			continue;
		device->groups[i] = device->groups[--device->groupCount];
		return B_OK;
	}
	return B_BAD_VALUE;
}


static status_t
device_control(net_device*, int32, void*, size_t)
{
	return B_NOT_SUPPORTED;
}


net_device_interface*
get_device_interface(const char* name, bool)
{
	int32 free = -1;
	for (int32 i = 0; i < kDevices; i++) {
		if (sDevices[i] == NULL)
			free = i;
		else if (strcmp(sDevices[i]->device->name, name) == 0)
			return acquire_device_interface(sDevices[i]);
	}

	if (free < 0) {
		fatal("too many devices", name);
		return NULL;
	}

	static uint32 sIndex = 100;
	Device* device = new Device;
	memset((void*)device, 0, sizeof(Device));
	device->module = &sDeviceModule;
	strcpy(device->name, name);
	device->index = ++sIndex;
	device->type = IFT_ETHER;
	device->flags = IFF_BROADCAST | IFF_MULTICAST;
	device->mtu = 1500;
	device->address.length = 6;
	device->address.data[5] = sIndex;

	net_device_interface* interface = new net_device_interface;
	interface->device = device;
	interface->ref_count = 1;
	interface->up_count = 0;
	interface->busy = false;
	interface->monitor_count = 0;
	sDevices[free] = interface;
	return interface;
}


net_device_interface*
acquire_device_interface(net_device_interface* interface)
{
	interface->ref_count++;
	return interface;
}


void
put_device_interface(net_device_interface* interface)
{
	if (interface == NULL)
		return;
	if (sInConsumer)
		sWrongPut = "the thread of the device";
	else if (held_lock() != NULL)
		sWrongPut = held_lock();
	if (--interface->ref_count > 0)
		return;

	if ((interface->device->flags & IFF_UP) != 0)
		fatal("removed while it is up", interface->device->name);
	for (int32 i = 0; i < kDevices; i++) {
		if (sDevices[i] == interface)
			sDevices[i] = NULL;
	}
	delete static_cast<Device*>(interface->device);
	delete interface;
	sDevicesGone++;
}


status_t
up_device_interface(net_device_interface* interface)
{
	interface->up_count++;
	interface->device->flags |= IFF_UP;
	return B_OK;
}


void
down_device_interface(net_device_interface* interface)
{
	interface->device->flags &= ~IFF_UP;
	static_cast<Device*>(interface->device)->groupCount = 0;
}


/*!	As in device_interfaces.cpp: one handler for each type of packet, so a
	second interface on the same device cannot be made while the first exists.
*/
static status_t
add_handler(net_device* _device, int32 type)
{
	Device* device = static_cast<Device*>(_device);
	for (int32 i = 0; i < device->handlerCount; i++) {
		if (device->handlers[i] == type)
			return B_ERROR;
	}
	device->handlers[device->handlerCount++] = type;
	return B_OK;
}


static status_t
add_plain_handler(net_device* device, int32 type, net_receive_func, void*)
{
	return add_handler(device, type);
}


static status_t
add_domain_handler(net_device* device, int32 type, net_domain*)
{
	return add_handler(device, type);
}


static status_t
remove_handler(net_device* _device, int32 type)
{
	Device* device = static_cast<Device*>(_device);
	for (int32 i = 0; i < device->handlerCount; i++) {
		if (device->handlers[i] == type) {
			device->handlers[i] = device->handlers[--device->handlerCount];
			return B_OK;
		}
	}
	return B_BAD_VALUE;
}


// #pragma mark - the network stack


static net_domain_private* sDomains[2];
static net_stack_module_info sStack;
static net_buffer_module_info sBuffers;
static net_socket_module_info sSockets;


static status_t
test_register_domain(int family, const char* name,
	net_protocol_module_info* module, net_address_module_info* addressModule,
	net_domain** _domain)
{
	net_domain_private* domain = new net_domain_private;
	domain->family = family;
	domain->name = name;
	domain->module = module;
	domain->address_module = addressModule;
	recursive_lock_init(&domain->lock, name);
	sDomains[family == AF_INET ? 0 : 1] = domain;
	*_domain = domain;
	return B_OK;
}


net_domain*
get_domain(int family)
{
	if (family == AF_INET)
		return sDomains[0];
	return family == AF_INET6 ? sDomains[1] : NULL;
}


status_t
get_domain_datalink_protocols(Interface* interface, net_domain* domain)
{
	domain_datalink* datalink = interface->DomainDatalink(domain->family);
	net_datalink_protocol_module_info* infos[2] = {
		domain->family == AF_INET6 ? &gIPv6DataLinkModule
			: (net_datalink_protocol_module_info*)arp_modules[0],
		&gDatalinkInterfaceProtocolModule};

	net_datalink_protocol* last = NULL;
	for (int32 i = 0; i < 2; i++) {
		net_datalink_protocol* protocol;
		status_t status = infos[i]->init_protocol(interface, domain, &protocol);
		if (status != B_OK)
			return status;
		protocol->module = infos[i];
		protocol->interface = interface;
		protocol->domain = domain;
		protocol->next = NULL;
		if (last == NULL) {
			datalink->first_protocol = protocol;
			datalink->first_info = infos[i];
		} else
			last->next = protocol;
		last = protocol;
	}
	return B_OK;
}


status_t
put_domain_datalink_protocols(Interface* interface, net_domain* domain)
{
	domain_datalink* datalink = interface->DomainDatalink(domain->family);
	net_datalink_protocol* protocol = datalink->first_protocol;
	while (protocol != NULL) {
		net_datalink_protocol* next = protocol->next;
		protocol->module->uninit_protocol(protocol);
		protocol = next;
	}
	return B_OK;
}


static status_t
test_register_protocols(int, int, int, ...)
{
	return B_OK;
}


static status_t
test_register_receiving(int, int, const char*)
{
	return B_OK;
}


static void
test_init_timer(net_timer* timer, net_timer_func hook, void* data)
{
	timer->hook = hook;
	timer->data = data;
}


static net_buffer* test_no_buffer(size_t) { return NULL; }
	// ARP does not announce the address then
static void test_set_timer(net_timer*, bigtime_t) {}
static bool test_cancel_timer(net_timer*) { return true; }
static status_t test_wait_for_timer(net_timer*) { return B_OK; }


static void
fill_dependencies(module_dependency* dependencies)
{
	for (; dependencies->name != NULL; dependencies++) {
		module_info* module = NULL;
		if (strcmp(dependencies->name, NET_STACK_MODULE_NAME) == 0)
			module = &sStack.info;
		else if (strcmp(dependencies->name, NET_BUFFER_MODULE_NAME) == 0)
			module = &sBuffers.info;
		else if (strcmp(dependencies->name, NET_DATALINK_MODULE_NAME) == 0)
			module = &gNetDatalinkModule.info;
		else if (strcmp(dependencies->name, NET_SOCKET_MODULE_NAME) == 0)
			module = &sSockets.info;
		else if (strcmp(dependencies->name, "network/protocols/ipv6/v1") == 0)
			module = &gIPv6Module.info;
		else
			fatal("unknown module", dependencies->name);
		*dependencies->info = module;
	}
}


static void
start()
{
	sDeviceModule.add_multicast = device_add_multicast;
	sDeviceModule.remove_multicast = device_remove_multicast;
	sDeviceModule.control = device_control;
	gNetStackInterfaceModule.info.name = "interface";
	sBuffers.create = test_no_buffer;

	sStack.register_domain = test_register_domain;
	sStack.get_domain = get_domain;
	sStack.register_domain_protocols = test_register_protocols;
	sStack.register_domain_receiving_protocol = test_register_receiving;
	sStack.register_domain_device_handler = add_domain_handler;
	sStack.register_device_handler = add_plain_handler;
	sStack.unregister_device_handler = remove_handler;
	sStack.init_timer = test_init_timer;
	sStack.set_timer = test_set_timer;
	sStack.cancel_timer = test_cancel_timer;
	sStack.wait_for_timer = test_wait_for_timer;
#ifndef OLD_SOURCE
	sStack.add_interface_listener = add_interface_listener;
	sStack.remove_interface_listener = remove_interface_listener;
#endif

	init_interfaces();
	fill_dependencies(ipv4_dependencies);
	fill_dependencies(ipv6_dependencies);
	fill_dependencies(ndp_dependencies);
	fill_dependencies(arp_dependencies);
	if (gIPv4Module.info.std_ops(B_MODULE_INIT) != B_OK
		|| gIPv6Module.info.std_ops(B_MODULE_INIT) != B_OK
		|| arp_modules[0]->std_ops(B_MODULE_INIT) != B_OK
		|| gIPv6DataLinkModule.info.std_ops(B_MODULE_INIT) != B_OK)
		fatal("did not start", "a protocol");
}


// #pragma mark - what programs do


static void
set_address(sockaddr_storage& storage, int family, uint8 last)
{
	memset(&storage, 0, sizeof(storage));
	if (family == AF_INET) {
		sockaddr_in* address = (sockaddr_in*)&storage;
		address->sin_len = sizeof(sockaddr_in);
		address->sin_family = AF_INET;
		address->sin_addr.s_addr = htonl(0x0a000200 | last);
	} else {
		sockaddr_in6* address = (sockaddr_in6*)&storage;
		address->sin6_len = sizeof(sockaddr_in6);
		address->sin6_family = AF_INET6;
		address->sin6_addr.s6_addr[0] = 0xfe;
		address->sin6_addr.s6_addr[1] = 0x80;
		address->sin6_addr.s6_addr[15] = last;
	}
}


static void
finish_removal()
{
	if (delete_removed_interfaces != NULL)
		delete_removed_interfaces();
}


static status_t
add_address(const char* name, int family, uint8 last)
{
	net_domain_private* domain = (net_domain_private*)get_domain(family);
	ifaliasreq request;
	memset(&request, 0, sizeof(request));
	strcpy(request.ifra_name, name);
	set_address(request.ifra_addr, family, last);

	Interface* interface = get_interface(domain, name);
	if (interface != NULL) {
		status_t status = add_interface_address(interface, domain, request);
		interface->ReleaseReference();
		return status;
	}

	net_device_interface* device = get_device_interface(name);
	status_t status = add_interface(name, domain, request, device);
	put_device_interface(device);
	return status;
}


static status_t
bring_up(const char* name)
{
	net_domain* domain = get_domain(AF_INET);
	Interface* interface = get_interface(domain, name);
	if (interface == NULL)
		return B_DEVICE_NOT_FOUND;
	ifreq request;
	memset(&request, 0, sizeof(request));
	request.ifr_flags = IFF_UP;
	status_t status = interface->Control(domain, SIOCSIFFLAGS, request,
		&request, sizeof(request));
	interface->ReleaseReference();
	return status;
}


/*!	A card as net_server sets it up: up, then an address of each family. */
static status_t
add_card(const char* name, uint8 last)
{
	status_t status = add_address(name, AF_INET, last);
	if (status == B_OK)
		status = bring_up(name);
	if (status == B_OK)
		status = add_address(name, AF_INET6, last);
	return status;
}


static uint32
index_of(const char* name)
{
	Interface* interface = get_interface(get_domain(AF_INET), name);
	if (interface == NULL)
		return 0;
	uint32 index = interface->index;
	interface->ReleaseReference();
	return index;
}


static bool
remove_card(const char* name)
{
	Interface* interface = get_interface(get_domain(AF_INET), name);
	if (interface == NULL)
		return false;
	remove_interface(interface);
	interface->ReleaseReference();
	finish_removal();
	return true;
}


static net_protocol*
open_socket(int family)
{
	net_socket* socket = (net_socket*)test_malloc(sizeof(net_socket));
	memset((void*)socket, 0, sizeof(net_socket));
	socket->family = family;
	socket->type = SOCK_DGRAM;
	net_protocol_module_info* module
		= family == AF_INET ? &gIPv4Module : &gIPv6Module;
	net_protocol* protocol = module->init_protocol(socket);
	protocol->module = module;
	protocol->socket = socket;
	protocol->next = NULL;
	return protocol;
}


static void
close_socket(net_protocol* protocol)
{
	net_socket* socket = protocol->socket;
	protocol->module->uninit_protocol(protocol);
	test_free(socket);
}


static status_t
change_group(net_protocol* protocol, uint32 interface, uint8 last, bool join)
{
	if (protocol->socket->family == AF_INET) {
		group_req request;
		memset(&request, 0, sizeof(request));
		request.gr_interface = interface;
		sockaddr_in* group = (sockaddr_in*)&request.gr_group;
		group->sin_len = sizeof(sockaddr_in);
		group->sin_family = AF_INET;
		group->sin_addr.s_addr = htonl(0xe0000000 | last);
		return protocol->module->setsockopt(protocol, IPPROTO_IP,
			join ? MCAST_JOIN_GROUP : MCAST_LEAVE_GROUP, &request,
			sizeof(request));
	}

	ipv6_mreq request;
	memset(&request, 0, sizeof(request));
	request.ipv6mr_interface = interface;
	request.ipv6mr_multiaddr.s6_addr[0] = 0xff;
	request.ipv6mr_multiaddr.s6_addr[1] = 0x02;
	request.ipv6mr_multiaddr.s6_addr[15] = last;
	return protocol->module->setsockopt(protocol, IPPROTO_IPV6,
		join ? IPV6_JOIN_GROUP : IPV6_LEAVE_GROUP, &request, sizeof(request));
}


// #pragma mark - tests


/*!	The report: net_server stops, both cards go, and net_server starts again.
	With \a keepOpen the sockets are closed only after the cards went.
*/
static void
test_restart(int family, bool keepOpen)
{
	const char* v = family == AF_INET ? "IPv4" : "IPv6";
	printf("INFO %s, sockets closed %s the cards\n", v,
		keepOpen ? "after" : "before");
	fflush(NULL);

	bool added = true;
	bool joined = true;
	bool gone = true;
	for (int32 round = 0; round < 6; round++) {
		added &= add_card("/dev/net/a/0", 10) == B_OK;
		added &= add_card("/dev/net/b/0", 11) == B_OK;
		if (!added)
			break;

		net_protocol* sockets[4];
		for (int32 i = 0; i < 4; i++) {
			sockets[i] = open_socket(family);
			for (uint8 group = 1; group < 12; group++) {
				joined &= change_group(sockets[i], index_of("/dev/net/a/0"),
					group, true) == B_OK;
				joined &= change_group(sockets[i], index_of("/dev/net/b/0"),
					group, true) == B_OK;
			}
			joined &= change_group(sockets[i], index_of("/dev/net/b/0"), 3,
				false) == B_OK;
		}
		int32 before = sDevicesGone;
		if (!keepOpen) {
			for (int32 i = 0; i < 4; i++)
				close_socket(sockets[i]);
		}
		remove_card("/dev/net/a/0");
		remove_card("/dev/net/b/0");
		gone &= sDevicesGone == before + 2;
		if (keepOpen) {
			// two are closed while the new cards are there
			close_socket(sockets[0]);
			close_socket(sockets[1]);
			added &= add_card("/dev/net/a/0", 12) == B_OK;
			if (added) {
				joined &= change_group(sockets[2], index_of("/dev/net/a/0"), 1,
					true) == B_OK;
			}
			close_socket(sockets[2]);
			remove_card("/dev/net/a/0");
			close_socket(sockets[3]);
		}
	}
	check(added, "the cards can be added again");
	check(joined, "groups can be joined on them");
	check(gone, "a card that is removed is really gone");
}


static void
test_twice()
{
	add_card("/dev/net/c/0", 20);
	Interface* interface = get_interface(get_domain(AF_INET), "/dev/net/c/0");
	net_protocol* v4 = open_socket(AF_INET);
	net_protocol* v6 = open_socket(AF_INET6);
	uint32 index = interface->index;
	int32 gone = sDevicesGone;
	int32 notes = sRemovedNotes;

	interface->AcquireReference();
	remove_interface(interface);
#ifndef OLD_SOURCE
	remove_interface(interface);
	check(sRemovedNotes == notes + 1, "removed twice counts once");
#endif
	check(change_group(v4, index, 1, true) != B_OK
		&& change_group(v6, index, 1, true) != B_OK,
		"no group on a removed interface");

	// somebody looked it up just before it was removed
	sockaddr_storage address;
	set_address(address, AF_INET, 21);
	check(gNetDatalinkModule.join_multicast(interface, get_domain(AF_INET),
		(sockaddr*)&address) != B_OK, "nor by an old pointer");
	ifaliasreq request;
	memset(&request, 0, sizeof(request));
	set_address(request.ifra_addr, AF_INET, 21);
	check(add_interface_address(interface,
		(net_domain_private*)get_domain(AF_INET), request) != B_OK,
		"no address on a removed interface");
	ifreq flags;
	memset(&flags, 0, sizeof(flags));
	flags.ifr_flags = IFF_UP;
	interface->Control(get_domain(AF_INET), SIOCSIFFLAGS, flags, &flags,
		sizeof(flags));
	check((interface->flags & IFF_UP) == 0, "a removed interface stays down");

	interface->ReleaseReference();
	check(sDevicesGone == gone, "a reference keeps it");
	interface->ReleaseReference();
	finish_removal();
	check(sDevicesGone == gone + 1, "until the last one is put");
	close_socket(v4);
	close_socket(v6);
}


static void
test_direct_route()
{
	add_card("/dev/net/d/0", 30);
	Interface* interface = get_interface(get_domain(AF_INET6), "/dev/net/d/0");
	uint32 device = interface->device->index;
	interface->ReleaseReference();
	int32 gone = sDevicesGone;

	// a program is sending on the device, and a packet waits in a queue
	net_route* route;
	if (get_device_route(get_domain(AF_INET6), device, &route) != B_OK)
		fatal("no route", "of the device");
	InterfaceAddress* queued = (InterfaceAddress*)route->interface_address;
	queued->AcquireReference();

	remove_card("/dev/net/d/0");
	check(sDevicesGone == gone, "the route of a device keeps the interface");
	if (sDevicesGone == gone) {
		check(strcmp(route->interface_address->interface->name, "/dev/net/d/0")
			== 0, "and can still be used");
		put_route(get_domain(AF_INET6), route);
		check(sDevicesGone == gone, "a packet in a queue keeps it, too");
		queued->ReleaseReference();
		finish_removal();
	}
	check(sDevicesGone == gone + 1, "it goes with the last of them");
}


static void
test_never_up()
{
	int32 gone = sDevicesGone;
	bool added = add_address("/dev/net/e/0", AF_INET, 40) == B_OK;
	remove_card("/dev/net/e/0");
	check(added && sDevicesGone == gone + 1,
		"an interface that was never up goes, with its routes");
}


static int32
count_handlers(const char* name)
{
	Interface* interface = get_interface(get_domain(AF_INET), name);
	if (interface == NULL)
		return -1;
	int32 count = static_cast<Device*>(interface->device)->handlerCount;
	interface->ReleaseReference();
	return count;
}


/*!	A connection is open, or a packet was not read yet: both have a reference
	to an address of the card, for as long as they want.
*/
static void
test_still_used(int family)
{
	const char* name = "/dev/net/f/0";
	add_card(name, 50);
	int32 handlers = count_handlers(name);
	sockaddr_storage storage;
	set_address(storage, family, 50);
	InterfaceAddress* used = get_interface_address((sockaddr*)&storage);
	if (used == NULL)
		fatal("no address", name);

	int32 gone = sDevicesGone;
	remove_card(name);
	check(sDevicesGone == gone, family == AF_INET
		? "an IPv4 address in use keeps the old interface"
		: "an IPv6 address in use keeps the old interface");
	check(add_card(name, 51) == B_OK, "the card can be added again meanwhile");
	check(count_handlers(name) == handlers, "it receives packets");
	used->ReleaseReference();
	finish_removal();
	check(count_handlers(name) == handlers,
		"also after the old interface is gone");
	remove_card(name);
	check(sDevicesGone == gone + 1, "and it can be removed");
}


/*!	A TCP connection has a route. It is closed after the card was added again,
	and the old interface goes with it.
*/
static void
test_held_route(int family)
{
	const char* name = "/dev/net/g/0";
	add_card(name, 60);
	sockaddr_storage storage;
	set_address(storage, family, 60);
	net_domain* domain = get_domain(family);
	net_route* route = get_route(domain, (sockaddr*)&storage);
	if (route == NULL)
		fatal("no route", name);

	remove_card(name);
	check(add_card(name, 61) == B_OK, "a connection is open, and the card "
		"can be added again");
	sWrongPut = NULL;
	put_route(domain, route);
	finish_removal();
	check(sWrongPut == NULL, "no lock is held when the old interface goes");
	if (sWrongPut != NULL)
		printf("INFO held: %s\n", sWrongPut);

	remove_card(name);
}


/*!	A packet has the last reference, and is freed in the thread that hands out
	the packets of this device.
*/
static void
test_last_in_consumer()
{
	const char* name = "/dev/net/h/0";
	add_card(name, 70);
	sockaddr_storage storage;
	set_address(storage, AF_INET, 70);
	InterfaceAddress* packet = get_interface_address((sockaddr*)&storage);
	remove_card(name);

	int32 gone = sDevicesGone;
	sWrongPut = NULL;
	sInConsumer = true;
	packet->ReleaseReference();
	sInConsumer = false;
	finish_removal();
	check(sWrongPut == NULL, "the thread of a device does not free the device");
	check(sDevicesGone == gone + 1, "but it is freed");
}


/*!	Somebody found the address just before the interface was removed, and adds
	its routes just after that.
*/
static void
test_late_route(int family)
{
	const char* name = "/dev/net/i/0";
	net_domain_private* domain = (net_domain_private*)get_domain(family);
	uint32 before = route_table_size(domain);
	add_card(name, 80);
	sockaddr_storage storage;
	set_address(storage, family, 80);
	InterfaceAddress* address = get_interface_address((sockaddr*)&storage);
	remove_card(name);
	address->AddDefaultRoutes(SIOCSIFADDR);
	check(route_table_size(domain) == before,
		"no route to an interface that is gone");

	int32 gone = sDevicesGone;
	address->ReleaseReference();
	finish_removal();
	check(sDevicesGone == gone + 1, "and no route keeps it");
}


static void
test_many_cards()
{
	char name[IF_NAMESIZE];
	bool added = true;
	for (int32 i = 0; i < 40; i++) {
		snprintf(name, sizeof(name), "/dev/net/m/%d", (int)i);
		added &= add_card(name, 100 + i) == B_OK;
	}
	// the last one is still used when it is removed
	sockaddr_storage storage;
	set_address(storage, AF_INET, 139);
	InterfaceAddress* used = get_interface_address((sockaddr*)&storage);
	remove_card(name);
	added &= add_card(name, 140) == B_OK;
	check(added, "card number 40 can be added again, too");
	used->ReleaseReference();
	for (int32 i = 0; i < 40; i++) {
		snprintf(name, sizeof(name), "/dev/net/m/%d", (int)i);
		remove_card(name);
	}
}


/*!	Without an argument all tests run. The name of one runs that alone, to see
	what each of them does with older code.
*/
int
main(int argc, char** argv)
{
	const char* only = argc > 1 ? argv[1] : "";
	bool all = only[0] == '\0';
	start();
	if (all || strcmp(only, "ipv6") == 0) {
		test_restart(AF_INET6, false);
		test_restart(AF_INET6, true);
	}
	if (all || strcmp(only, "ipv4") == 0) {
		test_restart(AF_INET, false);
		test_restart(AF_INET, true);
	}
	if (all || strcmp(only, "twice") == 0)
		test_twice();
	if (all || strcmp(only, "route") == 0)
		test_direct_route();
	if (all || strcmp(only, "down") == 0)
		test_never_up();
	if (all || strcmp(only, "used") == 0) {
		test_still_used(AF_INET);
		test_still_used(AF_INET6);
	}
	if (all || strcmp(only, "held") == 0) {
		test_held_route(AF_INET);
		test_held_route(AF_INET6);
	}
	if (all || strcmp(only, "consumer") == 0)
		test_last_in_consumer();
	if (all || strcmp(only, "late") == 0) {
		test_late_route(AF_INET);
		test_late_route(AF_INET6);
	}
	if (all || strcmp(only, "many") == 0)
		test_many_cards();
	check(freed_memory_is_untouched(), "nothing writes to freed memory");
	check(lock_order_is_right("IPv4 multicast groups"),
		"the IPv4 multicast lock is taken in one order");
	check(lock_order_is_right("IPv6 multicast groups"),
		"the IPv6 multicast lock is taken in one order");
	if (sFailures == 0)
		printf("all passed\n");
	else
		printf("%d failed\n", (int)sFailures);
	return sFailures == 0 ? 0 : 1;
}
