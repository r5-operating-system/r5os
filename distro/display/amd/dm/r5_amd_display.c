/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5OS Contributors
 *
 * libr5display_amd: the AMD engine behind libr5display. It creates AMD
 * Display Core for the GPU, starts the display firmware, finds the screens
 * and commits outputs. Display Core computes clocks, bandwidth, watermarks
 * and the pipe layout; this file only says what should be on which screen.
 *
 * The sequence follows Display Core's documented use (dc.h): dc_create,
 * DMUB start, dc_hardware_init, dc_setup_system_context on an APU, then per
 * frame dc_commit_streams and dc_update_planes_and_stream.
 */
#include "r5_amd.h"
#include "R5DisplayAmd.h"

#include "dc_stream.h"
#include "dc_plane.h"
#include "dc_state.h"
#include "dc_dmub_srv.h"
#include "dal_asic_id.h"
#include "mod_info_packet.h"
#include "dcn20/dcn20_hubbub.h"
#include "dmub/dmub_srv.h"

#include <stdio.h>

/* GPUs with Display Core's DCN 2.1 (Renoir family), by PCI device. The
 * only list of device IDs in this engine. */
static const struct {
	uint16_t device;
	const char *name;
	uint32_t internalRevision;	/* revision 0 of the silicon, as amdgpu's
		soc15.c sets external_rev_id: Renoir 0x91, Green Sardine 0xa1 */
	uint32_t gbAddrConfig;	/* GB_ADDR_CONFIG, the GPU's memory layout:
		golden_settings_gc_9_1_rn in Linux gfx_v9_0.c, the value R5's GPU
		start writes (gfx9_start.cpp) */
} kDcn21Devices[] = {
	{ 0x1636, "Renoir", RENOIR_A0, 0x24000042 },
	{ 0x1638, "Cezanne", GREEN_SARDINE_A0, 0x24000042 },
	{ 0x164c, "Lucienne", RENOIR_A0, 0x24000042 },
	{ 0x15e7, "Barcelo", GREEN_SARDINE_A0, 0x24000042 },
};


static uint32_t
dcn21_gb_addr_config(uint16_t device)
{
	for (size_t i = 0; i < ARRAY_SIZE(kDcn21Devices); i++) {
		if (kDcn21Devices[i].device == device)
			return kDcn21Devices[i].gbAddrConfig;
	}
	return 0;
}


/* The scanout's view of the memory layout, decoded from GB_ADDR_CONFIG as
 * amdgpu does (gfx_v9_0_get_gb_addr_config(), then
 * amdgpu_dm_plane_fill_gfx9_tiling_info_from_device()). Display Core writes
 * it into each HUBP's DCSURF_ADDR_CONFIG; left at zero it becomes all ones. */
static void
fill_gfx9_layout(struct dc_tiling_info *tiling, uint32_t gb)
{
	tiling->gfx9.num_pipes = 1u << (gb & 0x7);
	tiling->gfx9.pipe_interleave = 1u << (8 + ((gb >> 3) & 0x7));
	tiling->gfx9.max_compressed_frags = 1u << ((gb >> 6) & 0x3);
	tiling->gfx9.num_banks = 1u << ((gb >> 12) & 0x7);
	tiling->gfx9.num_shader_engines = 1u << ((gb >> 19) & 0x3);
	tiling->gfx9.num_rb_per_se = 1u << ((gb >> 26) & 0x3);
	tiling->gfx9.shaderEnable = 1;
}


static uint32_t
dcn21_internal_revision(uint16_t device)
{
	for (size_t i = 0; i < ARRAY_SIZE(kDcn21Devices); i++) {
		if (kDcn21Devices[i].device == device)
			return kDcn21Devices[i].internalRevision;
	}
	return 0;
}


static const char *
dcn21_name(uint16_t device)
{
	for (size_t i = 0; i < ARRAY_SIZE(kDcn21Devices); i++) {
		if (kDcn21Devices[i].device == device)
			return kDcn21Devices[i].name;
	}
	return NULL;
}


static bool
r5_amd_probe(const struct r5_display_device *device)
{
	return device->vendor == 0x1002 && dcn21_name(device->device) != NULL;
}


static uint32_t
r5_cgs_read(struct cgs_device *cgs, unsigned offset)
{
	struct r5_amd *amd = ((struct r5_amd_cgs *)cgs)->amd;
	return amd->host.read32(amd->host.cookie, offset * 4);
}


