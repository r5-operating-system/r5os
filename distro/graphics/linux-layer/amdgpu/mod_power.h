/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * In the place of AMD's modules/inc/mod_power.h, which has no licence text in
 * Linux 7.3 and was not opened. The power module runs the brightness of a
 * built-in panel, and how the panel shows its own picture while nothing moves
 * (PSR and Replay). AMD's files for it are free and are built as they are. This is
 * what they and amdgpu_dm use:
 * - the functions, as modules/power defines them;
 * - the values that mod_power_create() reads and amdgpu_dm.c sets;
 * - the events. modules/power keeps them as bits in one number and never gives
 *   that number to the card, so any bit will do; only the names are AMD's.
 */
#ifndef R5_MOD_POWER_H
#define R5_MOD_POWER_H


#include "dm_services.h"


/*	When a panel may show its own copy of the picture. The driver gives them to
	modules/power, which alone looks at them. */
enum pr_enable_option {
	pr_enable_option_general_ui = 1 << 0,
	pr_enable_option_static_screen = 1 << 1,
	pr_enable_option_static_screen_coasting = 1 << 2,
	pr_enable_option_full_screen = 1 << 3,
	pr_enable_option_full_screen_video = 1 << 4,
	pr_enable_option_full_screen_video_coasting = 1 << 5,
	pr_enable_option_mpo_video = 1 << 6,
	pr_enable_option_mpo_video_coasting = 1 << 7
};

/* AMD's code makes it, copies it and frees it, and never looks inside */
struct mod_power_psr_context {
	int unused;
};

/* the first part of AMD's struct core_power; nothing looks into it */
struct mod_power {
	int unused;
};


/* what to know of one built-in panel */
struct mod_power_init_params {
	/* read of the first panel only */
	bool allow_psr_smu_optimizations;
	bool allow_psr_multi_disp_optimizations;
	bool def_varibright_enable;
	unsigned int def_varibright_level;
	unsigned int varibright_level;
	unsigned int abm_config_setting;

	bool disable_fractional_pwm;
	bool use_nits_based_brightness;
	bool use_linear_backlight_curve;
	bool use_custom_backlight_caps;
	unsigned int custom_backlight_caps_config_no;
	bool backlight_ramping_override;
	unsigned int backlight_ramping_start;
	unsigned int backlight_ramping_reduction;
	unsigned int num_backlight_levels;
	unsigned int min_backlight_pwm;
	unsigned int max_backlight_pwm;
	unsigned int min_abm_backlight;
	/* thousandths of a nit */
	unsigned int panel_min_millinits;
	unsigned int panel_max_millinits;
};


/* Reasons why the panel may not show its own picture, and a few to make it. */
enum psr_event {
	psr_event_big_screen_video = 1 << 0,
	psr_event_crc_window_active = 1 << 1,
	psr_event_dds_defer_stream_enable = 1 << 2,
	psr_event_defer_enable = 1 << 3,
	psr_event_dynamic_display_switch = 1 << 4,
	psr_event_dynamic_link_rate_control = 1 << 5,
	psr_event_edp_panel_off_disable_psr = 1 << 6,
	psr_event_full_screen = 1 << 7,
	psr_event_hw_programming = 1 << 8,
	psr_event_immediate_flip = 1 << 9,
	psr_event_mpo_video_selective_update = 1 << 10,
	psr_event_os_override_hold = 1 << 11,
	psr_event_os_request_disable = 1 << 12,
	psr_event_os_request_force_ffu = 1 << 13,
	psr_event_pause = 1 << 14,
	psr_event_test_harness_disable_psr = 1 << 15,
	psr_event_test_harness_enable_psr = 1 << 16,
	psr_event_vrr_transition = 1 << 17,
	psr_event_vsync = 1 << 18
};


enum replay_event {
	replay_event_big_screen_video = 1 << 0,
	replay_event_crc_window_active = 1 << 1,
	replay_event_cursor_updating = 1 << 2,
	replay_event_disable_in_AC = 1 << 3,
	replay_event_disable_replay_while_DPMS = 1 << 4,
	replay_event_disable_replay_while_detect_display = 1 << 5,
	replay_event_disable_replay_while_switching_mux = 1 << 6,
	replay_event_edp_panel_off_disable_psr = 1 << 7,
	replay_event_full_screen = 1 << 8,
	replay_event_general_ui = 1 << 9,
	replay_event_hw_programming = 1 << 10,
	replay_event_immediate_flip = 1 << 11,
	replay_event_infopacket = 1 << 12,
	replay_event_mpo_video_selective_update = 1 << 13,
	replay_event_os_override_hold = 1 << 14,
	replay_event_os_request_disable = 1 << 15,
	replay_event_os_request_force_ffu = 1 << 16,
	replay_event_pause = 1 << 17,
	replay_event_prepare_vtotal = 1 << 18,
	replay_event_sleep_resume = 1 << 19,
	replay_event_test_harness_disable_replay = 1 << 20,
	replay_event_test_harness_enable_replay = 1 << 21,
	replay_event_test_harness_mode = 1 << 22,
	replay_event_test_harness_ultra_sleep = 1 << 23,
	replay_event_vrr = 1 << 24,
	replay_event_vrr_transition = 1 << 25,
	replay_event_vsync = 1 << 26,
	replay_event_waiting_stream_regen = 1 << 27
};


