/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What goes away together with a graphics card: memory, and calls that clean
 * something up. The last drm_dev_put() does it, the newest first. That can be
 * long after the driver has let go of the hardware, when a program still has
 * the card open; what belongs to the hardware goes with devm_*() instead.
 */
#ifndef R5_DRM_MANAGED_H
#define R5_DRM_MANAGED_H


struct drm_device;

typedef void (*drmm_release_t)(struct drm_device* dev, void* data);


/*	The memory is found again by drmm_kfree(), so do not kfree() it. */
void* drmm_kmalloc(struct drm_device* dev, size_t size, gfp_t flags);
char* drmm_kstrdup(struct drm_device* dev, const char* text, gfp_t flags);
void drmm_kfree(struct drm_device* dev, void* memory);

#define drmm_kzalloc(dev, size, flags) \
	drmm_kmalloc(dev, size, (flags) | __GFP_ZERO)
#define drmm_kmalloc_array(dev, count, size, flags) \
	drmm_kmalloc(dev, size_mul(count, size), flags)
#define drmm_kcalloc(dev, count, size, flags) \
	drmm_kmalloc_array(dev, count, size, (flags) | __GFP_ZERO)


/*	0, or -ENOMEM and the action never comes. */
int __must_check drmm_add_action(struct drm_device* dev, drmm_release_t action,
	void* data);
/*	The same, but without memory the action comes at once. */
int __must_check drmm_add_action_or_reset(struct drm_device* dev,
	drmm_release_t action, void* data);

/*	mutex_init(), and mutex_destroy() with the device. A driver may ignore the
	answer: without memory the lock works and is only not destroyed. */
int drmm_mutex_init(struct drm_device* dev, struct mutex* lock);


#endif	/* R5_DRM_MANAGED_H */