static void
r5_cgs_write(struct cgs_device *cgs, unsigned offset, uint32_t value)
{
	struct r5_amd *amd = ((struct r5_amd_cgs *)cgs)->amd;
	amd->host.write32(amd->host.cookie, offset * 4, value);
}


static uint32_t
r5_cgs_read_ind(struct cgs_device *cgs, enum cgs_ind_reg space, unsigned index)
{
	struct r5_amd *amd = ((struct r5_amd_cgs *)cgs)->amd;
	r5_amd_log(amd, R5_DISPLAY_LOG_WARN,
		"cgs: indirect read space %d index 0x%x is not supported", space,
		index);
	return 0;
}


static void
r5_cgs_write_ind(struct cgs_device *cgs, enum cgs_ind_reg space,
	unsigned index, uint32_t value)
{
	struct r5_amd *amd = ((struct r5_amd_cgs *)cgs)->amd;
	r5_amd_log(amd, R5_DISPLAY_LOG_WARN,
		"cgs: indirect write space %d index 0x%x value 0x%x is not supported",
		space, index, value);
}


static const struct cgs_ops kR5CgsOps = {
	.read_register = r5_cgs_read,
	.write_register = r5_cgs_write,
	.read_ind_register = r5_cgs_read_ind,
	.write_ind_register = r5_cgs_write_ind,
};


static void r5_amd_close(void *engine);


static void *
r5_amd_open(const struct r5_display_host *host,
	const struct r5_display_device *device)
{
	struct r5_amd *amd = kzalloc(sizeof(*amd), GFP_KERNEL);
	if (amd == NULL)
		return NULL;
	amd->host = *host;
	amd->device = *device;
	amd->cgs.base.ops = &kR5CgsOps;
	amd->cgs.amd = amd;
	/* Display Core only checks that an AtomBIOS context exists; the calls
	 * go to the host (r5_dm_services.c) */
	amd->adev.mode_info.atom_context = (struct atom_context *)amd;
	r5_amd_current = amd;

	if (device->videoBios == NULL || device->videoBiosSize < 512) {
		r5_amd_log(amd, R5_DISPLAY_LOG_ERROR, "amd: no video BIOS");
		r5_amd_close(amd);
		return NULL;
	}

	/* The display firmware (DMCUB) needs its code loaded by the PSP. A
	 * host that has not done that gives no firmware_load; Display Core
	 * then runs without DMUB and the VBIOS tables go to the host's
	 * AtomBIOS interpreter. */
	if (host->firmware_load != NULL) {
		if (r5_amd_dmub_create(amd) != 0) {
			r5_amd_close(amd);
			return NULL;
		}
	} else {
		r5_amd_log(amd, R5_DISPLAY_LOG_INFO,
			"amd: no display firmware; VBIOS tables run in the host's"
			" interpreter");
	}

	struct dc_init_data init = {0};
	init.asic_id.chip_family = FAMILY_RV;
	init.asic_id.chip_id = device->device;
	init.asic_id.pci_revision_id = device->revision;
	init.asic_id.hw_internal_rev = device->internalRevision != 0
		? device->internalRevision : dcn21_internal_revision(device->device);
	init.asic_id.vram_width = device->memoryWidth;
	init.asic_id.atombios_base_address = (void *)device->videoBios;
	init.driver = &amd->adev;
	init.cgs_device = &amd->cgs.base;
	init.dce_environment = DCE_ENV_PRODUCTION_DRV;
	/* DCN 2.1 with a production DMCUB firmware: no DMCU (amdgpu_dm) */
	init.flags.disable_dmcu = true;
	init.flags.gpu_vm_support = device->scanoutFromSystemMemory;
	/* No seamless boot: Display Core refuses it for a panel with VSC SDP
	 * colorimetry (dc_validate_boot_timing()), which the 5625U's panel has.
	 * The panel is set up from scratch, as amdgpu does. */
	init.flags.seamless_boot_edp_requested = false;

	amd->dc = dc_create(&init);
	if (amd->dc == NULL) {
		r5_amd_log(amd, R5_DISPLAY_LOG_ERROR, "amd: Display Core not created");
		r5_amd_close(amd);
		return NULL;
	}
	/* As amdgpu_dm with its default module options */
	amd->dc->debug.ignore_cable_id = true;

	snprintf(amd->name, sizeof(amd->name), "amd-dc %s (DCN 2.1, %s)", DC_VER,
		dcn21_name(device->device));
	r5_amd_log(amd, R5_DISPLAY_LOG_INFO, "amd: %s, %u links", amd->name,
		amd->dc->link_count);
	return amd;
}


