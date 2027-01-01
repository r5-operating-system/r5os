/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * R5's struct drm_device and what goes away with one (r5_drm_managed.c), and
 * Linux's own drm_vma_manager.c, which says which program may show a buffer.
 */


#include <drm/drm_device.h>
#include <drm/drm_managed.h>
#include <drm/drm_vma_manager.h>

#include "test.h"

#define THREADS	8
#define ROUNDS	2000

/* of r5_drm_managed.c, which only drm_drv.c calls */
void drm_managed_release(struct drm_device* dev);
void drmm_add_final_kfree(struct drm_device* dev, void* container);


/* as a driver has it: its own things around the device */
struct card {
	int					before;
	struct drm_device	drm;
	struct mutex		lock;
	char*				name;
	int					order[8];
	int					count;
	atomic_t			ends;
};

static struct card* sCard;


/* the lines of drm_dev_init() and drm_dev_release() that matter here */
static struct card*
card_create(void)
{
	struct card* card = kzalloc_obj(struct card);

	BUG_ON(card == NULL);
	kref_init(&card->drm.ref);
	INIT_LIST_HEAD(&card->drm.managed.resources);
	spin_lock_init(&card->drm.managed.lock);
	drmm_add_final_kfree(&card->drm, card);
	return card;
}


static void
card_release(struct kref* ref)
{
	struct drm_device* dev = container_of(ref, struct drm_device, ref);

	drm_managed_release(dev);
	CHECK(list_empty(&dev->managed.resources));
	kfree(dev->managed.final_kfree);
}


static struct card*
to_card(struct drm_device* dev)
{
	return container_of(dev, struct card, drm);
}


static void
note(struct drm_device* dev, void* data)
{
	struct card* card = to_card(dev);

	card->order[card->count++] = (long)data;
}


/* the name is older than this action, so it is still there */
static void
note_name(struct drm_device* dev, void* data)
{
	CHECK(strcmp(to_card(dev)->name, "card 0") == 0);
	note(dev, data);
}


/* an action may free something of the device, and add another action */
static void
note_and_add(struct drm_device* dev, void* data)
{
	note(dev, data);
	drmm_kfree(dev, to_card(dev)->name);
	to_card(dev)->name = NULL;
	CHECK(drmm_add_action(dev, note, (void*)5) == 0);
}


/* the first that was added, so the last that comes */
static void
check_order(struct drm_device* dev, void* data)
{
	static const int kWanted[] = { 4, 3, 2, 5, 1 };
	struct card* card = to_card(dev);

	CHECK(data == card);
	CHECK(card->count == ARRAY_SIZE(kWanted));
	CHECK(memcmp(card->order, kWanted, sizeof(kWanted)) == 0);
	atomic_inc(&card->ends);
	sCard = NULL;
}


static void
test_order(void)
{
	struct card* card = card_create();
	struct drm_device* dev = &card->drm;
	u8* memory;
	int i;

	sCard = card;
	CHECK(drmm_add_action(dev, check_order, card) == 0);
	CHECK(drmm_mutex_init(dev, &card->lock) == 0);
	mutex_lock(&card->lock);
	mutex_unlock(&card->lock);
	CHECK(drmm_add_action_or_reset(dev, note, (void*)1) == 0);

	card->name = drmm_kstrdup(dev, "card 0", GFP_KERNEL);
	CHECK(card->name != NULL);
	CHECK(drmm_kstrdup(dev, NULL, GFP_KERNEL) == NULL);
	CHECK(drmm_add_action(dev, note_and_add, (void*)2) == 0);
	CHECK(drmm_add_action(dev, note_name, (void*)3) == 0);

	memory = drmm_kzalloc(dev, 5000, GFP_KERNEL);
	CHECK(memory != NULL && (unsigned long)memory % 16 == 0);
	for (i = 0; i < 5000 && memory[i] == 0; i++)
		;
	CHECK(i == 5000);
	memset(memory, 0xff, 5000);
	drmm_kfree(dev, memory);
	drmm_kfree(dev, NULL);
	/* goes with the device */
	CHECK(drmm_kcalloc(dev, 10, 300, GFP_KERNEL) != NULL);
	CHECK(drmm_kcalloc(dev, SIZE_MAX / 2, 4, GFP_KERNEL) == NULL);
	CHECK(drmm_kmalloc(dev, SIZE_MAX, GFP_KERNEL) == NULL);

	/* what is not of the device is left alone */
	host_expect_warnings(1);
	drmm_kfree(dev, card);
	host_expect_warnings(0);
	CHECK(drmm_add_action(dev, note, (void*)4) == 0);

	/* a program still has it open when the driver goes */
	kref_get(&dev->ref);
	kref_put(&dev->ref, card_release);
	CHECK(sCard == card && card->count == 0);
	kref_put(&dev->ref, card_release);
	CHECK(sCard == NULL);
}