/* power.c */
bool mod_power_hw_init(struct mod_power* mod_power);
struct mod_power* mod_power_create(struct dc* dc, struct mod_power_init_params* init_params,
	unsigned int edp_num);
void mod_power_destroy(struct mod_power* mod_power);
bool mod_power_add_stream(struct mod_power* mod_power, struct dc_stream_state* stream,
	struct psr_caps* caps);
bool mod_power_remove_stream(struct mod_power* mod_power, const struct dc_stream_state* stream);
bool mod_power_replace_stream(struct mod_power* mod_power,
	const struct dc_stream_state* current_stream, struct dc_stream_state* new_stream,
	struct psr_caps* new_caps);
bool mod_power_notify_mode_change(struct mod_power* mod_power,
	const struct dc_stream_state* stream, bool is_hdr);

/* power_abm.c: the brightness */
bool mod_power_set_backlight_nits(struct mod_power* mod_power, struct dc_stream_state* stream,
	unsigned int backlight_millinit, unsigned int transition_time_millisec, bool skip_aux,
	bool is_hdr);
bool mod_power_backlight_percent_to_nits(struct mod_power* mod_power,
	struct dc_stream_state* stream, unsigned int backlight_millipercent,
	unsigned int* backlight_millinit);
bool mod_power_backlight_nits_to_percent(struct mod_power* mod_power,
	struct dc_stream_state* stream, unsigned int backlight_millinit,
	unsigned int* backlight_millipercent);
bool mod_power_set_backlight_percent(struct mod_power* mod_power,
	struct dc_stream_state* stream, unsigned int backlight_millipercent,
	unsigned int transition_time_millisec, bool is_hdr);
void mod_power_update_backlight(struct mod_power* mod_power, struct dc_stream_state* stream,
	unsigned int backlight_millipercent);
void mod_power_update_backlight_nits(struct mod_power* mod_power,
	struct dc_stream_state* stream, unsigned int backlight_millinit);
bool mod_power_get_backlight_pwm(struct mod_power* mod_power, unsigned int* backlight_pwm,
	unsigned int inst);
bool mod_power_get_backlight_nits(struct mod_power* mod_power, unsigned int* backlight_millinit,
	unsigned int inst);
bool mod_power_get_backlight_percent(struct mod_power* mod_power,
	unsigned int* backlight_millipercent, unsigned int inst);
bool mod_power_get_hw_target_backlight_pwm_nits(struct mod_power* mod_power,
	const struct dc_link* link, unsigned int* backlight_millinit, unsigned int inst);
bool mod_power_get_hw_target_backlight_pwm_percent(struct mod_power* mod_power,
	const struct dc_link* link, unsigned int* backlight_millipercent, unsigned int inst);
bool mod_power_get_hw_target_backlight_pwm(struct mod_power* mod_power,
	const struct dc_link* link, unsigned int* backlight_u16_16);
bool mod_power_get_hw_backlight_pwm_nits(struct mod_power* mod_power,
	const struct dc_link* link, unsigned int* backlight_millinit, unsigned int inst);
bool mod_power_get_hw_backlight_aux_nits(struct mod_power* mod_power,
	struct dc_stream_state** streams, int num_streams, unsigned int* backlight_millinit_avg,
	unsigned int* backlight_millinit_peak);
bool mod_power_get_hw_backlight_pwm_percent(struct mod_power* mod_power,
	const struct dc_link* link, unsigned int* backlight_millipercent, unsigned int inst);
bool mod_power_get_hw_backlight_pwm(struct mod_power* mod_power, const struct dc_link* link,
	unsigned int* backlight_u16_16);
bool mod_power_get_panel_backlight_boundaries(struct mod_power* mod_power,
	unsigned int* out_min_backlight, unsigned int* out_max_backlight,
	unsigned int* out_ac_backlight_percent, unsigned int* out_dc_backlight_percent,
	unsigned int inst);
bool mod_power_set_smooth_brightness(struct mod_power* mod_power, bool enable_brightness,
	unsigned int inst);
bool mod_power_varibright_feature_enable(struct mod_power* mod_power, bool enable,
	struct dc_stream_update* stream_update);