static int
r5_amd_start(void *engine)
{
	struct r5_amd *amd = engine;
	r5_amd_current = amd;

	if (amd->dmub != NULL) {
		int status = r5_amd_dmub_start(amd);
		if (status != 0)
			return status;
	}

	dc_hardware_init(amd->dc);

	/* An APU scans out through the system aperture (and GART with S/G
	 * display): tell the display hub where memory is, as amdgpu_dm does
	 * with mmhub_read_system_context(). */
	struct dc_phy_addr_space_config pa = {0};
	uint64_t low, high;
	bool agpOff = amd->device.agpStart > amd->device.agpEnd;
	if (agpOff) {
		low = amd->device.fbStart >> 18;
		high = (amd->device.fbEnd >> 18) + 1;	/* Raven2/Renoir erratum */
	} else {
		low = min(amd->device.fbStart, amd->device.agpStart) >> 18;
		high = max((amd->device.fbEnd >> 18) + 1, amd->device.agpEnd >> 18);
	}
	pa.system_aperture.start_addr = low << 18;
	pa.system_aperture.end_addr = high << 18;
	pa.system_aperture.agp_base = 0;
	pa.system_aperture.agp_bot = (amd->device.agpStart >> 24) << 24;
	pa.system_aperture.agp_top = (amd->device.agpEnd >> 24) << 24;
	pa.system_aperture.fb_base = amd->device.fbStart;
	pa.system_aperture.fb_offset = amd->device.fbPhysical;
	pa.system_aperture.fb_top = amd->device.fbEnd;
	pa.gart_config.page_table_start_addr = amd->device.gartStart;
	pa.gart_config.page_table_end_addr = amd->device.gartEnd;
	pa.gart_config.page_table_base_addr = amd->device.gartPageTable;
	pa.is_hvm_enabled = amd->device.scanoutFromSystemMemory;
	r5_amd_log(amd, R5_DISPLAY_LOG_INFO,
		"amd: system aperture 0x%llx-0x%llx, fb 0x%llx-0x%llx at 0x%llx,"
		" gart 0x%llx-0x%llx table 0x%llx, host VM %s",
		(unsigned long long)pa.system_aperture.start_addr,
		(unsigned long long)pa.system_aperture.end_addr,
		(unsigned long long)pa.system_aperture.fb_base,
		(unsigned long long)pa.system_aperture.fb_top,
		(unsigned long long)pa.system_aperture.fb_offset,
		(unsigned long long)pa.gart_config.page_table_start_addr,
		(unsigned long long)pa.gart_config.page_table_end_addr,
		(unsigned long long)pa.gart_config.page_table_base_addr,
		pa.is_hvm_enabled ? "on" : "off");
	dc_setup_system_context(amd->dc, &pa);

	r5_amd_log(amd, R5_DISPLAY_LOG_INFO, "amd: display hardware started");
	return 0;
}


static uint32_t
r5_amd_connector_count(void *engine)
{
	struct r5_amd *amd = engine;
	return amd->dc->link_count;
}


static uint32_t
signal_to_type(enum signal_type signal)
{
	switch (signal) {
		case SIGNAL_TYPE_HDMI_TYPE_A:
			return R5_DISPLAY_CONNECTOR_HDMI;
		case SIGNAL_TYPE_DISPLAY_PORT:
		case SIGNAL_TYPE_DISPLAY_PORT_MST:
			return R5_DISPLAY_CONNECTOR_DP;
		case SIGNAL_TYPE_EDP:
			return R5_DISPLAY_CONNECTOR_EDP;
		case SIGNAL_TYPE_DVI_SINGLE_LINK:
		case SIGNAL_TYPE_DVI_DUAL_LINK:
			return R5_DISPLAY_CONNECTOR_DVI;
		case SIGNAL_TYPE_RGB:
			return R5_DISPLAY_CONNECTOR_VGA;
		default:
			return R5_DISPLAY_CONNECTOR_UNKNOWN;
	}
}


static int
r5_amd_detect(void *engine, uint32_t connector,
	struct r5_display_connector_info *info)
{
	struct r5_amd *amd = engine;
	r5_amd_current = amd;
	struct dc_link *link = dc_get_link_at_index(amd->dc, connector);
	if (link == NULL)
		return -ENOENT;

	dc_link_detect(link, DETECT_REASON_BOOT);

