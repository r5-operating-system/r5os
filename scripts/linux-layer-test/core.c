/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A made-up driver on Linux's own DRM core, unchanged: a card comes, programs
 * open it, make buffers and fences and share them, and the card goes. There is
 * no screen (r5_drm_no_screen.c). Also Linux's own buddy.c, which divides a
 * card's memory.
 */


#include <drm/drm_drv.h>
#include <drm/drm_file.h>
#include <drm/drm_gem.h>
#include <drm/drm_ioctl.h>
#include <linux/gpu_buddy.h>

#include "drm_test.h"
#include "test.h"

#define USER(offset)	((void __user*)(TEST_USER_BASE + (offset)))
#define BUFFER_SIZE		(4 * PAGE_SIZE)

/* the driver's own call: makes a buffer and answers its number */
#define CALL_MAKE		DRM_IOR(DRM_COMMAND_BASE, u32)

/* of buddy.c; R5's shell calls them, too */
int lx_module_gpu_buddy_module_init(void);
void lx_module_gpu_buddy_module_exit(void);

static atomic_t sBuffers;
static int sParents, sCards;


/* #pragma mark - the driver */


static void
buffer_free(struct drm_gem_object* object)
{
	drm_gem_object_release(object);
	kfree(object);
	atomic_dec(&sBuffers);
}


static const struct drm_gem_object_funcs kBufferFunctions = {
	.free = buffer_free,
};


static int
make_buffer(struct drm_device* device, void* data, struct drm_file* file)
{
	struct drm_gem_object* object = kzalloc_obj(*object);
	int status;

	if (object == NULL)
		return -ENOMEM;
	object->funcs = &kBufferFunctions;
	drm_gem_private_object_init(device, object, BUFFER_SIZE);
	atomic_inc(&sBuffers);
	status = drm_gem_handle_create(file, object, data);
	/* the number keeps it now */
	drm_gem_object_put(object);
	return status;
}


void
card_gone(struct drm_device* device)
{
	sCards--;
}


static const struct drm_ioctl_desc kCalls[] = {
	[0] = { .cmd = CALL_MAKE, .func = make_buffer, .flags = DRM_RENDER_ALLOW,
		.name = "make" },
};

static const struct file_operations kFile = {
	.open = drm_open,
	.release = drm_release,
	.unlocked_ioctl = drm_ioctl,
	.fop_flags = FOP_UNSIGNED_OFFSET,
};

static const struct file_operations kNeverOpen = {};

static const struct drm_driver kDriver = {
	.driver_features = DRIVER_GEM | DRIVER_RENDER | DRIVER_SYNCOBJ
		| DRIVER_SYNCOBJ_TIMELINE,
	.release = card_gone,
	.ioctls = kCalls,
	.num_ioctls = ARRAY_SIZE(kCalls),
	.fops = &kFile,
	.name = "r5test",
	.desc = "a card that is not there",
	.major = 7,
	.minor = 3,
};

static const struct drm_driver kScreenDriver = {
	.driver_features = DRIVER_MODESET,
	.release = card_gone,
	.fops = &kFile,
	.name = "r5screen",
	.desc = "a driver that wants a screen",
};


static void
parent_gone(struct device* device)
{
	kfree(device);
	sParents--;
}


struct drm_device*
plug_card(const struct drm_driver* driver)
{
	struct device* parent = kzalloc_obj(*parent);
	struct drm_device* device;

	BUG_ON(parent == NULL);
	device_initialize(parent);
	parent->release = parent_gone;
	sParents++;
	CHECK(dev_set_name(parent, "0000:00:09.0") == 0);

	device = drm_dev_alloc(driver, parent);
	CHECK(!IS_ERR(device));
	sCards++;
	/* the card keeps what it hangs on */
	put_device(parent);
	return device;
}


/* #pragma mark - programs */


/* what R5's shell does for a program that opens the card */
struct file*
open_card(struct drm_minor* minor)
{
	const struct file_operations* calls = minor->dev->driver->fops;
	struct file* file = anon_inode_getfile("card", calls, NULL, O_RDWR);
	int status;

	BUG_ON(IS_ERR(file));
	file->f_inode->i_rdev = MKDEV(DRM_MAJOR, minor->index);
	status = calls->open(file->f_inode, file);
	if (status == 0)
		return file;

	/* it was never open, so it is not closed either */
	file->f_op = &kNeverOpen;
	fput(file);
	return ERR_PTR(status);
}


