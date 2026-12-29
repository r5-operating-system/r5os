/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A screen that is memory, for a program that wants to keep the picture. R5 makes
 * no such connector (amdgpu_dm_wb.c is left out), so there is never a job; the
 * MIT files of DRM look whether there is one. Written from what they use.
 */
#ifndef R5_DRM_WRITEBACK_H
#define R5_DRM_WRITEBACK_H


#include <drm/drm_connector.h>
#include <drm/drm_encoder.h>


struct dma_fence;
struct drm_framebuffer;
struct drm_property_blob;


struct drm_writeback_connector {
	struct drm_connector base;
	struct drm_encoder encoder;
	spinlock_t job_lock;
	struct drm_property_blob* pixel_formats_blob_ptr;
};

struct drm_writeback_job {
	struct drm_writeback_connector* connector;
	struct drm_framebuffer* fb;
	struct dma_fence* out_fence;
};


#define drm_connector_to_writeback(connector) \
	container_of(connector, struct drm_writeback_connector, base)
#define drm_writeback_cleanup_job(job)	((void)(job))
#define drm_writeback_prepare_job(job)	((void)(job), 0)
#define drm_writeback_queue_job(connector, state) \
	((void)(connector), (void)(state))
#define drm_writeback_signal_completion(connector, status) \
	((void)(connector), (void)(status))
#define drm_writeback_get_out_fence(connector) \
	((void)(connector), (struct dma_fence*)NULL)


static inline int
drm_writeback_set_fb(struct drm_connector_state* state,
	struct drm_framebuffer* buffer)
{
	return -EOPNOTSUPP;
}


#endif	/* R5_DRM_WRITEBACK_H */
