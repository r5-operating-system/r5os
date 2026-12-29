/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5OS Contributors
 *
 * libr5display_amd: private state of the AMD engine. AMD Display Core sees
 * R5 through two things: the struct amdgpu_device it gets as its driver
 * context (compat/include/amdgpu.h), which is the first member here, and
 * the cgs device that reads and writes registers.
 */
#ifndef R5_AMD_H
#define R5_AMD_H

#include "R5Display.h"

#include "dm_services.h"
#include "dc.h"
#include "amdgpu.h"
#include "cgs_common.h"

#define R5_AMD_MAX_LINKS 8

struct dmub_srv;
struct dmub_srv_fb_info;

struct r5_amd_cgs {
	struct cgs_device base;
	struct r5_amd *amd;
};

struct r5_amd {
	/* Display Core's driver context; must stay the first member */
	struct amdgpu_device adev;
	struct r5_amd_cgs cgs;

	struct r5_display_host host;
	struct r5_display_device device;
	char name[64];

	struct dc *dc;

	/* The display firmware (DMCUB) and its memory windows */
	const void *dmubFirmware;
	size_t dmubFirmwareSize;
	struct dmub_srv *dmub;
	struct dmub_srv_fb_info *dmubFbInfo;
	uint64_t dmubGpu;
	void *dmubCpu;
	uint32_t dmubInstConstSize;

	/* What runs now, per link */
	struct dc_stream_state *stream[R5_AMD_MAX_LINKS];
	struct dc_plane_state *plane[R5_AMD_MAX_LINKS];

	/* r5_display_power(false) turned the hardware off for a sleep */
	bool asleep;
};

/* The engine the log, the clock and the delays belong to (one GPU) */
extern struct r5_amd *r5_amd_current;

static inline struct r5_amd *
r5_amd_from_ctx(const struct dc_context *ctx)
{
	return (struct r5_amd *)ctx->driver_context;
}

void r5_amd_log(struct r5_amd *amd, int level, const char *fmt, ...)
	__attribute__((format(printf, 3, 4)));

int r5_amd_dmub_create(struct r5_amd *amd);
int r5_amd_dmub_start(struct r5_amd *amd);
void r5_amd_dmub_destroy(struct r5_amd *amd);

#endif /* R5_AMD_H */