/* the data is at the start of the memory of the program that calls */
static long
call(struct file* file, unsigned int what, void* data, size_t size)
{
	long status;

	memcpy(host_user(0), data, size);
	status = kFile.unlocked_ioctl(file, what, TEST_USER_BASE);
	memcpy(data, host_user(0), size);
	return status;
}

#define CALL(file, what, data)	call(file, what, &(data), sizeof(data))


static void
check_screen(struct file* file, long expected)
{
	/* one of each kind: about the whole, about a part, and a change */
	const unsigned int kScreen[] = {
		DRM_IOCTL_MODE_GETRESOURCES, DRM_IOCTL_MODE_GETCRTC,
		DRM_IOCTL_MODE_GETENCODER, DRM_IOCTL_MODE_GETCONNECTOR,
		DRM_IOCTL_MODE_GETPROPERTY, DRM_IOCTL_MODE_GETFB,
		DRM_IOCTL_MODE_ADDFB2, DRM_IOCTL_MODE_CREATE_DUMB,
		DRM_IOCTL_MODE_GETPLANERESOURCES, DRM_IOCTL_MODE_OBJ_GETPROPERTIES,
		DRM_IOCTL_MODE_ATOMIC, DRM_IOCTL_MODE_SETCRTC,
		DRM_IOCTL_MODE_PAGE_FLIP, DRM_IOCTL_MODE_CREATEPROPBLOB,
		DRM_IOCTL_WAIT_VBLANK, DRM_IOCTL_CRTC_GET_SEQUENCE,
	};
	int i;

	memset(host_user(0), 0, 512);
	for (i = 0; i < ARRAY_SIZE(kScreen); i++) {
		CHECK(kFile.unlocked_ioctl(file, kScreen[i], TEST_USER_BASE)
			== expected);
	}
}


static void
check_questions(struct file* file)
{
	struct drm_version version = {
		.name = USER(1024), .name_len = 16,
		.desc = USER(1040), .desc_len = 5,
	};
	struct drm_get_cap cap = { .capability = DRM_CAP_SYNCOBJ_TIMELINE };

	memset(host_user(1024), 0, 64);
	CHECK(CALL(file, DRM_IOCTL_VERSION, version) == 0);
	CHECK(version.version_major == 7 && version.version_minor == 3);
	CHECK(version.name_len == 6 && strcmp(host_user(1024), "r5test") == 0);
	/* as much as there was room for, and how long it is */
	CHECK(version.desc_len == strlen(kDriver.desc));
	CHECK(strcmp(host_user(1040), "a car") == 0);

	CHECK(CALL(file, DRM_IOCTL_GET_CAP, cap) == 0 && cap.value == 1);
	cap.capability = DRM_CAP_VBLANK_HIGH_CRTC;
	CHECK(CALL(file, DRM_IOCTL_GET_CAP, cap) == -EOPNOTSUPP);

	CHECK(kFile.unlocked_ioctl(file, DRM_IO(DRM_COMMAND_BASE + 1), 0)
		== -EINVAL);
	CHECK(kFile.unlocked_ioctl(file, _IO('x', 1), 0) == -ENOTTY);
	/* memory that the program does not have */
	CHECK(kFile.unlocked_ioctl(file, DRM_IOCTL_VERSION, PAGE_SIZE) == -EFAULT);
}


static void
check_fences(struct file* file)
{
	struct drm_syncobj_create create = {};
	struct drm_syncobj_array array = { .handles = 1024, .count_handles = 1 };
	struct drm_syncobj_wait wait = {
		.handles = 1024, .count_handles = 1,
		.flags = DRM_SYNCOBJ_WAIT_FLAGS_WAIT_FOR_SUBMIT,
	};
	struct drm_syncobj_destroy destroy = {};

	CHECK(CALL(file, DRM_IOCTL_SYNCOBJ_CREATE, create) == 0);
	CHECK(create.handle != 0);

	array.handles = wait.handles = TEST_USER_BASE + 1024;
	*(u32*)host_user(1024) = create.handle;
	/* until a moment that has been: does not wait */
	CHECK(CALL(file, DRM_IOCTL_SYNCOBJ_WAIT, wait) == -ETIME);
	CHECK(CALL(file, DRM_IOCTL_SYNCOBJ_SIGNAL, array) == 0);
	CHECK(CALL(file, DRM_IOCTL_SYNCOBJ_WAIT, wait) == 0);
	CHECK(CALL(file, DRM_IOCTL_SYNCOBJ_RESET, array) == 0);
	CHECK(CALL(file, DRM_IOCTL_SYNCOBJ_WAIT, wait) == -ETIME);

	destroy.handle = create.handle;
	CHECK(CALL(file, DRM_IOCTL_SYNCOBJ_DESTROY, destroy) == 0);
	CHECK(CALL(file, DRM_IOCTL_SYNCOBJ_DESTROY, destroy) == -EINVAL);
}


