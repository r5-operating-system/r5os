/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	A driver that keeps the computer awake when it is told to, for the sleep
	test (docs/POWER.md, section 6, "Test in QEMU"). It is in no image:
	scripts/qemu-stability-tests.py copies it into its own copy of one.

	A word written to /dev/misc/r5_sleep_test says what it does from then on:

	off		sleeps and wakes like any other
	refuse	its sleep check says no, before the programs hear of the sleep
	hook	its registered hook fails, before the device tree sleeps
	tree	its driver in the device tree fails. It is the last of the tree, so
			every other device sleeps by then
	late	the same driver needs longer than R5_SLEEP_HOOK_LIMIT, and does fall
			asleep after that

	Reading it gives two pairs of numbers, how often each of the two went to
	sleep and was woken: "hook 3 3 tree 2 2".
*/


#include <stdio.h>
#include <string.h>

#include <Drivers.h>
#include <KernelExport.h>
#include <device_manager.h>

#include <r5_sleep.h>


#define DRIVER_MODULE_NAME	"drivers/misc/r5_sleep_test/driver_v1"
#define TREE_MODULE_NAME	"drivers/misc/r5_sleep_test/tree_v1"
#define DEVICE_MODULE_NAME	"drivers/misc/r5_sleep_test/device_v1"

enum {
	MODE_OFF,
	MODE_REFUSE,
	MODE_HOOK,
	MODE_TREE,
	MODE_LATE,

	MODE_COUNT
};

static const char* const kModes[MODE_COUNT] = {
	"off", "refuse", "hook", "tree", "late"
};

static device_manager_info* sDeviceManager;
static int32 sMode;
static int32 sHookSlept;
static int32 sHookWoke;
static int32 sTreeSlept;
static int32 sTreeWoke;


static status_t
sleep_check(void* /*cookie*/, char* reason, size_t size)
{
	if (atomic_get(&sMode) != MODE_REFUSE)
		return B_OK;
	r5_sleep_refuse(reason, size, "the test driver refuses");
	return B_NOT_SUPPORTED;
}


static status_t
sleep_hook(void* /*cookie*/, bool resume)
{
	if (resume) {
		atomic_add(&sHookWoke, 1);
		return B_OK;
	}
	if (atomic_get(&sMode) == MODE_HOOK)
		return B_DEV_NOT_READY;
	atomic_add(&sHookSlept, 1);
	return B_OK;
}


//	#pragma mark - driver


static float
supports_device(device_node* parent)
{
	const char* bus = NULL;
	if (sDeviceManager->get_attr_string(parent, B_DEVICE_BUS, &bus, false)
			!= B_OK || strcmp(bus, "generic") != 0) {
		return -1;
	}
	return 0.8;
}


static status_t
register_device(device_node* parent)
{
	device_attr attrs[] = {
		{ B_DEVICE_PRETTY_NAME, B_STRING_TYPE, { .string = "Sleep test" } },
		{ B_DEVICE_FLAGS, B_UINT32_TYPE, { .ui32 = B_KEEP_DRIVER_LOADED } },
		{ NULL }
	};
	return sDeviceManager->register_node(parent, DRIVER_MODULE_NAME, attrs,
		NULL, NULL);
}


static status_t
init_driver(device_node* node, void** _cookie)
{
	status_t status = r5_register_sleep_check(&sleep_check, node);
	if (status != B_OK)
		return status;
	status = r5_register_sleep_hook("the test hook", NULL, &sleep_hook, node);
	if (status != B_OK) {
		r5_unregister_sleep_check(&sleep_check, node);
		return status;
	}
	*_cookie = node;
	return B_OK;
}


static void
uninit_driver(void* cookie)
{
	r5_unregister_sleep_hook(&sleep_hook, cookie);
	r5_unregister_sleep_check(&sleep_check, cookie);
}