	memset(info, 0, sizeof(*info));
	info->index = connector;
	info->type = signal_to_type(link->connector_signal);
	info->connected = link->local_sink != NULL;
	if (link->local_sink != NULL) {
		uint32_t size = link->local_sink->dc_edid.length;
		if (size > sizeof(info->edid))
			size = sizeof(info->edid);
		memcpy(info->edid, link->local_sink->dc_edid.raw_edid, size);
		info->edidSize = size;
	}
	r5_amd_log(amd, R5_DISPLAY_LOG_INFO,
		"amd: link %u signal %d %s, sink signal %d, %u EDID bytes", connector,
		link->connector_signal, info->connected ? "connected" : "empty",
		link->local_sink != NULL ? link->local_sink->sink_signal : 0,
		info->edidSize);
	return 0;
}


/*
 * The hot-plug pin only (dc_link_get_hpd_state(), as amdgpu reads it in its
 * HPD handler before it detects); R5 has no display interrupt, so the
 * accelerant polls this and runs a full detect only on a change.
 */
static int
r5_amd_hpd(void *engine, uint32_t connector)
{
	struct r5_amd *amd = engine;
	r5_amd_current = amd;
	struct dc_link *link = dc_get_link_at_index(amd->dc, connector);
	if (link == NULL)
		return -1;
	return dc_link_get_hpd_state(link) ? 1 : 0;
}


static void
fill_timing(struct dc_crtc_timing *t, const struct r5_display_mode *m)
{
	memset(t, 0, sizeof(*t));
	t->h_addressable = m->hActive;
	t->h_front_porch = m->hFrontPorch;
	t->h_sync_width = m->hSync;
	t->h_total = m->hTotal;
	t->v_addressable = m->vActive;
	t->v_front_porch = m->vFrontPorch;
	t->v_sync_width = m->vSync;
	t->v_total = m->vTotal;
	t->pix_clk_100hz = m->pixelClockKHz * 10;
	t->vic = m->hdmiVic;
	/* The four 4K formats that HDMI 1.4 has a code of its own for. Display
	 * Core then leaves the video code out of the AVI infoframe. */
	switch (m->hdmiVic) {
		case 95: t->hdmi_vic = 1; break;
		case 94: t->hdmi_vic = 2; break;
		case 93: t->hdmi_vic = 3; break;
		case 98: t->hdmi_vic = 4; break;
	}
	t->timing_3d_format = TIMING_3D_FORMAT_NONE;
	switch (m->bitsPerColour) {
		case 6: t->display_color_depth = COLOR_DEPTH_666; break;
		case 10: t->display_color_depth = COLOR_DEPTH_101010; break;
		case 12: t->display_color_depth = COLOR_DEPTH_121212; break;
		default: t->display_color_depth = COLOR_DEPTH_888; break;
	}
	t->pixel_encoding = PIXEL_ENCODING_RGB;
	t->scan_type = SCANNING_TYPE_NODATA;
	t->aspect_ratio = (m->hActive * 9 == m->vActive * 16)
		? ASPECT_RATIO_16_9 : ASPECT_RATIO_NO_DATA;
	t->flags.HSYNC_POSITIVE_POLARITY
		= (m->flags & R5_DISPLAY_MODE_HSYNC_POSITIVE) != 0;
	t->flags.VSYNC_POSITIVE_POLARITY
		= (m->flags & R5_DISPLAY_MODE_VSYNC_POSITIVE) != 0;
	t->flags.INTERLACE = (m->flags & R5_DISPLAY_MODE_INTERLACED) != 0;
}


/*
 * Black is 0 and white 255 (full range), or 16 and 235 (limited). HDMI goes by
 * CTA-861: a monitor takes RGB in a video format of a television as limited,
 * except code 1 (640x480), and in any other mode as full. When its EDID says
 * that the range can be chosen (qs_bit), full range keeps every step of the
 * colours, and Display Core names it in the AVI infoframe. DVI has no
 * infoframe, and DisplayPort and the panel are not television.
 */
static enum dc_color_space
output_color_space(const struct dc_stream_state* stream)
{
	if (stream->signal == SIGNAL_TYPE_HDMI_TYPE_A && stream->timing.vic > 1
		&& stream->qs_bit == 0)
		return COLOR_SPACE_SRGB_LIMITED;
	return COLOR_SPACE_SRGB;
}