static void
test_without_memory(void)
{
	struct card* card = card_create();
	struct drm_device* dev = &card->drm;

	/* the second try is after the drivers gave some back */
	host_refuse_me(2);
	CHECK(drmm_kmalloc(dev, 100, GFP_KERNEL) == NULL);
	host_refuse_me(2);
	CHECK(drmm_kstrdup(dev, "text", GFP_KERNEL) == NULL);
	host_refuse_me(2);
	CHECK(drmm_add_action(dev, note, (void*)1) == -ENOMEM);
	CHECK(card->count == 0);
	host_refuse_me(2);
	CHECK(drmm_add_action_or_reset(dev, note, (void*)2) == -ENOMEM);
	CHECK(card->count == 1 && card->order[0] == 2);
	/* the lock works; no one says that it ends */
	host_refuse_me(2);
	CHECK(drmm_mutex_init(dev, &card->lock) == -ENOMEM);
	mutex_lock(&card->lock);
	mutex_unlock(&card->lock);
	mutex_destroy(&card->lock);
	host_refuse_me(0);

	CHECK(list_empty(&dev->managed.resources));
	kref_put(&dev->ref, card_release);
}


static void
count_end(struct drm_device* dev, void* data)
{
	atomic_inc(data);
}


static atomic_t sEnds;


/* TTM adds to a device while programs touch their buffers */
static int
managed_thread(void* unused)
{
	struct drm_device* dev = &sCard->drm;
	int i;

	for (i = 0; i < ROUNDS; i++) {
		int* memory = drmm_kmalloc(dev, 64, GFP_KERNEL);

		*memory = i;
		if (i % 100 == 0)
			CHECK(drmm_add_action(dev, count_end, &sEnds) == 0);
		CHECK(*memory == i);
		if (i % 50 != 0)
			drmm_kfree(dev, memory);
	}
	return 0;
}


void
test_drm_device(void)
{
	struct device parent = {}, other = {};
	struct card* card;

	test_order();
	test_without_memory();

	card = card_create();
	sCard = card;
	atomic_set(&sEnds, 0);
	CHECK(run_threads(THREADS, managed_thread) == 0);
	CHECK(atomic_read(&sEnds) == 0);
	card->drm.dev = &parent;
	CHECK(drm_dev_dma_dev(&card->drm) == &parent);
	card->drm.dma_dev = &other;
	CHECK(drm_dev_dma_dev(&card->drm) == &other);
	/* drm_file.c opens a new device only when it is on */
	CHECK(card->drm.switch_power_state == DRM_SWITCH_POWER_ON);
	kref_put(&card->drm.ref, card_release);
	CHECK(atomic_read(&sEnds) == THREADS * ROUNDS / 100);
	sCard = NULL;
}


/* #pragma mark - which program may show a buffer */


/* only their addresses count */
static char sPrograms[2];


static struct drm_file*
program(int index)
{
	return (struct drm_file*)&sPrograms[index];
}


static struct drm_vma_offset_node*
look_up(struct drm_vma_offset_manager* manager, unsigned long place)
{
	struct drm_vma_offset_node* node;

	drm_vma_offset_lock_lookup(manager);
	node = drm_vma_offset_lookup_locked(manager, place, 1);
	drm_vma_offset_unlock_lookup(manager);
	return node;
}


void
test_vma_manager(void)
{
	static struct drm_vma_offset_manager sManager;
	static struct drm_vma_offset_node sNodes[2];
	unsigned long first, second;

	drm_vma_offset_manager_init(&sManager, DRM_FILE_PAGE_OFFSET_START, 100);
	drm_vma_node_reset(&sNodes[0]);
	drm_vma_node_reset(&sNodes[1]);
	CHECK(drm_vma_offset_add(&sManager, &sNodes[0], 60) == 0);
	CHECK(drm_vma_offset_add(&sManager, &sNodes[1], 60) == -ENOSPC);
	CHECK(drm_vma_offset_add(&sManager, &sNodes[1], 40) == 0);
	first = drm_vma_node_start(&sNodes[0]);
	second = drm_vma_node_start(&sNodes[1]);
	CHECK(first >= DRM_FILE_PAGE_OFFSET_START && first != second);
	CHECK(look_up(&sManager, first) == &sNodes[0]);
	CHECK(look_up(&sManager, first + 59) == &sNodes[0]);
	CHECK(look_up(&sManager, second + 39) == &sNodes[1]);
	CHECK(look_up(&sManager, DRM_FILE_PAGE_OFFSET_START + 100) == NULL);

	/* twice allowed is twice revoked, and another program has no part in it */
	CHECK(!drm_vma_node_is_allowed(&sNodes[0], program(0)));
	CHECK(drm_vma_node_allow(&sNodes[0], program(0)) == 0);
	CHECK(drm_vma_node_allow(&sNodes[0], program(0)) == 0);
	CHECK(drm_vma_node_verify_access(&sNodes[0], program(0)) == 0);
	CHECK(drm_vma_node_verify_access(&sNodes[0], program(1)) == -EACCES);
	drm_vma_node_revoke(&sNodes[0], program(0));
	CHECK(drm_vma_node_is_allowed(&sNodes[0], program(0)));
	drm_vma_node_revoke(&sNodes[0], program(0));
	CHECK(!drm_vma_node_is_allowed(&sNodes[0], program(0)));

	drm_vma_offset_remove(&sManager, &sNodes[0]);
	CHECK(look_up(&sManager, first) == NULL);
	drm_vma_offset_remove(&sManager, &sNodes[1]);
	drm_vma_offset_manager_destroy(&sManager);
}