/* Two programs share a buffer. Each has its own memory, numbers for files and
   handles; what goes between them is a file, and R5's shell takes it there. */
static struct {
	struct file* first;		/* the card, open in the one program */
	struct file* second;	/* and in the other */
	struct file* buffer;
	u32 made;				/* the handle of the first program */
	u32 found;				/* and of the second */
	int number;				/* of the first */
} sShare;

/* in memory of the program that no call uses */
#define NOTE	2048


static void
give_buffer(void)
{
	struct drm_prime_handle prime = { .flags = DRM_CLOEXEC };
	u32 again = 0;

	*(u32*)host_user(NOTE) = 1;
	CHECK(CALL(sShare.first, CALL_MAKE, sShare.made) == 0 && sShare.made != 0);
	CHECK(atomic_read(&sBuffers) == 1);
	prime.handle = sShare.made;
	CHECK(CALL(sShare.first, DRM_IOCTL_PRIME_HANDLE_TO_FD, prime) == 0);
	CHECK(prime.fd > 0);
	sShare.number = prime.fd;
	sShare.buffer = fget(prime.fd);
	CHECK(sShare.buffer != NULL);

	/* back in the same program it is the handle that it was */
	prime.handle = 0;
	CHECK(CALL(sShare.first, DRM_IOCTL_PRIME_FD_TO_HANDLE, prime) == 0);
	again = prime.handle;
	CHECK(again == sShare.made && atomic_read(&sBuffers) == 1);
}


static void
take_buffer(void)
{
	struct drm_prime_handle prime = { .fd = sShare.number };
	u32 note = 1;
	int number;

	CHECK(get_user(note, (u32 __user*)USER(NOTE)) == 0 && note != 1);
	/* the number of the other program says nothing here */
	CHECK(CALL(sShare.second, DRM_IOCTL_PRIME_FD_TO_HANDLE, prime) == -EBADF);

	number = get_unused_fd_flags(O_CLOEXEC);
	CHECK(number > 0);
	fd_install(number, get_file(sShare.buffer));
	prime.fd = number;
	CHECK(CALL(sShare.second, DRM_IOCTL_PRIME_FD_TO_HANDLE, prime) == 0);
	sShare.found = prime.handle;
	CHECK(sShare.found != 0 && atomic_read(&sBuffers) == 1);
	prime.handle = 0;
	CHECK(CALL(sShare.second, DRM_IOCTL_PRIME_FD_TO_HANDLE, prime) == 0);
	CHECK(prime.handle == sShare.found);
	CHECK(close_fd(number) == 0);
	flush_delayed_fput();
}


/* the one that made it is done with it, and the other one still has it */
static void
leave_buffer(void)
{
	struct drm_gem_close close = { .handle = sShare.made };

	fput(sShare.buffer);
	CHECK(close_fd(sShare.number) == 0);
	CHECK(CALL(sShare.first, DRM_IOCTL_GEM_CLOSE, close) == 0);
	CHECK(CALL(sShare.first, DRM_IOCTL_GEM_CLOSE, close) == -EINVAL);
	flush_delayed_fput();
	CHECK(atomic_read(&sBuffers) == 1);
}


static void
end_buffer(void)
{
	struct drm_gem_close close = { .handle = sShare.found };
	u32 made = 0;

	CHECK(CALL(sShare.second, DRM_IOCTL_GEM_CLOSE, close) == 0);
	/* the file that it was shared as goes on another thread, and the buffer with
	   it */
	flush_delayed_fput();
	CHECK(atomic_read(&sBuffers) == 0);

	/* this one stays, for when the program ends */
	CHECK(CALL(sShare.second, CALL_MAKE, made) == 0);
	CHECK(made != 0 && atomic_read(&sBuffers) == 1);
}


static void
check_second_program(void)
{
	check_questions(sShare.second);
	/* the way in for drawing never had these */
	check_screen(sShare.second, -EACCES);
	check_fences(sShare.second);
}


static struct drm_device* sCrowded;


static int
crowd(void* data)
{
	int i;

	for (i = 0; i < 100; i++) {
		struct file* file = open_card(sCrowded->render);
		struct drm_gem_object* object;
		struct drm_file* own;
		u32 handle = 0;

		CHECK(!IS_ERR(file));
		own = file->private_data;
		/* without the program's memory, which all threads share */
		CHECK(make_buffer(sCrowded, &handle, own) == 0 && handle != 0);
		object = drm_gem_object_lookup(own, handle);
		CHECK(object != NULL && object->size == BUFFER_SIZE);
		drm_gem_object_put(object);
		if (i % 2 == 0)
			CHECK(drm_gem_handle_delete(own, handle) == 0);
		fput(file);
	}
	return 0;
}


