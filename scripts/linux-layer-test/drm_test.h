/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A made-up card on Linux's DRM core, for more than one test. In core.c.
 */
#ifndef DRM_TEST_H
#define DRM_TEST_H


#include <drm/drm_drv.h>
#include <drm/drm_file.h>


/* of drm_drv.c; R5's shell calls them, too */
int lx_module_drm_core_init(void);
void lx_module_drm_core_exit(void);

/* a card with this driver; drm_dev_put() is its end */
struct drm_device* plug_card(const struct drm_driver* driver);
/* what R5's shell does for a program that opens it */
struct file* open_card(struct drm_minor* minor);
/* the release function of such a driver */
void card_gone(struct drm_device* device);


#endif	/* DRM_TEST_H */
