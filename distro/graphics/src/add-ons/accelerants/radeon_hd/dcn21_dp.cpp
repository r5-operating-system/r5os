/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5OS Contributors
 *
 * DCN 2.1 DisplayPort over USB-C (docs/DISPLAY-DCN.md, "DisplayPort over
 * USB-C"): detection, DP Alt Mode, link training, the DP stream and the HPD
 * long and short pulses, on top of the HDMI head (dcn21_head.cpp). Each
 * hardware step has its own radeon_hd setting, all off by default:
 *   dcn_dp_aux        HPD, Alt Mode state, AUX, DPCD caps, EDID over AUX
 *   dcn_dp_modeset    link training and the stream (DPG colour squares)
 *   dcn_dp_hpd_watch  hotplug and short pulses after the start
 * The panel's OTG, DIG, PHY and PLL and the HDMI head are never written.
 *
 * Written from Linux v6.12 (MIT, AMD), in the same order, cited per
 * function; not copied:
 *   dc/link/link_detection.c       wait_for_entering_dp_alt_mode(),
 *                                  detect_dp(), verify_link_capability()
 *   dc/link/protocols/link_dp_capability.c retrieve_link_cap(),
 *                                  dp_retrieve_lttpr_cap(),
 *                                  wake_up_aux_channel(),
 *                                  dpcd_set_source_specific_data(),
 *                                  dp_verify_link_cap(_with_retries)(),
 *                                  apply_usbc_combo_phy_reset_wa(),
 *                                  decide_fallback_link_setting(),
 *                                  decide_dp_link_settings()
 *   dc/link/protocols/link_dp_training.c dp_perform_link_training(),
 *                                  perform_link_training_with_retries(),
 *                                  dp_transition_to_video_idle(),
 *                                  perform_post_lt_adj_req_sequence(),
 *                                  dpcd_set_link_settings(),
 *                                  dpcd_set_lt_pattern_and_lane_settings(),
 *                                  dp_get_lane_status_and_lane_adjust(),
 *                                  dp_decide_lane_settings(),
 *                                  maximize_lane_settings(),
 *                                  dp_check_link_loss_status()
 *   dc/link/protocols/link_dp_training_8b_10b.c
 *                                  decide_8b_10b_training_settings(),
 *                                  perform_8b_10b_clock_recovery_sequence(),
 *                                  perform_8b_10b_channel_equalization_sequence()
 *   dc/link/protocols/link_dp_phy.c dp_enable_link_phy(),
 *                                  dp_disable_link_phy(), dp_set_drive_settings()
 *   dc/link/protocols/link_dp_irq_handler.c dp_handle_hpd_rx_irq(),
 *                                  dp_read_hpd_rx_irq_data(),
 *                                  dp_parse_link_loss_status(),
 *                                  dp_handle_link_loss()
 *   dc/link/protocols/link_hpd.c   program_hpd_filter()
 *   dc/link/link_dpms.c            link_set_dpms_on(), enable_link_dp()
 *   dc/link/hwss/link_hwss_dio.c   setup_dio_stream_encoder(),
 *                                  setup_dio_stream_attribute()
 *   dc/dcn21/dcn21_link_encoder.c  dcn21_link_encoder_acquire_phy(),
 *                                  release_phy(), enable_dp_output(),
 *                                  disable_output()
 *   dc/dio/dcn20/dcn20_link_encoder.c dcn20_link_encoder_is_in_alt_mode(),
 *                                  dcn20_link_encoder_get_max_link_cap()
 *   dc/dio/dcn10/dcn10_link_encoder.c dcn10_link_encoder_setup(),
 *                                  enc1_configure_encoder(),
 *                                  dcn10_link_encoder_enable_dp_output(),
 *                                  dcn10_link_encoder_disable_output(),
 *                                  dcn10_link_encoder_dp_set_lane_settings(),
 *                                  dcn10_link_encoder_set_dp_phy_pattern_
 *                                  training_pattern(),
 *                                  set_dp_phy_pattern_passthrough_mode(),
 *                                  dcn10_link_encoder_enable_hpd()
 *   dc/dio/dcn10/dcn10_stream_encoder.c enc1_stream_encoder_dp_set_stream_
 *                                  attribute(), enc1_stream_encoder_dp_blank(),
 *                                  enc1_setup_stereo_sync()
 *   dc/dio/dcn20/dcn20_stream_encoder.c enc2_stream_encoder_dp_unblank(),
 *                                  enc2_stream_encoder_dp_set_stream_attribute()
 *   dc/bios/command_table2.c       transmitter_control_v1_6() (via DMCUB)
 *
 * DP Alt Mode on DCN 2.1 is a PHY register, not a DMUB command: the USB-C
 * PD side (outside the GPU) muxes the lanes, and the DCN reads the result
 * in RDPCSTXn_RDPCSTX_PHY_CNTL6 (DPALT_DISABLE, DPALT_DP4). The DMUB command
 * DMUB_CMD__VBIOS_TRANSMITTER_QUERY_DP_ALT (dmub_cmd.h, 26) is used only by
 * DCN 3.1 and later (dio/dcn31/dcn31_dio_link_encoder.c query_dp_alt_from_
 * dmub()); R5 logs that it is not this chip's path.
 */


#include "dcn21_dp.h"

#include <pthread.h>
#include <stdio.h>
#include <string.h>

#include <Debug.h>
#include <OS.h>

#include "accelerant.h"
#include "accelerant_protos.h"
#include "bios.h"
#include "connector.h"
#include "dcn21_dp_regs.h"
#include "dcn21_head.h"
#include "dcn21_regs.h"
#include "edid.h"


#define DPLOG(x...) _sPrintf("radeon_hd: dcn dp: " x)


// atomfirmware.h command tables (v2.1 list) and parameter values.
static const int kTableSetPixelClock = 12;
static const int kTableTransmitterControl = 76;
static const uint8 kAtomTransmitterDisable = 0;
static const uint8 kAtomTransmitterEnable = 1;
static const uint8 kAtomTransmitterSetupVsemph = 11;
static const uint8 kAtomDigModeV6Dp = 0;			// ATOM_TRANSMITTER_DIGMODE_V6_DP
// atomfirmware.h ATOM_ENCODER_CAP_RECORD_*.
static const uint32 kEncoderCapHbr2En = 0x02;
static const uint32 kEncoderCapHbr3En = 0x08;
static const uint32 kEncoderCapUsbC = 0x100;

// dc_dp_types.h link rates (DPCD LINK_BW codes).
static const uint8 kRateRbr = 0x06;
static const uint8 kRateHbr = 0x0a;
static const uint8 kRateHbr2 = 0x14;
static const uint8 kRateHbr3 = 0x1e;
static const uint32 kLinkRateRefKHz = 27000;	// LINK_RATE_REF_FREQ_IN_KHZ
static const uint8 kLinkSpread05Downspread30KHz = 0x10;

// drm_dp.h DPCD addresses and fields.
static const uint32 kDpcdRev = 0x000;
static const uint32 kDpcdMaxLaneCount = 0x002;
static const uint32 kDpcdTrainingAuxRdInterval = 0x00e;
static const uint32 kDpcdLinkBwSet = 0x100;
static const uint32 kDpcdLaneCountSet = 0x101;
static const uint32 kDpcdTrainingPatternSet = 0x102;
static const uint32 kDpcdTrainingLane0Set = 0x103;
static const uint32 kDpcdDownspreadCtrl = 0x107;
static const uint32 kDpcdMainLinkChannelCodingSet = 0x108;
static const uint32 kDpcdSinkCount = 0x200;
static const uint32 kDpcdDeviceServiceIrqVector = 0x201;
static const uint32 kDpcdLane01Status = 0x202;
static const uint32 kDpcdSourceOui = 0x300;
static const uint32 kDpcdSetPower = 0x600;
static const uint32 kDpcdSinkCountEsi = 0x2002;
static const uint32 kDpcdDp13DpcdRev = 0x2200;
static const uint32 kDpcdDprxFeatureList = 0x2210;
static const uint8 kSetPowerD0 = 0x1;
static const uint8 kSetPowerD3 = 0x2;
static const uint8 kPostLtAdjReqSupported = 1u << 5;
static const uint8 kTps3Supported = 1u << 6;
static const uint8 kEnhancedFrameCap = 1u << 7;
static const uint8 kTps4Supported = 1u << 7;
static const uint8 kExtReceiverCapPresent = 1u << 7;
static const uint8 kSstSplitSdpCap = 1u << 1;
static const uint8 kScramblingDisable = 1u << 5;
static const uint8 kAutomatedTestRequest = 1u << 1;
static const uint8 kLaneCrDone = 1u << 0;
static const uint8 kLaneChannelEqDone = 1u << 1;
static const uint8 kLaneSymbolLocked = 1u << 2;
static const uint8 kInterlaneAlignDone = 1u << 0;
static const uint8 kPostLtAdjReqInProgress = 1u << 1;

// Training (link_dp_training*.h, link_dpms.c, link_detection.c).
static const uint32 kMaxRetryCount = 5;		// LINK_TRAINING_MAX_RETRY_COUNT
static const uint32 kMaxCrRetry = 100;		// LINK_TRAINING_MAX_CR_RETRY
static const int kTrainingAttempts = 4;		// LINK_TRAINING_ATTEMPTS
static const bigtime_t kRetryDelay = 50000;	// LINK_TRAINING_RETRY_DELAY
static const int kVerifyRetries = 2;		// LINK_TRAINING_MAX_VERIFY_RETRY
static const uint32 kPostLtAdjReqLimit = 6;
static const uint32 kPostLtAdjReqTimeout = 200;
static const uint32 kAuxTimeoutLttprUs = 3200;	// link_ddc.h
static const uint32 kAuxTimeoutDefaultUs = 552;
static const uint32 kVoltageSwingMax = 3;
static const uint32 kPreEmphasisMax = 3;

// dcn10_stream_encoder.c DP_BLANK_MAX_RETRY.
static const uint32 kDpBlankMaxRetry = 20;
// enum dce_version DCN_VERSION_2_1 (dal_types.h), for the source OUI.
static const uint8 kDceVersionDcn21 = 17;
static const bigtime_t kWatchPeriod = 100000;


enum dp_training_result {
	LT_SUCCESS,
	LT_CR_FAIL_LANE0,
	LT_CR_FAIL_LANE1,
	LT_CR_FAIL_LANE23,
	LT_EQ_FAIL_CR,
	LT_EQ_FAIL_CR_PARTIAL,
	LT_EQ_FAIL_EQ,
	LT_LQA_FAIL,
	LT_LINK_LOSS,
	LT_ABORT
};


struct dcn21_dp_link {
	bool		probed;
	uint32		connector;
	dcn21_aux	aux;
	int32		hpd;
	int32		dig;				// transmitter = DIG = PHY
	uint8		encoderObject;
	uint8		connectorObject;
	bool		usbC;
	uint32		encoderCaps;
	// DPCD caps (retrieve_link_cap()).
	uint8		caps[16];
	uint8		rev;
	uint8		maxRate;
	uint32		maxLanes;
	bool		tps3;
	bool		tps4;
	bool		postLtAdj;
	uint8		sinkCount;
	uint8		dprxFeature;
	uint32		crIntervalUs;
	uint32		eqIntervalUs;
	// Link state.
	uint8		verifiedRate;
	uint32		verifiedLanes;
	uint8		curRate;
	uint32		curLanes;
	uint8		vs;
	uint8		pe;
	bool		phyOn;
	edid1_info	edid;
	bool		edidFound;
	// The stream.
	dcn21_head	head;
	bool		headOn;
	bool		restarted;	// one restart per plug (watch)
};


static dcn21_dp_link sLinks[ATOM_MAX_SUPPORTED_DEVICE];
static pthread_mutex_t sDpLock = PTHREAD_MUTEX_INITIALIZER;
static thread_id sWatchThread = -1;


// Registers --------------------------------------------------------------


static inline uint32
dp_read(uint32 offset)
{
	return Read32(OUT, DCN21_BYTES(offset));
}


static inline void
dp_write(uint32 offset, uint32 value)
{
	Write32(OUT, DCN21_BYTES(offset), value);
}


static inline bool
dp_update(uint32 offset, uint32 mask, uint32 value)
{
	uint32 old = dp_read(offset);
	if (old == 0xffffffff)
		return false;
	dp_write(offset, (old & ~mask) | (value & mask));
	return true;
}


static inline uint32
dp_seg1_read(uint32 offset)
{
	return Read32(OUT, DCN21_SEG1_BYTES(offset));
}


static inline uint32
dpr(const dcn21_dp_link& link, uint32 dp0Offset)
{
	return dp0Offset + (uint32)link.dig * DCN21_DP_STRIDE;
}


static inline uint32
digr(const dcn21_dp_link& link, uint32 dig0Offset)
{
	return dig0Offset + (uint32)link.dig * DCN21_DIG_STRIDE;
}


static inline uint32
hpdr(const dcn21_dp_link& link, uint32 hpd0Offset)
{
	return hpd0Offset + (uint32)link.hpd * DCN21_HPD_STRIDE;
}


static bool
dp_wait(uint32 offset, uint32 mask, bool set, bigtime_t delay, uint32 tries)
{
	for (uint32 i = 0; i < tries; i++) {
		uint32 value = dp_read(offset);
		if (value != 0xffffffff && ((value & mask) != 0) == set)
			return true;
		spin(delay);
	}
	return false;
}


static uint32
link_rate_khz(uint8 rate)
{
	return (uint32)rate * kLinkRateRefKHz;
}


// dp_link_bandwidth_kbps() for 8b/10b without FEC.
static uint32
link_bandwidth_kbps(uint8 rate, uint32 lanes)
{
	return link_rate_khz(rate) * 8 * lanes;
}


static const char*
rate_name(uint8 rate)
{
	switch (rate) {
		case kRateRbr: return "RBR 1.62";
		case kRateHbr: return "HBR 2.7";
		case kRateHbr2: return "HBR2 5.4";
		case kRateHbr3: return "HBR3 8.1";
	}
	return "?";
}


static const char*
result_name(dp_training_result result)
{
	switch (result) {
		case LT_SUCCESS: return "success";
		case LT_CR_FAIL_LANE0: return "CR fail lane 0";
		case LT_CR_FAIL_LANE1: return "CR fail lane 1";
		case LT_CR_FAIL_LANE23: return "CR fail lane 2/3";
		case LT_EQ_FAIL_CR: return "EQ fail (CR lost)";
		case LT_EQ_FAIL_CR_PARTIAL: return "EQ fail (CR partly lost)";
		case LT_EQ_FAIL_EQ: return "EQ fail";
		case LT_LQA_FAIL: return "post-LT adjust fail";
		case LT_LINK_LOSS: return "link loss after training";
		case LT_ABORT: return "abort";
	}
	return "?";
}


// get_link_rate_from_max_link_bw(): the highest standard rate not above it.
static uint8
rate_from_max_link_bw(uint8 bw)
{
	if (bw >= kRateHbr3)
		return kRateHbr3;
	if (bw >= kRateHbr2)
		return kRateHbr2;
	if (bw >= kRateHbr)
		return kRateHbr;
	if (bw >= kRateRbr)
		return kRateRbr;
	return 0;
}


static uint8
reduce_rate(uint8 rate)
{
	switch (rate) {
		case kRateHbr3: return kRateHbr2;
		case kRateHbr2: return kRateHbr;
		case kRateHbr: return kRateRbr;
	}
	return 0;
}


static uint8
increase_rate(uint8 rate)
{
	switch (rate) {
		case kRateRbr: return kRateHbr;
		case kRateHbr: return kRateHbr2;
		case kRateHbr2: return kRateHbr3;
	}
	return 0;
}


// HPD and DP Alt Mode ---------------------------------------------------


static bool
hpd_sense(const dcn21_dp_link& link, uint32* _status)
{
	uint32 status = dp_read(hpdr(link, DCN21_HPD0_INT_STATUS));
	if (_status != NULL)
		*_status = status;
	// link_get_hpd_state() opens the HPD in interrupt mode, and hw_hpd.c
	// get_value() then reads DC_HPD_SENSE_DELAYED (after the filter).
	return status != 0xffffffff && (status & DCN21_HPD_SENSE_DELAYED) != 0;
}


// dcn10_link_encoder_enable_hpd() and program_hpd_filter() for a DP signal:
// connect delay 80 ms, disconnect 0 (in units of 10 ms).
static void
hpd_setup(const dcn21_dp_link& link)
{
	uint32 control = dp_read(hpdr(link, DCN21_HPD0_CONTROL));
	bool enable = control != 0xffffffff && (control & DCN21_HPD_EN) == 0;
	if (enable)
		dp_write(hpdr(link, DCN21_HPD0_CONTROL), control | DCN21_HPD_EN);
	dp_update(hpdr(link, DCN21_HPD0_TOGGLE_FILT_CNTL),
		DCN21_HPD_CONNECT_INT_DELAY_MASK | DCN21_HPD_DISCONNECT_INT_DELAY_MASK,
		80 / 10);
	// Linux enables HPD at init, long before detection; here the sense
	// needs the 80 ms connect filter once after the enable.
	if (enable)
		snooze(100000);
}


// dcn20_link_encoder_is_in_alt_mode().
static bool
in_alt_mode(const dcn21_dp_link& link, uint32* _cntl6)
{
	uint32 cntl6 = dp_read(DCN21_RDPCSTX_PHY_CNTL6(link.dig));
	if (_cntl6 != NULL)
		*_cntl6 = cntl6;
	if (!link.usbC || cntl6 == 0xffffffff)
		return false;
	return (cntl6 & DCN21_RDPCS_PHY_DPALT_DISABLE) == 0;
}


// wait_for_entering_dp_alt_mode(): 400 x 500 us.
static bool
wait_alt_mode(const dcn21_dp_link& link)
{
	if (!link.usbC)
		return true;
	uint32 cntl6 = 0;
	if (in_alt_mode(link, &cntl6))
		return true;
	bigtime_t start = system_time();
	for (int i = 0; i < 400; i++) {
		spin(500);
		if (in_alt_mode(link, &cntl6)) {
			DPLOG("connector %" B_PRIu32 " entered DP Alt Mode after %" B_PRId64
				" us\n", link.connector, system_time() - start);
			return true;
		}
	}
	DPLOG("connector %" B_PRIu32 " not in DP Alt Mode after 200 ms (cntl6"
		" 0x%08" B_PRIx32 ")\n", link.connector, cntl6);
	return false;
}


// dcn10_link_encoder_get_max_link_cap() and the dcn20 USB-C limit.
static void
encoder_max_link(const dcn21_dp_link& link, uint8* rate, uint32* lanes)
{
	// link_enc_feature in dcn21_resource.c is HBR2 and HBR3 capable; the
	// VBIOS encoder caps record overrides it when there is one
	// (dcn21_link_encoder_construct()). A caps value of 0 is read as no
	// record (R5 keeps the 16 low bits only).
	bool hbr2 = true;
	bool hbr3 = true;
	if (link.encoderCaps != 0) {
		hbr2 = (link.encoderCaps & kEncoderCapHbr2En) != 0;
		hbr3 = (link.encoderCaps & kEncoderCapHbr3En) != 0;
	}
	*rate = hbr3 ? kRateHbr3 : hbr2 ? kRateHbr2 : kRateHbr;
	*lanes = 4;
	uint32 cntl6 = 0;
	if (in_alt_mode(link, &cntl6)
		&& (cntl6 & DCN21_RDPCS_PHY_DPALT_DP4) == 0)
		*lanes = 2;
}


// The PHY -------------------------------------------------------------


static status_t
transmitter(const dcn21_dp_link& link, uint8 action, uint8 modeOrLaneSet,
	uint32 lanes, uint8 rate, uint8 connobj)
{
	// struct dig_transmitter_control_parameters_v1_6 (atomfirmware.h).
	struct {
		uint8	phyid;
		uint8	action;
		uint8	mode_laneset;
		uint8	lanenum;
		uint32	symclk_10khz;
		uint8	hpdsel;
		uint8	digfe_sel;
		uint8	connobj_id;
		uint8	reserved;
		uint32	reserved1;
	} _PACKED tx;
	static_assert(sizeof(tx) == 16, "transmitter control v1.6");
	memset(&tx, 0, sizeof(tx));
	tx.phyid = (uint8)link.dig;
	tx.action = action;
	tx.mode_laneset = modeOrLaneSet;
	tx.lanenum = (uint8)lanes;
	tx.symclk_10khz = link_rate_khz(rate) / 10;
	tx.hpdsel = (uint8)(link.hpd + 1);
	tx.digfe_sel = 0;	// dig_encoder_sel_to_atom() is 0 after DCE 8
	tx.connobj_id = connobj;
	return dcn21_run_table(kTableTransmitterControl, &tx, sizeof(tx));
}


// dcn21_link_encoder_acquire_phy().
static bool
acquire_phy(const dcn21_dp_link& link)
{
	uint32 reg = DCN21_RDPCSTX_PHY_CNTL6(link.dig);
	if (link.usbC) {
		uint32 value = dp_read(reg);
		if (value == 0xffffffff || (value & DCN21_RDPCS_PHY_DPALT_DISABLE) != 0) {
			DPLOG("acquire phy%" B_PRId32 ": DPALT_DISABLE set (0x%08" B_PRIx32
				")\n", link.dig, value);
			return false;
		}
		dp_update(reg, DCN21_RDPCS_PHY_DPALT_DISABLE_ACK, 0);
		spin(40);
		value = dp_read(reg);
		if (value == 0xffffffff || (value & DCN21_RDPCS_PHY_DPALT_DISABLE) != 0) {
			dp_update(reg, DCN21_RDPCS_PHY_DPALT_DISABLE_ACK,
				DCN21_RDPCS_PHY_DPALT_DISABLE_ACK);
			DPLOG("acquire phy%" B_PRId32 ": DPALT_DISABLE set after the ack"
				" (0x%08" B_PRIx32 ")\n", link.dig, value);
			return false;
		}
	}
	dp_update(reg, DCN21_RDPCS_PHY_DP_REF_CLK_EN, DCN21_RDPCS_PHY_DP_REF_CLK_EN);
	return true;
}


// dcn21_link_encoder_release_phy().
static void
release_phy(const dcn21_dp_link& link)
{
	uint32 reg = DCN21_RDPCSTX_PHY_CNTL6(link.dig);
	if (link.usbC) {
		dp_update(reg, DCN21_RDPCS_PHY_DPALT_DISABLE_ACK,
			DCN21_RDPCS_PHY_DPALT_DISABLE_ACK);
	}
	dp_update(reg, DCN21_RDPCS_PHY_DP_REF_CLK_EN, 0);
}


// dp_enable_link_phy(): dcn21_link_encoder_enable_dp_output() (acquire the
// PHY, then dcn10_link_encoder_enable_dp_output(): enc1_configure_encoder()
// and the VBIOS transmitter enable), then DP_SET_POWER D0.
static status_t
enable_link_phy(dcn21_dp_link& link, uint8 rate, uint32 lanes)
{
	link.curRate = rate;
	link.curLanes = lanes;
	if (!acquire_phy(link))
		return B_NOT_ALLOWED;
	dp_write(dpr(link, DCN21_DP_CONFIG), (lanes - 1) & DCN21_DP_UDI_LANES_MASK);
	dp_update(dpr(link, DCN21_DP_DPHY_SCRAM_CNTL), DCN21_DPHY_SCRAMBLER_ADVANCE,
		DCN21_DPHY_SCRAMBLER_ADVANCE);
	status_t status = transmitter(link, kAtomTransmitterEnable, kAtomDigModeV6Dp,
		lanes, rate, 0);
	DPLOG("phy%" B_PRId32 " on %s x%" B_PRIu32 ": %s (cntl6 0x%08" B_PRIx32
		" be 0x%08" B_PRIx32 " be_en 0x%08" B_PRIx32 ")\n", link.dig,
		rate_name(rate), lanes, strerror(status),
		dp_read(DCN21_RDPCSTX_PHY_CNTL6(link.dig)),
		dp_read(digr(link, DCN21_DIG_BE_CNTL)),
		dp_read(digr(link, DCN21_DIG_BE_EN_CNTL)));
	if (status != B_OK)
		return status;
	link.phyOn = true;
	dcn21_dpcd_write(link.aux, kDpcdSetPower, &kSetPowerD0, 1);
	return B_OK;
}


// dcn10_link_encoder_set_dp_phy_pattern_training_pattern(index).
static void
set_hw_training_pattern(dcn21_dp_link& link, uint32 index)
{
	dp_write(dpr(link, DCN21_DP_DPHY_TRAINING_PATTERN_SEL), index);
	dp_update(dpr(link, DCN21_DP_LINK_CNTL), DCN21_DP_LINK_TRAINING_COMPLETE, 0);
	dp_update(dpr(link, DCN21_DP_DPHY_CNTL), DCN21_DPHY_BYPASS, 0);
	dp_update(dpr(link, DCN21_DP_DPHY_PRBS_CNTL), DCN21_DPHY_PRBS_EN, 0);
}


// set_dp_phy_pattern_passthrough_mode(DP_PANEL_MODE_DEFAULT).
static void
set_hw_video_mode(dcn21_dp_link& link)
{
	dp_write(dpr(link, DCN21_DP_DPHY_INTERNAL_CTRL), 0);
	dp_update(dpr(link, DCN21_DP_LINK_FRAMING_CNTL),
		DCN21_DP_IDLE_BS_INTERVAL_MASK | DCN21_DP_VBID_DISABLE
			| DCN21_DP_VID_ENHANCED_FRAME_MODE,
		0x2000 | DCN21_DP_VID_ENHANCED_FRAME_MODE);
	dp_update(dpr(link, DCN21_DP_DPHY_SCRAM_CNTL),
		DCN21_DPHY_SCRAMBLER_BS_COUNT_MASK,
		0x1ffu << DCN21_DPHY_SCRAMBLER_BS_COUNT_SHIFT);
	dp_update(dpr(link, DCN21_DP_LINK_CNTL), DCN21_DP_LINK_TRAINING_COMPLETE,
		DCN21_DP_LINK_TRAINING_COMPLETE);
	dp_update(dpr(link, DCN21_DP_DPHY_CNTL), DCN21_DPHY_BYPASS, 0);
	dp_update(dpr(link, DCN21_DP_DPHY_PRBS_CNTL), DCN21_DPHY_PRBS_EN, 0);
}


// dcn10_link_encoder_dp_set_lane_settings(): the VBIOS SETUP_VSEMPH action
// once per lane (v1.6 has no lane select, so the commands are the same).
static void
set_hw_lane_settings(dcn21_dp_link& link)
{
	uint8 laneSet = (uint8)(link.vs | (link.pe << 3));
	for (uint32 lane = 0; lane < link.curLanes; lane++) {
		transmitter(link, kAtomTransmitterSetupVsemph, laneSet, link.curLanes,
			link.curRate, link.connectorObject);
	}
}


// dp_disable_link_phy(): DP_SET_POWER D3, then dcn21_link_encoder_disable_
// output(): the VBIOS transmitter disable (only while the DIG is enabled),
// link_encoder_disable(), release the PHY.
static void
disable_link_phy(dcn21_dp_link& link)
{
	dcn21_dpcd_write(link.aux, kDpcdSetPower, &kSetPowerD3, 1);
	uint32 beEn = dp_read(digr(link, DCN21_DIG_BE_EN_CNTL));
	if (beEn != 0xffffffff && (beEn & DCN21_DIG_ENABLE) != 0) {
		status_t status = transmitter(link, kAtomTransmitterDisable,
			kAtomDigModeV6Dp, link.curLanes, link.curRate, link.connectorObject);
		DPLOG("phy%" B_PRId32 " off: %s\n", link.dig, strerror(status));
		dp_write(dpr(link, DCN21_DP_DPHY_TRAINING_PATTERN_SEL), 0);
		dp_update(dpr(link, DCN21_DP_LINK_CNTL), DCN21_DP_LINK_TRAINING_COMPLETE,
			0);
		dp_write(dpr(link, DCN21_DP_DPHY_INTERNAL_CTRL), 0);
	}
	release_phy(link);
	link.phyOn = false;
	link.curRate = 0;
	link.curLanes = 0;
}


// Link training ---------------------------------------------------------


static void
dpcd_lane_settings(const dcn21_dp_link& link, uint8* lanes)
{
	// dp_hw_to_dpcd_lane_settings(): VS, PE and the max-reached bits.
	uint8 value = (uint8)(link.vs | (link.pe << 3));
	if (link.vs == kVoltageSwingMax)
		value |= 1u << 2;
	if (link.pe == kPreEmphasisMax)
		value |= 1u << 5;
	for (uint32 i = 0; i < 4; i++)
		lanes[i] = value;
}


// dpcd_set_lt_pattern_and_lane_settings(): one burst of the pattern byte and
// the lane bytes. TPS1 to TPS3 disable scrambling, TPS4 does not.
static status_t
dpcd_set_pattern_and_lanes(dcn21_dp_link& link, uint8 dpcdPattern)
{
	uint8 buffer[5];
	buffer[0] = dpcdPattern;
	if (dpcdPattern != 0 && dpcdPattern != 7)
		buffer[0] |= kScramblingDisable;
	dpcd_lane_settings(link, buffer + 1);
	return dcn21_dpcd_write(link.aux, kDpcdTrainingPatternSet, buffer,
		1 + link.curLanes);
}


static status_t
dpcd_set_lanes(dcn21_dp_link& link)
{
	uint8 lanes[4];
	dpcd_lane_settings(link, lanes);
	return dcn21_dpcd_write(link.aux, kDpcdTrainingLane0Set, lanes,
		link.curLanes);
}


// dp_get_lane_status_and_lane_adjust(): 0x202..0x207.
static status_t
lane_status(dcn21_dp_link& link, uint8* status, uint8* align, uint8* adjust)
{
	uint8 buffer[6];
	status_t result = dcn21_dpcd_read(link.aux, kDpcdLane01Status, buffer, 6);
	if (result != B_OK)
		return result;
	for (uint32 lane = 0; lane < 4; lane++) {
		status[lane] = (buffer[lane / 2] >> ((lane & 1) * 4)) & 0xf;
		adjust[lane] = (buffer[4 + lane / 2] >> ((lane & 1) * 4)) & 0xf;
	}
	*align = buffer[2];
	return B_OK;
}


static bool
all_lanes(const dcn21_dp_link& link, const uint8* status, uint8 bit)
{
	for (uint32 lane = 0; lane < link.curLanes; lane++) {
		if ((status[lane] & bit) == 0)
			return false;
	}
	return true;
}


// dp_decide_lane_settings() with disallow_per_lane_settings: the highest
// request of all lanes, PE limited by VS (maximize_lane_settings()).
static void
decide_lane_settings(dcn21_dp_link& link, const uint8* adjust)
{
	uint8 vs = 0;
	uint8 pe = 0;
	for (uint32 lane = 0; lane < link.curLanes; lane++) {
		uint8 laneVs = adjust[lane] & 0x3;
		uint8 lanePe = (adjust[lane] >> 2) & 0x3;
		if (laneVs > vs)
			vs = laneVs;
		if (lanePe > pe)
			pe = lanePe;
	}
	static const uint8 kMaxPe[4] = { 3, 2, 1, 0 };
	if (pe > kMaxPe[vs])
		pe = kMaxPe[vs];
	link.vs = vs;
	link.pe = pe;
}


static dp_training_result
cr_failure(const dcn21_dp_link& link, const uint8* status)
{
	if ((status[0] & kLaneCrDone) == 0)
		return LT_CR_FAIL_LANE0;
	if (link.curLanes >= 2 && (status[1] & kLaneCrDone) == 0)
		return LT_CR_FAIL_LANE1;
	if (link.curLanes >= 4 && ((status[2] & kLaneCrDone) == 0
			|| (status[3] & kLaneCrDone) == 0))
		return LT_CR_FAIL_LANE23;
	return LT_SUCCESS;
}


// perform_8b_10b_clock_recovery_sequence().
static dp_training_result
clock_recovery(dcn21_dp_link& link)
{
	set_hw_training_pattern(link, 0);	// TPS1
	uint32 retriesCr = 0;
	uint32 retryCount = 0;
	uint8 status[4] = {};
	uint8 adjust[4] = {};
	uint8 align = 0;
	while (retriesCr < kMaxRetryCount && retryCount < kMaxCrRetry) {
		set_hw_lane_settings(link);
		if (retryCount == 0)
			dpcd_set_pattern_and_lanes(link, 1);
		else
			dpcd_set_lanes(link);
		snooze(link.crIntervalUs);
		if (lane_status(link, status, &align, adjust) != B_OK)
			return LT_ABORT;
		if (all_lanes(link, status, kLaneCrDone))
			return LT_SUCCESS;
		// Max VS reached.
		if (link.vs == kVoltageSwingMax)
			break;
		if (link.vs == (adjust[0] & 0x3))
			retriesCr++;
		else
			retriesCr = 0;
		decide_lane_settings(link, adjust);
		retryCount++;
	}
	return cr_failure(link, status);
}


// perform_8b_10b_channel_equalization_sequence().
static dp_training_result
channel_equalization(dcn21_dp_link& link, uint32 hwPattern, uint8 dpcdPattern)
{
	set_hw_training_pattern(link, hwPattern);
	uint8 status[4] = {};
	uint8 adjust[4] = {};
	uint8 align = 0;
	for (uint32 retries = 0; retries <= kMaxRetryCount; retries++) {
		set_hw_lane_settings(link);
		if (retries == 0)
			dpcd_set_pattern_and_lanes(link, dpcdPattern);
		else
			dpcd_set_lanes(link);
		snooze(link.eqIntervalUs);
		if (lane_status(link, status, &align, adjust) != B_OK)
			return LT_ABORT;
		if (!all_lanes(link, status, kLaneCrDone)) {
			return (status[0] & kLaneCrDone) != 0 ? LT_EQ_FAIL_CR_PARTIAL
				: LT_EQ_FAIL_CR;
		}
		if (all_lanes(link, status, kLaneChannelEqDone)
			&& all_lanes(link, status, kLaneSymbolLocked)
			&& (align & kInterlaneAlignDone) != 0)
			return LT_SUCCESS;
		decide_lane_settings(link, adjust);
	}
	return LT_EQ_FAIL_EQ;
}


// dp_check_link_loss_status(): 0x200..0x205.
static dp_training_result
link_loss_status(dcn21_dp_link& link)
{
	uint8 buffer[6];
	if (dcn21_dpcd_read(link.aux, kDpcdSinkCount, buffer, 6) != B_OK)
		return LT_LINK_LOSS;
	for (uint32 lane = 0; lane < link.curLanes; lane++) {
		uint8 status = (buffer[2 + lane / 2] >> ((lane & 1) * 4)) & 0xf;
		if ((status & kLaneChannelEqDone) == 0 || (status & kLaneCrDone) == 0
			|| (status & kLaneSymbolLocked) == 0
			|| (buffer[4] & kInterlaneAlignDone) == 0)
			return LT_LINK_LOSS;
	}
	return LT_SUCCESS;
}


// perform_post_lt_adj_req_sequence().
static bool
post_lt_adjust(dcn21_dp_link& link)
{
	uint8 status[4];
	uint8 adjust[4];
	uint8 align;
	for (uint32 count = 0; count < kPostLtAdjReqLimit; count++) {
		bool changed = false;
		for (uint32 timer = 0; timer < kPostLtAdjReqTimeout; timer++) {
			if (lane_status(link, status, &align, adjust) != B_OK)
				return false;
			if ((align & kPostLtAdjReqInProgress) == 0)
				return true;
			if (!all_lanes(link, status, kLaneCrDone)
				|| !all_lanes(link, status, kLaneChannelEqDone)
				|| !all_lanes(link, status, kLaneSymbolLocked)
				|| (align & kInterlaneAlignDone) == 0)
				return false;
			for (uint32 lane = 0; lane < link.curLanes; lane++) {
				if (link.vs != (adjust[lane] & 0x3)
					|| link.pe != ((adjust[lane] >> 2) & 0x3)) {
					changed = true;
					break;
				}
			}
			if (changed) {
				decide_lane_settings(link, adjust);
				set_hw_lane_settings(link);
				dpcd_set_lanes(link);
				break;
			}
			snooze(1000);
		}
		if (!changed)
			return true;
	}
	return true;
}


// dp_perform_link_training() for 8b/10b without LTTPR. DCN 2.1 has no
// VBIOS LTTPR awareness (dc->caps.vbios_lttpr_aware stays false), so
// dp_retrieve_lttpr_cap() returns DC_NOT_SUPPORTED and Linux trains in
// LTTPR_MODE_NON_LTTPR; a repeater on the way runs transparently.
static dp_training_result
perform_link_training(dcn21_dp_link& link, bool skipVideoPattern)
{
	// decide_8b_10b_training_settings().
	uint32 eqHw = 1;
	uint8 eqDpcd = 2;
	if (link.tps4) {
		eqHw = 3;
		eqDpcd = 7;
	} else if (link.tps3) {
		eqHw = 2;
		eqDpcd = 3;
	}
	link.vs = 0;
	link.pe = 0;

	// dpcd_exit_training_mode(), dpcd_configure_lttpr_mode() (nothing),
	// dp_set_fec_ready(false) (nothing to undo), channel coding 8b/10b.
	uint8 zero = 0;
	dcn21_dpcd_write(link.aux, kDpcdTrainingPatternSet, &zero, 1);
	uint8 coding = 1;
	dcn21_dpcd_write(link.aux, kDpcdMainLinkChannelCodingSet, &coding, 1);

	// dpcd_set_link_settings(): spread, lane count + enhanced framing (+
	// POST_LT_ADJ_REQ_GRANTED below TPS4), link rate.
	uint8 spread = kLinkSpread05Downspread30KHz;
	dcn21_dpcd_write(link.aux, kDpcdDownspreadCtrl, &spread, 1);
	uint8 laneCountSet = (uint8)link.curLanes | kEnhancedFrameCap;
	if (eqDpcd != 7 && link.postLtAdj)
		laneCountSet |= kPostLtAdjReqSupported;
	dcn21_dpcd_write(link.aux, kDpcdLaneCountSet, &laneCountSet, 1);
	uint8 rate = link.curRate;
	dcn21_dpcd_write(link.aux, kDpcdLinkBwSet, &rate, 1);

	dp_training_result result = clock_recovery(link);
	if (result == LT_SUCCESS)
		result = channel_equalization(link, eqHw, eqDpcd);

	// Exit training mode, then dp_transition_to_video_idle().
	dcn21_dpcd_write(link.aux, kDpcdTrainingPatternSet, &zero, 1);
	if (result == LT_SUCCESS || !skipVideoPattern) {
		set_hw_video_mode(link);
		if (!link.postLtAdj || eqDpcd == 7) {
			if (result == LT_SUCCESS) {
				snooze(5000);
				result = link_loss_status(link);
			}
		} else {
			if (result == LT_SUCCESS && !post_lt_adjust(link))
				result = LT_LQA_FAIL;
			uint8 set = (uint8)link.curLanes | kEnhancedFrameCap;
			dcn21_dpcd_write(link.aux, kDpcdLaneCountSet, &set, 1);
		}
	}
	DPLOG("training %s x%" B_PRIu32 ": %s (vs %u pe %u, tps%u)\n",
		rate_name(link.curRate), link.curLanes, result_name(result), link.vs,
		link.pe, eqDpcd == 7 ? 4 : eqDpcd);
	return result;
}


// decide_fallback_link_setting() for 8b/10b.
static bool
decide_fallback(uint8* maxRate, uint32 maxLanes, uint8* rate, uint32* lanes,
	dp_training_result result)
{
	switch (result) {
		case LT_CR_FAIL_LANE0:
		case LT_CR_FAIL_LANE1:
		case LT_CR_FAIL_LANE23:
		case LT_LQA_FAIL:
			if (*rate > kRateRbr)
				*rate = reduce_rate(*rate);
			else if (*lanes > 1) {
				*rate = *maxRate;
				if (result == LT_CR_FAIL_LANE0)
					return false;
				else if (result == LT_CR_FAIL_LANE1)
					*lanes = 1;
				else if (result == LT_CR_FAIL_LANE23)
					*lanes = 2;
				else
					*lanes /= 2;
			} else
				return false;
			return true;
		case LT_EQ_FAIL_EQ:
		case LT_EQ_FAIL_CR_PARTIAL:
			if (*lanes > 1)
				*lanes /= 2;
			else if (*rate > kRateRbr) {
				*rate = reduce_rate(*rate);
				*maxRate = *rate;
				*lanes = maxLanes;
			} else
				return false;
			return true;
		case LT_EQ_FAIL_CR:
			if (*rate > kRateRbr) {
				*rate = reduce_rate(*rate);
				*maxRate = *rate;
				*lanes = maxLanes;
			} else
				return false;
			return true;
		default:
			return false;
	}
}


// dp_verify_link_cap_with_retries() -> dp_verify_link_cap(): train at the
// known limit, fall back until a setting trains, take that as the verified
// cap, and turn the PHY off again.
static bool
verify_link_cap(dcn21_dp_link& link, uint8 maxRate, uint32 maxLanes)
{
	for (int attempt = 0; attempt < kVerifyRetries; attempt++) {
		if (!hpd_sense(link, NULL))
			return false;
		// apply_usbc_combo_phy_reset_wa() (usbc_combo_phy_reset_wa true in
		// dcn21_resource.c debug_defaults_drv): one PHY on/off cycle first.
		if (link.usbC) {
			dcn_step("dp-phy-reset-wa");
			if (enable_link_phy(link, maxRate, maxLanes) == B_OK)
				disable_link_phy(link);
		}
		uint8 limitRate = maxRate;
		uint8 rate = maxRate;
		uint32 lanes = maxLanes;
		dp_training_result result;
		bool success = false;
		do {
			dcn_step("dp-verify");
			if (enable_link_phy(link, rate, lanes) != B_OK) {
				result = LT_ABORT;
				break;
			}
			result = perform_link_training(link, rate != kRateRbr);
			if (result == LT_SUCCESS) {
				success = true;
				snooze(1000);
			} else if (result == LT_LINK_LOSS)
				success = true;
			disable_link_phy(link);
		} while (!success && decide_fallback(&limitRate, maxLanes, &rate, &lanes,
			result));
		if (success) {
			link.verifiedRate = rate;
			link.verifiedLanes = lanes;
			DPLOG("connector %" B_PRIu32 " verified link %s x%" B_PRIu32 "\n",
				link.connector, rate_name(rate), lanes);
			return true;
		}
	}
	link.verifiedRate = 0;
	link.verifiedLanes = 0;
	return false;
}


// decide_dp_link_settings(): the lowest rate x lanes that carries the stream.
static bool
decide_link_settings(const dcn21_dp_link& link, uint32 requiredKbps,
	uint8* rate, uint32* lanes)
{
	if (requiredKbps > link_bandwidth_kbps(link.verifiedRate,
			link.verifiedLanes))
		return false;
	uint8 r = kRateRbr;
	uint32 l = 1;
	while (r != 0 && r <= link.verifiedRate) {
		if (requiredKbps <= link_bandwidth_kbps(r, l)) {
			*rate = r;
			*lanes = l;
			return true;
		}
		if (l < link.verifiedLanes)
			l *= 2;
		else {
			r = increase_rate(r);
			l = 1;
		}
	}
	return false;
}


// The stream encoder --------------------------------------------------


// enc1_setup_stereo_sync(otg, false), then enc2_stream_encoder_dp_set_
// stream_attribute() for RGB, 8 bpc, sRGB full range.
static void
set_stream_attribute(dcn21_dp_link& link)
{
	const dcn_timing& t = link.head.timing;
	dp_update(digr(link, DCN21_DIG_FE_CNTL), DCN21_DIG_STEREOSYNC_SELECT_MASK,
		link.head.otg << DCN21_DIG_STEREOSYNC_SELECT_SHIFT);
	dp_update(digr(link, DCN21_DIG_FE_CNTL), DCN21_DIG_STEREOSYNC_GATE_EN,
		DCN21_DIG_STEREOSYNC_GATE_EN);
	// DP_PIXEL_ENCODING RGB444 0, DP_COMPONENT_DEPTH 8 bpc 1.
	dp_update(dpr(link, DCN21_DP_PIXEL_FORMAT), DCN21_DP_PIXEL_ENCODING_MASK
		| DCN21_DP_COMPONENT_DEPTH_MASK, 1u << DCN21_DP_COMPONENT_DEPTH_SHIFT);
	// MISC1: bit 6 (VSC SDP colorimetry) and bit 7 (sRGB) clear. MISC0:
	// asynchronous clock, colorimetry bpc 1 (8 bpc) << 5, sRGB.
	uint32 misc1 = dp_read(dpr(link, DCN21_DP_MSA_MISC));
	if (misc1 == 0xffffffff)
		return;
	misc1 &= ~(0x40u | 0x80u);
	uint32 misc0 = 1u << 5;
	dp_write(dpr(link, DCN21_DP_MSA_COLORIMETRY),
		misc0 << DCN21_DP_MSA_MISC0_SHIFT);
	dp_write(dpr(link, DCN21_DP_MSA_MISC), misc1);
	dp_write(dpr(link, DCN21_DP_MSA_TIMING_PARAM1),
		(t.hTotal << 16) | t.vTotal);
	uint32 hBlank = t.hTotal - t.hActive;
	uint32 hBackPorch = hBlank - t.hFrontPorch - t.hSync;
	uint32 hStart = t.hSync + hBackPorch;
	uint32 vStart = t.vTotal - t.vActive - t.vFrontPorch;
	dp_write(dpr(link, DCN21_DP_MSA_TIMING_PARAM2), (hStart << 16) | vStart);
	dp_write(dpr(link, DCN21_DP_MSA_TIMING_PARAM3), (t.hSync << 16)
		| ((t.hPositive ? 0u : 1u) << 31) | t.vSync
		| ((t.vPositive ? 0u : 1u) << 15));
	dp_write(dpr(link, DCN21_DP_MSA_TIMING_PARAM4),
		(t.hActive << 16) | t.vActive);
	dp_update(dpr(link, DCN21_DP_SEC_FRAMING4), DCN21_DP_SST_SDP_SPLITTING,
		(link.dprxFeature & kSstSplitSdpCap) != 0 ? DCN21_DP_SST_SDP_SPLITTING
			: 0);
}


// dcn10_link_encoder_connect_dig_be_to_fe() (setup_dio_stream_encoder()).
static void
connect_be_to_fe(dcn21_dp_link& link)
{
	dp_update(digr(link, DCN21_DIG_BE_CNTL), DCN21_DIG_FE_SOURCE_SELECT_MASK,
		dp_read(digr(link, DCN21_DIG_BE_CNTL))
			| ((1u << link.dig) << DCN21_DIG_FE_SOURCE_SELECT_SHIFT));
	link.head.beConnected = true;
}


// enc2_stream_encoder_dp_unblank().
static void
unblank(dcn21_dp_link& link)
{
	uint32 nVid = 0x8000;
	uint64 mVid = (uint64)nVid * link.head.timing.pixelKHz
		/ link_rate_khz(link.curRate);
	dp_update(dpr(link, DCN21_DP_VID_TIMING), DCN21_DP_VID_M_N_GEN_EN, 0);
	dp_update(dpr(link, DCN21_DP_VID_N), DCN21_DP_VID_MN_MASK, nVid);
	dp_update(dpr(link, DCN21_DP_VID_M), DCN21_DP_VID_MN_MASK, (uint32)mVid);
	dp_update(dpr(link, DCN21_DP_VID_TIMING), DCN21_DP_VID_M_N_GEN_EN
		| DCN21_DP_VID_N_MUL_MASK, DCN21_DP_VID_M_N_GEN_EN);
	dp_update(dpr(link, DCN21_DP_VID_STREAM_CNTL), DCN21_DP_VID_STREAM_ENABLE,
		0);
	dp_wait(dpr(link, DCN21_DP_VID_STREAM_CNTL), DCN21_DP_VID_STREAM_STATUS,
		false, 10, 5000);
	dp_update(digr(link, DCN21_DIG_FE_CNTL), DCN21_DIG_START, DCN21_DIG_START);
	spin(1);
	dp_update(digr(link, DCN21_DIG_FE_CNTL), DCN21_DIG_START, 0);
	dp_update(dpr(link, DCN21_DP_STEER_FIFO), DCN21_DP_STEER_FIFO_RESET,
		DCN21_DP_STEER_FIFO_RESET);
	spin(10);
	dp_update(dpr(link, DCN21_DP_STEER_FIFO), DCN21_DP_STEER_FIFO_RESET, 0);
	spin(100);
	dp_update(dpr(link, DCN21_DP_VID_STREAM_CNTL), DCN21_DP_VID_STREAM_ENABLE,
		DCN21_DP_VID_STREAM_ENABLE);
	DPLOG("unblank: m %" B_PRIu32 " n %" B_PRIu32 "\n", (uint32)mVid, nVid);
}


// enc1_stream_encoder_dp_blank().
static void
blank(dcn21_dp_link& link)
{
	uint32 control = dp_read(dpr(link, DCN21_DP_VID_STREAM_CNTL));
	if (control == 0xffffffff || (control & DCN21_DP_VID_STREAM_ENABLE) == 0)
		return;
	dp_update(dpr(link, DCN21_DP_VID_STREAM_CNTL),
		DCN21_DP_VID_STREAM_DIS_DEFER_MASK, 2u << 8);
	dp_update(dpr(link, DCN21_DP_VID_STREAM_CNTL), DCN21_DP_VID_STREAM_ENABLE,
		0);
	dp_wait(dpr(link, DCN21_DP_VID_STREAM_CNTL), DCN21_DP_VID_STREAM_STATUS,
		false, 10, kDpBlankMaxRetry * 501);
	dp_update(dpr(link, DCN21_DP_STEER_FIFO), DCN21_DP_STEER_FIFO_RESET,
		DCN21_DP_STEER_FIFO_RESET);
}


// The chain from the DTO to the pins, read back (reads only).
static void
log_chain(dcn21_dp_link& link, const char* stage)
{
	uint32 otg = link.head.otg;
	uint8 lanes[6] = {};
	dcn21_dpcd_read(link.aux, kDpcdSinkCount, lanes, 6);
	DPLOG("chain %s: otg%" B_PRIu32 " rate 0x%08" B_PRIx32 " frame %" B_PRIu32
		" dig%" B_PRId32 " fe 0x%08" B_PRIx32 " be 0x%08" B_PRIx32 " be_en 0x%08"
		B_PRIx32 " dp link 0x%08" B_PRIx32 " config 0x%08" B_PRIx32 " stream 0x%08"
		B_PRIx32 " tps 0x%" B_PRIx32 " cntl6 0x%08" B_PRIx32 " dpcd 200h %02x %02x"
		" %02x %02x %02x %02x\n", stage, otg,
		dp_seg1_read(DCN21_OTG_PIXEL_RATE_CNTL + otg * 4),
		dp_read(DCN21_OTG_STATUS_FRAME_COUNT + otg * DCN21_OTG_STRIDE)
			& DCN21_OTG_FRAME_COUNT_MASK, link.dig,
		dp_read(digr(link, DCN21_DIG_FE_CNTL)),
		dp_read(digr(link, DCN21_DIG_BE_CNTL)),
		dp_read(digr(link, DCN21_DIG_BE_EN_CNTL)),
		dp_read(dpr(link, DCN21_DP_LINK_CNTL)),
		dp_read(dpr(link, DCN21_DP_CONFIG)),
		dp_read(dpr(link, DCN21_DP_VID_STREAM_CNTL)),
		dp_read(dpr(link, DCN21_DP_DPHY_TRAINING_PATTERN_SEL)),
		dp_read(DCN21_RDPCSTX_PHY_CNTL6(link.dig)), lanes[0], lanes[1],
		lanes[2], lanes[3], lanes[4], lanes[5]);
}


static const char*
check_chain(dcn21_dp_link& link)
{
	uint32 rate = dp_seg1_read(DCN21_OTG_PIXEL_RATE_CNTL + link.head.otg * 4);
	if ((rate & DCN21_DP_DTO_ENABLE) == 0)
		return "OTG_PIXEL_RATE_CNTL DP_DTO_ENABLE is 0 (no pixel clock)";
	uint32 be = dp_read(digr(link, DCN21_DIG_BE_CNTL));
	if (((be & DCN21_DIG_FE_SOURCE_SELECT_MASK)
			>> DCN21_DIG_FE_SOURCE_SELECT_SHIFT) != (1u << link.dig))
		return "DIG_BE_CNTL has no front end";
	if (((be & DCN21_DIG_MODE_MASK) >> DCN21_DIG_MODE_SHIFT) != DCN21_DIG_MODE_DP)
		return "DIG_BE_CNTL is not in DP mode";
	uint32 beEn = dp_read(digr(link, DCN21_DIG_BE_EN_CNTL));
	if ((beEn & DCN21_DIG_ENABLE) == 0)
		return "DIG_BE_EN_CNTL DIG_ENABLE is 0";
	if ((beEn & DCN21_DIG_SYMCLK_BE_ON) == 0)
		return "DIG_BE_EN_CNTL DIG_SYMCLK_BE_ON is 0 (no symbol clock)";
	if ((dp_read(dpr(link, DCN21_DP_LINK_CNTL))
			& DCN21_DP_LINK_TRAINING_COMPLETE) == 0)
		return "DP_LINK_CNTL training not complete";
	if ((dp_read(dpr(link, DCN21_DP_VID_STREAM_CNTL))
			& DCN21_DP_VID_STREAM_STATUS) == 0)
		return "DP_VID_STREAM_STATUS is 0 (no video on the link)";
	if ((rate & DCN21_OTG_DIO_FIFO_ERROR_MASK) != 0)
		return "OTG_PIXEL_RATE_CNTL DIO FIFO error";
	if (link_loss_status(link) != LT_SUCCESS)
		return "the sink reports the link lost (DPCD 202h-204h)";
	return NULL;
}


// Detection -----------------------------------------------------------


// dpcd_set_source_specific_data(): AMD's OUI 00 00 1a, then the device id.
static void
set_source_specific_data(dcn21_dp_link& link)
{
	uint8 oui[3] = {};
	if (dcn21_dpcd_read(link.aux, kDpcdSourceOui, oui, 3) != B_OK)
		return;
	if (oui[0] != 0 || oui[1] != 0 || oui[2] != 0x1a) {
		static const uint8 kAmdOui[3] = { 0x00, 0x00, 0x1a };
		dcn21_dpcd_write(link.aux, kDpcdSourceOui, kAmdOui, 3);
	}
	uint16 chip = gInfo->shared_info->pciID;
	uint8 device[9] = { (uint8)chip, (uint8)(chip >> 8), 0, 0, 0, 0,
		kDceVersionDcn21, 0, 0 };
	dcn21_dpcd_write(link.aux, kDpcdSourceOui + 3, device, sizeof(device));
}


// retrieve_link_cap() for DCN 2.1 (no LTTPR), then the EDID.
static status_t
retrieve_link_cap(dcn21_dp_link& link)
{
	dcn21_aux_configure_timeout(link.aux, kAuxTimeoutLttprUs);
	DPLOG("connector %" B_PRIu32 ": lttpr caps not read (DCN 2.1 has no VBIOS"
		" LTTPR awareness, as dp_retrieve_lttpr_cap())\n", link.connector);
	// wake_up_aux_channel(): read DP_SET_POWER up to 10 times, 1 ms apart
	// while it fails or reads D3.
	status_t status = B_ERROR;
	uint8 power = 0;
	for (int i = 0; i < 10; i++) {
		status = dcn21_dpcd_read(link.aux, kDpcdSetPower, &power, 1);
		if (status == B_OK && power != kSetPowerD3)
			break;
		snooze(1000);
	}
	if (status != B_OK) {
		dcn21_dpcd_write(link.aux, kDpcdSetPower, &kSetPowerD0, 1);
		dcn21_dpcd_write(link.aux, kDpcdSetPower, &kSetPowerD3, 1);
		DPLOG("connector %" B_PRIu32 ": failed to power up the sink (%s)\n",
			link.connector, strerror(status));
		return status;
	}
	set_source_specific_data(link);
	snooze(30000);	// post_oui_delay
	for (int i = 0; i < 3; i++) {
		status = dcn21_dpcd_read(link.aux, kDpcdRev, link.caps, 16);
		if (status == B_OK)
			break;
	}
	if (status != B_OK) {
		DPLOG("connector %" B_PRIu32 ": receiver caps read failed (%s)\n",
			link.connector, strerror(status));
		return status;
	}
	dcn21_aux_configure_timeout(link.aux, kAuxTimeoutDefaultUs);
	if ((link.caps[kDpcdTrainingAuxRdInterval] & kExtReceiverCapPresent) != 0) {
		uint8 ext[16];
		if (dcn21_dpcd_read(link.aux, kDpcdDp13DpcdRev, ext, 16) == B_OK)
			memcpy(link.caps, ext, 16);
		dcn21_dpcd_read(link.aux, kDpcdDprxFeatureList, &link.dprxFeature, 1);
	}
	link.rev = link.caps[0];
	link.maxRate = rate_from_max_link_bw(link.caps[1]);
	link.maxLanes = link.caps[kDpcdMaxLaneCount] & 0x1f;
	link.postLtAdj = (link.caps[kDpcdMaxLaneCount] & kPostLtAdjReqSupported)
		!= 0;
	link.tps3 = (link.caps[kDpcdMaxLaneCount] & kTps3Supported) != 0;
	link.tps4 = (link.caps[3] & kTps4Supported) != 0;
	// get_cr_training_aux_rd_interval() / get_eq_training_aux_rd_interval()
	// for DPCD 1.2 and later; 100 us and 400 us before.
	uint8 interval = 0;
	if (link.rev >= 0x12) {
		dcn21_dpcd_read(link.aux, kDpcdTrainingAuxRdInterval, &interval, 1);
		interval &= 0x7f;
	}
	link.crIntervalUs = interval != 0 ? interval * 4000u : 100u;
	static const uint32 kEq[7] = { 400, 4000, 8000, 12000, 16000, 32000,
		64000 };
	link.eqIntervalUs = interval < 7 ? kEq[interval] : 400;
	uint8 sink = 0;
	dcn21_dpcd_read(link.aux, kDpcdSinkCount, &sink, 1);
	link.sinkCount = sink & 0xbf;
	DPLOG("connector %" B_PRIu32 " dpcd %u.%u max %s x%" B_PRIu32 " tps3 %d"
		" tps4 %d post-lt-adj %d downstream 0x%02x sink count %u feature 0x%02x"
		" cr %" B_PRIu32 " us eq %" B_PRIu32 " us\n", link.connector,
		link.rev >> 4, link.rev & 0xf, rate_name(link.maxRate), link.maxLanes,
		link.tps3, link.tps4, link.postLtAdj, link.caps[5], link.sinkCount & 0x3f,
		link.dprxFeature, link.crIntervalUs, link.eqIntervalUs);
	if (link.maxRate == 0 || (link.maxLanes != 1 && link.maxLanes != 2
			&& link.maxLanes != 4)) {
		DPLOG("connector %" B_PRIu32 ": caps are not a DP sink's\n",
			link.connector);
		return B_BAD_DATA;
	}

	// The EDID over I2C-over-AUX.
	edid1_raw raw;
	status = dcn21_aux_read_edid_block(link.aux, 0, (uint8*)&raw);
	uint8 sum = 0;
	for (uint32 i = 0; i < 128; i++)
		sum += ((uint8*)&raw)[i];
	link.edidFound = status == B_OK && sum == 0;
	if (link.edidFound) {
		edid_decode(&link.edid, &raw);
		DPLOG("connector %" B_PRIu32 " edid over aux: %u extension block(s)\n",
			link.connector, ((uint8*)&raw)[126]);
	} else {
		DPLOG("connector %" B_PRIu32 " edid over aux: %s (checksum 0x%02x)\n",
			link.connector, strerror(status), sum);
	}
	return B_OK;
}


static dcn21_dp_link*
dp_link(uint32 connector)
{
	if (connector >= ATOM_MAX_SUPPORTED_DEVICE)
		return NULL;
	return &sLinks[connector];
}


// One probe, also used by the watch on a new plug.
static status_t
probe_locked(dcn21_dp_link& link)
{
	uint32 status = 0;
	hpd_setup(link);
	bool high = hpd_sense(link, &status);
	uint32 cntl6 = 0;
	bool alt = in_alt_mode(link, &cntl6);
	DPLOG("connector %" B_PRIu32 " hpd%" B_PRId32 " status 0x%08" B_PRIx32
		" sense %d; usb-c %d alt mode %d (cntl6 0x%08" B_PRIx32 " dp4 %d)\n",
		link.connector, link.hpd + 1, status, high, link.usbC, alt, cntl6,
		(cntl6 & DCN21_RDPCS_PHY_DPALT_DP4) != 0 && cntl6 != 0xffffffff);
	if (status == 0xffffffff)
		return B_IO_ERROR;
	if (!high) {
		DPLOG("connector %" B_PRIu32 " connected no (hpd low)\n",
			link.connector);
		return B_DEV_NOT_READY;
	}
	if (link.usbC && !wait_alt_mode(link))
		return B_DEV_NOT_READY;
	status_t result = dcn21_aux_init(link.aux);
	if (result != B_OK)
		return result;
	result = retrieve_link_cap(link);
	DPLOG("connector %" B_PRIu32 " connected %s (aux %" B_PRIu32 " transactions,"
		" %" B_PRIu32 " failed)\n", link.connector, result == B_OK ? "yes" : "no",
		link.aux.transactions, link.aux.failures);
	return result;
}


status_t
dcn21_dp_probe(uint32 connector, bool hasI2c, uint8 i2cId, bool hasHpd,
	uint8 hpdPin)
{
	dcn21_dp_link* link = dp_link(connector);
	connector_info* info = connector < ATOM_MAX_SUPPORTED_DEVICE
		? gConnector[connector] : NULL;
	if (link == NULL || info == NULL)
		return B_BAD_VALUE;
	pthread_mutex_lock(&sDpLock);
	memset(link, 0, sizeof(*link));
	link->connector = connector;
	link->hpd = -1;
	link->dig = dcn21_transmitter(info->encoder);
	link->encoderObject = (uint8)info->encoder.objectID;
	link->connectorObject = (uint8)info->objectID;
	link->encoderCaps = info->encoder.capabilities;
	link->usbC = (link->encoderCaps & kEncoderCapUsbC) != 0;

	// The DDC line of the I2C record is the AUX engine; the HPD record is
	// the HPD source (hw_translate_dcn21.c, as step 1 maps them).
	static const uint32 kDdcMasks[5] = { DCN21_GPIO_DDC1_MASK,
		DCN21_GPIO_DDC2_MASK, DCN21_GPIO_DDC3_MASK, DCN21_GPIO_DDC4_MASK,
		DCN21_GPIO_DDC5_MASK };
	static const uint32 kHpdBits[6] = { 0x00000001, 0x00000100, 0x00010000,
		0x01000000, 0x04000000, 0x10000000 };
	int32 pad = -1;
	uint32 reg = 0;
	uint8 shift = 0;
	if (hasI2c && dcn_vbios_pin_lookup(i2cId, &reg, &shift)) {
		for (uint32 i = 0; i < 5; i++) {
			if (reg == DCN21_SEG2 + kDdcMasks[i] + 1)
				pad = (int32)i;
		}
	}
	if (hasHpd && dcn_vbios_pin_lookup(hpdPin, &reg, &shift)
		&& reg == DCN21_SEG2 + DCN21_GPIO_HPD_A && shift < 32) {
		for (uint32 i = 0; i < 6; i++) {
			if ((1u << shift) == kHpdBits[i])
				link->hpd = (int32)i;
		}
	}
	DPLOG("connector %" B_PRIu32 " DP encoder 0x%x enum %" B_PRIu32 " -> dig %"
		B_PRId32 ", caps 0x%04" B_PRIx32 " (usb-c %d), i2c 0x%02x -> aux %"
		B_PRId32 ", hpd pin 0x%02x -> HPD%" B_PRId32 ";"
		" TRANSMITTER_QUERY_DP_ALT is DCN 3.1+, DCN 2.1 reads RDPCSTX_PHY_CNTL6\n",
		connector, (unsigned)info->encoder.objectID,
		info->encoder.linkEnumeration, link->dig, link->encoderCaps, link->usbC,
		hasI2c ? i2cId : 0xff, pad, hasHpd ? hpdPin : 0xff, link->hpd + 1);
	if (pad < 0 || link->hpd < 0 || (uint32)link->hpd >= DCN21_HPD_BLOCKS
		|| link->dig < 0 || (uint32)link->dig >= DCN21_DIG_COUNT) {
		DPLOG("connector %" B_PRIu32 ": no AUX, HPD or DIG for it, skipped\n",
			connector);
		pthread_mutex_unlock(&sDpLock);
		return B_NOT_SUPPORTED;
	}
	// The lit panel's DIG is never this connector's.
	uint32 be = dp_read(digr(*link, DCN21_DIG_BE_CNTL));
	if (be == 0xffffffff || (be & DCN21_DIG_FE_SOURCE_SELECT_MASK) != 0) {
		DPLOG("connector %" B_PRIu32 ": dig%" B_PRId32 " be 0x%08" B_PRIx32
			" is in use, skipped\n", connector, link->dig, be);
		pthread_mutex_unlock(&sDpLock);
		return B_BUSY;
	}
	link->aux.inst = (uint32)pad;
	link->aux.ddcMask = kDdcMasks[pad];
	link->aux.ddcNumber = (uint32)pad + 1;
	link->aux.hpd = link->hpd;
	link->probed = true;
	status_t status = probe_locked(*link);
	pthread_mutex_unlock(&sDpLock);
	return status;
}


// The start -----------------------------------------------------------


static void
head_off_locked(dcn21_dp_link& link, const char* why)
{
	DPLOG("connector %" B_PRIu32 " head off: %s\n", link.connector, why);
	// link_set_dpms_off(): blank, disable the link, then the pipe.
	blank(link);
	if (link.phyOn)
		disable_link_phy(link);
	dcn21_head_off(link.head);
	link.headOn = false;
}


// link_set_dpms_on() for DP SST, from the link encoder setup to unblank.
static status_t
dpms_on(dcn21_dp_link& link, uint8 rate, uint32 lanes)
{
	dcn_step("dp-encoder-setup");
	// dcn10_link_encoder_setup(DISPLAY_PORT): DIG_MODE 0.
	dp_update(digr(link, DCN21_DIG_BE_CNTL), DCN21_DIG_MODE_MASK,
		DCN21_DIG_MODE_DP << DCN21_DIG_MODE_SHIFT);
	// setup_dio_stream_attribute(): stereo sync and the MSA.
	set_stream_attribute(link);
	// update_info_frame: no SDP for an RGB SDR stream.

	// enable_link_dp(): source data, then perform_link_training_with_
	// retries(); before the first try setup_stream_encoder() (connect the
	// back end to the front end) so the idle pattern follows training.
	dcn_step("dp-train");
	set_source_specific_data(link);
	connect_be_to_fe(link);
	bool skipVideoPattern = rate != kRateRbr;
	bigtime_t delay = kRetryDelay;
	dp_training_result result = LT_CR_FAIL_LANE0;
	for (int attempt = 0; attempt < kTrainingAttempts; attempt++) {
		if (enable_link_phy(link, rate, lanes) != B_OK) {
			result = LT_ABORT;
			break;
		}
		link.head.phyOn = false;	// the DP PHY is ours, not dcn21_head_off()'s
		// dp_set_panel_mode(DP_PANEL_MODE_DEFAULT).
		dp_write(dpr(link, DCN21_DP_DPHY_INTERNAL_CTRL), 0);
		result = perform_link_training(link, skipVideoPattern);
		if (result == LT_SUCCESS)
			break;
		if (attempt == kTrainingAttempts - 1 || result == LT_ABORT)
			break;
		disable_link_phy(link);
		if (!hpd_sense(link, NULL)) {
			result = LT_ABORT;
			break;
		}
		snooze(delay);
		delay += kRetryDelay;
	}
	log_chain(link, "after training");
	if (result != LT_SUCCESS) {
		DPLOG("connector %" B_PRIu32 " training at %s x%" B_PRIu32 " failed: %s\n",
			link.connector, rate_name(rate), lanes, result_name(result));
		return B_ERROR;
	}
	// dp_set_fec_enable(): FEC is not made ready (deliberate difference).

	// link_set_dpms_on(): "This second call is needed to reconfigure the
	// DIG as a workaround for the incorrect value being applied from
	// transmitter control": dcn10_link_encoder_setup(DP) again. (The OTG
	// test pattern Linux turns off here is never on in R5.)
	dcn_step("dp-reconfigure");
	uint32 beAfterTx = dp_read(digr(link, DCN21_DIG_BE_CNTL));
	dp_update(digr(link, DCN21_DIG_BE_CNTL), DCN21_DIG_MODE_MASK,
		DCN21_DIG_MODE_DP << DCN21_DIG_MODE_SHIFT);
	DPLOG("dig%" B_PRId32 " be after training 0x%08" B_PRIx32 " -> 0x%08"
		B_PRIx32 " (setup again)\n", link.dig, beAfterTx,
		dp_read(digr(link, DCN21_DIG_BE_CNTL)));

	// dcn20_enable_stream(): setup_stream_encoder() again; no info frame,
	// set_early_control is empty on DCN 2.x.
	dcn_step("dp-enable-stream");
	connect_be_to_fe(link);
	// unblank_stream -> dcn20_unblank_stream() -> dp_unblank.
	dcn_step("dp-unblank");
	unblank(link);
	// enable_stream_features(): DOWNSPREAD_CTRL IGNORE_MSA_TIMING_PARAM only
	// changes for a stream that ignores the MSA; this one does not.
	return B_OK;
}


static status_t
start_locked(dcn21_dp_link& link)
{
	connector_info* info = gConnector[link.connector];
	if (!dcn21_dmub_ready()) {
		DPLOG("DMUB is not running: the VBIOS tables run only there, not"
			" started\n");
		return B_NOT_ALLOWED;
	}
	uint8 frev;
	uint8 crev;
	if (atom_parse_cmd_header(gAtomContext, kTableSetPixelClock, &frev, &crev)
			!= B_OK || crev != 7
		|| atom_parse_cmd_header(gAtomContext, kTableTransmitterControl, &frev,
			&crev) != B_OK || crev != 6) {
		DPLOG("VBIOS tables are not setpixelclock 7 and dig1transmittercontrol"
			" 6, not started\n");
		return B_NOT_SUPPORTED;
	}
	if (!hpd_sense(link, NULL) || (link.usbC && !wait_alt_mode(link)))
		return B_DEV_NOT_READY;

	// verify_link_capability(): destructive for a DP SST sink (8b/10b, no
	// MST), at the common limit of the encoder and the sink.
	uint8 encRate;
	uint32 encLanes;
	encoder_max_link(link, &encRate, &encLanes);
	uint8 maxRate = link.maxRate < encRate ? link.maxRate : encRate;
	uint32 maxLanes = link.maxLanes < encLanes ? link.maxLanes : encLanes;
	DPLOG("connector %" B_PRIu32 " link limit %s x%" B_PRIu32 " (encoder %s x%"
		B_PRIu32 ", sink %s x%" B_PRIu32 ")\n", link.connector,
		rate_name(maxRate), maxLanes, rate_name(encRate), encLanes,
		rate_name(link.maxRate), link.maxLanes);
	dcn21_head_reset_access();
	if (!verify_link_cap(link, maxRate, maxLanes)) {
		DPLOG("connector %" B_PRIu32 ": no link setting trains\n",
			link.connector);
		return B_ERROR;
	}

	// The mode: the EDID's first progressive timing the verified link
	// carries (RGB 8 bpc = 24 bits per pixel).
	dcn21_head& head = link.head;
	memset(&head, 0, sizeof(head));
	head.dp = true;
	head.dig = (uint32)link.dig;
	head.pll = (uint32)link.dig;
	head.hpd = link.hpd;
	head.ddcPad = -1;
	head.encoderObject = link.encoderObject;
	head.connectorObject = link.connectorObject;
	uint32 maxKHz = link_bandwidth_kbps(link.verifiedRate, link.verifiedLanes)
		/ 24;
	if (!link.edidFound || !dcn_timing_from_edid(&link.edid, maxKHz,
			&head.timing)) {
		DPLOG("no EDID timing up to %" B_PRIu32 " kHz, not started\n", maxKHz);
		return B_NOT_SUPPORTED;
	}
	uint8 rate = 0;
	uint32 lanes = 0;
	if (!decide_link_settings(link, head.timing.pixelKHz * 24, &rate, &lanes))
		return B_NOT_SUPPORTED;

	// The last OTG the firmware left off (round 11: HDMI takes the first,
	// and its trace path needs OTG1).
	bool found = false;
	for (uint32 i = DCN21_OTG_COUNT; i-- > 0 && !found;) {
		uint32 control = dp_read(DCN21_OTG_CONTROL + i * DCN21_OTG_STRIDE);
		if (control != 0xffffffff && (control & (DCN21_OTG_MASTER_EN
				| DCN21_OTG_CURRENT_MASTER_EN)) == 0) {
			head.otg = i;
			found = true;
		}
	}
	if (!found) {
		DPLOG("no free OTG, not started\n");
		return B_BUSY;
	}
	DPLOG("connector %" B_PRIu32 " otg%" B_PRIu32 " dig%" B_PRIu32 " phy %"
		B_PRIu32 " dp dto hpd%" B_PRId32 " mode %" B_PRIu32 "x%" B_PRIu32
		" total %" B_PRIu32 "x%" B_PRIu32 " %" B_PRIu32 " kHz link %s x%" B_PRIu32
		" (verified %s x%" B_PRIu32 ")\n", link.connector, head.otg, head.dig,
		head.dig, head.hpd + 1, head.timing.hActive, head.timing.vActive,
		head.timing.hTotal, head.timing.vTotal, head.timing.pixelKHz,
		rate_name(rate), lanes, rate_name(link.verifiedRate), link.verifiedLanes);
	(void)info;

	// dce110_apply_single_controller_ctx_to_hw(): FMT (DP gets the dynamic
	// expansion as HDMI does, opp1_set_dyn_expansion()), the stream timing
	// with the DP DTO and the DPG, then the VUPDATE position and the front
	// end to the OTG.
	dcn_step("dp-fmt");
	dcn21_program_fmt(head.otg * DCN21_OPP_STRIDE, true);
	status_t status = dcn21_enable_stream_timing(head);
	if (status != B_OK) {
		head_off_locked(link, "stream timing failed");
		return status;
	}
	uint32 otg = head.otg * DCN21_OTG_STRIDE;
	int32 asicBlankEnd = (int32)(head.timing.vTotal
		- (head.timing.vActive + head.timing.vFrontPorch));
	int32 vstartup = (int32)(dp_read(DCN21_OTG_VSTARTUP_PARAM + otg)
		& DCN21_OTG_VSTARTUP_MASK);
	int32 startLine = asicBlankEnd - vstartup + 1;
	if (startLine < 0)
		startLine = 0;
	dp_write(DCN21_OTG_VERTICAL_INTERRUPT2_POSITION + otg,
		(uint32)startLine & DCN21_OTG_FIELD15_MASK);
	dcn21_drr_and_static_screen(head.otg);
	dcn_step("dp-dig-connect");
	dp_update(digr(link, DCN21_DIG_FE_CNTL), DCN21_DIG_SOURCE_SELECT_MASK,
		head.otg);

	status = dpms_on(link, rate, lanes);
	if (status != B_OK || dcn21_head_access_lost()) {
		head_off_locked(link, "dpms on failed");
		return status != B_OK ? status : B_IO_ERROR;
	}
	link.headOn = true;

	snooze(100000);
	const char* broken = check_chain(link);
	log_chain(link, "head on");
	if (broken != NULL)
		DPLOG("chain broken: %s\n", broken);
	else {
		DPLOG("chain ok: dp dto on, back end in DP mode with its front end, DIG"
			" enabled with symbol clock, link trained, video stream on\n");
	}
	DPLOG("head on: connector %" B_PRIu32 " otg%" B_PRIu32 " control 0x%08"
		B_PRIx32 " dig%" B_PRId32 " be 0x%08" B_PRIx32 " link %s x%" B_PRIu32
		" vs %u pe %u\n", link.connector, head.otg,
		dp_read(DCN21_OTG_CONTROL + otg), link.dig,
		dp_read(digr(link, DCN21_DIG_BE_CNTL)), rate_name(link.curRate),
		link.curLanes, link.vs, link.pe);
	return B_OK;
}


status_t
dcn21_dp_start(uint32 connector)
{
	dcn21_dp_link* link = dp_link(connector);
	if (link == NULL || !link->probed)
		return B_BAD_VALUE;
	pthread_mutex_lock(&sDpLock);
	DPLOG("connector %" B_PRIu32 " start (dcn_dp_modeset true)\n", connector);
	status_t status = start_locked(*link);
	pthread_mutex_unlock(&sDpLock);
	return status;
}


// The watch: HPD long and short pulses ----------------------------------


// dp_handle_hpd_rx_irq(): read the IRQ data (0x200, or the ESI range from
// DPCD 1.4), clear an automated test request, and retrain on link loss
// (dp_parse_link_loss_status(), dp_handle_link_loss(): dpms off, dpms on).
static void
handle_short_pulse(dcn21_dp_link& link)
{
	uint8 data[6] = {};
	status_t status;
	if (link.rev < 0x14)
		status = dcn21_dpcd_read(link.aux, kDpcdSinkCount, data, 6);
	else {
		uint8 esi[14];
		status = dcn21_dpcd_read(link.aux, kDpcdSinkCountEsi, esi, 14);
		if (status == B_OK) {
			data[0] = esi[0];		// SINK_COUNT_ESI
			data[1] = esi[1];		// DEVICE_SERVICE_IRQ_VECTOR_ESI0
			data[2] = esi[10];		// LANE0_1_STATUS_ESI
			data[3] = esi[11];
			data[4] = esi[12];		// LANE_ALIGN_STATUS_UPDATED_ESI
			data[5] = esi[13];		// SINK_STATUS_ESI
		}
	}
	DPLOG("connector %" B_PRIu32 " short pulse: %s, irq data %02x %02x %02x"
		" %02x %02x %02x\n", link.connector, strerror(status), data[0], data[1],
		data[2], data[3], data[4], data[5]);
	if (status != B_OK)
		return;
	if ((data[1] & kAutomatedTestRequest) != 0) {
		uint8 clear = kAutomatedTestRequest;
		dcn21_dpcd_write(link.aux, kDpcdDeviceServiceIrqVector, &clear, 1);
		DPLOG("connector %" B_PRIu32 " automated test request cleared (tests"
			" not run)\n", link.connector);
		return;
	}
	if (!link.headOn || link.curLanes == 0)
		return;
	bool lost = (data[4] & kInterlaneAlignDone) == 0;
	for (uint32 lane = 0; lane < link.curLanes && !lost; lane++) {
		uint8 laneStatus = (data[2 + lane / 2] >> ((lane & 1) * 4)) & 0xf;
		lost = (laneStatus & (kLaneCrDone | kLaneChannelEqDone
			| kLaneSymbolLocked)) != (kLaneCrDone | kLaneChannelEqDone
			| kLaneSymbolLocked);
	}
	if (!lost)
		return;
	uint8 power = 0;
	if (dcn21_dpcd_read(link.aux, kDpcdSetPower, &power, 1) == B_OK
		&& power != kSetPowerD0)
		return;
	DPLOG("connector %" B_PRIu32 " link loss, training again\n", link.connector);
	if (!dcn_marker_arm("dp-link-loss"))
		return;
	uint8 rate = link.curRate;
	uint32 lanes = link.curLanes;
	blank(link);
	disable_link_phy(link);
	status = dpms_on(link, rate, lanes);
	dcn_marker_clear();
	dcn_settle_rearm();
	if (status != B_OK)
		head_off_locked(link, "retraining after link loss failed");
	else
		log_chain(link, "after link loss");
}


static status_t
watch_thread(void*)
{
	bool lastHigh[ATOM_MAX_SUPPORTED_DEVICE];
	for (uint32 i = 0; i < ATOM_MAX_SUPPORTED_DEVICE; i++) {
		lastHigh[i] = sLinks[i].probed && hpd_sense(sLinks[i], NULL);
		if (sLinks[i].probed) {
			// Clear what is latched before the watch starts.
			dp_update(hpdr(sLinks[i], DCN21_HPD0_INT_CONTROL),
				DCN21_HPD_INT_ACK | DCN21_HPD_RX_INT_ACK,
				DCN21_HPD_INT_ACK | DCN21_HPD_RX_INT_ACK);
		}
	}
	while (!dcn_is_off()) {
		snooze(kWatchPeriod);
		// The DCN lock first (the probe holds it when it takes sDpLock): the
		// HDMI head started by app_server uses the same DMUB inbox.
		dcn_lock();
		pthread_mutex_lock(&sDpLock);
		for (uint32 i = 0; i < ATOM_MAX_SUPPORTED_DEVICE; i++) {
			dcn21_dp_link& link = sLinks[i];
			if (!link.probed)
				continue;
			uint32 status = 0;
			bool high = hpd_sense(link, &status);
			if (status == 0xffffffff)
				continue;
			bool longPulse = (status & DCN21_HPD_INT_STATUS_BIT) != 0;
			bool shortPulse = (status & DCN21_HPD_RX_INT_STATUS) != 0;
			uint32 ack = (longPulse ? DCN21_HPD_INT_ACK : 0)
				| (shortPulse ? DCN21_HPD_RX_INT_ACK : 0);
			if (ack != 0) {
				dp_update(hpdr(link, DCN21_HPD0_INT_CONTROL), ack, ack);
			}
			if (high != lastHigh[i]) {
				DPLOG("connector %" B_PRIu32 " hpd %s\n", link.connector,
					high ? "high (plugged)" : "low (unplugged)");
				lastHigh[i] = high;
				if (!high) {
					if (link.headOn)
						head_off_locked(link, "unplugged");
					link.restarted = false;
				} else {
					status_t probe = probe_locked(link);
					if (probe == B_OK && !link.headOn && !link.restarted
						&& dcn_setting("dcn_dp_modeset", false)) {
						link.restarted = true;
						if (dcn_marker_arm("dp-head")) {
							status_t start = start_locked(link);
							dcn_marker_clear();
							dcn_settle_rearm();
							DPLOG("connector %" B_PRIu32 " start after plug: %s\n",
								link.connector, strerror(start));
						}
					}
				}
				continue;
			}
			if (high && shortPulse)
				handle_short_pulse(link);
		}
		pthread_mutex_unlock(&sDpLock);
		dcn_unlock();
	}
	DPLOG("watch stopped (dcn off)\n");
	return B_OK;
}


void
dcn21_dp_watch_start()
{
	if (sWatchThread >= 0)
		return;
	bool any = false;
	for (uint32 i = 0; i < ATOM_MAX_SUPPORTED_DEVICE; i++)
		any = any || sLinks[i].probed;
	if (!any) {
		DPLOG("watch: no DP connector probed, not started\n");
		return;
	}
	sWatchThread = spawn_thread(watch_thread, "radeon_hd dcn dp watch",
		B_LOW_PRIORITY, NULL);
	if (sWatchThread >= 0)
		resume_thread(sWatchThread);
	DPLOG("watch: %s (every %" B_PRId64 " ms; Linux uses the HPD interrupt)\n",
		sWatchThread >= 0 ? "started" : "spawn failed", kWatchPeriod / 1000);
}
