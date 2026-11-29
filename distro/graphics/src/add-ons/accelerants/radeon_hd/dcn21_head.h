/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5OS Contributors
 *
 * DCN 2.1 head, shared between the HDMI start (dcn21_head.cpp) and the
 * DisplayPort start (dcn21_dp.cpp, docs/DISPLAY-DCN.md "DisplayPort over
 * USB-C"). The OTG, OPP, FMT and DPG part of a stream is the same for both
 * signals (dcn20_enable_stream_timing(), dcn20_blank_pixel_data()); the link
 * part differs. Internal to the accelerant: nothing here is an API.
 */
#ifndef DCN21_HEAD_H
#define DCN21_HEAD_H


#include "dcn_display.h"


struct encoder_info;


// The pipe being started. Bounds are checked once by the caller.
struct dcn21_head {
	uint32		otg;		// instance 0..3; OPP, DPG and FMT use the same
	uint32		dig;		// instance 0..4 = transmitter = PHY
	uint32		pll;		// COMBOPHY PLL index = PHY (round 8)
	int32		hpd;		// 0-based
	int32		ddcPad;		// for SCDC (round 9), -1 unknown
	uint8		encoderObject;
	uint8		connectorObject;
	dcn_timing	timing;
	// Round 6 options (all off by default so dcn_hdmi_modeset alone stays DVI + DPG).
	bool		hdmiSignal;		// dcn_hdmi_signal: HDMI vs DVI signalling
	bool		hdmiAvi;		// dcn_hdmi_avi: CEA-861 AVI infoframe
	bool		hdmiLimited;	// dcn_hdmi_limited_range: RGB limited vs full
	bool		hdmiScramble;	// dcn_hdmi_scrambling: HDMI 2.0 scrambling
	bool		realPlane;		// dcn_hdmi_plane: Step 3 VRAM buffer via HUBP/DPP/MPC
	// DisplayPort: the pixel clock is the DP DTO (dcn21_resource.c
	// dp_clock_source, SetPixelClock with ATOM_DP_DTO), not a PHY PLL; the
	// link (PHY, training, stream encoder) is dcn21_dp.cpp's.
	bool		dp;
	// What has been turned on, so dcn21_head_off() undoes exactly that.
	bool		clocksOn;
	bool		pixelClockOn;
	bool		oppClockOn;
	bool		otgStarted;
	bool		beConnected;
	bool		phyOn;
	bool		planeOn;
	// Round 11: the boot test (dcn_hdmi_plane without app_server) holds the
	// colour squares and checks the plane with the CRC units; app_server's
	// start does neither. squaresSince: system_time() when the DPG squares
	// went on.
	bool		bootTest;
	bigtime_t	squaresSince;
	// Round 10: the plane's buffer (CPU view in this team), for app_server.
	uint8*		planeCpu;
	uint32		planePitchBytes;
};


// From dcn21_head.cpp.
status_t	dcn21_run_table(int index, const void* params, size_t bytes);
bool		dcn21_dmub_ready();
int32		dcn21_transmitter(const encoder_info& encoder);
void		dcn21_head_off(const dcn21_head& head);
void		dcn21_program_fmt(uint32 opp, bool hdmi);
void		dcn21_drr_and_static_screen(uint32 otgIndex);
status_t	dcn21_enable_stream_timing(dcn21_head& head);
// The block read all ones during this start; nothing more is written.
bool		dcn21_head_access_lost();
void		dcn21_head_reset_access();

// From dcn21_dp.cpp.
status_t	dcn21_dp_probe(uint32 connector, bool hasI2c, uint8 i2cId,
				bool hasHpd, uint8 hpdPin);
status_t	dcn21_dp_start(uint32 connector);
void		dcn21_dp_watch_start();


#endif	// DCN21_HEAD_H