static enum surface_pixel_format
plane_format(uint32_t format)
{
	return format == R5_DISPLAY_FORMAT_ARGB8888
		? SURFACE_PIXEL_FORMAT_GRPH_ARGB8888
		: SURFACE_PIXEL_FORMAT_GRPH_ARGB8888;
}


static void
fill_plane_info(struct dc_plane_info *info, const struct r5_display_buffer *b,
	uint32_t gbAddrConfig)
{
	memset(info, 0, sizeof(*info));
	info->plane_size.surface_size.width = b->width;
	info->plane_size.surface_size.height = b->height;
	info->plane_size.surface_pitch = b->bytesPerRow / 4;
	info->tiling_info.gfxversion = DcGfxVersion9;
	fill_gfx9_layout(&info->tiling_info, gbAddrConfig);
	info->tiling_info.gfx9.swizzle = DC_SW_LINEAR;
	info->format = plane_format(b->format);
	info->rotation = ROTATION_ANGLE_0;
	info->stereo_format = PLANE_STEREO_FORMAT_NONE;
	info->color_space = COLOR_SPACE_SRGB;
	info->visible = true;
	info->per_pixel_alpha = b->format == R5_DISPLAY_FORMAT_ARGB8888;
	info->global_alpha_value = 0xff;
	info->layer_index = 0;
}


static int
r5_amd_commit(void *engine, const struct r5_display_output *outputs,
	uint32_t count)
{
	struct r5_amd *amd = engine;
	r5_amd_current = amd;
	struct dc_stream_state *streams[R5_AMD_MAX_LINKS] = {0};
	struct dc_plane_state *planes[R5_AMD_MAX_LINKS] = {0};
	uint32_t links[R5_AMD_MAX_LINKS];
	uint32_t n = 0;

	for (uint32_t i = 0; i < count && n < R5_AMD_MAX_LINKS; i++) {
		const struct r5_display_output *o = &outputs[i];
		struct dc_link *link = dc_get_link_at_index(amd->dc, o->connector);
		if (link == NULL || link->local_sink == NULL) {
			r5_amd_log(amd, R5_DISPLAY_LOG_ERROR,
				"amd: connector %u has no screen", o->connector);
			return -ENODEV;
		}
		struct dc_stream_state *stream
			= dc_create_stream_for_sink(link->local_sink);
		if (stream == NULL)
			return -ENOMEM;
		fill_timing(&stream->timing, &o->mode);
		stream->output_color_space = output_color_space(stream);
		if (stream->signal == SIGNAL_TYPE_HDMI_TYPE_A) {
			/* The vendor infoframe for hdmi_vic, as amdgpu_dm. */
			mod_build_hf_vsif_infopacket(stream, &stream->vsp_infopacket,
				false, false);
		}
		r5_amd_log(amd, R5_DISPLAY_LOG_INFO,
			"amd: connector %u video code %u, %s range%s", o->connector,
			stream->timing.vic,
			stream->output_color_space == COLOR_SPACE_SRGB ? "full" : "limited",
			stream->qs_bit != 0 ? " (the monitor lets R5 choose)" : "");
		stream->src.width = o->mode.hActive;
		stream->src.height = o->mode.vActive;
		stream->dst = stream->src;
		streams[n] = stream;
		links[n] = o->connector;
		n++;
	}

	struct dc_commit_streams_params params = {0};
	params.streams = streams;
	params.stream_count = (uint8_t)n;
	params.power_source = DC_POWER_SOURCE_AC;
	enum dc_status status = dc_commit_streams(amd->dc, &params);
	r5_amd_log(amd, R5_DISPLAY_LOG_INFO, "amd: commit %u streams: %d", n,
		status);
	if (status != DC_OK)
		return -EIO;

	for (uint32_t i = 0; i < n; i++) {
		const struct r5_display_buffer *b = &outputs[i].buffer;
		struct dc_plane_state *plane = dc_create_plane_state(amd->dc);
		if (plane == NULL)
			return -ENOMEM;
		struct dc_plane_info info;
		fill_plane_info(&info, b, dcn21_gb_addr_config(amd->device.device));
		plane->format = info.format;
		plane->plane_size = info.plane_size;
		plane->tiling_info = info.tiling_info;
		plane->rotation = info.rotation;
		plane->color_space = info.color_space;
		plane->visible = true;
		plane->global_alpha_value = 0xff;
		plane->address.type = PLN_ADDR_TYPE_GRAPHICS;
		plane->address.grph.addr.quad_part = b->gpuAddress;
		struct rect r = { 0, 0, (int)b->width, (int)b->height };
		plane->src_rect = r;
		plane->dst_rect = r;
		plane->clip_rect = r;

		struct dc_scaling_info scaling = {0};
		scaling.src_rect = r;
		scaling.dst_rect = r;
		scaling.clip_rect = r;
		struct dc_flip_addrs flip = {0};
		flip.address = plane->address;

		struct dc_surface_update update = {0};
		update.surface = plane;
		update.plane_info = &info;
		update.scaling_info = &scaling;
		update.flip_addr = &flip;

		struct dc_stream_update streamUpdate = {0};
		streamUpdate.stream = streams[i];
		bool ok = dc_update_planes_and_stream(amd->dc, &update, 1, streams[i],
			&streamUpdate);
		r5_amd_log(amd, R5_DISPLAY_LOG_INFO,
			"amd: link %u plane 0x%llx %ux%u pitch %u: %s", links[i],
			(unsigned long long)b->gpuAddress, b->width, b->height,
			b->bytesPerRow, ok ? "shown" : "FAILED");
		planes[i] = plane;
		if (!ok)
			return -EIO;
	}

	for (uint32_t i = 0; i < R5_AMD_MAX_LINKS; i++) {
		if (amd->plane[i] != NULL)
			dc_plane_state_release(amd->plane[i]);
		if (amd->stream[i] != NULL)
			dc_stream_release(amd->stream[i]);
		amd->plane[i] = NULL;
		amd->stream[i] = NULL;
	}
	for (uint32_t i = 0; i < n; i++) {
		amd->stream[links[i]] = streams[i];
		amd->plane[links[i]] = planes[i];
	}
	return 0;
}


