/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5OS Contributors
 *
 * The DCN display track of the radeon_hd accelerant (docs/DISPLAY-DCN.md).
 * dcn_display.cpp is version-neutral: the version table, the crash marker,
 * the DCN lock, the VBIOS and EDID helpers, and the connector loop. Each DCN
 * version has its own dcnNN_*.cpp files behind one dcn_ops table.
 *
 * The DCN code shares nothing with the GFX9 ring, the GART or RADV: no
 * state, no lock. It never takes a GPU lock, and the GPU code never takes
 * the DCN lock.
 */
#ifndef DCN_DISPLAY_H
#define DCN_DISPLAY_H


#include <SupportDefs.h>


struct edid1_info;


// Called from connector_walk_object_records() for each I2C and HPD record of
// a display path, with the raw ids from the VBIOS (atom_i2c_record.i2c_id,
// atom_hpd_int_record.pin_id).
void dcn_note_i2c_record(uint32 connectorIndex, uint8 i2cId);
void dcn_note_hpd_record(uint32 connectorIndex, uint8 pinId);

// Called once from detect_displays() on DCN. Never changes gDisplay[].
void dcn_display_probe();


// What step 1 found on one connector.
struct dcn_connector_state {
	uint32	connector;
	int32	ddcPad;		// index in the version's pad table, -1 unknown
	int32	hpd;		// 0-based HPD number, -1 unknown
	bool	hpdHigh;
	bool	edidFound;
};

// One DCN version. Every call returns an error instead of waiting forever.
struct dcn_ops {
	const char*	name;
	// Step 1: hotplug and EDID of one connector. Logs; fills state and edid.
	status_t	(*probe_connector)(uint32 connector, bool hasI2c, uint8 i2cId,
					bool hasHpd, uint8 hpdPin, dcn_connector_state* state,
					edid1_info* edid);
	// Step 2a: log what the firmware left. Reads only.
	void		(*log_pipes)();
	// Reads only. B_OK when the display registers answer with values the
	// hardware can have; otherwise why, and nothing may write a DCN
	// register this boot.
	status_t	(*check_access)(char* why, size_t whySize);
	// Diagnosis: one other way into the registers, by name; only when
	// `dcn_probe_path` names it (dcn21_paths.cpp).
	status_t	(*probe_path)(const char* name);
	// Post-check_access DMUB state log + opt-in dmub_srv_hw_init
	// (dcn_dmub_hw_init true).
	void		(*dmub_hw_init)();
	// Step 2 / Step 3: light the connector on a free pipe (opt-in). With a
	// buffer (round 10, app_server's second screen), step 3 always runs and
	// the plane's buffer is returned; without, the settings decide.
	status_t	(*head_start)(const dcn_connector_state* state,
					const edid1_info* edid,
					struct r5_display_output_buffer* buffer);
	// Round 10: switch the head of the last head_start() off again.
	void		(*head_stop)();
	// Round 10: the hot-plug detect of a probed connector, reads only and
	// without a log line (polled every 500 ms).
	bool		(*read_hpd)(const dcn_connector_state* state);
	// DisplayPort (docs/DISPLAY-DCN.md, "DisplayPort over USB-C"); may be
	// NULL. Probe: HPD, DP Alt Mode, AUX, DPCD caps, EDID (dcn_dp_aux).
	// Start: link training and the stream (dcn_dp_modeset). Watch: HPD long
	// and short pulses after the start (dcn_dp_hpd_watch).
	status_t	(*dp_probe)(uint32 connector, bool hasI2c, uint8 i2cId,
					bool hasHpd, uint8 hpdPin);
	status_t	(*dp_start)(uint32 connector);
	void		(*dp_watch_start)();
};

// Round 10: the accelerant hooks of r5_display_outputs.h (dcn_display.cpp).
void* dcn_display_output_hook(uint32 feature);

extern const dcn_ops gDcn21Ops;


// Helpers for the version files ---------------------------------------------

// atomfirmware gpio_pin_lut v2.1: absolute dword index of the A register and
// the bit shift for gpio_id.
bool dcn_vbios_pin_lookup(uint8 gpioId, uint32* regIndex, uint8* bitShift);

// The crash marker. Before a step that writes DCN registers, arm it with the
// step's name; clear it when the step returned. A boot (or an app_server
// restart) that finds it armed switches DCN off until the radeon_hd settings
// change.
// False when the marker could not be written: DCN is then off, and the
// step must not run.
bool dcn_marker_arm(const char* step);
void dcn_marker_clear();
// Round 8: a step inside an armed marker (counter + fsynced step log).
void dcn_step(const char* step);

// The DCN lock, for a DCN thread outside the probe (the DP hotplug watch):
// the DMUB inbox and the heads are used under it.
void dcn_lock();
void dcn_unlock();
// Round 11: arm the "settle-head" marker again (after a marker of the DP
// watch replaced it).
void dcn_settle_rearm();
// Round 12: the boot test's report, kept across a hang (the whole file is
// rewritten and fsynced at every line; the next start prints it).
// Round 13: the register access log (accelerant.h, dcn_display.cpp).
void dcn_access_log_start();
void dcn_access_log_flush();
void dcn_access_log_stop(const char* why);
// Round 14: a record file next to the marker, filled and committed first
// (the state dump, dcn21_head.cpp).
int dcn_record_create(const char* name, size_t bytes);
// Round 14c: the panel guard tripped in a step: the marker says "failed"
// and stays on the disk, so the next start with these settings leaves DCN
// off and the panel on the firmware picture (dcn_display.cpp).
void dcn_guard_trip(const char* step);
void dcn_report_reset();
void dcn_report(const char* format, ...)
	__attribute__((format(printf, 1, 2)));

// A failed step switches DCN off for the rest of this boot.
void dcn_switch_off(const char* why);
bool dcn_is_off();

// radeon_hd settings switch.
bool dcn_setting(const char* name, bool defaultValue);
uint32 dcn_setting_uint32(const char* name, uint32 defaultValue);


// A timing from the EDID, in the fields Linux dc_crtc_timing uses.
struct dcn_timing {
	uint32	pixelKHz;
	uint32	hActive;
	uint32	hTotal;
	uint32	hFrontPorch;
	uint32	hSync;
	uint32	vActive;
	uint32	vTotal;
	uint32	vFrontPorch;
	uint32	vSync;
	bool	hPositive;
	bool	vPositive;
};

// The first progressive detailed timing up to maxKHz.
bool dcn_timing_from_edid(const edid1_info* edid, uint32 maxKHz,
	dcn_timing* timing);


#endif	// DCN_DISPLAY_H
