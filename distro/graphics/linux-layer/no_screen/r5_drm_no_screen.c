/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * "There is no screen", for the part of DRM that every driver shares. The
 * screen half of DRM is not built; this answers the names that the other half
 * calls (drm_drv.c, drm_file.c, drm_ioctl.c). intel_extreme or radeon_hd keeps
 * the screen (docs/design/gpu-linux-core/README.md).
 * It also has the entry of a card in Linux's /sys, of which drm_drv.c needs the
 * device itself: drivers print its name and hang things on it.
 *
 * Built with Linux's own headers, so the compiler compares every declaration.
 */


#include <drm/drm_drv.h>
#include <drm/drm_file.h>
#include <drm/drm_mode_config.h>
#include <video/nomodeset.h>

#include "drm_crtc_internal.h"
#include "drm_internal.h"


/* #pragma mark - calls of programs */

/* what Linux answers as well for a card without DRIVER_MODESET */
#define NO_SCREEN(name) \
int \
name(struct drm_device* device, void* data, struct drm_file* file) \
{ \
	return -EOPNOTSUPP; \
}


NO_SCREEN(drm_connector_property_set_ioctl)
NO_SCREEN(drm_crtc_get_sequence_ioctl)
NO_SCREEN(drm_crtc_queue_sequence_ioctl)
NO_SCREEN(drm_mode_addfb2_ioctl)
NO_SCREEN(drm_mode_addfb_ioctl)
NO_SCREEN(drm_mode_atomic_ioctl)
NO_SCREEN(drm_mode_closefb_ioctl)
NO_SCREEN(drm_mode_create_dumb_ioctl)
NO_SCREEN(drm_mode_createblob_ioctl)
NO_SCREEN(drm_mode_cursor2_ioctl)
NO_SCREEN(drm_mode_cursor_ioctl)
NO_SCREEN(drm_mode_destroy_dumb_ioctl)
NO_SCREEN(drm_mode_destroyblob_ioctl)
NO_SCREEN(drm_mode_dirtyfb_ioctl)
NO_SCREEN(drm_mode_gamma_get_ioctl)
NO_SCREEN(drm_mode_gamma_set_ioctl)
NO_SCREEN(drm_mode_getblob_ioctl)
NO_SCREEN(drm_mode_getconnector)
NO_SCREEN(drm_mode_getcrtc)
NO_SCREEN(drm_mode_getencoder)
NO_SCREEN(drm_mode_getfb)
NO_SCREEN(drm_mode_getfb2_ioctl)
NO_SCREEN(drm_mode_getplane)
NO_SCREEN(drm_mode_getplane_res)
NO_SCREEN(drm_mode_getproperty_ioctl)
NO_SCREEN(drm_mode_getresources)
NO_SCREEN(drm_mode_mmap_dumb_ioctl)
NO_SCREEN(drm_mode_obj_get_properties_ioctl)
NO_SCREEN(drm_mode_obj_set_property_ioctl)
NO_SCREEN(drm_mode_page_flip_ioctl)
NO_SCREEN(drm_mode_rmfb_ioctl)
NO_SCREEN(drm_mode_setcrtc)
NO_SCREEN(drm_mode_setplane)
NO_SCREEN(drm_wait_vblank_ioctl)


/* #pragma mark - from the start of a card to its end */


bool
video_firmware_drivers_only(void)
{
	/* Linux's "nomodeset"; whether R5 uses a card is settled before this */
	return false;
}


void
drm_connector_ida_init(void)
{
}


void
drm_connector_ida_destroy(void)
{
}


void
drm_mode_config_validate(struct drm_device* device)
{
}


void
drm_mode_config_reset(struct drm_device* device)
{
}


/*	Only called for a driver that says it has a screen (DRIVER_MODESET). It has
	to take that back before it gets here, so this is a mistake to hear about. */
int
drm_modeset_register_all(struct drm_device* device)
{
	pr_err("%s: this driver wants a screen, and the screen is not built in\n",
		device->driver->name);
	return -EOPNOTSUPP;
}


void
drm_modeset_unregister_all(struct drm_device* device)
{
}


void
drm_fb_release(struct drm_file* file)
{
}


void
drm_property_destroy_user_blobs(struct drm_device* device,
	struct drm_file* file)
{
}


/* #pragma mark - the entry of a card */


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