static int
r5_amd_flip(void *engine, uint32_t connector,
	const struct r5_display_buffer *buffer)
{
	struct r5_amd *amd = engine;
	r5_amd_current = amd;
	if (connector >= R5_AMD_MAX_LINKS || amd->plane[connector] == NULL)
		return -ENOENT;
	struct dc_flip_addrs flip = {0};
	flip.address.type = PLN_ADDR_TYPE_GRAPHICS;
	flip.address.grph.addr.quad_part = buffer->gpuAddress;
	struct dc_surface_update update = {0};
	update.surface = amd->plane[connector];
	update.flip_addr = &flip;
	amd->plane[connector]->address = flip.address;
	return dc_update_planes_and_stream(amd->dc, &update, 1,
		amd->stream[connector], NULL) ? 0 : -EIO;
}


/*
 * Where the connector's stream is being scanned out: Display Core's own
 * dc_stream_get_scanoutpos() (OTG_V_BLANK_START_END and the OTG position),
 * as amdgpu_dm_crtc_get_scanoutpos() reads it on Linux. Register reads
 * only; the accelerant uses it to wait for the retrace.
 */
static int
r5_amd_scanout_position(void *engine, uint32_t connector,
	struct r5_display_scanout *where)
{
	struct r5_amd *amd = engine;
	r5_amd_current = amd;
	if (connector >= R5_AMD_MAX_LINKS || amd->stream[connector] == NULL)
		return -1;
	struct dc_stream_state *stream = amd->stream[connector];
	uint32_t vBlankStart = 0;
	uint32_t vBlankEnd = 0;
	uint32_t h = 0;
	uint32_t v = 0;
	if (!dc_stream_get_scanoutpos(stream, &vBlankStart, &vBlankEnd, &h, &v))
		return -1;
	where->vPosition = v;
	where->hPosition = h;
	where->vBlankStart = vBlankStart;
	where->vBlankEnd = vBlankEnd;
	where->vTotal = stream->timing.v_total;
	where->hTotal = stream->timing.h_total;
	where->pixelClockKHz = stream->timing.pix_clk_100hz / 10;
	return 0;
}


/*
 * The pointer of one connector, as amdgpu_dm_plane_get_cursor_position()
 * and amdgpu_dm_plane_handle_cursor_update() hand it to Display Core
 * (Linux 7.2.11). Display Core writes the cursor registers of the pipe
 * itself (HUBP CURSOR_SURFACE_ADDRESS, CURSOR_SIZE, CURSOR_CONTROL,
 * CURSOR_POSITION, CURSOR_HOT_SPOT, the DPP cursor control, inside
 * cursor_lock). Like Linux, every update while the pointer shows sets the
 * image and the place; an update that hides it sets only the place.
 */