/* #pragma mark - the tests */


void
test_drm_core(void)
{
	struct drm_device* device;
	struct file* file;

	CHECK(lx_module_drm_core_init() == 0);

	device = plug_card(&kDriver);
	CHECK(strcmp(dev_name(device->primary->kdev), "card0") == 0);
	CHECK(strcmp(dev_name(device->render->kdev), "renderD128") == 0);
	CHECK(device->primary->kdev->parent == device->dev);
	CHECK(dev_get_drvdata(device->render->kdev) == device->render);
	/* not open for programs yet */
	CHECK(open_card(device->render) == ERR_PTR(-ENODEV));
	CHECK(drm_dev_register(device, 0) == 0);

	sShare.first = open_card(device->primary);
	sShare.second = open_card(device->render);
	CHECK(!IS_ERR(sShare.first) && !IS_ERR(sShare.second));
	check_questions(sShare.first);
	check_screen(sShare.first, -EOPNOTSUPP);
	host_in_program(check_second_program);
	give_buffer();
	host_in_program(take_buffer);
	leave_buffer();
	lx_files_team_gone(host_in_program(end_buffer));

	/* the card goes while both have it open */
	drm_dev_unplug(device);
	CHECK(kFile.unlocked_ioctl(sShare.first, DRM_IOCTL_VERSION, TEST_USER_BASE)
		== -ENODEV);
	file = open_card(device->render);
	CHECK(file == ERR_PTR(-ENODEV));
	drm_dev_put(device);
	CHECK(sCards == 1 && sParents == 1);
	fput(sShare.first);
	fput(sShare.second);
	flush_delayed_fput();
	CHECK(sCards == 0 && sParents == 0 && atomic_read(&sBuffers) == 0);

	/* a card for many */
	sCrowded = plug_card(&kDriver);
	CHECK(drm_dev_register(sCrowded, 0) == 0);
	run_threads(8, crowd);
	flush_delayed_fput();
	CHECK(atomic_read(&sBuffers) == 0);
	drm_dev_unregister(sCrowded);
	drm_dev_put(sCrowded);
	CHECK(sCards == 0 && sParents == 0);

	/* who wants a screen does not start */
	device = plug_card(&kScreenDriver);
	CHECK(drm_dev_register(device, 0) == -EOPNOTSUPP);
	drm_dev_put(device);
	/* and does when the card says that it has none */
	device = plug_card(&kScreenDriver);
	device->driver_features &= ~DRIVER_MODESET;
	CHECK(drm_dev_register(device, 0) == 0);
	drm_dev_unregister(device);
	drm_dev_put(device);
	CHECK(sCards == 0 && sParents == 0);

	lx_module_drm_core_exit();
}


void
test_buddy(void)
{
	struct gpu_buddy memory;
	struct gpu_buddy_block* block;
	LIST_HEAD(small);
	LIST_HEAD(large);
	LIST_HEAD(none);
	u64 total = 0;

	CHECK(lx_module_gpu_buddy_module_init() == 0);
	CHECK(gpu_buddy_init(&memory, 5 * SZ_1M, SZ_4K) == 0);
	CHECK(gpu_buddy_alloc_blocks(&memory, 0, memory.size, 3 * SZ_4K, SZ_4K,
		&small, 0) == 0);
	CHECK(gpu_buddy_alloc_blocks(&memory, 0, memory.size, SZ_4M, SZ_4M,
		&large, 0) == 0);
	CHECK(memory.avail == SZ_1M - 3 * SZ_4K);
	CHECK(gpu_buddy_alloc_blocks(&memory, 0, memory.size, SZ_1M, SZ_4K,
		&none, 0) == -ENOSPC);
	CHECK(list_empty(&none));

	list_for_each_entry(block, &small, link)
		total += gpu_buddy_block_size(&memory, block);
	CHECK(total == 3 * SZ_4K);
	block = list_first_entry(&large, struct gpu_buddy_block, link);
	CHECK(gpu_buddy_block_offset(block) % SZ_4M == 0);

	gpu_buddy_free_list(&memory, &small, 0);
	gpu_buddy_free_list(&memory, &large, 0);
	CHECK(memory.avail == memory.size);
	gpu_buddy_fini(&memory);
	lx_module_gpu_buddy_module_exit();
}
