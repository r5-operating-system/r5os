/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What goes away together with a graphics card, in the place of Linux's
 * drm_managed.c. drm_drv.c, which is Linux's own, calls the last two functions
 * of this file.
 */


#include <drm/drm_device.h>
#include <drm/drm_managed.h>
#include <drm/drm_accel.h>


/* a call that comes, or memory that goes when there is no call */
struct resource_of_device {
	struct list_head	link;
	drmm_release_t		action;
	void*				data;
	/* as kmalloc() gives it, so for any type */
	unsigned char		memory[] __aligned(16);
};


DEFINE_XARRAY_ALLOC(accel_minors_xa);

void drm_managed_release(struct drm_device* dev);
void drmm_add_final_kfree(struct drm_device* dev, void* container);


static void
add(struct drm_device* dev, struct resource_of_device* resource)
{
	unsigned long flags;

	spin_lock_irqsave(&dev->managed.lock, flags);
	list_add(&resource->link, &dev->managed.resources);
	spin_unlock_irqrestore(&dev->managed.lock, flags);
}


void*
drmm_kmalloc(struct drm_device* dev, size_t size, gfp_t flags)
{
	struct resource_of_device* resource
		= kmalloc(size_add(sizeof(*resource), size), flags);

	if (resource == NULL)
		return NULL;
	resource->action = NULL;
	resource->data = NULL;
	add(dev, resource);
	return resource->memory;
}


char*
drmm_kstrdup(struct drm_device* dev, const char* text, gfp_t flags)
{
	size_t size;
	char* copy;

	if (text == NULL)
		return NULL;
	size = strlen(text) + 1;
	copy = drmm_kmalloc(dev, size, flags);
	return copy != NULL ? memcpy(copy, text, size) : NULL;
}


void
drmm_kfree(struct drm_device* dev, void* memory)
{
	struct resource_of_device* resource;
	struct resource_of_device* found = NULL;
	unsigned long flags;

	if (memory == NULL)
		return;
	spin_lock_irqsave(&dev->managed.lock, flags);
	list_for_each_entry(resource, &dev->managed.resources, link) {
		if (resource->action == NULL && resource->memory == memory) {
			found = resource;
			list_del(&found->link);
			break;
		}
	}
	spin_unlock_irqrestore(&dev->managed.lock, flags);

	if (!WARN_ON(found == NULL))
		kfree(found);
}


int
drmm_add_action(struct drm_device* dev, drmm_release_t action, void* data)
{
	struct resource_of_device* resource
		= kmalloc(sizeof(*resource), GFP_KERNEL);

	if (resource == NULL)
		return -ENOMEM;
	resource->action = action;
	resource->data = data;
	add(dev, resource);
	return 0;
}


int
drmm_add_action_or_reset(struct drm_device* dev, drmm_release_t action,
	void* data)
{
	int error = drmm_add_action(dev, action, data);

	if (error != 0)
		action(dev, data);
	return error;
}


static void
destroy_mutex(struct drm_device* dev, void* data)
{
	struct mutex* lock = data;

	mutex_destroy(lock);
}


int
drmm_mutex_init(struct drm_device* dev, struct mutex* lock)
{
	mutex_init(lock);
	return drmm_add_action(dev, destroy_mutex, lock);
}


/*	The device itself: drm_drv.c frees it as the very last. */
void
drmm_add_final_kfree(struct drm_device* dev, void* container)
{
	WARN_ON(dev->managed.final_kfree != NULL);
	dev->managed.final_kfree = container;
}


/*	One at a time and without the lock, because an action may wait, free
	something of the device, or add to it. */
void
drm_managed_release(struct drm_device* dev)
{
	for (;;) {
		struct resource_of_device* resource;
		unsigned long flags;

		spin_lock_irqsave(&dev->managed.lock, flags);
		resource = list_first_entry_or_null(&dev->managed.resources,
			struct resource_of_device, link);
		if (resource != NULL)
			list_del(&resource->link);
		spin_unlock_irqrestore(&dev->managed.lock, flags);

		if (resource == NULL)
			break;
		if (resource->action != NULL)
			resource->action(dev, resource->data);
		kfree(resource);
	}
}