static int
r5_amd_cursor(void* engine, uint32_t connector,
	const struct r5_display_cursor_state* cursor)
{
	struct r5_amd* amd = engine;
	r5_amd_current = amd;
	if (connector >= R5_AMD_MAX_LINKS || amd->stream[connector] == NULL)
		return -1;
	struct dc_stream_state* stream = amd->stream[connector];
	int max = (int)amd->dc->caps.max_cursor_size;

	/* amdgpu_dm_plane_get_cursor_position(): off when the image is wholly
	 * left of or above the screen; a part left of or above it moves the
	 * hot spot (at most max - 1) and the place to 0 */
	struct dc_cursor_position position;
	memset(&position, 0, sizeof(position));
	int x = cursor->x;
	int y = cursor->y;
	if (cursor->visible && cursor->gpuAddress != 0 && x > -max && y > -max) {
		uint32_t xOrigin = 0;
		uint32_t yOrigin = 0;
		if (x < 0) {
			xOrigin = (uint32_t)min(-x, max - 1);
			x = 0;
		}
		if (y < 0) {
			yOrigin = (uint32_t)min(-y, max - 1);
			y = 0;
		}
		position.enable = true;
		position.x = (uint32_t)x;
		position.y = (uint32_t)y;
		position.x_hotspot = xOrigin;
		position.y_hotspot = yOrigin;
		/* below DCE IP 4.0.1; DCN 2.1 is DCE IP 2.1.0 */
		position.translate_by_source = true;
	}
	if (!position.enable) {
		return dc_stream_program_cursor_position(stream, &position)
			? 0 : -1;
	}

	/* dm_check_cursor_fb(): at most max_cursor_size, linear, the pitch in
	 * pixels equal to the width and 64, 128 or 256 */
	uint32_t pitch = cursor->bytesPerRow / 4;
	if (cursor->width > (uint32_t)max || cursor->height > (uint32_t)max
		|| cursor->bytesPerRow % 4 != 0 || cursor->width != pitch
		|| (pitch != 64 && pitch != 128 && pitch != 256)) {
		r5_amd_log(amd, R5_DISPLAY_LOG_ERROR,
			"amd: cursor %ux%u pitch %u refused (at most %d, pitch 64,"
			" 128 or 256 and equal to the width)", cursor->width,
			cursor->height, pitch, max);
		return -1;
	}

	struct dc_cursor_attributes attributes;
	memset(&attributes, 0, sizeof(attributes));
	attributes.address.high_part = (uint32_t)(cursor->gpuAddress >> 32);
	attributes.address.low_part = (uint32_t)cursor->gpuAddress;
	attributes.width = cursor->width;
	attributes.height = cursor->height;
	attributes.color_format = CURSOR_MODE_COLOR_PRE_MULTIPLIED_ALPHA;
	attributes.rotation_angle = 0;
	attributes.attribute_flags.value = 0;
	/* No ENABLE_CURSOR_DEGAMMA: Linux sets it only when
	 * caps.color.dpp.gamma_corr, which is 0 on DCN 2.1 */
	attributes.pitch = pitch;

	if (!dc_stream_program_cursor_attributes(stream, &attributes)) {
		r5_amd_log(amd, R5_DISPLAY_LOG_ERROR,
			"amd: link %u: DC failed to set cursor attributes", connector);
		return -1;
	}
	if (!dc_stream_program_cursor_position(stream, &position)) {
		r5_amd_log(amd, R5_DISPLAY_LOG_ERROR,
			"amd: link %u: DC failed to set cursor position", connector);
		return -1;
	}
	return 0;
}


static uint32_t
r5_amd_cursor_max(void* engine)
{
	struct r5_amd* amd = engine;
	return amd->dc != NULL ? amd->dc->caps.max_cursor_size : 0;
}


static void
r5_amd_close(void *engine)
{
	struct r5_amd *amd = engine;
	if (amd == NULL)
		return;
	r5_amd_current = amd;
	for (uint32_t i = 0; i < R5_AMD_MAX_LINKS; i++) {
		if (amd->plane[i] != NULL)
			dc_plane_state_release(amd->plane[i]);
		if (amd->stream[i] != NULL)
			dc_stream_release(amd->stream[i]);
	}
	r5_amd_dmub_destroy(amd);
	if (amd->dc != NULL)
		dc_destroy(&amd->dc);
	if (r5_amd_current == amd)
		r5_amd_current = NULL;
	kfree(amd);
}


