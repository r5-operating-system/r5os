/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Pictures whose parts are GEM buffers, in the place of Linux's
 * drm_gem_framebuffer_helper.c and drm_gem_atomic_helper.c, which are GPL. Written
 * from their callers in amdgpu and DRM and from the comments there; Linux's files
 * were not opened. Protection against copying (HDCP) is not offered.
 */


#include <linux/dma-fence-unwrap.h>
#include <linux/dma-resv.h>

#include <drm/display/drm_hdcp_helper.h>
#include <drm/drm_atomic.h>
#include <drm/drm_connector.h>
#include <drm/drm_framebuffer.h>
#include <drm/drm_gem.h>
#include <drm/drm_gem_atomic_helper.h>
#include <drm/drm_gem_framebuffer_helper.h>
#include <drm/drm_plane.h>
#include <drm/drm_utils.h>


struct drm_gem_object*
drm_gem_fb_get_obj(struct drm_framebuffer* picture, unsigned int part)
{
	return part < ARRAY_SIZE(picture->obj) ? picture->obj[part] : NULL;
}


void
drm_gem_fb_destroy(struct drm_framebuffer* picture)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(picture->obj); i++)
		drm_gem_object_put(picture->obj[i]);
	drm_framebuffer_cleanup(picture);
	kfree(picture);
}


int
drm_gem_fb_create_handle(struct drm_framebuffer* picture, struct drm_file* file,
	unsigned int* _handle)
{
	if (picture->obj[0] == NULL)
		return -EINVAL;
	return drm_gem_handle_create(file, picture->obj[0], _handle);
}


/*	Puts in the state what has to be finished before the picture can be shown: the
	drawing in each of its buffers. A program that gave a fence of its own said
	what to wait for; then only the kernel's own work, such as moving a buffer,
	comes with it. */
int
drm_gem_plane_helper_prepare_fb(struct drm_plane* plane,
	struct drm_plane_state* state)
{
	enum dma_resv_usage usage = state->fence != NULL
		? DMA_RESV_USAGE_KERNEL : DMA_RESV_USAGE_WRITE;
	unsigned int i;

	if (state->fb == NULL)
		return 0;

	for (i = 0; i < ARRAY_SIZE(state->fb->obj); i++) {
		struct drm_gem_object* object = state->fb->obj[i];
		struct dma_fence* work;
		struct dma_fence* both;
		int status;

		if (object == NULL)
			continue;
		status = dma_resv_get_singleton(object->resv, usage, &work);
		if (status != 0)
			return status;
		if (work == NULL)
			continue;
		if (state->fence == NULL) {
			state->fence = work;
			continue;
		}
		both = dma_fence_unwrap_merge(state->fence, work);
		dma_fence_put(work);
		if (both == NULL)
			return -ENOMEM;
		dma_fence_put(state->fence);
		state->fence = both;
	}
	return 0;
}


/* #pragma mark - panels that need something else */


/*	Linux knows some computers by name whose panel stands on its side, and some
	panels whose light works in another way. That list is not here. */
int
drm_get_panel_orientation_quirk(int width, int height)
{
	return DRM_MODE_PANEL_ORIENTATION_UNKNOWN;
}


const struct drm_panel_backlight_quirk*
drm_get_panel_backlight_quirk(const struct drm_edid* edid)
{
	return ERR_PTR(-ENODATA);
}


/* #pragma mark - protection against copying */


/* without the property no program can ask for it, so the driver never starts it */
int
drm_connector_attach_content_protection_property(struct drm_connector* connector,
	bool withType)
{
	return -EOPNOTSUPP;
}


void
drm_hdcp_update_content_protection(struct drm_connector* connector, u64 value)
{
}
