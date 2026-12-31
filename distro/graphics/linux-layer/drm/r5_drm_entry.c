/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The entry of a card in Linux's /sys, and those of its screens. R5 has none, but
 * DRM needs the devices themselves: drivers print their names and hang things on
 * them. What Linux tells a program through sysfs goes to R5's part of the driver.
 */


#include <drm/drm_connector.h>
#include <drm/drm_drv.h>
#include <drm/drm_file.h>
#include <drm/drm_sysfs.h>
#include <video/nomodeset.h>

#include "drm_internal.h"


bool
video_firmware_drivers_only(void)
{
	/* Linux's "nomodeset"; whether R5 uses a card is settled before this */
	return false;
}


static void
release_entry(struct device* entry)
{
	kfree(entry);
}


int
drm_sysfs_init(void)
{
	return 0;
}


void
drm_sysfs_destroy(void)
{
}


/*	The device of one way into a card. drm_drv.c adds it, removes it and gives it
	back, and then release_entry() is called. */
struct device*
drm_sysfs_minor_alloc(struct drm_minor* minor)
{
	const char* name = minor->type == DRM_MINOR_RENDER ? "renderD%d"
		: minor->type == DRM_MINOR_PRIMARY ? "card%d" : "accel%d";
	struct device* entry = kzalloc_obj(struct device);
	int status;

	if (entry == NULL)
		return ERR_PTR(-ENOMEM);

	device_initialize(entry);
	entry->release = release_entry;
	entry->parent = minor->dev->dev;
	dev_set_drvdata(entry, minor);

	status = dev_set_name(entry, name, minor->index);
	if (status != 0) {
		put_device(entry);
		return ERR_PTR(status);
	}
	return entry;
}


/* #pragma mark - the entry of a screen */


int
drm_sysfs_connector_add(struct drm_connector* connector)
{
	struct device* entry;
	int status;

	if (connector->kdev != NULL)
		return 0;
	entry = kzalloc_obj(struct device);
	if (entry == NULL)
		return -ENOMEM;

	device_initialize(entry);
	entry->release = release_entry;
	entry->parent = connector->dev->primary->kdev;
	dev_set_drvdata(entry, connector);

	status = dev_set_name(entry, "card%d-%s", connector->dev->primary->index,
		connector->name);
	if (status == 0)
		status = device_add(entry);
	if (status != 0) {
		put_device(entry);
		return status;
	}
	connector->kdev = entry;
	return 0;
}


/* in Linux the link to the bus of the screen */
int
drm_sysfs_connector_add_late(struct drm_connector* connector)
{
	return 0;
}


void
drm_sysfs_connector_remove_early(struct drm_connector* connector)
{
}


void
drm_sysfs_connector_remove(struct drm_connector* connector)
{
	if (connector->kdev == NULL)
		return;
	device_unregister(connector->kdev);
	connector->kdev = NULL;
}


void
drm_sysfs_hotplug_event(struct drm_device* device)
{
	void (*changed)(struct drm_device*) = READ_ONCE(device->lx_screens_changed);

	if (changed != NULL)
		changed(device);
}


void
drm_sysfs_connector_hotplug_event(struct drm_connector* connector)
{
	drm_sysfs_hotplug_event(connector->dev);
}


/* only about protection against copying and the quality of a cable */
void
drm_sysfs_connector_property_event(struct drm_connector* connector,
	struct drm_property* property)
{
}