/*
 * Whether the last flip of the connector waits for its blank. Linux learns
 * it from the flip interrupt (amdgpu_dm.c, dm_pflip_high_irq); without one
 * this asks Display Core with dc_plane_get_status() (dc_surface.c, Linux
 * v7.2.11): dcn10_update_pending_status() -> hubp2_is_flip_pending() on
 * DCN 2.1, which reads DCSURF_FLIP_CONTROL
 * SURFACE_FLIP_PENDING and compares DCSURF_SURFACE_EARLIEST_INUSE with the
 * address asked for. Register reads only.
 */
static int
r5_amd_flip_pending(void* engine, uint32_t connector)
{
	struct r5_amd* amd = engine;
	r5_amd_current = amd;
	if (connector >= R5_AMD_MAX_LINKS || amd->plane[connector] == NULL)
		return -1;
	union dc_plane_status_update_flags flags = {0};
	flags.bits.address = 1;
	const struct dc_plane_status* status
		= dc_plane_get_status(amd->plane[connector], flags);
	if (status == NULL)
		return -1;
	return status->is_flip_pending ? 1 : 0;
}


/*
 * Off and on around a sleep, with the calls Display Core has for it: no
 * streams, then dc_set_power_state(D3); and back dc_set_power_state(D0),
 * which programs the hub, the clocks, the power domains and the backlight
 * again, then dc_resume() for the connectors. docs/DISPLAY-CORE.md, "Around a
 * sleep", compares the registers with a recording of the same sleep in Linux.
 */
static int
r5_amd_power(void* engine, bool on)
{
	struct r5_amd* amd = engine;
	r5_amd_current = amd;
	struct dc* dc = amd->dc;

	if (!on) {
		int status = r5_amd_commit(engine, NULL, 0);
		if (status != 0)
			return status;
		dc_set_power_state(dc, DC_ACPI_CM_POWER_STATE_D3);
		dc_dmub_srv_set_power_state(dc->ctx->dmub_srv,
			DC_ACPI_CM_POWER_STATE_D3);
		amd->asleep = true;
		return 0;
	}
	if (!amd->asleep)
		return 0;

	if (amd->dmub != NULL) {
		/* It keeps its memory in S0ix, and then goes on by itself. */
		bool running = false;
		if (dmub_srv_is_hw_init(amd->dmub, &running) != DMUB_STATUS_OK
			|| !running) {
			r5_amd_log(amd, R5_DISPLAY_LOG_WARN,
				"dmub: not running after the sleep, started again");
			int status = r5_amd_dmub_start(amd);
			if (status != 0)
				return status;
		}
		dc_dmub_srv_set_power_state(dc->ctx->dmub_srv,
			DC_ACPI_CM_POWER_STATE_D0);
	}
	dc_set_power_state(dc, DC_ACPI_CM_POWER_STATE_D0);
	dc_resume(dc);

	/* Display Core reads no answer of a chip that is gone as an error. The
	 * hub's frame buffer base was written just now: is it there? */
	const struct dcn20_hubbub* hub = TO_DCN20_HUBBUB(dc->res_pool->hubbub);
	uint32_t base = amd->host.read32(amd->host.cookie,
		hub->regs->DCN_VM_FB_LOCATION_BASE * 4);
	uint32_t wanted = (uint32_t)(amd->device.fbStart >> 24);
	if (base != wanted) {
		r5_amd_log(amd, R5_DISPLAY_LOG_ERROR,
			"amd: the display hub does not answer after the sleep (0x%x, not"
			" 0x%x)", base, wanted);
		return -EIO;
	}
	amd->asleep = false;
	return 0;
}


static const char *
r5_amd_engine_name(void *engine)
{
	return ((struct r5_amd *)engine)->name;
}


const struct r5_display_engine r5_display_engine_amd = {
	.name = "amd-dc",
	.probe = r5_amd_probe,
	.open = r5_amd_open,
	.start = r5_amd_start,
	.connector_count = r5_amd_connector_count,
	.detect = r5_amd_detect,
	.commit = r5_amd_commit,
	.flip = r5_amd_flip,
	.close = r5_amd_close,
	.engine_name = r5_amd_engine_name,
	.hpd = r5_amd_hpd,
	.scanout_position = r5_amd_scanout_position,
	.flip_pending = r5_amd_flip_pending,
	.cursor = r5_amd_cursor,
	.cursor_max = r5_amd_cursor_max,
	.power = r5_amd_power,
};
