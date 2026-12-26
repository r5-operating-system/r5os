/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5OS Contributors
 *
 * libr5display_amd: the services AMD Display Core expects from its host
 * ("dm" in Display Core's words), written for R5 on struct r5_display_host.
 * On Linux, amdgpu_dm provides these on the DRM core; R5 has no DRM core,
 * so each call goes to the host's register, clock, log, EDID and BIOS
 * callbacks, or to Display Core's own hardware paths (AUX, I2C, DMUB).
 *
 * The prototypes are Display Core's (dm_services.h, dm_helpers.h); the code
 * is R5's. DisplayPort MST, DSC and HDCP are not used yet and answer "no".
 */
#include "r5_amd.h"

#include "dm_helpers.h"
#include "dc_dmub_srv.h"
#include "dc_ddc_types.h"
#include "dm_pp_smu.h"
#include "dmub/dmub_srv.h"

#include <stdarg.h>
#include <stdio.h>
#include <time.h>

struct r5_amd *r5_amd_current;


void
r5_amd_log(struct r5_amd *amd, int level, const char *fmt, ...)
{
	char line[512];
	va_list args;
	va_start(args, fmt);
	vsnprintf(line, sizeof(line), fmt, args);
	va_end(args);
	size_t n = strlen(line);
	while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r'))
		line[--n] = 0;
	if (amd != NULL && amd->host.log != NULL)
		amd->host.log(amd->host.cookie, level, line);
	else
		fprintf(stderr, "%s\n", line);
}


/* --- Linux kernel services used by Display Core (r5_linux_compat.h) ----- */

void
r5_dc_log(int level, const char *fmt, ...)
{
	char line[512];
	va_list args;
	va_start(args, fmt);
	vsnprintf(line, sizeof(line), fmt, args);
	va_end(args);
	r5_amd_log(r5_amd_current, level, "%s", line);
}


int
r5_dc_warn(bool cond, const char *file, int line, const char *expr)
{
	if (cond) {
		const char *base = strrchr(file, '/');
		r5_amd_log(r5_amd_current, R5_DISPLAY_LOG_WARN, "dc: warning %s:%d %s",
			base != NULL ? base + 1 : file, line, expr);
	}
	return cond;
}


u64
ktime_get_raw_ns(void)
{
	struct r5_amd *amd = r5_amd_current;
	if (amd != NULL && amd->host.now_ns != NULL)
		return amd->host.now_ns(amd->host.cookie);
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (u64)ts.tv_sec * 1000000000ull + ts.tv_nsec;
}


u64
ktime_get_ns(void)
{
	return ktime_get_raw_ns();
}


void
udelay(unsigned long us)
{
	struct r5_amd *amd = r5_amd_current;
	if (amd != NULL && amd->host.delay_us != NULL)
		amd->host.delay_us(amd->host.cookie, (uint32_t)us);
}


void
ndelay(unsigned long ns)
{
	udelay((ns + 999) / 1000);
}


void
msleep(unsigned int ms)
{
	udelay((unsigned long)ms * 1000);
}


void
usleep_range(unsigned long min, unsigned long max)
{
	(void)max;
	udelay(min);
}


int
vscnprintf(char *buf, size_t size, const char *fmt, va_list args)
{
	if (size == 0)
		return 0;
	int n = vsnprintf(buf, size, fmt, args);
	if (n < 0)
		return 0;
	return (size_t)n >= size ? (int)size - 1 : n;
}


int
scnprintf(char *buf, size_t size, const char *fmt, ...)
{
	va_list args;
	va_start(args, fmt);
	int n = vscnprintf(buf, size, fmt, args);
	va_end(args);
	return n;
}


/* --- AtomBIOS command tables (compat/include/amdgpu.h) ------------------- */

int
amdgpu_atom_execute_table(struct atom_context *ctx, int index,
	uint32_t *params, int params_size)
{
	(void)ctx;
	struct r5_amd *amd = r5_amd_current;
	if (amd == NULL || amd->host.bios_execute == NULL) {
		r5_amd_log(amd, R5_DISPLAY_LOG_ERROR,
			"bios: table %d needs the host's interpreter, which is missing",
			index);
		return -EINVAL;
	}
	return amd->host.bios_execute(amd->host.cookie, index, params,
		params_size);
}


bool
amdgpu_atom_parse_cmd_header(struct atom_context *ctx, int index,
	uint8_t *frev, uint8_t *crev)
{
	(void)ctx;
	struct r5_amd *amd = r5_amd_current;
	if (amd == NULL || amd->host.bios_table_revision == NULL)
		return false;
	return amd->host.bios_table_revision(amd->host.cookie, index, frev, crev);
}


/* --- Registers ------------------------------------------------------------ */

uint32_t
dm_read_reg_func(const struct dc_context *ctx, uint32_t address,
	const char *func_name)
{
	(void)func_name;
	return cgs_read_register(ctx->cgs_device, address);
}


void
dm_write_reg_func(const struct dc_context *ctx, uint32_t address,
	uint32_t value, const char *func_name)
{
	(void)func_name;
	cgs_write_register(ctx->cgs_device, address, value);
}


unsigned long long
dm_get_elapse_time_in_ns(struct dc_context *ctx,
	unsigned long long current_time_stamp,
	unsigned long long last_time_stamp)
{
	(void)ctx;
	return current_time_stamp - last_time_stamp;
}


void
dm_perf_trace_timestamp(const char *func_name, unsigned int line,
	struct dc_context *ctx)
{
	(void)func_name;
	(void)line;
	(void)ctx;
}


/* --- Power play: R5 has no SMU driver; Display Core uses the VBIOS
 * mailbox of the SMU itself (rn_clk_mgr_vbios_smu.c). These answer "done"
 * and log what Linux would have sent to its SMU driver. ------------------ */

bool
dm_pp_apply_display_requirements(const struct dc_context *ctx,
	const struct dm_pp_display_configuration *pp_display_cfg)
{
	(void)ctx;
	(void)pp_display_cfg;
	return true;
}


bool
dm_pp_get_clock_levels_by_type(const struct dc_context *ctx,
	enum dm_pp_clock_type clk_type, struct dm_pp_clock_levels *clk_level_info)
{
	(void)ctx;
	(void)clk_type;
	memset(clk_level_info, 0, sizeof(*clk_level_info));
	return false;
}


bool
dm_pp_get_clock_levels_by_type_with_latency(const struct dc_context *ctx,
	enum dm_pp_clock_type clk_type,
	struct dm_pp_clock_levels_with_latency *clk_level_info)
{
	(void)ctx;
	(void)clk_type;
	memset(clk_level_info, 0, sizeof(*clk_level_info));
	return false;
}


bool
dm_pp_get_clock_levels_by_type_with_voltage(const struct dc_context *ctx,
	enum dm_pp_clock_type clk_type,
	struct dm_pp_clock_levels_with_voltage *clk_level_info)
{
	(void)ctx;
	(void)clk_type;
	memset(clk_level_info, 0, sizeof(*clk_level_info));
	return false;
}


bool
dm_pp_notify_wm_clock_changes(const struct dc_context *ctx,
	struct dm_pp_wm_sets_with_clock_ranges *wm_with_clock_ranges)
{
	(void)ctx;
	(void)wm_with_clock_ranges;
	return false;
}


static enum pp_smu_status
r5_pp_rn_set_wm_ranges(struct pp_smu *pp, struct pp_smu_wm_range_sets *ranges)
{
	struct r5_amd *amd = r5_amd_from_ctx((const struct dc_context *)pp->dm);
	r5_amd_log(amd, R5_DISPLAY_LOG_INFO,
		"pp_smu: watermark ranges for the SMU (%u reader, %u writer sets);"
		" Linux sends them with SetWatermarksTable, R5 does not yet",
		ranges->num_reader_wm_sets, ranges->num_writer_wm_sets);
	for (unsigned int i = 0; i < ranges->num_reader_wm_sets; i++) {
		r5_amd_log(amd, R5_DISPLAY_LOG_DEBUG,
			"pp_smu: reader set %u inst %u dcfclk %u-%u fclk %u-%u", i,
			ranges->reader_wm_sets[i].wm_inst,
			ranges->reader_wm_sets[i].min_drain_clk_mhz,
			ranges->reader_wm_sets[i].max_drain_clk_mhz,
			ranges->reader_wm_sets[i].min_fill_clk_mhz,
			ranges->reader_wm_sets[i].max_fill_clk_mhz);
	}
	return PP_SMU_RESULT_UNSUPPORTED;
}


void
dm_pp_get_funcs(struct dc_context *ctx, struct pp_smu_funcs *funcs)
{
	memset(funcs, 0, sizeof(*funcs));
	switch (ctx->dce_version) {
		case DCN_VERSION_2_1:
			funcs->ctx.ver = PP_SMU_VER_RN;
			funcs->rn_funcs.pp_smu.dm = ctx;
			funcs->rn_funcs.set_wm_ranges = r5_pp_rn_set_wm_ranges;
			/* get_dpm_clock_table stays NULL: Display Core then uses its
			 * own Renoir/Green Sardine defaults (rn_clk_mgr.c) */
			break;
		default:
			break;
	}
}


/* --- DMUB, the display firmware ------------------------------------------ */

/* One debug line per firmware command: type, sub type and the payload */
static void
log_dmub_cmd(const struct dc_context *ctx, const union dmub_rb_cmd *cmd)
{
	const struct dmub_cmd_header *h = &cmd->cmd_common.header;
	char hex[3 * 64 + 1];
	uint32_t n = h->payload_bytes;
	if (n > 64)
		n = 64;
	const uint8_t *p = (const uint8_t *)cmd + sizeof(*h);
	for (uint32_t i = 0; i < n; i++)
		snprintf(hex + i * 3, 4, "%02x ", p[i]);
	hex[n * 3] = 0;
	r5_amd_log(r5_amd_from_ctx(ctx), R5_DISPLAY_LOG_DEBUG,
		"dmub: cmd type %u sub %u bytes %u: %s", h->type, h->sub_type,
		h->payload_bytes, hex);
}


bool
dm_execute_dmub_cmd(const struct dc_context *ctx, union dmub_rb_cmd *cmd,
	enum dm_dmub_wait_type wait_type)
{
	log_dmub_cmd(ctx, cmd);
	return dc_dmub_srv_cmd_run(ctx->dmub_srv, cmd, wait_type);
}


bool
dm_execute_dmub_cmd_list(const struct dc_context *ctx, unsigned int count,
	union dmub_rb_cmd *cmd, enum dm_dmub_wait_type wait_type)
{
	for (unsigned int i = 0; i < count; i++)
		log_dmub_cmd(ctx, &cmd[i]);
	return dc_dmub_srv_cmd_run_list(ctx->dmub_srv, count, cmd, wait_type);
}


bool
dm_helpers_dmub_outbox_interrupt_control(struct dc_context *ctx, bool enable)
{
	(void)ctx;
	(void)enable;
	return false;
}


void
dm_helpers_dmu_timeout(struct dc_context *ctx)
{
	r5_amd_log(r5_amd_from_ctx(ctx), R5_DISPLAY_LOG_ERROR,
		"dmub: the display firmware did not answer in time");
}


void
dm_helpers_smu_timeout(struct dc_context *ctx, unsigned int msg_id,
	unsigned int param, unsigned int timeout_us)
{
	r5_amd_log(r5_amd_from_ctx(ctx), R5_DISPLAY_LOG_ERROR,
		"smu: message 0x%x (param %u) got no answer in %u us", msg_id, param,
		timeout_us);
}


int
dm_helper_dmub_aux_transfer_sync(struct dc_context *ctx,
	const struct dc_link *link, struct aux_payload *payload,
	enum aux_return_code_type *operation_result)
{
	(void)ctx;
	(void)link;
	(void)payload;
	*operation_result = AUX_RET_ERROR_ENGINE_ACQUIRE;
	return -1;
}


int
dm_helpers_dmub_set_config_sync(struct dc_context *ctx,
	const struct dc_link *link, struct set_config_cmd_payload *payload,
	enum set_config_status *operation_result)
{
	(void)ctx;
	(void)link;
	(void)payload;
	*operation_result = SET_CONFIG_UNKNOWN_ERROR;
	return -1;
}


bool
dm_helpers_execute_fused_io(struct dc_context *ctx, struct dc_link *link,
	union dmub_rb_cmd *commands, uint8_t count, uint32_t timeout_us)
{
	(void)ctx;
	(void)link;
	(void)commands;
	(void)count;
	(void)timeout_us;
	return false;
}


/* --- DisplayPort and I2C, through Display Core's own engines ------------ */

/* Native AUX for DPCD, at most 16 bytes per request. A DEFER reply is
 * retried after 500 us, up to 7 times, like the I2C path above. */
static bool
aux_dpcd(const struct dc_link *link, bool write, uint32_t address,
	uint8_t *data, uint32_t size)
{
	uint32_t done = 0;
	while (done < size) {
		uint32_t chunk = size - done;
		if (chunk > DEFAULT_AUX_MAX_DATA_SIZE)
			chunk = DEFAULT_AUX_MAX_DATA_SIZE;
		bool ok = false;
		for (int retry = 0; retry < 7 && !ok; retry++) {
			uint8_t reply = 0;
			struct aux_payload payload = {0};
			payload.write = write;
			payload.address = address + done;
			payload.length = chunk;
			payload.data = data + done;
			payload.reply = &reply;
			enum aux_return_code_type result;
			int n = dc_link_aux_transfer_raw(link->ddc, &payload, &result);
			if (n >= 0 && reply == AUX_TRANSACTION_REPLY_AUX_ACK) {
				if (write) {
					done += chunk;
					ok = true;
				} else if (n > 0) {
					done += (uint32_t)n;
					ok = true;
				}
				if (ok)
					break;
			} else if (reply != AUX_TRANSACTION_REPLY_AUX_DEFER) {
				return false;
			}
			udelay(500);
		}
		if (!ok)
			return false;
	}
	return true;
}


bool
dm_helpers_dp_read_dpcd(struct dc_context *ctx, const struct dc_link *link,
	uint32_t address, uint8_t *data, uint32_t size)
{
	struct r5_amd *amd = r5_amd_from_ctx(ctx);
	if (amd->host.dp_aux != NULL) {
		return amd->host.dp_aux(amd->host.cookie, link->link_index, 0,
			address, data, size) == (int)size;
	}
	return aux_dpcd(link, false, address, data, size);
}


bool
dm_helpers_dp_write_dpcd(struct dc_context *ctx, const struct dc_link *link,
	uint32_t address, const uint8_t *data, uint32_t size)
{
	struct r5_amd *amd = r5_amd_from_ctx(ctx);
	if (amd->host.dp_aux != NULL) {
		return amd->host.dp_aux(amd->host.cookie, link->link_index,
			R5_DISPLAY_AUX_WRITE, address, (uint8_t *)data, size) == (int)size;
	}
	return aux_dpcd(link, true, address, (uint8_t *)data, size);
}


bool
dm_helpers_submit_i2c(struct dc_context *ctx, const struct dc_link *link,
	struct i2c_command *cmd)
{
	return dc_submit_i2c(ctx->dc, link->link_index, cmd);
}


bool
dm_helpers_is_dp_sink_present(struct dc_link *link)
{
	(void)link;
	return true;
}


bool
dm_helpers_dp_handle_test_pattern_request(struct dc_context *ctx,
	const struct dc_link *link, union link_test_pattern dpcd_test_pattern,
	union test_misc dpcd_test_params)
{
	(void)ctx;
	(void)link;
	(void)dpcd_test_pattern;
	(void)dpcd_test_params;
	return false;
}


bool
dm_helpers_dp_write_dsc_enable(struct dc_context *ctx,
	const struct dc_stream_state *stream, bool enable)
{
	(void)ctx;
	(void)stream;
	(void)enable;
	return false;
}


bool
dm_helpers_dp_write_hblank_reduction(struct dc_context *ctx,
	const struct dc_stream_state *stream)
{
	(void)ctx;
	(void)stream;
	return false;
}


void
dm_helpers_dp_update_branch_info(struct dc_context *ctx,
	const struct dc_link *link)
{
	(void)ctx;
	(void)link;
}


/* DisplayPort MST is not used yet: no branch, no payloads */

bool
dm_helpers_dp_mst_write_payload_allocation_table(struct dc_context *ctx,
	const struct dc_stream_state *stream,
	struct dc_dp_mst_stream_allocation_table *proposed_table, bool enable)
{
	(void)ctx; (void)stream; (void)proposed_table; (void)enable;
	return false;
}


void
dm_helpers_dp_mst_poll_pending_down_reply(struct dc_context *ctx,
	const struct dc_link *link)
{
	(void)ctx; (void)link;
}


void
dm_helpers_dp_mst_clear_payload_allocation_table(struct dc_context *ctx,
	const struct dc_link *link)
{
	(void)ctx; (void)link;
}


enum act_return_status
dm_helpers_dp_mst_poll_for_allocation_change_trigger(struct dc_context *ctx,
	const struct dc_stream_state *stream)
{
	(void)ctx; (void)stream;
	return ACT_FAILED;
}


void
dm_helpers_dp_mst_send_payload_allocation(struct dc_context *ctx,
	const struct dc_stream_state *stream)
{
	(void)ctx; (void)stream;
}


void
dm_helpers_dp_mst_update_mst_mgr_for_deallocation(struct dc_context *ctx,
	const struct dc_stream_state *stream)
{
	(void)ctx; (void)stream;
}


bool
dm_helpers_dp_mst_start_top_mgr(struct dc_context *ctx,
	const struct dc_link *link, bool boot)
{
	(void)ctx; (void)link; (void)boot;
	return false;
}


bool
dm_helpers_dp_mst_stop_top_mgr(struct dc_context *ctx, struct dc_link *link)
{
	(void)ctx; (void)link;
	return false;
}


void
dm_helpers_dp_mst_update_branch_bandwidth(struct dc_context *ctx,
	struct dc_link *link)
{
	(void)ctx; (void)link;
}


void
dm_helpers_mst_enable_stream_features(const struct dc_stream_state *stream)
{
	(void)stream;
}


/* --- EDID ------------------------------------------------------------------ */

/* CTA-861 extension: HDMI vendor block (OUI 00-0C-03), HDMI Forum block
 * (OUI C4-5D-D8), short audio descriptors, speaker allocation, video
 * capability. */
static void
r5_parse_cta(const uint8_t *block, struct dc_edid_caps *caps)
{
	if (block[0] != 0x02)
		return;
	uint8_t end = block[2];
	if (end < 4 || end > 127)
		return;
	for (uint8_t i = 4; i < end;) {
		uint8_t tag = block[i] >> 5;
		uint8_t len = block[i] & 0x1f;
		const uint8_t *p = block + i + 1;
		if (i + 1 + len > end)
			break;
		if (tag == 3 && len >= 3) {
			uint32_t oui = p[0] | (p[1] << 8) | (p[2] << 16);
			if (oui == 0x000c03) {
				caps->edid_hdmi = true;
				if (len >= 7 && p[6] != 0)
					caps->max_tmds_clk_mhz = p[6] * 5;
			} else if (oui == 0xc45dd8) {
				caps->edid_hdmi = true;
				/* p[3] version, p[4] max TMDS character rate / 5 MHz,
				 * p[5] bit 7 SCDC present, bit 3 LTE_340Mcsc_scramble */
				if (len >= 5 && p[4] != 0)
					caps->max_tmds_clk_mhz = p[4] * 5;
				if (len >= 6) {
					caps->scdc_present = (p[5] & 0x80) != 0;
					caps->lte_340mcsc_scramble = (p[5] & 0x08) != 0;
				}
			}
		} else if (tag == 1) {
			for (uint8_t s = 0; s + 2 < len
					&& caps->audio_mode_count < DC_MAX_AUDIO_DESC_COUNT; s += 3) {
				struct dc_cea_audio_mode *m
					= &caps->audio_modes[caps->audio_mode_count++];
				m->format_code = (p[s] >> 3) & 0x0f;
				m->channel_count = (p[s] & 0x07) + 1;
				m->sample_rate = p[s + 1];
				m->sample_size = p[s + 2];
			}
		} else if (tag == 4 && len >= 1) {
			caps->speaker_flags = p[0];
		} else if (tag == 7 && len >= 2 && p[0] == 0) {
			/* Video capability data block, bit 6 (QS): the monitor goes by
			 * the range of RGB that the AVI infoframe names. */
			caps->qs_bit = (p[1] & 0x40) != 0;
		}
		i += 1 + len;
	}
	/* As amdgpu_dm: audio without a speaker block means front left and
	 * right (DEFAULT_SPEAKER_LOCATION). */
	if (caps->audio_mode_count != 0 && caps->speaker_flags == 0)
		caps->speaker_flags = DEFAULT_SPEAKER_LOCATION;
}


enum dc_edid_status
dm_helpers_parse_edid_caps(struct dc_link *link, const struct dc_edid *edid,
	struct dc_edid_caps *edid_caps)
{
	(void)link;
	static const uint8_t header[8] = {0, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0};
	if (edid == NULL || edid->length < 128
		|| memcmp(edid->raw_edid, header, 8) != 0)
		return EDID_BAD_INPUT;

	const uint8_t *e = edid->raw_edid;
	uint8_t sum = 0;
	for (int i = 0; i < 128; i++)
		sum += e[i];
	if (sum != 0)
		return EDID_BAD_CHECKSUM;

	memset(edid_caps, 0, sizeof(*edid_caps));
	edid_caps->manufacturer_id = (uint16_t)(e[8] | (e[9] << 8));
	edid_caps->product_id = (uint16_t)(e[10] | (e[11] << 8));
	edid_caps->serial_number = e[12] | (e[13] << 8) | (e[14] << 16)
		| ((uint32_t)e[15] << 24);
	edid_caps->manufacture_week = e[16];
	edid_caps->manufacture_year = e[17];
	edid_caps->analog = (e[20] & 0x80) == 0;

	for (int d = 54; d <= 108; d += 18) {
		if (e[d] == 0 && e[d + 1] == 0 && e[d + 3] == 0xfc) {
			int n = 0;
			for (; n < 13 && n < AUDIO_INFO_DISPLAY_NAME_SIZE_IN_CHARS - 1; n++) {
				if (e[d + 5 + n] == 0x0a)
					break;
				edid_caps->display_name[n] = e[d + 5 + n];
			}
			edid_caps->display_name[n] = 0;
		}
	}

	for (uint32_t b = 1; (b + 1) * 128 <= edid->length && b <= e[126]; b++)
		r5_parse_cta(e + b * 128, edid_caps);
	return EDID_OK;
}


/* I2C over AUX: one request of at most 16 bytes, through the host when it
 * does AUX itself (tests), else through Display Core's AUX engine. */
static bool
aux_i2c(struct r5_amd *amd, const struct dc_link *link, bool write,
	uint8_t address, bool mot, uint8_t *data, uint32_t length)
{
	if (amd->host.dp_aux != NULL) {
		uint32_t flags = R5_DISPLAY_AUX_I2C | (write ? R5_DISPLAY_AUX_WRITE : 0)
			| (mot ? R5_DISPLAY_AUX_MOT : 0);
		return amd->host.dp_aux(amd->host.cookie, link->link_index, flags,
			address, data, length) == (int)length;
	}
	for (int retry = 0; retry < 7; retry++) {
		uint8_t reply = 0;
		struct aux_payload payload = {0};
		payload.i2c_over_aux = true;
		payload.write = write;
		payload.mot = mot;
		payload.address = address;
		payload.length = length;
		payload.data = data;
		payload.reply = &reply;
		enum aux_return_code_type result;
		int n = dc_link_aux_transfer_raw(link->ddc, &payload, &result);
		if (n >= 0 && reply == AUX_TRANSACTION_REPLY_AUX_ACK
			&& (write || (uint32_t)n == length))
			return true;
		if (reply != AUX_TRANSACTION_REPLY_AUX_DEFER
			&& reply != AUX_TRANSACTION_REPLY_I2C_OVER_AUX_DEFER)
			return false;
		udelay(500);
	}
	return false;
}


/* One 128-byte EDID block (E-DDC: segment pointer 0x30 for blocks 2 and
 * up, word offset at 0x50), over DDC or over AUX. */
static bool
edid_read_block(struct r5_amd *amd, struct dc_context *ctx,
	const struct dc_link *link, uint32_t block, uint8_t *data)
{
	uint8_t segment = (uint8_t)(block / 2);
	uint8_t offset = (uint8_t)((block % 2) * 128);

	if (!link->aux_mode) {
		struct i2c_payload payloads[3];
		int n = 0;
		if (segment != 0) {
			payloads[n++] = (struct i2c_payload){ .write = true,
				.address = 0x30, .length = 1, .data = &segment };
		}
		payloads[n++] = (struct i2c_payload){ .write = true, .address = 0x50,
			.length = 1, .data = &offset };
		payloads[n++] = (struct i2c_payload){ .write = false, .address = 0x50,
			.length = 128, .data = data };
		struct i2c_command cmd = { .payloads = payloads,
			.number_of_payloads = (uint8_t)n,
			.engine = I2C_COMMAND_ENGINE_DEFAULT, .speed = 100 };
		return dm_helpers_submit_i2c(ctx, link, &cmd);
	}

	if (segment != 0 && !aux_i2c(amd, link, true, 0x30, true, &segment, 1))
		return false;
	if (!aux_i2c(amd, link, true, 0x50, true, &offset, 1))
		return false;
	for (uint32_t done = 0; done < 128; done += 16) {
		if (!aux_i2c(amd, link, false, 0x50, done + 16 < 128, data + done, 16))
			return false;
	}
	return true;
}


enum dc_edid_status
dm_helpers_read_local_edid(struct dc_context *ctx, struct dc_link *link,
	struct dc_sink *sink)
{
	struct r5_amd *amd = r5_amd_from_ctx(ctx);
	int size = -1;

	if (amd->host.read_edid != NULL) {
		uint32_t type = R5_DISPLAY_CONNECTOR_UNKNOWN;
		switch (link->connector_signal) {
			case SIGNAL_TYPE_HDMI_TYPE_A: type = R5_DISPLAY_CONNECTOR_HDMI; break;
			case SIGNAL_TYPE_EDP: type = R5_DISPLAY_CONNECTOR_EDP; break;
			case SIGNAL_TYPE_DISPLAY_PORT: type = R5_DISPLAY_CONNECTOR_DP; break;
			default: break;
		}
		size = amd->host.read_edid(amd->host.cookie, link->link_index, type,
			sink->dc_edid.raw_edid, sizeof(sink->dc_edid.raw_edid));
	}
	if (size < 128) {
		/* DDC, or I2C over AUX for DisplayPort and eDP, block by block */
		size = 0;
		uint32_t blocks = 1;
		for (uint32_t b = 0; b < blocks && (b + 1) * 128
				<= sizeof(sink->dc_edid.raw_edid); b++) {
			uint8_t *block = sink->dc_edid.raw_edid + b * 128;
			if (!edid_read_block(amd, ctx, link, b, block))
				break;
			if (b == 0)
				blocks = 1 + block[126];
			size += 128;
		}
		if (size == 0)
			size = -1;
	}

	if (size < 128) {
		r5_amd_log(amd, R5_DISPLAY_LOG_INFO, "link %u: no EDID",
			link->link_index);
		return EDID_NO_RESPONSE;
	}
	sink->dc_edid.length = (uint32_t)size;
	return dm_helpers_parse_edid_caps(link, &sink->dc_edid, &sink->edid_caps);
}


void
dm_helpers_read_mccs_caps(struct dc_context *ctx, struct dc_link *link,
	struct dc_sink *sink)
{
	(void)ctx; (void)link; (void)sink;
}


void
dm_helpers_init_panel_settings(struct dc_context *ctx,
	struct dc_panel_config *config, struct dc_sink *sink)
{
	/* As amdgpu_dm_helpers.c: panel power-sequence extras from the
	 * panel patch, DSC allowed on eDP. */
	config->pps.extra_t3_ms = sink->edid_caps.panel_patch.extra_t3_ms;
	config->pps.extra_t7_ms = sink->edid_caps.panel_patch.extra_t7_ms;
	config->pps.extra_delay_backlight_off
		= sink->edid_caps.panel_patch.extra_delay_backlight_off;
	config->pps.extra_post_t7_ms = 0;
	config->pps.extra_pre_t11_ms = 0;
	config->pps.extra_t12_ms = sink->edid_caps.panel_patch.extra_t12_ms;
	config->pps.extra_post_OUI_ms = 0;
	config->dsc.disable_dsc_edp = false;
	config->dsc.force_dsc_edp_policy = 0;

	/* R5 difference: PSR and Replay are run by the DMUB firmware. Without a
	 * running DMUB service (display_core_dmub false, disable_dmcu true)
	 * there is nothing to run them, so they stay off. */
	struct r5_amd *amd = r5_amd_from_ctx(ctx);
	if (amd->dmub == NULL) {
		config->psr.disable_psr = true;
		config->psr.disallow_psrsu = true;
		config->psr.disallow_replay = true;
	}
}


void
dm_helpers_override_panel_settings(struct dc_context *ctx,
	struct dc_link *link)
{
	(void)ctx; (void)link;
}


bool
dm_helpers_is_hdr_on(struct dc_context *ctx, struct dc_stream_state *stream)
{
	(void)ctx; (void)stream;
	return false;
}


void
dm_set_dcn_clocks(struct dc_context *ctx, struct dc_clocks *clks)
{
	(void)ctx; (void)clks;
}


void
dm_acpi_process_phy_transition_interlock(const struct dc_context *ctx,
	struct dm_process_phy_transition_init_params process_phy_transition_init_params)
{
	(void)ctx;
	(void)process_phy_transition_init_params;
}


/* --- The DTN log (Display Core's own state dump) ------------------------- */

void
dm_dtn_log_begin(struct dc_context *ctx, struct dc_log_buffer_ctx *log_ctx)
{
	(void)log_ctx;
	r5_amd_log(r5_amd_from_ctx(ctx), R5_DISPLAY_LOG_INFO, "dtn: begin");
}


void
dm_dtn_log_append_v(struct dc_context *ctx, struct dc_log_buffer_ctx *log_ctx,
	const char *msg, ...)
{
	(void)log_ctx;
	char line[512];
	va_list args;
	va_start(args, msg);
	vsnprintf(line, sizeof(line), msg, args);
	va_end(args);
	r5_amd_log(r5_amd_from_ctx(ctx), R5_DISPLAY_LOG_INFO, "dtn: %s", line);
}


void
dm_dtn_log_end(struct dc_context *ctx, struct dc_log_buffer_ctx *log_ctx)
{
	(void)log_ctx;
	r5_amd_log(r5_amd_from_ctx(ctx), R5_DISPLAY_LOG_INFO, "dtn: end");
}