/*!	Also adds the second driver, below the root of the tree and after all that
	is there: the children of a node sleep in their order.
*/
static status_t
register_child_devices(void* cookie)
{
	device_attr attrs[] = {
		{ B_DEVICE_PRETTY_NAME, B_STRING_TYPE,
			{ .string = "Sleep test, last of the tree" } },
		{ B_DEVICE_FLAGS, B_UINT32_TYPE, { .ui32 = B_FIND_MULTIPLE_CHILDREN
			| B_FIND_CHILD_ON_DEMAND | B_KEEP_DRIVER_LOADED } },
			// a bus comes after the devices, see device_node::AddChild()
		{ NULL }
	};
	device_node* root = sDeviceManager->get_root_node();
	status_t status = sDeviceManager->register_node(root, TREE_MODULE_NAME,
		attrs, NULL, NULL);
	sDeviceManager->put_node(root);
	if (status != B_OK && status != B_NAME_IN_USE)
		return status;
	return sDeviceManager->publish_device((device_node*)cookie,
		"misc/r5_sleep_test", DEVICE_MODULE_NAME);
}


static status_t
suspend_driver(void* /*cookie*/, int32 /*state*/)
{
	int32 mode = atomic_get(&sMode);
	if (mode == MODE_TREE)
		return B_DEV_NOT_READY;
	if (mode == MODE_LATE)
		snooze(R5_SLEEP_HOOK_LIMIT + 3000000);
	atomic_add(&sTreeSlept, 1);
	return B_OK;
}


static status_t
resume_driver(void* /*cookie*/)
{
	atomic_add(&sTreeWoke, 1);
	return B_OK;
}


//	#pragma mark - device


static status_t
init_device(void* driverCookie, void** _cookie)
{
	*_cookie = driverCookie;
	return B_OK;
}


static void
uninit_device(void* /*cookie*/)
{
}


static status_t
device_open(void* /*deviceCookie*/, const char* /*path*/, int /*openMode*/,
	void** _cookie)
{
	*_cookie = NULL;
	return B_OK;
}


static status_t
device_close(void* /*cookie*/)
{
	return B_OK;
}


static status_t
device_read(void* /*cookie*/, off_t position, void* buffer, size_t* _length)
{
	char text[128];
	size_t length = snprintf(text, sizeof(text), "hook %" B_PRId32 " %" B_PRId32
		" tree %" B_PRId32 " %" B_PRId32 "\n", atomic_get(&sHookSlept),
		atomic_get(&sHookWoke), atomic_get(&sTreeSlept),
		atomic_get(&sTreeWoke));
	if (position < 0 || position >= (off_t)length) {
		*_length = 0;
		return B_OK;
	}
	*_length = min_c(*_length, length - (size_t)position);
	return user_memcpy(buffer, text + position, *_length);
}


static status_t
device_write(void* /*cookie*/, off_t /*position*/, const void* buffer,
	size_t* _length)
{
	char text[16];
	if (*_length == 0 || *_length >= sizeof(text))
		return B_BAD_VALUE;
	if (user_memcpy(text, buffer, *_length) != B_OK)
		return B_BAD_ADDRESS;
	text[*_length] = '\0';
	text[strcspn(text, "\r\n")] = '\0';
	for (int32 i = 0; i < MODE_COUNT; i++) {
		if (strcmp(text, kModes[i]) == 0) {
			atomic_set(&sMode, i);
			return B_OK;
		}
	}
	return B_BAD_VALUE;
}


static status_t
device_control(void* /*cookie*/, uint32 /*op*/, void* /*buffer*/,
	size_t /*length*/)
{
	return B_DEV_INVALID_IOCTL;
}


module_dependency module_dependencies[] = {
	{ B_DEVICE_MANAGER_MODULE_NAME, (module_info**)&sDeviceManager },
	{}
};


static driver_module_info sDriverModule = {
	{ DRIVER_MODULE_NAME, 0, NULL },

	supports_device,
	register_device,
	init_driver,
	uninit_driver,
	register_child_devices,
};

static driver_module_info sTreeModule = {
	{ TREE_MODULE_NAME, 0, NULL },

	NULL,	// supports device
	NULL,	// register device
	NULL,	// init driver
	NULL,	// uninit driver
	NULL,	// register child devices
	NULL,	// rescan
	NULL,	// device removed
	suspend_driver,
	resume_driver
};

static device_module_info sDeviceModule = {
	{ DEVICE_MODULE_NAME, 0, NULL },

	init_device,
	uninit_device,
	NULL,	// removed

	device_open,
	device_close,
	device_close,	// free

	device_read,
	device_write,
	NULL,	// io

	device_control,

	NULL,	// select
	NULL	// deselect
};

module_info* modules[] = {
	(module_info*)&sDriverModule,
	(module_info*)&sTreeModule,
	(module_info*)&sDeviceModule,
	NULL
};