bool mod_power_varibright_activate(struct mod_power* mod_power, bool activate,
	struct dc_stream_update* stream_update);
bool mod_power_varibright_set_level(struct mod_power* mod_power, unsigned int level,
	struct dc_stream_update* stream_update);
bool mod_power_varibright_set_hw_level(struct mod_power* mod_power, unsigned int level,
	struct dc_stream_update* stream_update);
bool mod_power_get_varibright_level(struct mod_power* mod_power,
	unsigned int* varibright_level);
bool mod_power_get_varibright_hw_level(struct mod_power* mod_power,
	unsigned int* varibright_level);
bool mod_power_get_varibright_default_level(struct mod_power* mod_power,
	unsigned int* varibright_level);
bool mod_power_get_varibright_enable(struct mod_power* mod_power, bool* varibright_enable);
bool mod_power_is_abm_active(struct mod_power* mod_power, const struct dc_link* link,
	unsigned int inst);
bool mod_power_is_abm_supported(struct mod_power* mod_power, unsigned int inst);
bool mod_power_abm_set_event(struct mod_power* mod_power, unsigned int full_screen,
	unsigned int trans_info, unsigned int hdr_mode, unsigned int scaling_enable,
	unsigned int scaling_strength_map, unsigned int inst);
bool mod_power_abm_set_strength(struct mod_power* mod_power, unsigned int strength,
	unsigned int inst);

/* power_psr.c */
bool mod_power_get_psr_event(struct mod_power* mod_power, struct dc_stream_state* stream,
	unsigned int* active_psr_events);
bool mod_power_set_psr_event(struct mod_power* mod_power, struct dc_stream_state* stream,
	bool set_event, enum psr_event event, bool wait);
bool mod_power_get_psr_state(struct mod_power* mod_power, const struct dc_stream_state* stream,
	enum dc_psr_state* state);
bool mod_power_get_psr_enabled_status(struct mod_power* mod_power,
	const struct dc_stream_state* stream, bool* psr_enabled);
void mod_power_psr_residency(struct mod_power* mod_power, const struct dc_stream_state* stream,
	unsigned int* residency, const uint8_t mode);
bool mod_power_psr_get_active_psr_events(struct mod_power* mod_power,
	const struct dc_stream_state* stream, unsigned int* active_psr_events);
bool mod_power_psr_set_sink_vtotal_in_psr_active(struct mod_power* mod_power,
	const struct dc_stream_state* stream, uint16_t psr_vtotal_idle, uint16_t psr_vtotal_su);

/* power_replay.c */
bool mod_power_get_replay_event(struct mod_power* mod_power, struct dc_stream_state* stream,
	unsigned int* active_replay_events);
bool mod_power_replay_set_coasting_vtotal(struct mod_power* mod_power,
	const struct dc_stream_state* stream, uint32_t coasting_vtotal, uint16_t frame_skip_number);
void mod_power_replay_set_timing_sync_supported(struct mod_power* mod_power,
	const struct dc_stream_state* stream);
void mod_power_replay_disabled_adaptive_sync_sdp(struct mod_power* mod_power,
	const struct dc_stream_state* stream, bool force_disabled);
void mod_power_replay_disabled_desync_error_detection(struct mod_power* mod_power,
	const struct dc_stream_state* stream, bool force_disabled);
void mod_power_set_low_rr_activate(struct mod_power* mod_power,
	const struct dc_stream_state* stream, bool low_rr_supported);
void mod_power_set_video_conferencing_activate(struct mod_power* mod_power,
	const struct dc_stream_state* stream, bool video_conferencing_activate);
void mod_power_set_coasting_vtotal_without_frame_update(struct mod_power* mod_power,
	const struct dc_stream_state* stream, uint32_t coasting_vtotal);
void mod_power_set_replay_continuously_resync(struct mod_power* mod_power,
	const struct dc_stream_state* stream, bool enable);
void mod_power_set_live_capture_with_cvt_activate(struct mod_power* mod_power,
	const struct dc_stream_state* stream, bool live_capture_with_cvt_activate);
bool mod_power_set_replay_event(struct mod_power* mod_power, struct dc_stream_state* stream,
	bool set_event, enum replay_event event, bool wait_for_disable);
bool mod_power_get_replay_active_status(const struct dc_stream_state* stream,
	bool* replay_active);
void mod_power_replay_residency(const struct dc_stream_state* stream, unsigned int* residency,
	const bool is_start, const bool is_alpm);
bool mod_power_replay_set_power_opt_and_coasting_vtotal(struct mod_power* mod_power,
	const struct dc_stream_state* stream, unsigned int active_replay_events,
	uint32_t coasting_vtotal, bool is_ultra_sleep_mode, uint16_t frame_skip_number);


#endif	/* R5_MOD_POWER_H */
