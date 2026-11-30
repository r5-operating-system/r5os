/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5OS Contributors
 *
 * DCN 2.1 step 2 (docs/DISPLAY-DCN.md): with `dcn_hdmi_modeset true`, light
 * one HDMI or DVI connector on a pipe the firmware left off, as a DVI (TMDS)
 * stream without a plane. The OPP's display pattern generator (DPG) shows
 * colour squares. The panel's OTG, OPP, DIG and PHY are never written.
 *
 * The sequence is Linux v6.12 DC (all MIT, AMD) for a stream without a
 * plane on DCN 2.1, in the same order with the same values:
 *   hwss/dce110/dce110_hwseq.c  dce110_apply_single_controller_ctx_to_hw()
 *   hwss/dcn20/dcn20_hwseq.c    dcn20_enable_stream_timing(),
 *                               dcn20_blank_pixel_data(),
 *                               dcn20_wait_for_blank_complete(),
 *                               dcn20_setup_vupdate_interrupt(),
 *                               dcn20_enable_stream()
 *   hwss/dcn10/dcn10_hwseq.c    dcn10_get_vupdate_offset_from_vsync()
 *   optc/dcn10/dcn10_optc.c     optc1_enable_optc_clock(),
 *                               optc1_program_timing(),
 *                               optc1_program_global_sync(),
 *                               optc1_set_vtg_params(), optc1_set_drr(),
 *                               optc1_set_static_screen_control(),
 *                               optc1_setup_vertical_interrupt2()
 *   optc/dcn20/dcn20_optc.c     optc2_enable_crtc(),
 *                               optc2_setup_manual_trigger()
 *   opp/dcn10/dcn10_opp.c       opp1_program_fmt(), opp1_set_dyn_expansion(),
 *                               opp1_pipe_clock_control()
 *   opp/dcn20/dcn20_opp.c       opp2_set_disp_pattern_generator(),
 *                               opp2_program_left_edge_extra_pixel(),
 *                               opp2_dpg_is_pending()
 *   core/dc_resource.c          resource_build_bit_depth_reduction_params(),
 *                               resource_map_clock_resources()
 *   dce/dce_clock_source.c      dce112_program_pix_clk(),
 *                               dce112_program_pixel_clk_resync()
 *   bios/command_table2.c       set_pixel_clock_v7(),
 *                               encoder_control_digx_v1_5(),
 *                               transmitter_control_v1_6()
 *   bios/dce112/command_table_helper2_dce112.c (parameter values)
 *   dio/dcn10/dcn10_stream_encoder.c enc1_dig_connect_to_otg(),
 *                               enc1_setup_stereo_sync(),
 *                               enc1_stream_encoder_dvi_set_stream_attribute()
 *   dio/dcn10/dcn10_link_encoder.c dcn10_link_encoder_setup(),
 *                               dcn10_link_encoder_connect_dig_be_to_fe(),
 *                               dcn10_link_encoder_enable_tmds_output()
 *   link/link_dpms.c            link_set_dpms_on(), enable_link_hdmi()
 *   link/hwss/link_hwss_dio.c   setup_dio_stream_encoder(),
 *                               setup_dio_stream_attribute()
 *
 * Deliberate differences (docs/DISPLAY-DCN.md, "Step 2, compared with
 * Linux"): DVI signal on the HDMI connector; DPG colour squares instead of
 * black (Linux's own visual_confirm path); no DISPCLK/DCFCLK update and no
 * watermarks (no plane, no HUBP fetch); VSTARTUP/VUPDATE/VREADY without DML;
 * no DMCUB (the VBIOS tables run in the accelerant's interpreter, the
 * fallback command_table2.c has); no dc init_hw (the firmware state is kept,
 * as with Linux's seamless boot).
 */


#include "dcn_display.h"
#include <r5_display_outputs.h>

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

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


#define HEADLOG(x...) _sPrintf("radeon_hd: dcn head: " x)


// atomfirmware.h atom_master_list_of_command_functions_v2_1, from 0.
static const int kTableDigEncoderControl = 4;
static const int kTableSetPixelClock = 12;
static const int kTableTransmitterControl = 76;

// atomfirmware.h and atombios.h values.
static const uint8 kAtomComboPhyPll0 = 20;			// ATOM_COMBOPHY_PLL0
// Round 8: a TMDS stream uses the PLL of its own PHY, ATOM_COMBOPHY_PLL0
// + n for PHY n (atomfirmware.h, PLL0 20 to PLL5 25; dcn21_resource.c
// clock_sources[PLLn] = clk_src_regs[n], PHYPLL A to E). PLL0 is PHY A,
// the eDP panel's PHY, and the DP DTO the panel runs on reuses PHYPLLA's
// registers. The 5625U mmiotrace programs PHYPLLB for HDMI-A-1.
static const uint8 kAtomCrtcInvalid = 0xff;			// ATOM_CRTC_INVALID
// PIXEL_CLOCK_V7_MISC_FORCE_PROG_PPLL (dce110_clock_source_power_down sets
// FORCE_PROGRAMMING_OF_PLL).
static const uint8 kPixelClockForceProgPpll = 0x01;
static const uint8 kAtomEncoderModeDvi = 2;			// ATOM_ENCODER_MODE_DVI
static const uint8 kAtomEncoderModeHdmi = 3;		// ATOM_ENCODER_MODE_HDMI
static const uint8 kAtomEncoderCmdStreamSetup = 0x0f;
static const uint8 kAtomTransmitterDisable = 0;
static const uint8 kAtomTransmitterEnable = 1;
static const uint8 kAtomDigModeV6Dvi = 2;			// ATOM_TRANSMITTER_DIGMODE_V6_DVI
static const uint8 kAtomDigModeV6Hdmi = 3;			// ATOM_TRANSMITTER_DIGMODE_V6_HDMI
// hw_shared.h: TEST_PATTERN_MODE_COLORSQUARES_RGB 0,
// TEST_PATTERN_DYN_RANGE_VESA 0, TEST_PATTERN_COLOR_FORMAT_BPC_8 1.
static const uint32 kDpgBitDepth8 = 1;
// optc2_setup_manual_trigger(): TRIGA source 21, rising edge 1.
static const uint32 kTrigaSource = 21;

// DVI single link stops at 165 MHz; HDMI 2.0 goes up to 600 MHz.
static const uint32 kDviSingleLinkKHz = 165000;
static const uint32 kHdmi20MaxKHz = 600000;
static const uint32 kHdmiScrambleThresholdKHz = 340000;

// VBIOS/display SMU mailbox (MP1 seg 0 0x16000, rn_clk_mgr_vbios_smu.c).
static const uint32 kVbiosSmuMsgByte = (0x16000u + 0x0283u) * 4u;	// C2PMSG_67
static const uint32 kVbiosSmuParamByte = (0x16000u + 0x0293u) * 4u;	// C2PMSG_83
static const uint32 kVbiosSmuRespByte = (0x16000u + 0x029bu) * 4u;	// C2PMSG_91
// Linux v6.12 rn_clk_mgr_vbios_smu.c VBIOSSMC_MSG_*. Round 10: HardMinDcfclk
// is 0x08; round 6 used 0x05, which is SetDprefclkFreq (the DP reference
// clock that the panel's DP DTO runs from).
static const uint32 kVbiosSmuSetDispclk = 0x04u;
static const uint32 kVbiosSmuSetDppclk = 0x07u;
static const uint32 kVbiosSmuSetHardMinDcfclk = 0x08u;
static const uint32 kVbiosSmuSetMinDeepSleepDcfclk = 0x09u;
static const uint32 kVbiosSmuSetDisplayCount = 0x0cu;
// Round 13: the rest of Linux's sequence (rn_clk_mgr_vbios_smu.c).
static const uint32 kVbiosSmuGetSmuVersion = 0x02u;
static const uint32 kVbiosSmuSetPhyclkVoltageByFreq = 0x0au;
static const uint32 kVbiosSmuEnableTmdp48MHzRefclkPwrDown = 0x0du;
static const uint32 kVbiosSmuUpdatePmeRestore = 0x0eu;
static const uint32 kVbiosSmuIsPeriodicRetrainingDisabled = 0x0fu;

// ObjectID.h encoder ids.
static const uint16 kUniphy = 0x1e;
static const uint16 kUniphy1 = 0x20;
static const uint16 kUniphy2 = 0x21;

// Waits, with Linux's limits.
static const bigtime_t kClockOnTimeout = 1000;		// REG_WAIT 1 x 1000 us
static const int kBlankPolls = 1000;				// 1000 x 100 us


// The VBIOS parameter blocks, laid out as in atomfirmware.h.
struct dcn21_set_pixel_clock_v1_7 {
	uint32	pixclk_100hz;
	uint8	pll_id;
	uint8	encoderobjid;
	uint8	encoder_mode;
	uint8	miscinfo;
	uint8	crtc_id;
	uint8	deep_color_ratio;
	uint8	reserved1[2];
	uint32	reserved2;
} _PACKED;

struct dcn21_dig_encoder_stream_setup_v1_5 {
	uint8	digid;
	uint8	action;
	uint8	digmode;
	uint8	lanenum;
	uint32	pclk_10khz;
	uint8	bitpercolor;
	uint8	dplinkrate_270mhz;
	uint8	reserved[2];
} _PACKED;

struct dcn21_dig_transmitter_control_v1_6 {
	uint8	phyid;
	uint8	action;
	uint8	digmode;
	uint8	lanenum;
	uint32	symclk_10khz;
	uint8	hpdsel;
	uint8	digfe_sel;
	uint8	connobj_id;
	uint8	reserved;
	uint32	reserved1;
} _PACKED;

static_assert(sizeof(dcn21_set_pixel_clock_v1_7) == 16, "pixel clock v1.7");
static_assert(sizeof(dcn21_dig_encoder_stream_setup_v1_5) == 12,
	"stream setup v1.5");
static_assert(sizeof(dcn21_dig_transmitter_control_v1_6) == 16,
	"transmitter control v1.6");


// struct dcn21_head is in dcn21_head.h (shared with dcn21_dp.cpp).


// Set when a register read all ones during the start: the block stopped
// answering, and nothing more is written.
static bool sAccessLost = false;
// Round 14: set when the panel guard tripped (dcn21_panel_guard()); stays set
// for the boot: no SMU message, no register access of the HDMI head.
static bool sGuardTripped = false;


static inline uint32
dcn21_read(uint32 offset)
{
	return Read32(OUT, DCN21_BYTES(offset));
}


static inline void
dcn21_write(uint32 offset, uint32 value)
{
	Write32(OUT, DCN21_BYTES(offset), value);
}


// Read-modify-write that never writes back a value read as all ones.
static inline bool
dcn21_update(uint32 offset, uint32 mask, uint32 value)
{
	uint32 old = dcn21_read(offset);
	if (old == 0xffffffff) {
		if (!sAccessLost)
			HEADLOG("register 0x%" B_PRIx32 " reads 0xffffffff, stopping\n",
				offset);
		sAccessLost = true;
		return false;
	}
	dcn21_write(offset, (old & ~mask) | (value & mask));
	return true;
}


// DCCG registers are in DMU segment 1 (BASE_IDX 1), not 2.
static inline uint32
dcn21_read_seg1(uint32 offset)
{
	return Read32(OUT, DCN21_SEG1_BYTES(offset));
}


static inline bool
dcn21_update_seg1(uint32 offset, uint32 mask, uint32 value)
{
	uint32 old = dcn21_read_seg1(offset);
	if (old == 0xffffffff) {
		sAccessLost = true;
		return false;
	}
	Write32(OUT, DCN21_SEG1_BYTES(offset), (old & ~mask) | (value & mask));
	return true;
}


// REG_WAIT for a bit to become set; all ones is not "set".
static bool
dcn21_wait_set(uint32 offset, uint32 bit, bigtime_t timeout)
{
	bigtime_t end = system_time() + timeout;
	do {
		uint32 value = dcn21_read(offset);
		if (value == 0xffffffff) {
			sAccessLost = true;
			return false;
		}
		if ((value & bit) != 0)
			return true;
		spin(10);
	} while (system_time() < end);
	return false;
}


// REG_WAIT for a bit to become clear; all ones is not "clear".
static bool
dcn21_wait_clear(uint32 offset, uint32 bit, bigtime_t timeout)
{
	bigtime_t end = system_time() + timeout;
	do {
		uint32 value = dcn21_read(offset);
		if (value != 0xffffffff && (value & bit) == 0)
			return true;
		snooze(100);
	} while (system_time() < end);
	return false;
}


// Round 9 (docs/DISPLAY-DCN.md, "Round 9", D2): on DCN 2.1 Linux runs
// SetPixelClock, DIGxEncoderControl and DIG1TransmitterControl in the DMCUB
// (command_table2.c set_pixel_clock_dmcub(), encoder_control_dmcub(),
// transmitter_control_dmcub(); dcn21_resource.c dmub_command_table true).
// The host trace of the 5625U has no PHY, UNIPHY, SYMCLK or PIXEL_RATE write:
// the tables do all of that inside the DMCUB. Round 8 ran them in the CPU
// interpreter: "No error", but no TMDS link and DIO FIFO error 3. So the
// tables run only through the DMCUB now; without it step 2 does not start.
//
// The inbox is the ring dcn21_dmub_hw_init() set up (REGION4, 8 KiB),
// 64-byte commands (dmub_cmd.h DMUB_RB_CMD_SIZE), header type 128
// (DMUB_CMD__VBIOS), sub type 0/1/2, payload_bytes = sizeof(command) -
// header: 12, 60 and 16 (the transmitter union includes the 60-byte v1.7).
static uint8* sDmubInbox = NULL;
static uint32 sDmubInboxBytes = 0;
static uint32 sDmubWptr = 0;
static bool sDmubReady = false;

static const uint32 kDmubCmdBytes = 64;
static const uint8 kDmubCmdVbios = 128;
static const uint8 kDmubVbiosDigxEncoderControl = 0;
static const uint8 kDmubVbiosTransmitterControl = 1;
static const uint8 kDmubVbiosSetPixelClock = 2;
static const bigtime_t kDmubIdleTimeout = 100000;
	// dc_dmub_srv_wait_idle() -> dmub_srv_wait_for_idle(dmub, 100000)


static status_t
dcn21_dmub_vbios(uint8 subType, uint8 payloadBytes, const void* payload,
	size_t bytes)
{
	if (!sDmubReady || sDmubInbox == NULL || bytes > kDmubCmdBytes - 4)
		return B_NOT_INITIALIZED;
	uint32 cmd[kDmubCmdBytes / 4];
	memset(cmd, 0, sizeof(cmd));
	// dmub_cmd_header: type 8, sub_type 8, ret_status 1, multi_cmd_pending
	// 1, reserved 6, payload_bytes 6, reserved 2.
	cmd[0] = kDmubCmdVbios | ((uint32)subType << 8)
		| ((uint32)(payloadBytes & 0x3f) << 24);
	memcpy(&cmd[1], payload, bytes);

	uint32 rptr = dcn21_read(DCN21_DMCUB_INBOX1_RPTR);
	if (rptr == 0xffffffff) {
		sAccessLost = true;
		return B_IO_ERROR;
	}
	if ((sDmubWptr + kDmubCmdBytes) % sDmubInboxBytes == rptr)
		return B_BUSY;
	// dmub_rb_push_front(), then dmub_rb_flush_pending(): read every dword
	// back so the write-combined VRAM stores are out before the WPTR write.
	volatile uint32* dst = (volatile uint32*)(sDmubInbox + sDmubWptr);
	for (uint32 i = 0; i < kDmubCmdBytes / 4; i++)
		dst[i] = cmd[i];
	for (uint32 i = 0; i < kDmubCmdBytes / 4; i++)
		(void)dst[i];
	__sync_synchronize();
	sDmubWptr = (sDmubWptr + kDmubCmdBytes) % sDmubInboxBytes;
	dcn21_write(DCN21_DMCUB_INBOX1_WPTR, sDmubWptr);

	bigtime_t end = system_time() + kDmubIdleTimeout;
	do {
		rptr = dcn21_read(DCN21_DMCUB_INBOX1_RPTR);
		if (rptr == sDmubWptr)
			return B_OK;
		if (rptr == 0xffffffff) {
			sAccessLost = true;
			return B_IO_ERROR;
		}
		spin(10);
	} while (system_time() < end);
	HEADLOG("dmub vbios sub %u: rptr 0x%" B_PRIx32 " wptr 0x%" B_PRIx32
		" after 100 ms\n", subType, rptr, sDmubWptr);
	return B_TIMED_OUT;
}


status_t
dcn21_run_table(int index, const void* params, size_t bytes)
{
	status_t status;
	if (index == kTableSetPixelClock)
		status = dcn21_dmub_vbios(kDmubVbiosSetPixelClock, 16, params, bytes);
	else if (index == kTableDigEncoderControl) {
		status = dcn21_dmub_vbios(kDmubVbiosDigxEncoderControl, 12, params,
			bytes);
	} else if (index == kTableTransmitterControl) {
		status = dcn21_dmub_vbios(kDmubVbiosTransmitterControl, 60, params,
			bytes);
	} else
		status = B_BAD_VALUE;
	HEADLOG("dmub vbios table %d (%zu bytes): %s, wptr 0x%" B_PRIx32 "\n",
		index, bytes, strerror(status), sDmubWptr);
	return status;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// For dcn21_dp.cpp (dcn21_head.h).
bool
dcn21_dmub_ready()
{
	return sDmubReady;
}


bool
dcn21_head_access_lost()
{
	return sAccessLost;
}


void
dcn21_head_reset_access()
{
	// Round 14: not after the panel guard tripped.
	sAccessLost = sGuardTripped;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// Round 14: the dc-init globals of Linux's trace (generated/linux-live
// trace.txt), in Linux's order, as BAR byte offsets
// (scripts/hw-trace/dcn21-regs-state.txt names them). R5 never wrote them;
// Linux's state keeps these values.
struct dcn21_global_write {
	uint32		byte;
	uint32		value;
	const char*	name;
};


static const dcn21_global_write kDcn21DcInitGlobals[] = {
	{ 0x14f80, 0x00a00032, "HPD1_DC_HPD_TOGGLE_FILT_CNTL" },	// 70.894244
	{ 0x004ec, 0x00120230, "MICROSECOND_TIME_BASE_DIV" },		// 71.087348
	{ 0x004c0, 0x0010bb80, "MILLISECOND_TIME_BASE_DIV" },
	{ 0x004c4, 0x0e01003c, "DISPCLK_FREQ_CHANGE_CNTL" },
	{ 0x00424, 0x00000000, "REFCLK_CNTL" },
	{ 0x14e78, 0x00000000, "DIO_MEM_PWR_CTRL" },				// 71.111122
	{ 0x004d0, 0x00000000, "DCCG_GATE_DISABLE_CNTL" },
	{ 0x004f0, 0x00000000, "DCCG_GATE_DISABLE_CNTL2" },
	{ 0x0e7c0, 0x00000200, "DCFCLK_CNTL" },
};


static void dcn21_dc_init_globals();
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// Round 14: the panel guard (docs/DISPLAY-DCN.md, "Round 14"). Stick 69:
// after deep sleep 10 the DCN core stopped answering (0xffffffff, 139 ms per
// read) and the panel went dark. After every VBIOS SMU message and every
// step of the HDMI start the guard reads two canaries of the panel's pipe:
// HUBP0's DCHUBP_CNTL (not all ones, and answered in under 10 ms) and OTG0's
// frame count (it must count while OTG0 runs). When one fails, the HDMI
// start stops: the step goes into the report, sAccessLost is set, and no
// further SMU message is sent this boot.


static bool
dcn21_panel_guard(const char* after)
{
	if (sGuardTripped)
		return false;
	bigtime_t start = system_time();
	uint32 hubp = dcn21_read(DCN21_HUBP_DCHUBP_CNTL);
	bigtime_t took = system_time() - start;
	if (took > 10000 && hubp != 0xffffffff) {
		// once more: a single slow read can be preemption
		start = system_time();
		hubp = dcn21_read(DCN21_HUBP_DCHUBP_CNTL);
		took = system_time() - start;
	}
	uint32 control = 0;
	uint32 first = 0;
	uint32 now = 0;
	const char* why = NULL;
	if (hubp == 0xffffffff)
		why = "HUBP0 control reads all ones";
	else if (took > 10000)
		why = "a HUBP0 read took over 10 ms";
	else {
		control = dcn21_read(DCN21_OTG_CONTROL);
		if (control == 0xffffffff)
			why = "OTG0 control reads all ones";
		else if ((control & DCN21_OTG_MASTER_EN) != 0) {
			// One frame of the panel: at most 34 ms (30 Hz).
			first = dcn21_read(DCN21_OTG_STATUS_FRAME_COUNT)
				& DCN21_OTG_FRAME_COUNT_MASK;
			now = first;
			bigtime_t end = system_time() + 50000;
			while (now == first && system_time() < end) {
				snooze(1000);
				now = dcn21_read(DCN21_OTG_STATUS_FRAME_COUNT)
					& DCN21_OTG_FRAME_COUNT_MASK;
			}
			if (now == first)
				why = "OTG0's frame count stopped";
		}
	}
	if (why == NULL)
		return true;
	sGuardTripped = true;
	sAccessLost = true;
	// Round 14c: the next start with these settings leaves DCN off.
	dcn_guard_trip(after);
	dcn_report("panel guard: tripped after %s: %s (hubp0 control 0x%08" B_PRIx32
		" in %" B_PRId64 " us, otg0 control 0x%08" B_PRIx32 " frame %" B_PRIu32
		" then %" B_PRIu32 "); the HDMI start stops, no more SMU messages",
		after, why, hubp, took, control, first, now);
	HEADLOG("panel guard: tripped after %s: %s\n", after, why);
	return false;
}


static void
dcn21_dc_init_globals()
{
	for (uint32 i = 0; i < B_COUNT_OF(kDcn21DcInitGlobals); i++) {
		const dcn21_global_write& g = kDcn21DcInitGlobals[i];
		uint32 old = Read32(OUT, g.byte);
		if (old == 0xffffffff) {
			sAccessLost = true;
			dcn_report("dc init: %s reads all ones, stopping", g.name);
			return;
		}
		if (old != g.value)
			Write32(OUT, g.byte, g.value);
		dcn_report("dc init: %s 0x%08" B_PRIx32 " -> 0x%08" B_PRIx32, g.name,
			old, g.value);
	}
}


// Round 14c: DMUB_GPINT__IDLE_OPT_NOTIFY_STREAM_MASK. Linux's dc tells the
// DMCUB firmware which pipes carry a stream (dc_commit_state_no_check():
// dc_dmub_srv_notify_stream_mask(get_stream_mask()), one bit per pipe
// index), at the start of every commit: trace 72.596185 0x3, 72.610608
// 0xb, 72.625735 0xf, each written to DMCUB_GPINT_DATAIN1 as status 1
// (bit 28), command 8 (bits 27:16), parameter (bits 15:0), and acked by
// the firmware clearing the status bit (the reads that follow). R5 starts
// the DMCUB itself (dcn21_dmub_hw_init()) and never told it; every start
// that died (sticks 67 to 70) ran the DMCUB this way, and no start with
// the DMCUB off ever did. "dcn_dmub_stream_mask false" leaves it out.
static const uint32 kDmcubGpintDatain1Byte = 0x19d88;
static const uint32 kGpintStatus = 1u << 28;
static const uint32 kGpintIdleOptNotifyStreamMask = 8;


static void
dcn21_dmub_notify_stream_mask(uint32 mask, const char* why)
{
	if (!sDmubReady || sGuardTripped
		|| !dcn_setting("dcn_dmub_stream_mask", true))
		return;
	Write32(OUT, kDmcubGpintDatain1Byte, kGpintStatus
		| (kGpintIdleOptNotifyStreamMask << 16) | (mask & 0xffffu));
	uint32 value = 0;
	bigtime_t end = system_time() + 100000;
	do {
		value = Read32(OUT, kDmcubGpintDatain1Byte);
		if (value == 0xffffffff || (value & kGpintStatus) == 0)
			break;
		spin(10);
	} while (system_time() < end);
	dcn_report("dmub: stream mask 0x%" B_PRIx32 " (%s): %s, datain1 0x%08"
		B_PRIx32, mask, why, (value & kGpintStatus) == 0 ? "acked"
			: "NOT acked", value);
}


// A step of the HDMI start: the step is recorded first (so a guard read
// that hangs names it), then the guard checks the panel before it runs.
// When the guard trips, the caller returns B_IO_ERROR without
// dcn21_head_off(): the core may not answer, and every read would take
// 139 ms (stick 69); the panel's own pipe is never touched.
static bool
dcn21_step(const char* step)
{
	dcn_step(step);
	char before[64];
	snprintf(before, sizeof(before), "before %s", step);
	return dcn21_panel_guard(before);
}


// Round 14: the display state, the same registers Linux's state dump reads
// (scripts/hw-trace/state-dump.py, docs/HARDWARE-BRINGUP.md "State dump"),
// for scripts/hw-trace/state-diff.py. Opt-in: "dcn_state_dump true". Taken
// twice, on the first HDMI start of the boot only: just before
// UpdatePmeRestore / the plane replay ("before"), and after the replay
// ("after", comparable with Linux's state once its commit is done).
//
// The same gating as Linux's dump: a pipe only when its two power domains
// are on and its HUBP and DPP clocks run, an OTG only when it runs, links 0
// (the panel) and 1 (HDMI), a DSC only when its domain is on, never the
// "skip" class. Every register is one fixed line in a file that is filled
// first (and committed with sync()), so a line written later changes only
// data, which BFS's fsync() writes: before each read the previous value and
// "reading" for this offset go out in one pwrite() and one fsync(). After a
// hang the file names the register. Three reads in a row that take over
// 10 ms and read all ones (stick 69's dead core) stop the dump. The access
// log is paused while it runs.
#include "dcn21_state_regs.h"


static const size_t kStateLine = 19;	// "0x0d504 0x12345678\n"


struct dcn21_state_file {
	int			fd;
	off_t		position;
	char		previous[kStateLine + 1];
	bool		havePrevious;
	uint32		slowInRow;
	bool		dead;
	uint32		reads;
};


static void
dcn21_state_put(dcn21_state_file& file, const char* text, size_t length)
{
	char buffer[kStateLine + 160];
	size_t used = 0;
	if (file.havePrevious) {
		memcpy(buffer, file.previous, kStateLine);
		used = kStateLine;
	}
	if (length > sizeof(buffer) - used)
		length = sizeof(buffer) - used;
	memcpy(buffer + used, text, length);
	pwrite(file.fd, buffer, used + length, file.position);
	fsync(file.fd);
	if (file.havePrevious) {
		file.position += kStateLine;
		file.havePrevious = false;
	}
}


static void
dcn21_state_note(dcn21_state_file& file, const char* format, ...)
{
	char text[150];
	text[0] = '#';
	text[1] = ' ';
	va_list args;
	va_start(args, format);
	vsnprintf(text + 2, sizeof(text) - 3, format, args);
	va_end(args);
	size_t length = strlen(text);
	text[length++] = '\n';
	dcn21_state_put(file, text, length);
	file.position += length;
	text[length - 1] = 0;
	dcn_report("state %s", text + 2);
}


static uint32
dcn21_state_read(dcn21_state_file& file, uint32 offset)
{
	if (file.dead)
		return 0xffffffff;
	char reading[kStateLine + 1];
	snprintf(reading, sizeof(reading), "0x%05" B_PRIx32 " reading   \n",
		offset);
	dcn21_state_put(file, reading, kStateLine);
	bigtime_t start = system_time();
	uint32 value = Read32(OUT, offset);
	bigtime_t took = system_time() - start;
	snprintf(file.previous, sizeof(file.previous), "0x%05" B_PRIx32 " 0x%08"
		B_PRIx32 "\n", offset, value);
	file.havePrevious = true;
	file.reads++;
	// Round 14c: the first slow all-ones read stops the dump (stick 70 read
	// three, 0.4 s on a dead core), and every 64 reads the panel guard
	// checks that the panel still runs.
	if (value == 0xffffffff && took > 10000)
		file.dead = true;
	else if ((file.reads % 64) == 0 && !dcn21_panel_guard("a state dump read"))
		file.dead = true;
	return value;
}


static void
dcn21_state_dump(uint32 index, const char* tag)
{
	static bool sDone[2] = { false, false };
	if (index >= 2 || sDone[index] || sAccessLost
		|| !dcn_setting("dcn_state_dump", false))
		return;
	sDone[index] = true;

	const uint32 count = B_COUNT_OF(kDcn21StateRegs);
	char name[64];
	snprintf(name, sizeof(name), "radeon_hd_dcn_state_%s", tag);
	dcn21_state_file file;
	memset(&file, 0, sizeof(file));
	file.fd = dcn_record_create(name, count * kStateLine + 16384);
	if (file.fd < 0) {
		dcn_report("state %s: the file could not be made", tag);
		return;
	}
	int32 accessLog = atomic_get((int32*)&gR5AccessLogOn);
	atomic_set((int32*)&gR5AccessLogOn, 0);
	bigtime_t start = system_time();
	dcn21_state_note(file, "R5 state %s, %" B_PRIu32 " registers in the list",
		tag, count);

	// What is powered and clocked.
	bool domainOn[19];
	for (uint32 d = 0; d < 19; d++) {
		domainOn[d] = false;
		if (kDcn21StateDomainStatus[d] == 0)
			continue;
		uint32 v = dcn21_state_read(file, kDcn21StateDomainStatus[d]);
		domainOn[d] = v != 0xffffffff && ((v >> 30) & 3u) == 0;
	}
	bool pipeOn[4] = {};
	bool otgOn[4] = {};
	bool dscOn[3] = {};
	for (uint32 n = 0; n < 4; n++) {
		if (!domainOn[2 * n] || !domainOn[2 * n + 1]) {
			dcn21_state_note(file, "pipe %" B_PRIu32 ": power domain off: not"
				" read", n);
			continue;
		}
		uint32 hubp = dcn21_state_read(file, kDcn21StateHubpClock[n]);
		uint32 dpp = dcn21_state_read(file, kDcn21StateDppControl[n]);
		if (hubp != 0xffffffff && (hubp & 1u) != 0 && dpp != 0xffffffff
			&& (dpp & 0x10u) != 0)
			pipeOn[n] = true;
		else {
			dcn21_state_note(file, "pipe %" B_PRIu32 ": powered, but HUBP clock"
				" 0x%" B_PRIx32 " / DPP control 0x%" B_PRIx32 " not both on:"
				" not read", n, hubp, dpp);
		}
	}
	for (uint32 n = 0; n < 3; n++) {
		dscOn[n] = domainOn[16 + n];
		if (!dscOn[n])
			dcn21_state_note(file, "dsc %" B_PRIu32 ": power domain off: not"
				" read", n);
	}
	for (uint32 n = 0; n < 4; n++) {
		uint32 v = dcn21_state_read(file, kDcn21StateOtgControl[n]);
		otgOn[n] = v != 0xffffffff && (v & 1u) != 0;
		if (!otgOn[n])
			dcn21_state_note(file, "otg %" B_PRIu32 ": not running: its"
				" OTG/OPP/FMT/DPG not read", n);
	}

	// kind: 0 global, 1 pipe, 2 otg, 3 dig, 4 dsc, 5 skip
	uint32 skipped[6][8] = {};
	for (uint32 i = 0; i < count && !file.dead; i++) {
		const dcn21_state_reg& r = kDcn21StateRegs[i];
		uint32 n = r.instance >= 0 && r.instance < 8 ? (uint32)r.instance : 0;
		bool read = true;
		switch (r.kind) {
			case 1:
				read = r.instance >= 0 && r.instance < 4 && pipeOn[n];
				break;
			case 2:
				read = r.instance >= 0 && r.instance < 4 && otgOn[n];
				break;
			case 3:
				read = r.instance == 0 || r.instance == 1;
				break;
			case 4:
				read = r.instance >= 0 && r.instance < 3 && dscOn[n];
				break;
			case 5:
				read = false;
				break;
		}
		if (!read) {
			skipped[r.kind < 6 ? r.kind : 5][n]++;
			continue;
		}
		dcn21_state_read(file, r.offset);
	}
	static const char* const kKinds[6]
		= { "global", "pipe", "otg", "dig", "dsc", "skip" };
	for (uint32 k = 1; k < 6; k++) {
		for (uint32 n = 0; n < 8; n++) {
			if (skipped[k][n] == 0)
				continue;
			if (k == 5) {
				dcn21_state_note(file, "skipped %" B_PRIu32 " never read"
					" (writeback, audio, VGA or unknown block)",
					skipped[k][n]);
			} else {
				dcn21_state_note(file, "skipped %s %" B_PRIu32 ": %" B_PRIu32
					" registers (off)", kKinds[k], n, skipped[k][n]);
			}
		}
	}
	if (file.dead) {
		dcn21_state_note(file, "stopped: a read took over 10 ms and read all"
			" ones, or the panel guard tripped (the core does not answer)");
		sAccessLost = true;
	}
	dcn21_state_note(file, "%" B_PRIu32 " registers read in %" B_PRId64 " ms",
		file.reads, (system_time() - start) / 1000);
	close(file.fd);
	sync();
	atomic_set((int32*)&gR5AccessLogOn, accessLog);
}
// SPDX-SnippetEnd


int32
dcn21_transmitter(const encoder_info& encoder)
{
	// link_factory.c translate_encoder_to_transmitter().
	if (!encoder.valid || encoder.isExternal)
		return -1;
	int32 base;
	switch (encoder.objectID) {
		case kUniphy:
			base = 0;
			break;
		case kUniphy1:
			base = 2;
			break;
		case kUniphy2:
			base = 4;
			break;
		default:
			return -1;
	}
	if (encoder.linkEnumeration == 1)
		return base;
	if (encoder.linkEnumeration == 2)
		return base + 1;
	return -1;
}


// Undo, in reverse order, what a failed start turned on: the PHY
// (dcn10_link_encoder_disable_output, VBIOS transmitter disable), the
// DIG back end's front-end select, the OTG (optc1_disable_crtc: master
// off, VTG off, wait up to 100 ms for OTG_BUSY to clear), the DPG, the OPP
// clock (opp1_pipe_clock_control(false)), the OTG and OPTC clocks
// (optc1_enable_optc_clock(false)) and the PLL
// (dce110_clock_source_power_down: setpixelclock with pixel clock 0).
// Writes stop if the block stops answering.
void
dcn21_head_off(const dcn21_head& head)
{
	// Round 14: after the panel guard tripped no register access (each
	// read may take 139 ms on a core that does not answer).
	if (sGuardTripped)
		return;
	uint32 dig = head.dig * DCN21_DIG_STRIDE;
	uint32 otg = head.otg * DCN21_OTG_STRIDE;
	uint32 odm = head.otg * DCN21_ODM_STRIDE;
	uint32 opp = head.otg * DCN21_OPP_STRIDE;
	if (head.phyOn) {
		dcn21_dig_transmitter_control_v1_6 tx;
		memset(&tx, 0, sizeof(tx));
		tx.phyid = (uint8)head.dig;
		tx.action = kAtomTransmitterDisable;
		tx.digmode = head.hdmiSignal ? kAtomDigModeV6Hdmi : kAtomDigModeV6Dvi;
		tx.lanenum = 4;
		tx.symclk_10khz = head.timing.pixelKHz / 10;
		tx.hpdsel = (uint8)(head.hpd + 1);
		tx.connobj_id = 0;	// as the enable (round 9, D6)
		status_t status = dcn21_run_table(kTableTransmitterControl, &tx,
			sizeof(tx));
		HEADLOG("transmitter %" B_PRIu32 " off: %s\n", head.dig,
			strerror(status));
	}
	if (head.beConnected)
		dcn21_update(DCN21_DIG_BE_CNTL + dig, DCN21_DIG_FE_SOURCE_SELECT_MASK,
			0);
	if (head.otgStarted) {
		dcn21_update(DCN21_OTG_CONTROL + otg, DCN21_OTG_DISABLE_POINT_MASK
			| DCN21_OTG_MASTER_EN, 3u << DCN21_OTG_DISABLE_POINT_SHIFT);
		dcn21_update(DCN21_VTG_CONTROL + head.otg, DCN21_VTG_ENABLE, 0);
		if (!dcn21_wait_clear(DCN21_OTG_CLOCK_CONTROL + otg,
				DCN21_OTG_BUSY, 100000))
			HEADLOG("otg%" B_PRIu32 " still busy after 100 ms\n", head.otg);
	}
	dcn21_update(DCN21_DPG_CONTROL + opp, DCN21_DPG_EN, 0);
	if (head.oppClockOn)
		dcn21_update(DCN21_OPP_PIPE_CONTROL + opp, DCN21_OPP_PIPE_CLOCK_EN, 0);
	if (head.clocksOn) {
		dcn21_update(DCN21_OTG_CLOCK_CONTROL + otg,
			DCN21_OTG_CLOCK_GATE_DIS | DCN21_OTG_CLOCK_EN, 0);
		dcn21_update(DCN21_OPTC_INPUT_CLOCK_CONTROL + odm,
			DCN21_OPTC_INPUT_CLK_GATE_DIS | DCN21_OPTC_INPUT_CLK_EN, 0);
	}
	// DisplayPort: the DP DTO is not powered down
	// (dce110_clock_source_power_down() returns for dp_clk_src).
	if (head.pixelClockOn && !head.dp) {
		dcn21_set_pixel_clock_v1_7 clock;
		memset(&clock, 0, sizeof(clock));
		clock.pll_id = (uint8)(kAtomComboPhyPll0 + head.pll);
		clock.crtc_id = kAtomCrtcInvalid;
		clock.miscinfo = kPixelClockForceProgPpll;
		clock.encoder_mode = 0x0f;	// as the init power-down (round 9, D9)
		status_t status = dcn21_run_table(kTableSetPixelClock, &clock,
			sizeof(clock));
		HEADLOG("pll combophy%" B_PRIu32 " off: %s\n", head.pll,
			strerror(status));
	}
	HEADLOG("otg%" B_PRIu32 " off\n", head.otg);
}


// opp1_program_fmt() with resource_build_bit_depth_reduction_params() for
// 8 bpc RGB and the default dither option (DITHER_OPTION_SPATIAL8), and
// clamping CLAMPING_FULL_RANGE (0, the value a new stream has); then
// opp1_set_dyn_expansion() for a DVI signal (only the reset).
void
dcn21_program_fmt(uint32 opp, bool hdmi)
{
	// opp1_set_truncation(): TRUNCATE_ENABLED 0.
	dcn21_update(DCN21_FMT_BIT_DEPTH_CONTROL + opp, DCN21_FMT_TRUNCATE_EN
		| DCN21_FMT_TRUNCATE_MODE | DCN21_FMT_TRUNCATE_DEPTH_MASK, 0);
	// opp1_set_spatial_dither(): clear, FRAME_RANDOM 0 so the counter
	// fields are 0, seeds 0, then the SPATIAL8 flags.
	dcn21_update(DCN21_FMT_BIT_DEPTH_CONTROL + opp, DCN21_FMT_SPATIAL_DITHER_EN
		| DCN21_FMT_SPATIAL_DITHER_MODE_MASK
		| DCN21_FMT_SPATIAL_DITHER_DEPTH_MASK | DCN21_FMT_TEMPORAL_DITHER_EN
		| DCN21_FMT_HIGHPASS_RANDOM_ENABLE | DCN21_FMT_FRAME_RANDOM_ENABLE
		| DCN21_FMT_RGB_RANDOM_ENABLE, 0);
	dcn21_update(DCN21_FMT_CONTROL + opp,
		DCN21_FMT_DITHER_FRAME_COUNTER_MAX_MASK
		| DCN21_FMT_DITHER_FRAME_COUNTER_BIT_SWAP_MASK, 0);
	dcn21_write(DCN21_FMT_DITHER_RAND_R_SEED + opp, 0);
	dcn21_write(DCN21_FMT_DITHER_RAND_G_SEED + opp, 0);
	dcn21_write(DCN21_FMT_DITHER_RAND_B_SEED + opp, 0);
	dcn21_update(DCN21_FMT_BIT_DEPTH_CONTROL + opp, DCN21_FMT_SPATIAL_DITHER_EN
		| DCN21_FMT_SPATIAL_DITHER_MODE_MASK
		| DCN21_FMT_SPATIAL_DITHER_DEPTH_MASK
		| DCN21_FMT_HIGHPASS_RANDOM_ENABLE | DCN21_FMT_FRAME_RANDOM_ENABLE
		| DCN21_FMT_RGB_RANDOM_ENABLE, DCN21_FMT_SPATIAL_DITHER_EN
		| (1u << DCN21_FMT_SPATIAL_DITHER_DEPTH_SHIFT)
		| DCN21_FMT_HIGHPASS_RANDOM_ENABLE | DCN21_FMT_RGB_RANDOM_ENABLE);
	// opp1_set_clamping(): reset, then CLAMPING_FULL_RANGE.
	dcn21_update(DCN21_FMT_CLAMP_CNTL + opp, DCN21_FMT_CLAMP_DATA_EN
		| DCN21_FMT_CLAMP_COLOR_FORMAT_MASK, 0);
	dcn21_update(DCN21_FMT_CLAMP_CNTL + opp, DCN21_FMT_CLAMP_DATA_EN
		| DCN21_FMT_CLAMP_COLOR_FORMAT_MASK, DCN21_FMT_CLAMP_DATA_EN);
	// opp1_set_pixel_encoding(): RGB.
	dcn21_update(DCN21_FMT_CONTROL + opp, DCN21_FMT_PIXEL_ENCODING_MASK
		| DCN21_FMT_SUBSAMPLING_MODE_MASK | DCN21_FMT_CBCR_BIT_REDUCTION_BYPASS,
		0);
	// opp1_set_dyn_expansion(): reset, then for HDMI (and DP) at 8 bpc
	// EN 1 and MODE 1; DVI is not in the list that enables it. Round 9
	// (D12): the trace writes 0x0 then 0x11 for HDMI-A-1.
	dcn21_update(DCN21_FMT_DYNAMIC_EXP_CNTL + opp,
		DCN21_FMT_DYNAMIC_EXP_EN | DCN21_FMT_DYNAMIC_EXP_MODE, 0);
	if (hdmi) {
		dcn21_update(DCN21_FMT_DYNAMIC_EXP_CNTL + opp,
			DCN21_FMT_DYNAMIC_EXP_EN | DCN21_FMT_DYNAMIC_EXP_MODE,
			DCN21_FMT_DYNAMIC_EXP_EN | DCN21_FMT_DYNAMIC_EXP_MODE);
	}
}


// optc1_set_drr() with zero parameters: only optc2_setup_manual_trigger().
// Then optc1_set_static_screen_control(event 0, 2 frames).
void
dcn21_drr_and_static_screen(uint32 otgIndex)
{
	uint32 otg = otgIndex * DCN21_OTG_STRIDE;
	dcn21_update(DCN21_OTG_V_TOTAL_CONTROL + otg, DCN21_OTG_V_TOTAL_MIN_SEL
		| DCN21_OTG_V_TOTAL_MAX_SEL | DCN21_OTG_FORCE_LOCK_ON_EVENT
		| DCN21_OTG_SET_V_TOTAL_MIN_MASK_MASK, DCN21_OTG_V_TOTAL_MIN_SEL
		| DCN21_OTG_V_TOTAL_MAX_SEL
		| ((1u << 1) << DCN21_OTG_SET_V_TOTAL_MIN_MASK_SHIFT));
	dcn21_write(DCN21_OTG_TRIGA_CNTL + otg,
		(kTrigaSource << DCN21_OTG_TRIGA_SOURCE_SELECT_SHIFT)
		| (otgIndex << DCN21_OTG_TRIGA_SOURCE_PIPE_SELECT_SHIFT)
		| (1u << DCN21_OTG_TRIGA_RISING_EDGE_DETECT_SHIFT)
		| DCN21_OTG_TRIGA_CLEAR);
	dcn21_write(DCN21_OTG_STATIC_SCREEN_CONTROL + otg,
		2u << DCN21_OTG_STATIC_SCREEN_FRAME_COUNT_SHIFT);
}


// Round 9: the one mode amdgpu programmed in the 5625U trace (HDMI-A-1,
// L22i-30): 1920x1080, 2200x1125, 148.5 MHz. Values taken from that trace
// (DML results) are only used for it.
static bool
dcn21_is_trace_mode(const dcn_timing& t)
{
	return t.pixelKHz == 148500 && t.hActive == 1920 && t.vActive == 1080
		&& t.hTotal == 2200 && t.vTotal == 1125;
}


// Round 9 (D16, D3, D4): read back every link of the chain from the PLL to
// the pins after each step, so a dark monitor names the link that does not
// run. Reads only. In the trace, after the DMCUB table, PHYPLLB reads 0x101
// (PIXCLK_ENABLE, RESYNC_ENABLE); the panel's DIG0 reads BE_EN 0x101
// (DIG_ENABLE, SYMCLK_BE_ON); OTG_PIXEL_RATE_CNTL has no DIO FIFO error.
static void
dcn21_log_chain(const dcn21_head& head, const char* stage)
{
	uint32 dig = head.dig * DCN21_DIG_STRIDE;
	uint32 otg = head.otg * DCN21_OTG_STRIDE;
	HEADLOG("chain %s: pll%" B_PRIu32 " resync 0x%08" B_PRIx32 " otg%" B_PRIu32
		" rate 0x%08" B_PRIx32 " status 0x%08" B_PRIx32 " frame %" B_PRIu32
		" dig%" B_PRIu32 " fe 0x%08" B_PRIx32 " be 0x%08" B_PRIx32 " be_en 0x%08"
		B_PRIx32 " fifo 0x%08" B_PRIx32 " clkpat 0x%08" B_PRIx32 " tmds 0x%08"
		B_PRIx32 " ctl 0x%08" B_PRIx32 " uniphy%" B_PRIu32 " link 0x%08" B_PRIx32
		" xbar 0x%08" B_PRIx32 " dmub r 0x%" B_PRIx32 " w 0x%" B_PRIx32 "\n",
		stage, head.pll,
		dcn21_read_seg1(DCN21_PHYPLL_PIXCLK_RESYNC_CNTL(head.pll)), head.otg,
		dcn21_read_seg1(DCN21_OTG_PIXEL_RATE_CNTL + head.otg * 4),
		dcn21_read(DCN21_OTG_STATUS + otg),
		dcn21_read(DCN21_OTG_STATUS_FRAME_COUNT + otg)
			& DCN21_OTG_FRAME_COUNT_MASK,
		head.dig, dcn21_read(DCN21_DIG_FE_CNTL + dig),
		dcn21_read(DCN21_DIG_BE_CNTL + dig),
		dcn21_read(DCN21_DIG_BE_EN_CNTL + dig),
		dcn21_read(DCN21_DIG_FIFO_STATUS + dig),
		dcn21_read(DCN21_DIG_CLOCK_PATTERN + dig),
		dcn21_read(DCN21_TMDS_CNTL + dig), dcn21_read(DCN21_TMDS_CTL_BITS + dig),
		head.dig, dcn21_read(DCN21_UNIPHY_LINK_CNTL(head.dig)),
		dcn21_read(DCN21_UNIPHY_CHANNEL_XBAR(head.dig)),
		dcn21_read(DCN21_DMCUB_INBOX1_RPTR), sDmubWptr);
}


// The check before "head on": every link Linux has running at this point.
// Returns the first broken link, or NULL.
static const char*
dcn21_check_chain(const dcn21_head& head)
{
	uint32 dig = head.dig * DCN21_DIG_STRIDE;
	uint32 resync = dcn21_read_seg1(DCN21_PHYPLL_PIXCLK_RESYNC_CNTL(head.pll));
	if ((resync & DCN21_PHYPLL_PIXCLK_ENABLE) == 0)
		return "PHYPLL PIXCLK_ENABLE is 0 (no pixel clock to the PHY)";
	uint32 be = dcn21_read(DCN21_DIG_BE_CNTL + dig);
	if (((be & DCN21_DIG_FE_SOURCE_SELECT_MASK)
			>> DCN21_DIG_FE_SOURCE_SELECT_SHIFT) != (1u << head.dig))
		return "DIG_BE_CNTL has no front end";
	uint32 beEn = dcn21_read(DCN21_DIG_BE_EN_CNTL + dig);
	if ((beEn & DCN21_DIG_ENABLE) == 0)
		return "DIG_BE_EN_CNTL DIG_ENABLE is 0";
	if ((beEn & DCN21_DIG_SYMCLK_BE_ON) == 0)
		return "DIG_BE_EN_CNTL DIG_SYMCLK_BE_ON is 0 (no symbol clock)";
	// D4: the DIO FIFO error of round 8. Write the error bits back (they
	// clear if they are write-one-to-clear; a read-only field ignores it),
	// wait two frames, read again.
	uint32 rate = DCN21_OTG_PIXEL_RATE_CNTL + head.otg * 4;
	uint32 before = dcn21_read_seg1(rate);
	if ((before & DCN21_OTG_DIO_FIFO_ERROR_MASK) != 0) {
		dcn21_update_seg1(rate, DCN21_OTG_DIO_FIFO_ERROR_MASK,
			DCN21_OTG_DIO_FIFO_ERROR_MASK);
		snooze(40000);
		uint32 after = dcn21_read_seg1(rate);
		HEADLOG("otg%" B_PRIu32 " dio fifo error 0x%08" B_PRIx32 " -> 0x%08"
			B_PRIx32 " after a clear and two frames\n", head.otg, before,
			after);
		if ((after & DCN21_OTG_DIO_FIFO_ERROR_MASK) != 0)
			return "OTG_PIXEL_RATE_CNTL DIO FIFO error stays set";
	}
	return NULL;
}


// dcn20_enable_stream_timing(), for one OTG without ODM. Returns an error
// instead of waiting without a limit.
// The DPG colour squares (opp2_set_disp_pattern_generator, colour squares
// RGB, 6 x 6 blocks), step 2's picture.
static void
dcn21_dpg_squares(uint32 opp)
{
	dcn21_update(DCN21_DPG_CONTROL + opp, DCN21_DPG_CONTROL_FIELDS,
		DCN21_DPG_EN | (kDpgBitDepth8 << DCN21_DPG_BIT_DEPTH_SHIFT)
		| (6u << DCN21_DPG_VRES_SHIFT) | (6u << DCN21_DPG_HRES_SHIFT));
}


// Round 11: one colour from the DPG, as opp2_set_disp_pattern_generator()
// draws CONTROLLER_DP_TEST_PATTERN_SOLID_COLOR: horizontal bars with both
// colours alike. The values are 16 bit (MSB aligned).
static void
dcn21_dpg_solid(uint32 opp, uint16 r, uint16 g, uint16 b)
{
	dcn21_write(DCN21_DPG_COLOUR_R_CR + opp, ((uint32)r << 16) | r);
	dcn21_write(DCN21_DPG_COLOUR_G_Y + opp, ((uint32)g << 16) | g);
	dcn21_write(DCN21_DPG_COLOUR_B_CB + opp, ((uint32)b << 16) | b);
	dcn21_update(DCN21_DPG_CONTROL + opp, DCN21_DPG_CONTROL_FIELDS,
		DCN21_DPG_EN | (DCN21_DPG_MODE_HORIZONTAL_BARS << DCN21_DPG_MODE_SHIFT)
		| (kDpgBitDepth8 << DCN21_DPG_BIT_DEPTH_SHIFT));
}


status_t
dcn21_enable_stream_timing(dcn21_head& head)
{
	const dcn_timing& t = head.timing;
	uint32 o = head.otg;
	uint32 otg = o * DCN21_OTG_STRIDE;
	uint32 odm = o * DCN21_ODM_STRIDE;
	uint32 opp = o * DCN21_OPP_STRIDE;

	// set_pixel_rate_div: dccg21_funcs has none.

	if (!dcn21_step("otg-clocks"))	// round 8
		return B_IO_ERROR;
	// optc1_enable_optc_clock(true).
	dcn21_update(DCN21_OPTC_INPUT_CLOCK_CONTROL + odm,
		DCN21_OPTC_INPUT_CLK_EN | DCN21_OPTC_INPUT_CLK_GATE_DIS,
		DCN21_OPTC_INPUT_CLK_EN | DCN21_OPTC_INPUT_CLK_GATE_DIS);
	bool optcOn = dcn21_wait_set(DCN21_OPTC_INPUT_CLOCK_CONTROL + odm,
		DCN21_OPTC_INPUT_CLK_ON, kClockOnTimeout);
	dcn21_update(DCN21_OTG_CLOCK_CONTROL + otg, DCN21_OTG_CLOCK_EN
		| DCN21_OTG_CLOCK_GATE_DIS, DCN21_OTG_CLOCK_EN
		| DCN21_OTG_CLOCK_GATE_DIS);
	// Round 14: OTG_DOUBLE_BUFFER_CONTROL as Linux's optc init (trace
	// 71.110740 and 71.395521: BLANK_DATA_DOUBLE_BUFFER_EN 1,
	// RANGE_TIMING_DBUF_UPDATE_MODE 2); R5 never wrote it. Here, with the
	// OTG clock on, so the write is kept.
	dcn21_write(DCN21_OTG_DOUBLE_BUFFER_CONTROL + otg, 0x02010000);
	dcn_report("otg%" B_PRIu32 " double buffer control 0x%08" B_PRIx32
		" (Linux 0x02010000)", head.otg,
		dcn21_read(DCN21_OTG_DOUBLE_BUFFER_CONTROL + otg));
	head.clocksOn = true;
	bool otgOn = dcn21_wait_set(DCN21_OTG_CLOCK_CONTROL + otg,
		DCN21_OTG_CLOCK_ON, kClockOnTimeout);
	HEADLOG("otg%" B_PRIu32 " clocks optc %s otg %s\n", o,
		optcOn ? "on" : "OFF", otgOn ? "on" : "OFF");
	if (!optcOn || !otgOn)
		return B_TIMED_OUT;

	if (!dcn21_step("setpixelclock"))	// round 8
		return B_IO_ERROR;
	// program_pix_clk: dcn20_program_pix_clk() -> dce112_program_pix_clk():
	// SET_XTALIN_REF_SRC (0) for a PLL, no spread spectrum change on DCN.
	dcn21_set_pixel_clock_v1_7 clock;
	memset(&clock, 0, sizeof(clock));
	clock.pixclk_100hz = t.pixelKHz * 10;
	clock.pll_id = (uint8)(kAtomComboPhyPll0 + head.pll);
	clock.encoderobjid = head.encoderObject;
	clock.encoder_mode = head.hdmiSignal ? kAtomEncoderModeHdmi
		: kAtomEncoderModeDvi;
	clock.crtc_id = (uint8)o;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// DisplayPort: the stream's clock source is the DP DTO (dcn21_resource.c
	// pool->dp_clock_source; resource_map_clock_resources() for a DP
	// signal). dce112_program_pix_clk() sends SetPixelClock with pll_id
	// ATOM_DP_DTO (atomfirmware.h 11), the DP encoder mode
	// (ATOM_ENCODER_MODE_DP 0) and no XTALIN flag, and does no resync.
	if (head.dp) {
		clock.pll_id = 11;		// ATOM_DP_DTO
		clock.encoder_mode = 0;	// ATOM_ENCODER_MODE_DP
	}
	// SPDX-SnippetEnd
	status_t status = dcn21_run_table(kTableSetPixelClock, &clock,
		sizeof(clock));
	head.pixelClockOn = true;
	HEADLOG("setpixelclock: %s, pixel rate 0x%08" B_PRIx32 "\n",
		strerror(status), dcn21_read_seg1(DCN21_OTG_PIXEL_RATE_CNTL + o * 4));
	if (status != B_OK)
		return status;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	if (head.dp) {
		// The DMCUB table programs DP_DTOn_PHASE/MODULO and sets DP_DTO0_ENABLE
		// in OTGn_PIXEL_RATE_CNTL (dcn20_override_dp_pix_clk() names the same
		// registers). Without the enable the OTG gets no pixel clock.
		uint32 rate = dcn21_read_seg1(DCN21_OTG_PIXEL_RATE_CNTL + o * 4);
		HEADLOG("dp dto%" B_PRIu32 ": rate 0x%08" B_PRIx32 " phase %" B_PRIu32
			" modulo %" B_PRIu32 "\n", o, rate,
			dcn21_read_seg1(DCN21_DP_DTO_PHASE(o)),
			dcn21_read_seg1(DCN21_DP_DTO_MODULO(o)));
		if (rate == 0xffffffff || (rate & DCN21_DP_DTO_ENABLE) == 0) {
			HEADLOG("dp dto%" B_PRIu32 " not enabled after setpixelclock,"
				" stopping\n", o);
			return B_ERROR;
		}
	} else {
	// SPDX-SnippetEnd
	// dce112_program_pixel_clk_resync(): 8 bpc, so deep colour 0, on the
	// PHYPLL of this stream's PLL (clk_src_regs[pll] in dcn21_resource.c;
	// round 8: the trace writes PHYPLLB_PIXCLK_RESYNC_CNTL for HDMI-A-1).
	dcn21_update_seg1(DCN21_PHYPLL_PIXCLK_RESYNC_CNTL(head.pll),
		DCN21_PHYPLL_DCCG_DEEP_COLOR_CNTL_MASK, 0);
	// Round 9 (D3): the trace reads 0x101 here (PIXCLK_ENABLE and
	// RESYNC_ENABLE, set by the DMCUB table). Without PIXCLK_ENABLE the PHY
	// gets no pixel clock and the monitor sees no TMDS clock.
	dcn21_log_chain(head, "after setpixelclock");
	uint32 resync = dcn21_read_seg1(DCN21_PHYPLL_PIXCLK_RESYNC_CNTL(head.pll));
	if ((resync & DCN21_PHYPLL_PIXCLK_ENABLE) == 0) {
		HEADLOG("pll combophy%" B_PRIu32 " resync 0x%08" B_PRIx32
			": PIXCLK_ENABLE 0 after setpixelclock, stopping\n", head.pll,
			resync);
		return B_ERROR;
	}
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	}	// TMDS (left unindented so the HDMI lines above stay as they were)
	// SPDX-SnippetEnd

	if (!dcn21_step("otg-timing"))	// round 8
		return B_IO_ERROR;
	// optc1_program_timing().
	uint32 hBlankStart = t.hTotal - t.hFrontPorch;
	uint32 hBlankEnd = hBlankStart - t.hActive;
	uint32 vBlankStart = t.vTotal - t.vFrontPorch;
	uint32 vBlankEnd = vBlankStart - t.vActive;
	dcn21_write(DCN21_OTG_H_TOTAL + otg, t.hTotal - 1);
	dcn21_update(DCN21_OTG_H_SYNC_A + otg, 0x7fff7fffu, t.hSync << 16);
	dcn21_update(DCN21_OTG_H_BLANK_START_END + otg, 0x7fff7fffu,
		hBlankStart | (hBlankEnd << 16));
	dcn21_update(DCN21_OTG_H_SYNC_A_CNTL + otg, 1, t.hPositive ? 0 : 1);
	dcn21_write(DCN21_OTG_V_TOTAL + otg, t.vTotal - 1);
	// set_vtotal_min_max(v_total, v_total).
	dcn21_write(DCN21_OTG_V_TOTAL_MAX + otg, t.vTotal - 1);
	dcn21_write(DCN21_OTG_V_TOTAL_MIN + otg, t.vTotal - 1);
	dcn21_update(DCN21_OTG_V_SYNC_A + otg, 0x7fff7fffu, t.vSync << 16);
	dcn21_update(DCN21_OTG_V_BLANK_START_END + otg, 0x7fff7fffu,
		vBlankStart | (vBlankEnd << 16));
	dcn21_update(DCN21_OTG_V_SYNC_A_CNTL + otg, 1, t.vPositive ? 0 : 1);
	// DVI: start point 0, field number 0.
	dcn21_update(DCN21_OTG_INTERLACE_CONTROL + otg, 1, 0);
	dcn21_update(DCN21_VTG_CONTROL + o, DCN21_VTG_ENABLE, 0);
	dcn21_update(DCN21_OTG_CONTROL + otg,
		DCN21_OTG_START_POINT_CNTL | DCN21_OTG_FIELD_NUMBER_CNTL, 0);
	// optc1_program_global_sync(). Linux takes these from DML for the HUBP
	// fetch. This pipe has no plane. VSTARTUP counts lines back from the
	// start of active: vblank - 1 puts it at the first line of the blank.
	// VUPDATE offset 0 width 1, VREADY 1 (difference, see the doc).
	uint32 vstartup = t.vTotal - t.vActive - 1;
	if (vstartup > DCN21_OTG_VSTARTUP_MASK)
		vstartup = DCN21_OTG_VSTARTUP_MASK;
	uint32 vupdate = 1u << DCN21_OTG_VUPDATE_WIDTH_SHIFT;
	uint32 vready = 1;
	// Round 9 (D13): for the mode of the trace (1920x1080@60, 2200x1125,
	// 148.5 MHz) amdgpu's DML gives VSTARTUP 0xd, VUPDATE 0x11b0226 and
	// VREADY 0x16e (OTG1, 72.5586 s). With VSTARTUP 13 the formulas below
	// give the trace's VTG1_CONTROL 0x4610000 and VERTICAL_INTERRUPT2 0x1d.
	// Other modes keep the plane-less values (no DML in R5).
	if (dcn21_is_trace_mode(t)) {
		vstartup = 0xd;
		vupdate = 0x011b0226;
		vready = 0x16e;
	}
	dcn21_write(DCN21_OTG_VSTARTUP_PARAM + otg, vstartup);
	dcn21_write(DCN21_OTG_VUPDATE_PARAM + otg, vupdate);
	dcn21_write(DCN21_OTG_VREADY_PARAM + otg, vready);
	// optc1_set_vtg_params(program_fp2 true).
	uint32 vInit = t.vTotal - t.vFrontPorch;
	int32 lineStart = (int32)(vInit - t.vActive) - (int32)vstartup + 1;
	uint32 fp2 = lineStart < 0 ? (uint32)-lineStart : 0;
	dcn21_update(DCN21_VTG_CONTROL + o, DCN21_VTG_FP2_MASK
		| DCN21_VTG_VCOUNT_INIT_MASK, fp2 | (vInit << DCN21_VTG_VCOUNT_INIT_SHIFT));
	// OPTC_DATA_FORMAT 0 (RGB), OTG_H_TIMING_DIV_BY2 0.
	dcn21_update(DCN21_OPTC_DATA_FORMAT_CONTROL + odm,
		DCN21_OPTC_DATA_FORMAT_MASK, 0);
	dcn21_update(DCN21_OTG_H_TIMING_CNTL + otg, 1, 0);

	// set_out_rate_control: the DCN 2.0 MPC has none.
	// opp1_pipe_clock_control(true), opp2_program_left_edge_extra_pixel(RGB).
	dcn21_update(DCN21_OPP_PIPE_CONTROL + opp, DCN21_OPP_PIPE_CLOCK_EN,
		DCN21_OPP_PIPE_CLOCK_EN);
	head.oppClockOn = true;
	dcn21_update(DCN21_FMT_422_CONTROL + opp,
		DCN21_FMT_LEFT_EDGE_EXTRA_PIXEL_COUNT, 0);

	if (!dcn21_step("dpg"))	// round 8
		return B_IO_ERROR;
	// dcn20_blank_pixel_data(true) with visual_confirm: DPG colour squares
	// (opp2_set_disp_pattern_generator).
	dcn21_write(DCN21_DPG_DIMENSIONS + opp,
		(t.hActive << DCN21_DPG_WIDTH_SHIFT) | t.vActive);
	dcn21_write(DCN21_DPG_OFFSET_SEGMENT + opp, 0);
	dcn21_dpg_squares(opp);
	head.squaresSince = system_time();

	// Nothing is started on a block that stopped answering.
	if (sAccessLost)
		return B_IO_ERROR;

	if (!dcn21_step("otg-enable"))	// round 8
		return B_IO_ERROR;
	// optc2_enable_crtc().
	// Round 9 (D10): SEG1_SRC_SEL 0xf (no second segment), as the trace's
	// ODM1_OPTC_DATA_SOURCE_SELECT 0xf100 (optc2_enable_crtc()).
	dcn21_update(DCN21_OPTC_DATA_SOURCE_SELECT + odm,
		DCN21_OPTC_SEG0_SRC_SEL_MASK | DCN21_OPTC_SEG1_SRC_SEL_MASK
			| DCN21_OPTC_NUM_OF_INPUT_SEGMENT,
		(o << DCN21_OPTC_SEG0_SRC_SEL_SHIFT) | DCN21_OPTC_SEG1_SRC_SEL_MASK);
	dcn21_update(DCN21_VTG_CONTROL + o, DCN21_VTG_ENABLE, DCN21_VTG_ENABLE);
	dcn21_update(DCN21_OTG_CONTROL + otg, DCN21_OTG_DISABLE_POINT_MASK
		| DCN21_OTG_MASTER_EN, (3u << DCN21_OTG_DISABLE_POINT_SHIFT)
		| DCN21_OTG_MASTER_EN);
	head.otgStarted = true;

	// dcn20_wait_for_blank_complete(): up to 1000 x 100 us.
	int polls = 0;
	while (polls < kBlankPolls
		&& (dcn21_read(DCN21_DPG_STATUS + opp)
			& DCN21_DPG_DOUBLE_BUFFER_PENDING) != 0) {
		snooze(100);
		polls++;
	}
	if (polls == kBlankPolls) {
		HEADLOG("otg%" B_PRIu32 " dpg still pending after 100 ms\n", o);
		return B_TIMED_OUT;
	}

	dcn21_drr_and_static_screen(o);

	// Not in Linux: check that the OTG counts frames, so a pixel clock that
	// did not arrive stops here and not after the PHY is on.
	uint32 frame0 = dcn21_read(DCN21_OTG_STATUS_FRAME_COUNT + otg)
		& DCN21_OTG_FRAME_COUNT_MASK;
	snooze(100000);
	uint32 frame1 = dcn21_read(DCN21_OTG_STATUS_FRAME_COUNT + otg)
		& DCN21_OTG_FRAME_COUNT_MASK;
	HEADLOG("otg%" B_PRIu32 " control 0x%08" B_PRIx32 " frames %" B_PRIu32
		" -> %" B_PRIu32 " in 100 ms\n", o, dcn21_read(DCN21_OTG_CONTROL + otg),
		frame0, frame1);
	if (frame1 == frame0)
		return B_TIMED_OUT;
	return B_OK;
}


// Send one message on the VBIOS/display SMU mailbox (MP1 C2PMSG_67/83/91,
// Linux v6.12 rn_clk_mgr_vbios_smu.c). Used by Step 3 (dcn_hdmi_plane) to
// ensure DISPCLK/DPPCLK/DCFCLK and DisplayCount cover two active pipes.
static bool
dcn21_vbios_smu_send(uint32 msg, uint32 param, uint32* _resp)
{
	if (_resp != NULL)
		*_resp = 0;
	// Round 14: no message after the panel guard tripped.
	if (sGuardTripped)
		return false;
	for (int i = 0; i < 1000; i++) {
		uint32 r = Read32(OUT, kVbiosSmuRespByte);
		if (r != 0 && r != 0xffffffff)
			break;
		snooze(100);
	}
	Write32(OUT, kVbiosSmuRespByte, 0);
	Write32(OUT, kVbiosSmuParamByte, param);
	Write32(OUT, kVbiosSmuMsgByte, msg);
	uint32 resp = 0;
	for (int i = 0; i < 10000; i++) {
		resp = Read32(OUT, kVbiosSmuRespByte);
		if (resp != 0)
			break;
		snooze(100);
	}
	if (_resp != NULL)
		*_resp = resp;
	return resp == 1;
}


// Round 13: one VBIOS SMU message, and what it did: the answer, the value
// the SMU actually set (C2PMSG_83, "Actual dispclk set is returned in the
// parameter register", rn_vbios_smu_send_msg_with_param()) and
// DENTIST_DISPCLK_CNTL after it, into the report.
static uint32
dcn21_vbios_smu_report(const char* name, uint32 msg, uint32 param,
	uint32* _resp = NULL)
{
	uint32 resp = 0;
	if (sGuardTripped) {
		dcn_report("smu %s(%" B_PRIu32 "): not sent (the panel guard tripped)",
			name, param);
		if (_resp != NULL)
			*_resp = 0;
		return 0;
	}
	dcn21_vbios_smu_send(msg, param, &resp);
	uint32 actual = Read32(OUT, kVbiosSmuParamByte);
	dcn_report("smu %s(%" B_PRIu32 "): answer %" B_PRIu32 ", actual %" B_PRIu32
		", dentist 0x%08" B_PRIx32, name, param, resp, actual,
		dcn21_read_seg1(DCN21_DENTIST_DISPCLK_CNTL));
	// Round 14: the panel still runs after this message.
	char after[64];
	snprintf(after, sizeof(after), "smu %s(%" B_PRIu32 ")", name, param);
	dcn21_panel_guard(after);
	if (_resp != NULL)
		*_resp = resp;
	return actual;
}


// CEA-861 AVI InfoFrame (Version 2, Type 0x82, Length 13) + HDMI packet
// enable, following Linux v6.12 dcn10_stream_encoder.c
// enc1_stream_encoder_hdmi_set_stream_attribute() and
// enc1_update_hdmi_info_packets().
static void
dcn21_program_hdmi_signal(const dcn21_head& head)
{
	uint32 dig = head.dig * DCN21_DIG_STRIDE;
	bool scramble = head.hdmiScramble
		|| head.timing.pixelKHz > kHdmiScrambleThresholdKHz;

	// HDMI_CONTROL: packet gen v1, keepout mode, 8 bpc (deep color off),
	// optional HDMI 2.0 TMDS scrambling (>340 MHz or dcn_hdmi_scrambling).
	// Round 9: enc1_stream_encoder_hdmi_set_stream_attribute() as in the
	// trace for HDMI-A-1: HDMI_CONTROL 0x10019 (keepout, no extra null
	// packet, packet gen v1, unscrambled control line 1), VBI 0x31, GC
	// 0x4 (AVMUTE_CONT), and at the end HDMI_DB_DISABLE.
	uint32 hdmiCntl = DCN21_HDMI_KEEPOUT_MODE
		| DCN21_HDMI_NO_EXTRA_NULL_PACKET_FILLED
		| DCN21_HDMI_PACKET_GEN_VERSION
		| (1u << DCN21_HDMI_UNSCRAMBLED_LINE_NUM_SHIFT);
	if (scramble) {
		hdmiCntl |= DCN21_HDMI_DATA_SCRAMBLE_EN;
		if (head.timing.pixelKHz > kHdmiScrambleThresholdKHz)
			hdmiCntl |= DCN21_HDMI_CLOCK_CHANNEL_RATE;
	}
	dcn21_write(DCN21_HDMI_CONTROL + dig, hdmiCntl);
	dcn21_write(DCN21_HDMI_VBI_PACKET_CONTROL + dig,
		DCN21_HDMI_NULL_SEND | DCN21_HDMI_GC_SEND | DCN21_HDMI_GC_CONT);
	dcn21_write(DCN21_HDMI_GC + dig, DCN21_HDMI_GC_AVMUTE_CONT);
	// The trace writes HDMI_DB_CONTROL 0x9001 here (DB_DISABLE plus pending
	// status bits written back), then AFMT_CNTL 0x1 (AFMT_AUDIO_CLOCK_EN,
	// enc1_stream_encoder_hdmi_set_stream_attribute()).
	dcn21_update(DCN21_HDMI_DB_CONTROL + dig, DCN21_HDMI_DB_DISABLE,
		DCN21_HDMI_DB_DISABLE);
	dcn21_update(DCN21_AFMT_CNTL + dig, DCN21_AFMT_AUDIO_CLOCK_EN,
		DCN21_AFMT_AUDIO_CLOCK_EN);

	if (head.hdmiAvi) {
		// Round 9 (D11): the AVI frame of the trace for HDMI-A-1
		// (mod_build_hdmi_avi_infoframe via dc_resource set_avi_info_frame):
		// PB1 0x1e: Y=0 (RGB), A0=1, B=3 (bar info valid), S=2 (underscan);
		// PB2 0x08: R=8 (same as picture); PB3 0x80: ITC=1, Q=0 (default
		// for the VIC); PB4: VIC (16 for 1920x1080@60, the trace mode,
		// else 0); bars: top 0, bottom v_total+1, left 0, right h_total+1.
		// Checksum 0xae for the trace mode, as GENERIC_0 0x80081eae.
		// dcn_hdmi_limited_range true sets Q=1 (limited) instead.
		const dcn_timing& t = head.timing;
		uint8 pb[13];
		memset(pb, 0, sizeof(pb));
		pb[0] = 0x1e;
		pb[1] = 0x08;
		pb[2] = 0x80 | (head.hdmiLimited ? (1u << 2) : 0);
		pb[3] = dcn21_is_trace_mode(t) ? 16 : 0;
		uint32 bottom = t.vTotal + 1;
		uint32 right = t.hTotal + 1;
		pb[7] = (uint8)bottom;
		pb[8] = (uint8)(bottom >> 8);
		pb[11] = (uint8)right;
		pb[12] = (uint8)(right >> 8);
		uint32 sum = 0x82u + 0x02u + 13u;
		for (int i = 0; i < 13; i++)
			sum += pb[i];
		uint8 checksum = (uint8)((256u - (sum & 0xffu)) & 0xffu);

		// Pack into AFMT_GENERIC_HDR (hb0 | hb1<<8 | hb2<<16) and
		// AFMT_GENERIC_0..3 (checksum + pb[0..12]).
		uint32 hdr = 0x82u | (0x02u << 8) | (13u << 16);
		uint32 d0 = (uint32)checksum | ((uint32)pb[0] << 8)
			| ((uint32)pb[1] << 16) | ((uint32)pb[2] << 24);
		uint32 d1 = (uint32)pb[3] | ((uint32)pb[4] << 8)
			| ((uint32)pb[5] << 16) | ((uint32)pb[6] << 24);
		uint32 d2 = (uint32)pb[7] | ((uint32)pb[8] << 8)
			| ((uint32)pb[9] << 16) | ((uint32)pb[10] << 24);
		uint32 d3 = (uint32)pb[11] | ((uint32)pb[12] << 8);

		// Round 9: DCN sends the AVI frame as generic packet 0
		// (enc1_update_generic_info_packet(), enc1_update_hdmi_info_packet();
		// the trace: CONFLICT_CLR, index 0, header 0xd0282, the 8 data
		// words, GENERIC0_IMMEDIATE_UPDATE, GENERIC0 SEND|CONT, line 2).
		// HDMI_INFOFRAME_CONTROL0/1 are the audio frame there, not AVI.
		dcn21_update(DCN21_AFMT_VBI_PACKET_CONTROL + dig,
			DCN21_AFMT_GENERIC_CONFLICT_CLR, DCN21_AFMT_GENERIC_CONFLICT_CLR);
		dcn21_update(DCN21_AFMT_VBI_PACKET_CONTROL + dig,
			DCN21_AFMT_GENERIC_INDEX_MASK | DCN21_AFMT_GENERIC_CONFLICT_CLR, 0);
		dcn21_write(DCN21_AFMT_GENERIC_HDR + dig, hdr);
		dcn21_write(DCN21_AFMT_GENERIC_0 + dig, d0);
		dcn21_write(DCN21_AFMT_GENERIC_0 + 1 + dig, d1);
		dcn21_write(DCN21_AFMT_GENERIC_0 + 2 + dig, d2);
		dcn21_write(DCN21_AFMT_GENERIC_0 + 3 + dig, d3);
		for (uint32 i = 4; i < 8; i++)
			dcn21_write(DCN21_AFMT_GENERIC_0 + i + dig, 0);
		dcn21_update(DCN21_AFMT_VBI_PACKET_CONTROL1 + dig,
			DCN21_AFMT_GENERIC0_IMMEDIATE_UPDATE,
			DCN21_AFMT_GENERIC0_IMMEDIATE_UPDATE);
		dcn21_write(DCN21_HDMI_GENERIC_PACKET_CTRL0 + dig,
			DCN21_HDMI_GENERIC0_SEND | DCN21_HDMI_GENERIC0_CONT);
		dcn21_update(DCN21_HDMI_GENERIC_PACKET_CTRL1 + dig,
			DCN21_HDMI_GENERIC0_LINE_MASK, 2);
	}
	// enc1_update_hdmi_info_packets(): the other generic slots are off
	// (the trace: GENERIC_PACKET_CONTROL2, 3 and 4 = 0).
	dcn21_write(DCN21_HDMI_GENERIC_PACKET_CTRL2 + dig, 0);
	dcn21_write(DCN21_HDMI_GENERIC_PACKET_CTRL3 + dig, 0);
	dcn21_write(DCN21_HDMI_GENERIC_PACKET_CTRL4 + dig, 0);

	HEADLOG("hdmi dig%" B_PRIu32 ": cntl 0x%08" B_PRIx32 " avi %s range %s"
		" scramble %s\n", head.dig, dcn21_read(DCN21_HDMI_CONTROL + dig),
		head.hdmiAvi ? "on" : "off", head.hdmiLimited ? "limited" : "full",
		scramble ? "on" : "off");
}


// Round 10: hubbub21_init_dchub() and dcn21_dchvm_init() (Linux v6.12
// dcn21_hubbub.c), which amdgpu runs at dc init (trace 71.1113) and R5 never
// ran. Without them HUBP translates the surface address with whatever the
// firmware left: DCN_VM_FB_LOCATION_TOP is in 16 MiB units, so a firmware
// top that only covers its own framebuffer puts R5's buffer (FB offset
// 0x10c9000) outside the frame buffer; and the plane's
// DCHUBBUB_ARB_HOSTVM_CNTL expects the rIOMMU handshake. The values are
// R5's own MC layout, as Linux takes them from adev->gmc (amdgpu_dm.c
// mmhub_read_system_context()): FB base/top/offset and AGP from the GC MC
// registers, VMID 0 from GC VM_CONTEXT0 (the GART), base | 1 ("hack" in
// hubbub21_init_dchub()). On the 5625U the trace has 0xf400, 0xf41f, 0x810,
// AGP 0xffffff/0/0, R5's MC logs FB_LOCATION 0xf400-0xf41f, FB_OFFSET 0x810.
static void
dcn21_hubbub_init_dchub()
{
	uint32 fbBase = Read32(OUT, DCN21_GC_BYTES(0x980u)) & 0xffffffu;
	uint32 fbTop = Read32(OUT, DCN21_GC_BYTES(0x981u)) & 0xffffffu;
	uint32 fbOffset = Read32(OUT, DCN21_GC_BYTES(0x96bu)) & 0xffffffu;
	uint32 agpTop = Read32(OUT, DCN21_GC_BYTES(0x982u)) & 0xffffffu;
	uint32 agpBot = Read32(OUT, DCN21_GC_BYTES(0x983u)) & 0xffffffu;
	uint32 agpBase = Read32(OUT, DCN21_GC_BYTES(0x984u)) & 0xffffffu;
	HEADLOG("dchub before: fb 0x%" B_PRIx32 "-0x%" B_PRIx32 " offset 0x%"
		B_PRIx32 " agp bot 0x%" B_PRIx32 " top 0x%" B_PRIx32 " base 0x%"
		B_PRIx32 " ctx0 cntl 0x%" B_PRIx32 " dchvm ctrl0 0x%" B_PRIx32
		" riommu 0x%" B_PRIx32 "/0x%" B_PRIx32 " clk 0x%" B_PRIx32 "\n",
		dcn21_read(DCN21_DCN_VM_FB_LOCATION_BASE),
		dcn21_read(DCN21_DCN_VM_FB_LOCATION_TOP),
		dcn21_read(DCN21_DCN_VM_FB_OFFSET), dcn21_read(DCN21_DCN_VM_AGP_BOT),
		dcn21_read(DCN21_DCN_VM_AGP_TOP), dcn21_read(DCN21_DCN_VM_AGP_BASE),
		dcn21_read(DCN21_DCN_VM_CONTEXT0_CNTL),
		Read32(OUT, DCN21_DCHVM_CTRL0_BYTES),
		Read32(OUT, DCN21_DCHVM_RIOMMU_CTRL0_BYTES),
		Read32(OUT, DCN21_DCHVM_RIOMMU_STAT0_BYTES),
		Read32(OUT, DCN21_DCHVM_CLK_CTRL_BYTES));
	if (fbBase == 0 || fbTop < fbBase || fbOffset == 0) {
		HEADLOG("dchub: GC MC layout fb 0x%" B_PRIx32 "-0x%" B_PRIx32
			" offset 0x%" B_PRIx32 " is not usable, left alone\n", fbBase,
			fbTop, fbOffset);
		return;
	}

	// hubbub21_init_dchub(), in its order.
	dcn21_write(DCN21_DCN_VM_FB_LOCATION_BASE, fbBase);
	dcn21_write(DCN21_DCN_VM_FB_LOCATION_TOP, fbTop);
	dcn21_write(DCN21_DCN_VM_FB_OFFSET, fbOffset);
	// Round 12: an empty GC AGP window (top at or below bottom; R5's GC has
	// 0/0/0) is written as Linux writes AGP off (trace 71.111355: bot
	// 0xffffff, top 0, base 0). 0/0 would be a 16 MiB window at address 0.
	if (agpTop <= agpBot) {
		agpBot = 0xffffff;
		agpTop = 0;
		agpBase = 0;
	}
	dcn21_write(DCN21_DCN_VM_AGP_BOT, agpBot);
	dcn21_write(DCN21_DCN_VM_AGP_TOP, agpTop);
	dcn21_write(DCN21_DCN_VM_AGP_BASE, agpBase);
	// dcn20_vmid_setup() for VMID 0 when the GART has a range: start, end
	// (4 KiB pages), CNTL depth 0 / block size 0, then the base.
	uint32 startLo = Read32(OUT, DCN21_GC_BYTES(0x90bu));
	uint32 startHi = Read32(OUT, DCN21_GC_BYTES(0x90cu));
	uint32 endLo = Read32(OUT, DCN21_GC_BYTES(0x92bu));
	uint32 endHi = Read32(OUT, DCN21_GC_BYTES(0x92cu));
	uint32 baseLo = Read32(OUT, DCN21_GC_BYTES(0x8ebu));
	uint32 baseHi = Read32(OUT, DCN21_GC_BYTES(0x8ecu));
	if (startLo != endLo || startHi != endHi) {
		dcn21_write(DCN21_DCN_VM_CONTEXT0_START_HI, startHi);
		dcn21_write(DCN21_DCN_VM_CONTEXT0_START_LO, startLo);
		dcn21_write(DCN21_DCN_VM_CONTEXT0_END_HI, endHi);
		dcn21_write(DCN21_DCN_VM_CONTEXT0_END_LO, endLo);
		dcn21_write(DCN21_DCN_VM_CONTEXT0_CNTL, 0);
		dcn21_write(DCN21_DCN_VM_CONTEXT0_BASE_HI, baseHi);
		dcn21_write(DCN21_DCN_VM_CONTEXT0_BASE_LO, baseLo | 1);
	}

	// dcn21_dchvm_init(): HOSTVM_INIT_REQ, poll RIOMMU_ACTIVE 100 x 5 us,
	// then POWERSTATUS, PREFETCH_REQ, clock gating on, poll PREFETCH_DONE.
	// Round 12: "dcn_dchvm false" leaves it out (boot-next dcn12 boot 3:
	// does the HOSTVM init without an rIOMMU stall the HUBP fetch?).
	bool dchvm = dcn_setting("dcn_dchvm", true);
	if (dchvm) {
		uint32 ctrl0 = Read32(OUT, DCN21_DCHVM_CTRL0_BYTES);
		Write32(OUT, DCN21_DCHVM_CTRL0_BYTES, ctrl0 | DCN21_HOSTVM_INIT_REQ);
	}
	bool active = false;
	for (int i = 0; dchvm && i < 100 && !active; i++) {
		active = (Read32(OUT, DCN21_DCHVM_RIOMMU_STAT0_BYTES)
			& DCN21_RIOMMU_ACTIVE) != 0;
		if (!active)
			spin(5);
	}
	bool prefetched = false;
	if (active) {
		uint32 riommu = Read32(OUT, DCN21_DCHVM_RIOMMU_CTRL0_BYTES);
		Write32(OUT, DCN21_DCHVM_RIOMMU_CTRL0_BYTES,
			riommu | DCN21_HOSTVM_POWERSTATUS);
		Write32(OUT, DCN21_DCHVM_RIOMMU_CTRL0_BYTES,
			riommu | DCN21_HOSTVM_POWERSTATUS | DCN21_HOSTVM_PREFETCH_REQ);
		uint32 clk = Read32(OUT, DCN21_DCHVM_CLK_CTRL_BYTES);
		Write32(OUT, DCN21_DCHVM_CLK_CTRL_BYTES, clk & ~DCN21_HVM_GATE_DIS_MASK);
		// REG_WAIT(..., 1, 5, 100): 100 tries 5 us apart.
		for (int i = 0; i < 100 && !prefetched; i++) {
			prefetched = (Read32(OUT, DCN21_DCHVM_RIOMMU_STAT0_BYTES)
				& DCN21_HOSTVM_PREFETCH_DONE) != 0;
			if (!prefetched)
				spin(5);
		}
	}
	HEADLOG("dchub after: fb 0x%" B_PRIx32 "-0x%" B_PRIx32 " offset 0x%"
		B_PRIx32 " agp 0x%" B_PRIx32 "/0x%" B_PRIx32 "/0x%" B_PRIx32
		" vmid0 0x%" B_PRIx32 "%08" B_PRIx32 "-0x%" B_PRIx32 "%08" B_PRIx32
		" base 0x%" B_PRIx32 "%08" B_PRIx32 " riommu %s, prefetch %s\n",
		dcn21_read(DCN21_DCN_VM_FB_LOCATION_BASE),
		dcn21_read(DCN21_DCN_VM_FB_LOCATION_TOP),
		dcn21_read(DCN21_DCN_VM_FB_OFFSET), agpBot, agpTop, agpBase, startHi,
		startLo, endHi, endLo, baseHi, baseLo | 1,
		active ? "active" : "NOT ACTIVE", prefetched ? "done" : "NOT DONE");
	dcn_report("dchub: agp 0x%" B_PRIx32 "/0x%" B_PRIx32 "/0x%" B_PRIx32
		", dchvm init %s, riommu %s, dchvm ctrl0 0x%" B_PRIx32, agpBot, agpTop,
		agpBase, dchvm ? "done" : "LEFT OUT (dcn_dchvm false)",
		active ? "active" : "not active", Read32(OUT, DCN21_DCHVM_CTRL0_BYTES));
}


// Round 10: the plane's state after the start, so a picture that does not
// come names the link: per pipe the HUBP control (underflow, blank,
// timeout), the flip control (update lock, flip pending), the address
// HUBP has in use, the read-line status; per MPCC idle/busy/disabled/pixel
// error; the OTG pipe update status; OPP pipe clock. Underflow is cleared
// once and read again two frames later.
static void
dcn21_log_plane(const char* stage, bool report = false)
{
	// Round 12: pipe 0 too, the panel's (it shows a picture), as the
	// reference for every value of pipes 1 and 2. Reads only.
	for (uint32 pipe = 0; pipe <= 2; pipe++) {
		uint32 h = (pipe - 1) * DCN21_HUBP_PIPE_BYTES;
		uint32 m = (pipe - 1) * DCN21_MPCC_PIPE_BYTES;
		uint32 cntl = Read32(OUT, DCN21_HUBP1_DCHUBP_CNTL_BYTES + h);
		uint32 flip = Read32(OUT, DCN21_HUBPREQ1_FLIP_CONTROL_BYTES + h);
		uint32 inuseHi = Read32(OUT, DCN21_HUBPREQ1_INUSE_HIGH_BYTES + h);
		uint32 inuse = Read32(OUT, DCN21_HUBPREQ1_INUSE_BYTES + h);
		uint32 earliestHi = Read32(OUT, DCN21_HUBPREQ1_EARLIEST_HIGH_BYTES + h);
		uint32 earliest = Read32(OUT, DCN21_HUBPREQ1_EARLIEST_BYTES + h);
		uint32 readline = Read32(OUT, DCN21_HUBPRET1_READ_LINE_STATUS_BYTES + h);
		uint32 mpcc = Read32(OUT, DCN21_MPCC1_STATUS_BYTES + m);
		HEADLOG("plane %s: hubp%" B_PRIu32 " cntl 0x%08" B_PRIx32 " flip 0x%08"
			B_PRIx32 " inuse 0x%" B_PRIx32 "%08" B_PRIx32 " earliest 0x%" B_PRIx32
			"%08" B_PRIx32 " readline 0x%08" B_PRIx32 " mpcc%" B_PRIu32
			" status 0x%08" B_PRIx32 "%s\n", stage, pipe, cntl, flip, inuseHi,
			inuse, earliestHi, earliest, readline, pipe, mpcc,
			pipe == 0 ? " (the panel's pipe)" : "");
		if (report) {
			dcn_report("plane %s: hubp%" B_PRIu32 " cntl 0x%08" B_PRIx32
				" flip 0x%08" B_PRIx32 " inuse 0x%" B_PRIx32 "%08" B_PRIx32
				" earliest 0x%" B_PRIx32 "%08" B_PRIx32 " readline 0x%08" B_PRIx32
				" mpcc 0x%08" B_PRIx32, stage, pipe, cntl, flip, inuseHi, inuse,
				earliestHi, earliest, readline, mpcc);
		}
	}
	HEADLOG("plane %s: otg1 pipe update 0x%08" B_PRIx32 " opp1 pipe 0x%08"
		B_PRIx32 " dcn_vm fb 0x%" B_PRIx32 "-0x%" B_PRIx32 "\n", stage,
		Read32(OUT, DCN21_OTG1_PIPE_UPDATE_STATUS_BYTES),
		Read32(OUT, DCN21_OPP_PIPE1_CONTROL_BYTES),
		dcn21_read(DCN21_DCN_VM_FB_LOCATION_BASE),
		dcn21_read(DCN21_DCN_VM_FB_LOCATION_TOP));
}


static void
dcn21_check_underflow()
{
	bool any = false;
	for (uint32 p = 0; p < 2; p++) {
		uint32 reg = DCN21_HUBP1_DCHUBP_CNTL_BYTES + p * DCN21_HUBP_PIPE_BYTES;
		uint32 cntl = Read32(OUT, reg);
		if ((cntl & DCN21_HUBP_UNDERFLOW_STATUS_MASK) != 0) {
			any = true;
			Write32(OUT, reg, cntl | DCN21_HUBP_UNDERFLOW_CLEAR);
		}
	}
	if (!any) {
		HEADLOG("plane: no hubp underflow\n");
		return;
	}
	snooze(40000);
	for (uint32 p = 0; p < 2; p++) {
		uint32 cntl = Read32(OUT,
			DCN21_HUBP1_DCHUBP_CNTL_BYTES + p * DCN21_HUBP_PIPE_BYTES);
		HEADLOG("plane: hubp%" B_PRIu32 " underflow after clear and two"
			" frames: %s (cntl 0x%08" B_PRIx32 ")\n", p + 1,
			(cntl & DCN21_HUBP_UNDERFLOW_STATUS_MASK) != 0 ? "AGAIN" : "gone",
			cntl);
	}
}


// Round 9 (D5): Linux's plane for HDMI-A-1 in the trace mode is a pipe
// split, HUBP1 and HUBP2 each fetching half the width (viewport start 0
// and 0x3c0) and blended in MPCC1 -> MPCC2 onto OPP1, with amdgpu's DML
// values for request sizes, TTU, prefetch, watermarks and DPPCLK. That is
// 802 ordered writes (dcn21_plane_1080p60.h, generated from the trace by
// scripts/dcn21-plane-from-trace.py), replayed as they were, with only the
// surface address changed to R5's buffer (same format: linear, pitch 1920,
// XRGB8888). The order matters: double-buffered registers under
// OTG1_MASTER_UPDATE_LOCK and the pipe power-up (dcn20 dpp_pg_control,
// hubp_pg_control: DC_IP_REQUEST_CNTL, DOMAIN PG_CONFIG 0, then REG_WAIT
// PGFSM_PWR_STATUS 0, up to 1000 x 1 us).
#include "dcn21_plane_1080p60.h"


static bool
dcn21_wait_domain_on(uint32 domain)
{
	for (int i = 0; i < 1000; i++) {
		uint32 status = dcn21_read(DCN21_DOMAIN_PG_STATUS(domain));
		if (status == 0xffffffff) {
			sAccessLost = true;
			return false;
		}
		if ((status & DCN21_DOMAIN_PGFSM_PWR_STATUS_MASK) == 0)
			return true;
		spin(1);
	}
	return false;
}


// Round 11: the trace's DPG1 writes (Linux blanks with the DPG while it
// programs the pipe, then switches it off). R5 leaves them out: the colour
// squares of step 2 stay on during the replay, and R5 switches the DPG off
// itself after it (dcn21_enable_real_plane()).
static bool
dcn21_is_dpg1_byte(uint32 byte)
{
	return byte >= DCN21_BYTES(DCN21_DPG_CONTROL + DCN21_OPP_STRIDE)
		&& byte <= DCN21_BYTES(DCN21_DPG_STATUS + DCN21_OPP_STRIDE);
}


static const uint32 kDcn21PlaneRows = sizeof(kDcn21Plane1080p60)
	/ sizeof(kDcn21Plane1080p60[0]);


static status_t
dcn21_replay_plane(uint64 surfMc)
{
	// DPPCLK_DTO_CTRL: only the pipe 1 and pipe 2 fields (bits 4..11).
	const uint32 kDppclkPipes12 = 0x00000ff0u;
	uint32 written = 0;
	uint32 dpgRows = 0;
	for (uint32 i = 0; i < kDcn21PlaneRows; i++) {
		const dcn21_trace_write& w = kDcn21Plane1080p60[i];
		if (w.kind == 0 && dcn21_is_dpg1_byte(w.byte)) {
			dpgRows++;
			continue;
		}
		switch (w.kind) {
			case 0:
				Write32(OUT, w.byte, w.value);
				break;
			case 1:
				Write32(OUT, w.byte, (uint32)surfMc);
				break;
			case 2:
				Write32(OUT, w.byte, (uint32)(surfMc >> 32));
				break;
			case 3:
			{
				uint32 old = Read32(OUT, w.byte);
				if (old == 0xffffffff) {
					sAccessLost = true;
					return B_IO_ERROR;
				}
				Write32(OUT, w.byte, (old & ~kDppclkPipes12)
					| (w.value & kDppclkPipes12));
				break;
			}
			case 4:
			{
				bool on = true;
				for (uint32 d = 2; d <= 5; d++) {
					uint32 config = dcn21_read(DCN21_DOMAIN_PG_CONFIG(d));
					if ((config & DCN21_DOMAIN_POWER_GATE) == 0
						&& !dcn21_wait_domain_on(d))
						on = false;
				}
				HEADLOG("plane replay row %" B_PRIu32 ": pipe power %s (domain2"
					" 0x%08" B_PRIx32 " 3 0x%08" B_PRIx32 " 4 0x%08" B_PRIx32
					" 5 0x%08" B_PRIx32 ")\n", i, on ? "on" : "NOT ON",
					dcn21_read(DCN21_DOMAIN_PG_STATUS(2)),
					dcn21_read(DCN21_DOMAIN_PG_STATUS(3)),
					dcn21_read(DCN21_DOMAIN_PG_STATUS(4)),
					dcn21_read(DCN21_DOMAIN_PG_STATUS(5)));
				if (!on)
					return B_TIMED_OUT;
				break;
			}
		}
		written++;
		// Stop if the block stops answering (checked every 32 writes).
		if ((i & 31) == 31 && dcn21_read(DCN21_DMCUB_CNTL) == 0xffffffff) {
			sAccessLost = true;
			return B_IO_ERROR;
		}
	}
	HEADLOG("plane replay: %" B_PRIu32 " trace writes (pipe split hubp1 +"
		" hubp2 onto opp1), %" B_PRIu32 " DPG rows left to R5 (the squares stay"
		" on)\n", written, dpgRows);
	return sAccessLost ? B_IO_ERROR : B_OK;
}


// Round 13: amdgpu's dc init of pipes 1 and 2 before the replayed commit
// (dcn21_pipe_init_1080p60.h, generated by scripts/dcn21-pipe-init-from-
// trace.py): power up, MPC tree reset, HUBP blank, clocks off, power gate,
// then the DTO and the watermarks. scripts/dcn21-diff-linux.py found it
// missing: R5 started the replay from the firmware's pipe state. Rows run
// in the part of the start where Linux ran them (us: microseconds after
// 71 s in the trace).
#include "dcn21_pipe_init_1080p60.h"


static bool
dcn21_wait_domain_state(uint32 domain)
{
	// dcn20_dpp_pg_control()/dcn20_hubp_pg_control(): PGFSM_PWR_STATUS 0
	// when powered on, 2 when gated, up to 1000 x 1 us.
	bool gate = (dcn21_read(DCN21_DOMAIN_PG_CONFIG(domain))
		& DCN21_DOMAIN_POWER_GATE) != 0;
	uint32 want = gate ? 2u : 0u;
	for (int i = 0; i < 1000; i++) {
		uint32 status = dcn21_read(DCN21_DOMAIN_PG_STATUS(domain));
		if (status == 0xffffffff) {
			sAccessLost = true;
			return false;
		}
		uint32 shift = __builtin_ctz(DCN21_DOMAIN_PGFSM_PWR_STATUS_MASK);
		if (((status & DCN21_DOMAIN_PGFSM_PWR_STATUS_MASK) >> shift) == want)
			return true;
		spin(1);
	}
	return false;
}


static status_t
dcn21_pipe_init(uint32 fromUs, uint32 toUs, const char* part)
{
	const uint32 kDppclkPipes12 = 0x00000ff0u;
	uint32 written = 0;
	bool settled = true;
	for (uint32 i = 0; i < sizeof(kDcn21PipeInit1080p60)
			/ sizeof(kDcn21PipeInit1080p60[0]); i++) {
		const dcn21_init_write& w = kDcn21PipeInit1080p60[i];
		if (w.us < fromUs || w.us >= toUs)
			continue;
		switch (w.kind) {
			case 0:
				Write32(OUT, w.byte, w.value);
				break;
			case 3:
			{
				uint32 old = Read32(OUT, w.byte);
				if (old == 0xffffffff) {
					sAccessLost = true;
					return B_IO_ERROR;
				}
				Write32(OUT, w.byte, (old & ~kDppclkPipes12)
					| (w.value & kDppclkPipes12));
				break;
			}
			case 5:
				for (uint32 d = 2; d <= 5; d++) {
					if (!dcn21_wait_domain_state(d))
						settled = false;
				}
				break;
		}
		written++;
	}
	dcn_report("pipe init %s: %" B_PRIu32 " of Linux's dc-init writes for pipes"
		" 1/2%s (domain status 2 0x%08" B_PRIx32 " 3 0x%08" B_PRIx32 " 4 0x%08"
		B_PRIx32 " 5 0x%08" B_PRIx32 ")", part, written,
		settled ? "" : ", a power domain did NOT reach its state",
		dcn21_read(DCN21_DOMAIN_PG_STATUS(2)), dcn21_read(DCN21_DOMAIN_PG_STATUS(3)),
		dcn21_read(DCN21_DOMAIN_PG_STATUS(4)), dcn21_read(DCN21_DOMAIN_PG_STATUS(5)));
	return sAccessLost ? B_IO_ERROR : B_OK;
}


// Round 11: every register the replay wrote, read back and compared with
// the last value Linux wrote there (the trace's after-values). Rows R5
// leaves out (DPG) and the surface address (R5's own) are skipped; the
// DPPCLK DTO control is compared for pipes 1 and 2 only.
static void
dcn21_compare_trace()
{
	const uint32 kDppclkPipes12 = 0x00000ff0u;
	uint32 checked = 0;
	uint32 differ = 0;
	for (uint32 i = kDcn21PlaneRows; i-- > 0;) {
		const dcn21_trace_write& w = kDcn21Plane1080p60[i];
		if ((w.kind != 0 && w.kind != 3) || dcn21_is_dpg1_byte(w.byte))
			continue;
		bool later = false;
		for (uint32 j = i + 1; j < kDcn21PlaneRows && !later; j++)
			later = kDcn21Plane1080p60[j].byte == w.byte;
		if (later)
			continue;
		checked++;
		uint32 now = Read32(OUT, w.byte);
		uint32 mask = w.kind == 3 ? kDppclkPipes12 : 0xffffffffu;
		if ((now & mask) == (w.value & mask))
			continue;
		differ++;
		HEADLOG("trace check: row %" B_PRIu32 " byte 0x%05" B_PRIx32 " linux 0x%08"
			B_PRIx32 " now 0x%08" B_PRIx32 "\n", i, w.byte, w.value, now);
		if (differ <= 24) {
			dcn_report("trace check: row %" B_PRIu32 " byte 0x%05" B_PRIx32
				" linux 0x%08" B_PRIx32 " now 0x%08" B_PRIx32, i, w.byte, w.value,
				now);
		}
	}
	HEADLOG("trace check: %" B_PRIu32 " of %" B_PRIu32 " registers differ from"
		" Linux's last write (status bits and self-clearing bits can)\n",
		differ, checked);
	dcn_report("trace check: %" B_PRIu32 " of %" B_PRIu32 " registers differ"
		" from Linux's last write", differ, checked);
}


// Round 11: the panel's pipe 0 (the firmware's, it shows a picture) next to
// the HDMI pipe 1, register by register (dcn21_pipe_regs.h, generated from
// amdgpu's offsets). Differences in size, viewport and address are
// expected; the others name what pipe 1 lacks.
#include "dcn21_pipe_regs.h"


static void
dcn21_compare_pipes()
{
	uint32 count = sizeof(kDcn21PipeRegs) / sizeof(kDcn21PipeRegs[0]);
	uint32 differ = 0;
	for (uint32 i = 0; i < count; i++) {
		const dcn21_pipe_reg& r = kDcn21PipeRegs[i];
		uint32 v0 = dcn21_read(r.pipe0);
		uint32 v1 = dcn21_read(r.pipe1);
		if (v0 == v1)
			continue;
		differ++;
		HEADLOG("pipes: %s pipe0 0x%08" B_PRIx32 " pipe1 0x%08" B_PRIx32 "\n",
			r.name, v0, v1);
		if (differ <= 40) {
			dcn_report("pipes: %s pipe0 0x%08" B_PRIx32 " pipe1 0x%08" B_PRIx32,
				r.name, v0, v1);
		}
	}
	HEADLOG("pipes: %" B_PRIu32 " of %" B_PRIu32 " registers differ between the"
		" panel's pipe 0 and the HDMI pipe 1\n", differ, count);
	dcn_report("pipes: %" B_PRIu32 " of %" B_PRIu32 " registers differ between"
		" the panel's pipe 0 and the HDMI pipe 1", differ, count);
}


static const bigtime_t kDcn21Frame = 16700;


// Round 13: what the plane's blend tree and clocks are after the replay:
// MPCC control, top, bottom, OPP and status of pipes 1 and 2 (and pipe 0's
// status, the panel's, for reference), MPC_OUT1_MUX, DENTIST and the
// HOSTVM arbiter. Into the report. Reads only.
static void
dcn21_plane_readback(const char* stage)
{
	for (uint32 m = 1; m <= 2; m++) {
		uint32 mpcc = m * DCN21_MPCC_STRIDE;
		dcn_report("readback %s: mpcc%" B_PRIu32 " control 0x%08" B_PRIx32
			" top %" B_PRIu32 " bot %" B_PRIu32 " opp %" B_PRIu32 " status 0x%"
			B_PRIx32, stage, m, dcn21_read(DCN21_MPCC_CONTROL + mpcc),
			dcn21_read(DCN21_MPCC_TOP_SEL + mpcc),
			dcn21_read(DCN21_MPCC_BOT_SEL + mpcc),
			dcn21_read(DCN21_MPCC_OPP_ID + mpcc),
			dcn21_read(DCN21_MPCC_STATUS + mpcc));
	}
	dcn_report("readback %s: mpcc0 (panel) status 0x%" B_PRIx32 ", mpc_out1_mux"
		" %" B_PRIu32 ", dentist 0x%08" B_PRIx32 ", hostvm arb 0x%08" B_PRIx32,
		stage, dcn21_read(DCN21_MPCC_STATUS),
		dcn21_read(DCN21_MPC_OUT_MUX + DCN21_MPC_OUT_MUX_STRIDE),
		dcn21_read_seg1(DCN21_DENTIST_DISPCLK_CNTL),
		dcn21_read(DCN21_DCHUBBUB_ARB_HOSTVM_CNTL));
	dcn21_log_plane(stage, true);
}


// Round 13: the same read-back about 1 s later, from its own thread (the
// start must not hold the DCN lock for a second), then a heartbeat: one
// line every 2 s for 60 s, synced to the disk like every report line. On
// stick 68 the machine froze seconds after the desktop came up, and
// nothing of those seconds reached the disk; the last heartbeat says when
// and in which state. sPlaneEpoch changes at every start and stop, so a
// head stopped meanwhile is not read.
static int32 sPlaneEpoch;


static status_t
dcn21_plane_recheck_thread(void* data)
{
	int32 epoch = (int32)(addr_t)data;
	bigtime_t start = system_time();
	snooze(1000000);
	dcn_lock();
	bool live = epoch == atomic_get(&sPlaneEpoch) && !sAccessLost;
	if (live)
		dcn21_plane_readback("1 s later");
	dcn_unlock();
	for (int beat = 0; live && beat < 30; beat++) {
		snooze(2000000);
		dcn_lock();
		live = epoch == atomic_get(&sPlaneEpoch) && !sAccessLost;
		if (live) {
			uint32 otg = DCN21_OTG_STRIDE;
			dcn_report("heartbeat %" B_PRId64 " s: otg1 frame %" B_PRIu32
				" control 0x%08" B_PRIx32 ", hubp1 0x%08" B_PRIx32 " hubp2 0x%08"
				B_PRIx32 ", mpcc0 0x%" B_PRIx32 " mpcc1 0x%" B_PRIx32 " mpcc2 0x%"
				B_PRIx32 ", dpg1 0x%08" B_PRIx32,
				(system_time() - start) / 1000000,
				dcn21_read(DCN21_OTG_STATUS_FRAME_COUNT + otg)
					& DCN21_OTG_FRAME_COUNT_MASK,
				dcn21_read(DCN21_OTG_CONTROL + otg),
				Read32(OUT, DCN21_HUBP1_DCHUBP_CNTL_BYTES),
				Read32(OUT, DCN21_HUBP1_DCHUBP_CNTL_BYTES + DCN21_HUBP_PIPE_BYTES),
				dcn21_read(DCN21_MPCC_STATUS),
				dcn21_read(DCN21_MPCC_STATUS + DCN21_MPCC_STRIDE),
				dcn21_read(DCN21_MPCC_STATUS + 2 * DCN21_MPCC_STRIDE),
				dcn21_read(DCN21_DPG_CONTROL + DCN21_OPP_STRIDE));
		}
		dcn_unlock();
	}
	return B_OK;
}


static void
dcn21_plane_recheck_start()
{
	int32 epoch = atomic_add(&sPlaneEpoch, 1) + 1;
	thread_id thread = spawn_thread(dcn21_plane_recheck_thread,
		"dcn plane recheck", B_LOW_PRIORITY, (void*)(addr_t)epoch);
	if (thread >= 0)
		resume_thread(thread);
}


static uint64
dcn21_otg_crc(uint32 otg)
{
	uint32 o = otg * DCN21_OTG_STRIDE;
	return ((uint64)dcn21_read(DCN21_OTG_CRC0_DATA_B + o) << 32)
		| dcn21_read(DCN21_OTG_CRC0_DATA_RG + o);
}


static uint64
dcn21_dpp_crc(uint32 pipe)
{
	uint32 d = pipe * DCN21_DPP_STRIDE;
	return ((uint64)dcn21_read(DCN21_DPP_CRC_VAL_B_A + d) << 32)
		| dcn21_read(DCN21_DPP_CRC_VAL_R_G + d);
}


static bool
dcn21_hubp_took(uint32 pipe, uint64 surfMc)
{
	uint32 h = (pipe - 1) * DCN21_HUBP_PIPE_BYTES;
	// SURFACE_EARLIEST_INUSE_ADDRESS_HIGH is bits 15:0.
	uint64 earliest = ((uint64)(Read32(OUT, DCN21_HUBPREQ1_EARLIEST_HIGH_BYTES
		+ h) & 0xffffu) << 32) | Read32(OUT, DCN21_HUBPREQ1_EARLIEST_BYTES + h);
	return earliest == surfMc;
}


// Round 12: a plane that failed the test is switched off cleanly before
// the squares (or the magenta background) are left on the monitor:
// hubp2_set_blank(true) for HUBP1 and HUBP2 (HUBP_BLANK_EN and
// HUBP_TTU_DISABLE), then up to 100 ms for HUBP_NO_OUTSTANDING_REQ. Stick
// 67 hung within 10 s after a failed test that left both pipes fetching
// under the squares; every other start (plane on, DPG off) did not.
static void
dcn21_plane_blank()
{
	bool idle = true;
	for (uint32 p = 0; p < 2; p++) {
		uint32 reg = DCN21_HUBP1_DCHUBP_CNTL_BYTES + p * DCN21_HUBP_PIPE_BYTES;
		uint32 cntl = Read32(OUT, reg);
		if (cntl == 0xffffffff) {
			sAccessLost = true;
			dcn_report("plane: NOT blanked, the display block stopped answering");
			return;
		}
		Write32(OUT, reg, (cntl & ~DCN21_HUBP_UNDERFLOW_CLEAR)
			| DCN21_HUBP_BLANK_EN | DCN21_HUBP_TTU_DISABLE);
	}
	for (uint32 p = 0; p < 2; p++) {
		uint32 reg = DCN21_HUBP1_DCHUBP_CNTL_BYTES + p * DCN21_HUBP_PIPE_BYTES;
		bool done = false;
		for (int i = 0; i < 1000 && !done; i++) {
			done = (Read32(OUT, reg) & DCN21_HUBP_NO_OUTSTANDING_REQ) != 0;
			if (!done)
				snooze(100);
		}
		idle = idle && done;
	}
	dcn_report("plane: hubp1 and hubp2 blanked (%s)", idle ? "no outstanding"
		" requests" : "STILL REQUESTS after 100 ms");
}


/*!	Round 11, round 12: boot 1 names its own result (docs/DISPLAY-DCN.md).
	The OTG's CRC is taken of the DPG squares, of DPG black and of DPG
	magenta; then MPCC1 and MPCC2 get a magenta background and the DPG goes
	off, so the monitor shows what the MPC tree gives. The CRC says which:
	- the same as black: the plane delivers black pixels;
	- the same as magenta: the plane gives no pixels (the background);
	- another value: a picture; the plane works and stays.
	A plane that fails is blanked (dcn21_plane_blank()) and the colour
	squares go back on. Every value goes into the report (dcn_report()),
	which survives a hang. The DPP CRCs of pipes 1 and 2 say whether the
	DPPs get pixels; the panel's DPP 0 is not touched (round 12).
*/
static void
dcn21_plane_boot_test(dcn21_head& head, uint64 surfMc)
{
	uint32 opp = head.otg * DCN21_OPP_STRIDE;
	uint32 otg = head.otg * DCN21_OTG_STRIDE;
	uint32 w = head.timing.hActive;
	uint32 h = head.timing.vActive;
	if (sAccessLost) {
		dcn_report("boot test: not run (the display block stopped answering)");
		return;
	}
	if (!dcn21_step("boot-test"))
		return;
	dcn21_write(DCN21_OTG_CRC_CNTL + otg, 0);
	dcn21_write(DCN21_OTG_CRC0_WINDOWA_X + otg, w << 16);
	dcn21_write(DCN21_OTG_CRC0_WINDOWA_Y + otg, h << 16);
	dcn21_write(DCN21_OTG_CRC0_WINDOWB_X + otg, w << 16);
	dcn21_write(DCN21_OTG_CRC0_WINDOWB_Y + otg, h << 16);
	dcn21_write(DCN21_OTG_CRC_CNTL + otg,
		DCN21_OTG_CRC_EN | DCN21_OTG_CRC_CONT_EN);
	uint32 dppCtrl[3] = { 0, 0, 0 };
	for (uint32 p = 1; p <= 2; p++) {
		uint32 reg = DCN21_DPP_CRC_CTRL + p * DCN21_DPP_STRIDE;
		dppCtrl[p] = dcn21_read(reg);
		// Every pixel bit in the CRC (DPP_CRC_MASK, bits 31:16).
		dcn21_write(reg, dppCtrl[p] | DCN21_DPP_CRC_MASK_ALL | DCN21_DPP_CRC_EN
			| DCN21_DPP_CRC_CONT_EN);
	}
	snooze(4 * kDcn21Frame);
	uint64 squares = dcn21_otg_crc(head.otg);
	dcn21_dpg_solid(opp, 0, 0, 0);
	snooze(4 * kDcn21Frame);
	uint64 black = dcn21_otg_crc(head.otg);
	dcn21_dpg_solid(opp, 0xffff, 0, 0xffff);
	snooze(4 * kDcn21Frame);
	uint64 magenta = dcn21_otg_crc(head.otg);
	bool usable = squares != black && black != magenta && squares != magenta;
	dcn_report("boot test: otg%" B_PRIu32 " crc squares 0x%012" B_PRIx64
		" black 0x%012" B_PRIx64 " magenta 0x%012" B_PRIx64 " (%s); dpp crc"
		" control was 0x%08" B_PRIx32 " 0x%08" B_PRIx32, head.otg, squares,
		black, magenta, usable ? "usable" : "NOT USABLE", dppCtrl[1],
		dppCtrl[2]);

	// The MPCC background is 12 bit (the trace's MPCC_BG_BPC 4; Linux's
	// mpc2_set_bg_color() shifts its 10-bit colour left by 2): full red and
	// blue, the same pixel as the DPG magenta above after the 8-bit FMT.
	for (uint32 m = 1; m <= 2; m++) {
		uint32 mpcc = m * DCN21_MPCC_STRIDE;
		dcn21_write(DCN21_MPCC_BG_R_CR + mpcc, 0xfff);
		dcn21_write(DCN21_MPCC_BG_G_Y + mpcc, 0);
		dcn21_write(DCN21_MPCC_BG_B_CB + mpcc, 0xfff);
	}
	dcn21_update(DCN21_DPG_CONTROL + opp, DCN21_DPG_EN, 0);
	dcn_report("boot test: DPG off at %" B_PRId64 " ms after the squares went"
		" on; mpcc1/mpcc2 background magenta",
		(system_time() - head.squaresSince) / 1000);
	snooze(4 * kDcn21Frame);
	uint64 plane = dcn21_otg_crc(head.otg);
	uint64 dpp1a = dcn21_dpp_crc(1);
	uint64 dpp2a = dcn21_dpp_crc(2);
	snooze(3 * kDcn21Frame);
	uint64 plane2 = dcn21_otg_crc(head.otg);
	uint64 dpp1b = dcn21_dpp_crc(1);
	uint64 dpp2b = dcn21_dpp_crc(2);
	dcn_report("boot test: otg%" B_PRIu32 " crc plane 0x%012" B_PRIx64 " then"
		" 0x%012" B_PRIx64 "; dpp crc pipe1 0x%" B_PRIx64 " 0x%" B_PRIx64
		", pipe2 0x%" B_PRIx64 " 0x%" B_PRIx64 "; hubp1 took the surface %s,"
		" hubp2 %s", head.otg, plane, plane2, dpp1a, dpp1b, dpp2a, dpp2b,
		dcn21_hubp_took(1, surfMc) ? "yes" : "NO",
		dcn21_hubp_took(2, surfMc) ? "yes" : "NO");
	dcn21_log_plane("boot test", true);

	const char* result;
	bool keep = false;
	if (!usable) {
		// As round 11: without usable CRCs nothing is known, so the plane
		// stays on and the owner's eyes decide.
		result = "UNKNOWN: the OTG CRC gives no usable values";
		keep = true;
	}
	else if (plane == black)
		result = "PLANE BLACK: the plane delivers black pixels";
	else if (plane == magenta)
		result = "BACKGROUND: the plane gives no pixels";
	else if (plane == squares)
		result = "SQUARES: the DPG did not go off";
	else {
		result = plane == plane2 ? "PICTURE: the plane shows a picture (crc"
			" stable)" : "PICTURE: the plane shows a picture (crc changing)";
		keep = true;
	}
	// The verdict first, before anything else is changed.
	dcn_report("boot test: result %s", result);
	if (!keep) {
		dcn21_plane_blank();
		bool magentaStays = usable && plane == magenta;
		if (!magentaStays) {
			for (uint32 m = 1; m <= 2; m++) {
				uint32 mpcc = m * DCN21_MPCC_STRIDE;
				dcn21_write(DCN21_MPCC_BG_R_CR + mpcc, 0);
				dcn21_write(DCN21_MPCC_BG_B_CB + mpcc, 0);
			}
			dcn21_dpg_squares(opp);
		}
		dcn_report("boot test: the monitor shows %s", magentaStays
			? "magenta (the plane gave no pixels)"
			: "the colour squares again (the plane failed)");
	} else if (!usable) {
		dcn_report("boot test: the monitor shows the plane as it is (the CRC"
			" could not tell); what the owner sees is the answer");
	} else
		dcn_report("boot test: the monitor shows the plane");

	// The CRC units as they were.
	dcn21_write(DCN21_OTG_CRC_CNTL + otg, 0);
	for (uint32 p = 1; p <= 2; p++)
		dcn21_write(DCN21_DPP_CRC_CTRL + p * DCN21_DPP_STRIDE, dppCtrl[p]);
}


// Pipe power-up for the one-pipe path (other modes): dcn20_dpp_pg_control()
// then dcn20_hubp_pg_control() for pipe n: DOMAIN 2n+1, then 2n.
static bool
dcn21_pipe_power_on(uint32 pipe)
{
	dcn21_write(DCN21_DC_IP_REQUEST_CNTL, 1);
	dcn21_update(DCN21_DOMAIN_PG_CONFIG(2 * pipe + 1), DCN21_DOMAIN_POWER_GATE,
		0);
	dcn21_update(DCN21_DOMAIN_PG_CONFIG(2 * pipe), DCN21_DOMAIN_POWER_GATE, 0);
	dcn21_write(DCN21_DC_IP_REQUEST_CNTL, 0);
	bool on = dcn21_wait_domain_on(2 * pipe + 1) && dcn21_wait_domain_on(2 * pipe);
	HEADLOG("pipe%" B_PRIu32 " power %s (dpp 0x%08" B_PRIx32 " hubp 0x%08"
		B_PRIx32 ")\n", pipe, on ? "on" : "NOT ON",
		dcn21_read(DCN21_DOMAIN_PG_STATUS(2 * pipe + 1)),
		dcn21_read(DCN21_DOMAIN_PG_STATUS(2 * pipe)));
	return on;
}


// Step 3 (dcn_hdmi_plane true): allocate a real linear XRGB8888 scanout buffer
// in visible VRAM, raise display clocks via VBIOS SMU, program HUBP + DPP +
// MPC for pipe head.otg, and turn off OPP DPG so the real buffer scans out.
// Linux v6.12: dcn20_hubp.c, dcn10_mpc.c, rn_clk_mgr_vbios_smu.c.
static status_t
dcn21_enable_real_plane(dcn21_head& head)
{
	uint32 width = head.timing.hActive;
	uint32 height = head.timing.vActive;
	uint32 pitchPixels = (width + 63u) & ~63u;
	uint64 pitchBytes = (uint64)pitchPixels * 4u;
	uint64 bytes = pitchBytes * height;
	uint64 vramOffset = 0;
	uint8* cpu = NULL;
	// Round 10: one buffer for the head, kept across stop and start (an
	// unplug and a plug in again, or a new mode of the same size).
	static uint8* sPlaneCpu = NULL;
	static uint64 sPlaneOffset = 0;
	static uint64 sPlaneBytes = 0;
	status_t alloc = B_OK;
	if (sPlaneCpu != NULL && sPlaneBytes >= bytes) {
		cpu = sPlaneCpu;
		vramOffset = sPlaneOffset;
	} else {
		alloc = radeon_vram_alloc(bytes, 4096, &vramOffset, &cpu);
		if (alloc == B_OK && cpu != NULL) {
			sPlaneCpu = cpu;
			sPlaneOffset = vramOffset;
			sPlaneBytes = bytes;
		}
	}
	head.planeCpu = cpu;
	head.planePitchBytes = (uint32)pitchBytes;
	if (alloc != B_OK || cpu == NULL) {
		HEADLOG("plane vram alloc %" B_PRIu64 " bytes failed: %s\n", bytes,
			strerror(alloc));
		if (head.bootTest) {
			dcn_report("boot test: not run (no plane buffer: %s)",
				strerror(alloc));
		}
		return alloc == B_OK ? B_NO_MEMORY : alloc;
	}

	// Paint a distinct R5 test frame (slate blue fill, white 8px border,
	// amber diagonal band) so it is unmistakable vs OPP DPG colour squares.
	for (uint32 y = 0; y < height; y++) {
		uint32* row = (uint32*)(cpu + (uint64)y * pitchBytes);
		for (uint32 x = 0; x < width; x++) {
			bool border = x < 8 || y < 8 || x >= width - 8 || y >= height - 8;
			bool band = (x > y ? x - y : y - x) < 16;
			// Opaque (alpha 0xff): the surface is ARGB8888. The trace's
			// MPCC blends with global alpha 0xff, so alpha is not read, but
			// an opaque pixel is right either way.
			row[x] = border ? 0xfff4f4f4u : (band ? 0xfff0a830u : 0xff1c3552u);
		}
	}
	// The CPU writes went through the write-combined BAR: read one back and
	// fence, so the HUBP fetch sees the picture.
	(void)*(volatile uint32*)(cpu + bytes - 4);
	__sync_synchronize();

	// Round 12: the boot test's report starts here (it survives a hang).
	if (head.bootTest) {
		dcn_report_reset();
		dcn_report("boot test: start, otg%" B_PRIu32 " %" B_PRIu32 "x%" B_PRIu32,
			head.otg, width, height);
	}

	// Round 13: Linux's dc init of pipes 1 and 2 in its three parts (see
	// dcn21_pipe_init()), only for the pipe split the replay programs.
	bool tracePlane = dcn21_is_trace_mode(head.timing) && head.otg == 1
		&& pitchPixels == 1920;
	if (tracePlane) {
		if (!dcn21_step("pipe-init"))
			return B_IO_ERROR;
		dcn21_pipe_init(0, 111351, "before the hub init");
	}

	// Round 10: hubbub21_init_dchub() / dcn21_dchvm_init(), which Linux runs
	// at dc init before any plane.
	if (!dcn21_step("dchub"))
		return B_IO_ERROR;
	dcn21_hubbub_init_dchub();
	if (tracePlane)
		dcn21_pipe_init(111351, 709015, "after the hub init");
	if (!dcn21_panel_guard("the hub init and pipe init part 2"))
		return B_IO_ERROR;

	// Display clocks through the VBIOS SMU mailbox (rn_vbios_smu_*). Linux
	// sent (trace 71.709): display count 1, hard min DCFCLK 400 MHz, deep
	// sleep DCFCLK 11 MHz, DISPCLK 151 MHz, DPPCLK 100 MHz. Deliberate
	// difference: Linux also splits the eDP panel over pipes 0 and 3, so
	// 100 MHz per pipe is enough there; under R5 the panel runs on pipe 0
	// alone at 138.8 MHz and needs DPPCLK above that. So DISPCLK and DPPCLK
	// stay at least 720 MHz (round 8 and 9 ran with that, panel fine); the
	// replay's DPPCLK DTOs (8/10) then give the HDMI pipes 576 MHz, above
	// what they need. DCFCLK 400 and deep sleep 11 are Linux's values.
	uint32 rDisp = 0, rDpp = 0, rDcf = 0, rCnt = 0, rSleep = 0;
	uint32 minClkMHz = (head.timing.pixelKHz + 999u) / 1000u;
	if (minClkMHz < 720)
		minClkMHz = 720;
	// Round 13: Linux's VBIOS SMU sequence (trace 70.893 to 72.627), in its
	// order (GetSmuVersion and EnableTmdp48MHzRefclkPwrDown(1) at the start of
	// the head, before the PHY, as Linux at init): display count 1 (Linux's own value; R5 sent 2), hard min DCFCLK
	// 400, deep sleep 11, DISPCLK, DPPCLK, PHY clock voltage 270 (MHz, the
	// panel's 2.7 Gbps link); UpdatePmeRestore(0) right before the plane,
	// deep sleep 10 after it. Deliberate difference that stays: DISPCLK and
	// DPPCLK 720 MHz (Linux 151/100, which ends at 200/100), because R5's
	// panel runs on one pipe; DENTIST 0x141f1414 is that 720 MHz (DID 0x14 =
	// divider 5 of the 3600 MHz VCO), so the SMU leaves it as it is.
	// Linux's rn_update_clocks() at 71.709: display count 0, then 1.
	dcn21_vbios_smu_report("SetDisplayCount", kVbiosSmuSetDisplayCount, 0);
	dcn21_vbios_smu_report("SetDisplayCount", kVbiosSmuSetDisplayCount, 1,
		&rCnt);
	dcn21_vbios_smu_report("SetHardMinDcfclk", kVbiosSmuSetHardMinDcfclk, 400,
		&rDcf);
	dcn21_vbios_smu_report("SetMinDeepSleepDcfclk",
		kVbiosSmuSetMinDeepSleepDcfclk, 11, &rSleep);
	dcn21_vbios_smu_report("SetDispclk", kVbiosSmuSetDispclk, minClkMHz,
		&rDisp);
	dcn21_vbios_smu_report("SetDppclk", kVbiosSmuSetDppclk, minClkMHz, &rDpp);
	dcn21_vbios_smu_report("SetPhyclkVoltageByFreq",
		kVbiosSmuSetPhyclkVoltageByFreq, 270);
	// Linux's DPP DTO and watermarks right after its clock messages.
	if (tracePlane && !sGuardTripped)
		dcn21_pipe_init(709015, 0xffffffffu, "after the clocks");
	if (!dcn21_panel_guard("the plane clocks and pipe init part 3"))
		return B_IO_ERROR;
	HEADLOG("plane clocks: count %" B_PRIu32 " dcfclk %" B_PRIu32 " sleep %"
		B_PRIu32 " dispclk %" B_PRIu32 " dppclk %" B_PRIu32 " (1 = ok), dentist"
		" 0x%08" B_PRIx32 "\n", rCnt, rDcf, rSleep, rDisp, rDpp,
		dcn21_read_seg1(DCN21_DENTIST_DISPCLK_CNTL));

	// GPU MC address of the visible VRAM buffer: MMHUB MC_VM_FB_LOCATION_BASE
	// (0x1a82c in mmhub_1_0_offset.h, verified 0x0000f400 on 5625U in Round 2).
	uint32 fbLoc = Read32(OUT, 0x1a82cu * 4u);
	uint64 fbBase = ((uint64)(fbLoc & 0xffffu)) << 24;
	if (fbBase == 0)
		fbBase = 0xf400000000ull;
	uint64 surfMc = fbBase + vramOffset;

	// Round 9 (D5): the trace mode on OTG1 is programmed exactly as amdgpu
	// did (pipe split, DML values from the trace).
	if (dcn21_is_trace_mode(head.timing) && head.otg == 1
		&& pitchPixels == 1920) {
		// Round 11: the boot test holds the squares at least 5 s (round 10
		// showed them 0.13 s), so the monitor locks and the owner sees them.
		if (head.bootTest) {
			dcn_report("boot test: settings dcn_plane_mirror_panel %s,"
				" dcn_dchvm %s",
				dcn_setting("dcn_plane_mirror_panel", false) ? "true" : "false",
				dcn_setting("dcn_dchvm", true) ? "true" : "false");
			bigtime_t held = system_time() - head.squaresSince;
			if (held < 5000000)
				snooze(5000000 - held);
			dcn_report("boot test: colour squares on for %" B_PRId64 " ms, now"
				" the plane", (system_time() - head.squaresSince) / 1000);
		}
		// Round 11: what the CPU wrote, read back through the BAR.
		const volatile uint32* pixels = (const volatile uint32*)cpu;
		dcn_report("plane buffer read-back (vram offset 0x%" B_PRIx64 ", mc 0x%"
			B_PRIx64 "): first 0x%08" B_PRIx32 " 0x%08" B_PRIx32 ", row 540 col"
			" 960 0x%08" B_PRIx32 ", last 0x%08" B_PRIx32 " (painted border"
			" 0xfff4f4f4, fill 0xff1c3552)", vramOffset, surfMc, pixels[0],
			pixels[1], pixels[540 * (pitchBytes / 4) + 960],
			pixels[(bytes / 4) - 1]);
		// Round 12, boot-next dcn12 boot 2: the plane fetches the panel's
		// own frame buffer (HUBP0's surface, which the panel shows), so a
		// picture there means the pipe works and the problem is R5's
		// buffer; black there means the pipe. Only when the panel's
		// surface is the same format: linear ARGB8888, pitch 1920.
		// Round 13: also on app_server's start (boot-next dcn13 boot 2).
		if (dcn_setting("dcn_plane_mirror_panel", false)) {
			uint64 panel = ((uint64)(Read32(OUT,
				DCN21_HUBPREQ0_PRIMARY_ADDRESS_HIGH_BYTES) & 0xffffu) << 32)
				| Read32(OUT, DCN21_HUBPREQ0_PRIMARY_ADDRESS_BYTES);
			uint32 panelPitch = Read32(OUT, DCN21_HUBPREQ0_SURFACE_PITCH_BYTES);
			uint32 panelFormat = Read32(OUT, DCN21_HUBP0_SURFACE_CONFIG_BYTES);
			uint32 panelTiling = Read32(OUT, DCN21_HUBP0_TILING_CONFIG_BYTES);
			bool same = panel != 0 && (panelPitch & 0x3fffu) == 0x77fu
				&& (panelFormat & 0x7fu) == 8u && (panelTiling & 0x1fu) == 0;
			dcn_report("boot test: the panel's surface 0x%" B_PRIx64 " pitch"
				" 0x%" B_PRIx32 " format 0x%" B_PRIx32 " tiling 0x%" B_PRIx32
				": %s", panel, panelPitch, panelFormat, panelTiling,
				same ? "the plane fetches it (mirror)"
				: "NOT the same format, R5's buffer instead");
			if (same)
				surfMc = panel;
		}
		// Round 12: DCSURF_FLIP_CONTROL2 0 after the replay (hubp init,
		// 71.395499: the pipes are power-gated until the replay powers them
		// up, and a write to a gated HUBP is lost). Round 13: the ODM1
		// underflow clear is in the pipe init table now, with Linux's exact
		// value at Linux's time (dcn21_pipe_init()).
		// Round 14c: no state dump before the replay by default. On stick
		// 70 the core stopped answering 2.2 s into this dump, with OTG1
		// running and pipes 1/2 power-gated; "dcn_state_dump_before true"
		// still takes it.
		if (dcn_setting("dcn_state_dump_before", false))
			dcn21_state_dump(0, "before");
		// Round 14c, for the stick bisect: "dcn_plane_hold_ms <n>" waits
		// here (OTG1 on, the plane not yet), the guard every 250 ms.
		uint32 holdMs = dcn_setting_uint32("dcn_plane_hold_ms", 0);
		if (holdMs > 30000)
			holdMs = 30000;
		if (holdMs > 0) {
			dcn_report("hold: %" B_PRIu32 " ms before the replay", holdMs);
			bigtime_t holdEnd = system_time() + (bigtime_t)holdMs * 1000;
			while (system_time() < holdEnd) {
				snooze(250000);
				if (!dcn21_panel_guard("the hold before the replay"))
					return B_IO_ERROR;
			}
			dcn_report("hold: done, the panel still runs");
		}
		// Round 14c: the HDMI pipes 1 and 2 join the panel's pipe 0.
		dcn21_dmub_notify_stream_mask(0x7, "the panel and HDMI pipes 1, 2");
		// Round 13: Linux sends UpdatePmeRestore(0) at 72.595562, the start
		// of the commit the replay is taken from (rn_vbios_smu_enable_pme_wa).
		// Round 14: only with "dcn_smu_pme_sleep true" (off by default):
		// on stick 69 the DCN core stopped answering after this message and
		// deep sleep 10, and Linux's main SMU driver messages, which R5
		// does not send, come before them under Linux.
		bool pmeSleep = dcn_setting("dcn_smu_pme_sleep", false);
		if (pmeSleep) {
			dcn21_vbios_smu_report("UpdatePmeRestore",
				kVbiosSmuUpdatePmeRestore, 0);
		} else
			dcn_report("smu UpdatePmeRestore(0): not sent (dcn_smu_pme_sleep)");
		if (!dcn21_step("plane-replay"))
			return B_IO_ERROR;
		status_t replay = dcn21_replay_plane(surfMc);
		head.planeOn = replay == B_OK;
		if (replay == B_OK) {
			for (uint32 p = 1; p <= 2; p++) {
				dcn21_write(DCN21_HUBPREQ_FLIP_CONTROL2 + p * DCN21_HUBP_STRIDE,
					0);
			}
			dcn_report("plane: flip control2 hubp1 0x%08" B_PRIx32 " hubp2 0x%08"
				B_PRIx32 " (Linux 0)",
				dcn21_read(DCN21_HUBPREQ_FLIP_CONTROL2 + DCN21_HUBP_STRIDE),
				dcn21_read(DCN21_HUBPREQ_FLIP_CONTROL2 + 2 * DCN21_HUBP_STRIDE));
			// Linux's deep sleep after the commit (72.626993: 10 MHz).
			// Round 14: opt-in, as UpdatePmeRestore.
			if (pmeSleep) {
				dcn21_vbios_smu_report("SetMinDeepSleepDcfclk",
					kVbiosSmuSetMinDeepSleepDcfclk, 10);
			} else {
				dcn_report("smu SetMinDeepSleepDcfclk(10): not sent"
					" (dcn_smu_pme_sleep)");
			}
		}
		if (!dcn21_panel_guard("the plane replay"))
			return B_IO_ERROR;
		dcn21_log_chain(head, "after plane");
		// Round 10: the plane's own state, after two frames (the replay
		// ends with OTG1_OTG_MASTER_UPDATE_LOCK 0, so the update latches at
		// the next VUPDATE).
		snooze(40000);
		// Round 14: Linux's static screen events after its commit (trace
		// 72.642686 onwards: 0x00020800, event mask bit 11); R5 left 0x20000.
		if (replay == B_OK)
			dcn21_write(DCN21_OTG_STATIC_SCREEN_CONTROL
				+ head.otg * DCN21_OTG_STRIDE, 0x00020800);
		dcn21_log_plane("after replay");
		// Round 14: the state after the replay (dcn_state_dump true).
		dcn21_state_dump(1, "after");
		dcn21_check_underflow();
		dcn21_log_plane("after underflow check");
		if (replay != B_OK && head.bootTest) {
			dcn_report("boot test: not run (the replay failed: %s)",
				strerror(replay));
		}
		if (replay == B_OK) {
			if (head.bootTest) {
				// Only in the boot test: on app_server's starts (each plug
				// in) this would be ~1100 reads and up to ~200 log lines
				// under the DCN lock.
				if (dcn21_step("plane-compare")) {
					dcn21_compare_trace();
					dcn21_compare_pipes();
					dcn21_plane_boot_test(head, surfMc);
					// Round 13: the read-back and the heartbeat here too.
					dcn21_plane_readback("after the boot test");
					dcn21_plane_recheck_start();
				}
			} else {
				// app_server's start: the DPG off, as at the end of the
				// trace (its DPG rows were left out).
				dcn21_update(DCN21_DPG_CONTROL + DCN21_OPP_STRIDE, DCN21_DPG_EN,
					0);
				// Round 13: the read-back now and 1 s later.
				dcn21_plane_readback("after the replay");
				dcn21_plane_recheck_start();
			}
		}
		HEADLOG("plane on: replay %s, hubp1+hubp2 surf 0x%" B_PRIx64 " %" B_PRIu32
			"x%" B_PRIu32 " pitch %" B_PRIu32 " smu(cnt=%" B_PRIu32 " disp=%"
			B_PRIu32 " dpp=%" B_PRIu32 " dcf=%" B_PRIu32 ")\n", strerror(replay),
			surfMc, width, height, pitchPixels, rCnt, rDisp, rDpp, rDcf);
		return replay;
	}

	// Other modes: one pipe, no split, and no DML values (R5 has no DML;
	// docs/DISPLAY-DCN.md, D5). The pipe is powered up first, which round 8
	// did not do.
	HEADLOG("plane: not the trace path (mode %s, otg%" B_PRIu32 ", pitch %"
		B_PRIu32 "), one pipe without DML values\n",
		dcn21_is_trace_mode(head.timing) ? "1920x1080@60" : "other", head.otg,
		pitchPixels);
	if (head.bootTest)
		dcn_report("boot test: not run (it needs the trace path)");
	uint32 o = head.otg;
	if (!dcn21_pipe_power_on(o))
		return B_TIMED_OUT;
	uint32 hubp = o * DCN21_HUBP_STRIDE;
	uint32 dpp = o * DCN21_DPP_STRIDE;
	uint32 mpcc = o * DCN21_MPCC_STRIDE;
	uint32 opp = o * DCN21_OPP_STRIDE;

	// HUBP clock + linear ARGB8888 surface + viewport + primary address.
	dcn21_update(DCN21_HUBP_CLK_CNTL + hubp, DCN21_HUBP_CLOCK_ENABLE,
		DCN21_HUBP_CLOCK_ENABLE);
	dcn21_write(DCN21_HUBP_SURFACE_CONFIG + hubp,
		DCN21_HUBP_PIXEL_FMT_ARGB8888);
	dcn21_write(DCN21_HUBPREQ_SURFACE_PITCH + hubp, pitchPixels - 1);
	dcn21_write(DCN21_HUBP_PRI_VIEWPORT_START + hubp, 0);
	dcn21_write(DCN21_HUBP_PRI_VIEWPORT_DIM + hubp, (height << 16) | width);
	dcn21_write(DCN21_HUBPREQ_PRIMARY_ADDRESS_HIGH + hubp,
		(uint32)(surfMc >> 32));
	dcn21_write(DCN21_HUBPREQ_PRIMARY_ADDRESS + hubp, (uint32)surfMc);
	dcn21_update(DCN21_HUBP_DCHUBP_CNTL + hubp, DCN21_HUBP_BLANK_EN, 0);

	// DPP bypass (DSCL + CM).
	dcn21_write(DCN21_DSCL_SCL_MODE + dpp, 0);
	dcn21_write(DCN21_CM_CONTROL + dpp, 0);

	// MPC: route DPP o -> MPCC o -> OPP o (mode 1 = top layer pass-through).
	dcn21_write(DCN21_MPCC_TOP_SEL + mpcc, o);
	dcn21_write(DCN21_MPCC_BOT_SEL + mpcc, 0xfu);
	dcn21_write(DCN21_MPCC_OPP_ID + mpcc, o);
	dcn21_write(DCN21_MPCC_CONTROL + mpcc, 1u);
	dcn21_write(DCN21_MPC_OUT_MUX + o * DCN21_MPC_OUT_MUX_STRIDE, o);

	// Disable OPP DPG so the real HUBP/DPP/MPC stream scans out.
	dcn21_update(DCN21_DPG_CONTROL + opp, DCN21_DPG_EN, 0);
	head.planeOn = true;

	HEADLOG("plane on: hubp%" B_PRIu32 " surf 0x%" B_PRIx64 " %" B_PRIu32
		"x%" B_PRIu32 " pitch %" B_PRIu32 " smu(cnt=%" B_PRIu32 " disp=%"
		B_PRIu32 " dpp=%" B_PRIu32 " dcf=%" B_PRIu32 ")\n", o, surfMc, width,
		height, pitchPixels, rCnt, rDisp, rDpp, rDcf);
	return sAccessLost ? B_IO_ERROR : B_OK;
}


// Post-check_access DMCUB state log + opt-in dmub_srv_hw_init
// (docs/DISPLAY-DCN.md, round 6; Linux v6.12 amdgpu_dm.c:1149-1310).
void
dcn21_dmub_hw_init()
{
	uint32 cntl = dcn21_read(DCN21_DMCUB_CNTL);
	uint32 mem = dcn21_read(DCN21_DMCUB_MEM_CNTL);
	uint32 scratch0 = dcn21_read(DCN21_DMCUB_SCRATCH0);
	uint32 inBase = dcn21_read(DCN21_DMCUB_INBOX1_BASE);
	uint32 inSize = dcn21_read(DCN21_DMCUB_INBOX1_SIZE);
	uint32 inRptr = dcn21_read(DCN21_DMCUB_INBOX1_RPTR);
	uint32 inWptr = dcn21_read(DCN21_DMCUB_INBOX1_WPTR);
	HEADLOG("dmub state: cntl 0x%08" B_PRIx32 " (%s) mem 0x%08" B_PRIx32
		" scratch0 0x%08" B_PRIx32 " inbox1 base 0x%08" B_PRIx32 " sz 0x%"
		B_PRIx32 " r %" B_PRIu32 " w %" B_PRIu32 "\n",
		cntl, (cntl & DCN21_DMCUB_ENABLE) != 0 ? "enabled" : "off",
		mem, scratch0, inBase, inSize, inRptr, inWptr);

	// Round 9: step 2 needs the DMCUB (the VBIOS tables run there), so it
	// starts with dcn_hdmi_modeset too, as amdgpu_dm always starts it.
	// The DisplayPort start needs it for the same reason (dcn_dp_modeset).
	if (!dcn_setting("dcn_dmub_hw_init", false)
		&& !dcn_setting("dcn_hdmi_modeset", false)
		&& !dcn_setting("multi_screen", false)
		&& !dcn_setting("dcn_dp_modeset", false))
		return;
	if (cntl == 0xffffffff || (cntl & DCN21_DMCUB_ENABLE) != 0) {
		HEADLOG("dmub_hw_init: not started (cntl 0x%08" B_PRIx32
			": running already or no answer), step 2 cannot use it\n", cntl);
		return;
	}

	// Round 7: dmub_srv_hw_init() for firmware the PSP loaded (Linux v6.12
	// dmub_srv.c dmub_srv_hw_init(), dmub_dcn20.c reset, setup_windows,
	// setup_outbox0, setup_mailbox, setup_out_mailbox, reset_release), in
	// that order, with the sizes and values of the 5625U mmiotrace
	// (docs/DISPLAY-DCN.md, "DMUB start, Linux and R5"). One VRAM block
	// holds the VBIOS copy (CW3), the mailbox (REGION4), the trace buffer
	// (CW5/REGION5) and the firmware state (CW6). CW2 (data) is empty, as
	// in the trace. CW0 and CW1 belong to the PSP load.
	const uint32 kBiosBytes = gInfo->shared_info->rom_size;
	const uint32 kMailboxBytes = 0x4000;	// 2 x DMUB_RB_SIZE (trace)
	const uint32 kRingBytes = 0x2000;
	const uint32 kTraceBytes = 0x440;		// trace: REGION5 top 0x43f
	const uint32 kTraceEntryOffset = 0x10;	// trace: OUTBOX0 base 0xa0000010
	const uint32 kFwStateBytes = 0x1200;	// trace: CW6 top 0x66001200
	if (gInfo->rom == NULL || kBiosBytes == 0 || kBiosBytes > 0x100000) {
		HEADLOG("dmub_hw_init: no VBIOS copy (%" B_PRIu32 " bytes)\n",
			kBiosBytes);
		return;
	}
	uint64 biosAt = 0;
	uint64 mailAt = (biosAt + kBiosBytes + 0xfff) & ~(uint64)0xfff;
	uint64 traceAt = mailAt + kMailboxBytes;
	uint64 stateAt = (traceAt + kTraceBytes + 0xfff) & ~(uint64)0xfff;
	uint64 blockBytes = (stateAt + kFwStateBytes + 0xfff) & ~(uint64)0xfff;
	uint64 vramOffset = 0;
	uint8* cpu = NULL;
	if (radeon_vram_alloc(blockBytes, 4096, &vramOffset, &cpu) != B_OK
		|| cpu == NULL) {
		HEADLOG("dmub_hw_init: vram alloc %" B_PRIu64 " bytes failed\n",
			blockBytes);
		return;
	}
	memset(cpu, 0, blockBytes);
	memcpy(cpu + biosAt, gInfo->rom, kBiosBytes);

	// dmub_dcn20_translate_addr(): gpu - fb_base + fb_offset. The block's
	// GPU address is fb_base + vramOffset, so the DMCUB offset is
	// fb_offset + vramOffset. fb_offset is MC_VM_FB_OFFSET << 24 (GC,
	// gc_9_0_offset.h mmMC_VM_FB_OFFSET 0x096b, byte 0xa5ac; trace 0x810).
	uint64 fbOffset = (uint64)(Read32(OUT, 0xa5acu) & 0xffffffu) << 24;
	if (fbOffset == 0) {
		HEADLOG("dmub_hw_init: MC_VM_FB_OFFSET reads 0\n");
		return;
	}
	uint64 dmcub = fbOffset + vramOffset;

	if (!dcn_marker_arm("dmub-hw-init"))
		return;
	// dmub_dcn20_reset(): firmware not running (SOFT_RESET set), so no
	// GPINT stop. SOFT_RESET 1, ENABLE 0, DMUIF reset, rings and SCRATCH0 0.
	dcn21_update(DCN21_DMCUB_CNTL, DCN21_DMCUB_SOFT_RESET,
		DCN21_DMCUB_SOFT_RESET);
	dcn21_update(DCN21_DMCUB_CNTL, DCN21_DMCUB_ENABLE, 0);
	dcn21_update(DCN21_MMHUBBUB_SOFT_RESET, DCN21_DMUIF_SOFT_RESET,
		DCN21_DMUIF_SOFT_RESET);
	dcn21_write(DCN21_DMCUB_INBOX1_RPTR, 0);
	dcn21_write(DCN21_DMCUB_INBOX1_WPTR, 0);
	dcn21_write(DCN21_DMCUB_OUTBOX1_RPTR, 0);
	dcn21_write(DCN21_DMCUB_OUTBOX1_WPTR, 0);
	dcn21_write(DCN21_DMCUB_SCRATCH0, 0);
	if (sAccessLost) {
		dcn_marker_clear();
		return;
	}

	// dmub_dcn20_setup_windows(): CW2 empty, CW3 VBIOS, REGION4 mailbox
	// (firmware 1.1 has no cached inbox, dmub_dcn20_use_cached_inbox()),
	// CW5 and REGION5 trace buffer, CW6 firmware state.
	dcn21_write(DCN21_DMCUB_CW_OFFSET(2), 0);
	dcn21_write(DCN21_DMCUB_CW_OFFSET_HIGH(2), 0);
	dcn21_write(DCN21_DMCUB_CW_BASE(2), 0);
	dcn21_write(DCN21_DMCUB_CW_TOP(2), 0);
	uint64 at = dmcub + biosAt;
	dcn21_write(DCN21_DMCUB_CW_OFFSET(3), (uint32)at);
	dcn21_write(DCN21_DMCUB_CW_OFFSET_HIGH(3), (uint32)(at >> 32));
	dcn21_write(DCN21_DMCUB_CW_BASE(3), 0x63000000u);
	dcn21_write(DCN21_DMCUB_CW_TOP(3), DCN21_DMCUB_WINDOW_ENABLE
		| ((0x63000000u + kBiosBytes) & DCN21_DMCUB_TOP_MASK));
	at = dmcub + mailAt;
	dcn21_write(DCN21_DMCUB_REGION4_OFFSET, (uint32)at);
	dcn21_write(DCN21_DMCUB_REGION4_OFFSET_HIGH, (uint32)(at >> 32));
	dcn21_write(DCN21_DMCUB_REGION4_TOP, DCN21_DMCUB_WINDOW_ENABLE
		| ((kMailboxBytes - 1) & DCN21_DMCUB_TOP_MASK));
	at = dmcub + traceAt;
	dcn21_write(DCN21_DMCUB_CW_OFFSET(5), (uint32)at);
	dcn21_write(DCN21_DMCUB_CW_OFFSET_HIGH(5), (uint32)(at >> 32));
	dcn21_write(DCN21_DMCUB_CW_BASE(5), 0x65000000u);
	dcn21_write(DCN21_DMCUB_CW_TOP(5), DCN21_DMCUB_WINDOW_ENABLE
		| ((0x65000000u + kTraceBytes) & DCN21_DMCUB_TOP_MASK));
	dcn21_write(DCN21_DMCUB_REGION5_OFFSET, (uint32)at);
	dcn21_write(DCN21_DMCUB_REGION5_OFFSET_HIGH, (uint32)(at >> 32));
	dcn21_write(DCN21_DMCUB_REGION5_TOP, DCN21_DMCUB_WINDOW_ENABLE
		| ((kTraceBytes - 1) & DCN21_DMCUB_TOP_MASK));
	at = dmcub + stateAt;
	dcn21_write(DCN21_DMCUB_CW_OFFSET(6), (uint32)at);
	dcn21_write(DCN21_DMCUB_CW_OFFSET_HIGH(6), (uint32)(at >> 32));
	dcn21_write(DCN21_DMCUB_CW_BASE(6), 0x66000000u);
	dcn21_write(DCN21_DMCUB_CW_TOP(6), DCN21_DMCUB_WINDOW_ENABLE
		| ((0x66000000u + kFwStateBytes) & DCN21_DMCUB_TOP_MASK));
	// setup_outbox0(), setup_mailbox(), setup_out_mailbox() (uncached).
	dcn21_write(DCN21_DMCUB_OUTBOX0_BASE, 0xa0000000u + kTraceEntryOffset);
	dcn21_write(DCN21_DMCUB_OUTBOX0_SIZE, kTraceBytes - kTraceEntryOffset);
	dcn21_write(DCN21_DMCUB_INBOX1_BASE, 0x80000000u);
	dcn21_write(DCN21_DMCUB_INBOX1_SIZE, kRingBytes);
	dcn21_write(DCN21_DMCUB_OUTBOX1_BASE, 0x80000000u + kRingBytes);
	dcn21_write(DCN21_DMCUB_OUTBOX1_SIZE, kMailboxBytes - kRingBytes);
	// enable_dmub_boot_options() and skip_dmub_panel_power_sequence(false):
	// SCRATCH14 0 in the trace.
	dcn21_write(DCN21_DMCUB_SCRATCH14, 0);
	// dmub_dcn20_reset_release(): DMUIF out of reset, SCRATCH15 = PSP
	// version & 0x001100ff (0 in the trace), ENABLE + TRACEPORT_EN, then
	// SOFT_RESET 0.
	dcn21_update(DCN21_MMHUBBUB_SOFT_RESET, DCN21_DMUIF_SOFT_RESET, 0);
	dcn21_write(DCN21_DMCUB_SCRATCH15, 0);
	dcn21_update(DCN21_DMCUB_CNTL,
		DCN21_DMCUB_ENABLE | DCN21_DMCUB_TRACEPORT_EN,
		DCN21_DMCUB_ENABLE | DCN21_DMCUB_TRACEPORT_EN);
	dcn21_update(DCN21_DMCUB_CNTL, DCN21_DMCUB_SOFT_RESET, 0);
	// dm_dmub_hw_init() then waits for the firmware (dmub_srv_wait_for_
	// auto_load): SCRATCH0 bits 0 and 1 (the trace reads 0x3 at once).
	bool ready = dcn21_wait_set(DCN21_DMCUB_SCRATCH0, 1u, 100000)
		&& dcn21_wait_set(DCN21_DMCUB_SCRATCH0, 2u, 100000);
	// Round 9 (D15): amdgpu later reads DMCUB_CNTL 0x190000, PWAIT_MODE_
	// STATUS set (the firmware idles in pwait). Wait up to 100 ms for it, as
	// information; the inbox works without it.
	bool idle = ready && dcn21_wait_set(DCN21_DMCUB_CNTL,
		DCN21_DMCUB_PWAIT_MODE_STATUS, 100000);
	dcn_marker_clear();
	if (ready) {
		// The inbox ring the VBIOS commands go into (dcn21_dmub_vbios()).
		sDmubInbox = cpu + mailAt;
		sDmubInboxBytes = kRingBytes;
		sDmubWptr = 0;
		sDmubReady = true;
	}
	HEADLOG("dmub_hw_init: %s (cntl 0x%08" B_PRIx32 " scratch0 0x%08" B_PRIx32
		", pwait %s)\n", ready ? "DMUB hardware initialized"
			: "scratch0 timeout",
		dcn21_read(DCN21_DMCUB_CNTL), dcn21_read(DCN21_DMCUB_SCRATCH0),
		idle ? "yes" : "no");
	// Round 14c: the panel (pipe 0) carries a stream from the start; Linux
	// tells the DMCUB at its first commit, R5 as soon as the DMCUB runs.
	dcn21_dmub_notify_stream_mask(0x1, "the panel on pipe 0");
}


// link_set_dpms_on() for a DVI or HDMI signal.
static status_t
dcn21_dpms_on(dcn21_head& head)
{
	const dcn_timing& t = head.timing;
	uint32 dig = head.dig * DCN21_DIG_STRIDE;

	if (!dcn21_step("encoder-setup"))	// round 8
		return B_IO_ERROR;
	// dcn10_link_encoder_setup(DVI or HDMI).
	dcn21_update(DCN21_DIG_BE_CNTL + dig, DCN21_DIG_MODE_MASK,
		(head.hdmiSignal ? DCN21_DIG_MODE_HDMI : DCN21_DIG_MODE_DVI)
			<< DCN21_DIG_MODE_SHIFT);

	// setup_dio_stream_attribute(): enc1_setup_stereo_sync(otg, false), then
	// enc1_stream_encoder_{dvi,hdmi}_set_stream_attribute().
	// enc1_setup_stereo_sync(): REG_UPDATE of the select, then of the gate
	// (the trace: DIG1_DIG_FE_CNTL 0x11, then 0x111).
	dcn21_update(DCN21_DIG_FE_CNTL + dig, DCN21_DIG_STEREOSYNC_SELECT_MASK,
		head.otg << DCN21_DIG_STEREOSYNC_SELECT_SHIFT);
	dcn21_update(DCN21_DIG_FE_CNTL + dig, DCN21_DIG_STEREOSYNC_GATE_EN,
		DCN21_DIG_STEREOSYNC_GATE_EN);
	dcn21_dig_encoder_stream_setup_v1_5 stream;
	memset(&stream, 0, sizeof(stream));
	stream.digid = (uint8)head.dig;
	stream.action = kAtomEncoderCmdStreamSetup;
	stream.digmode = head.hdmiSignal ? kAtomEncoderModeHdmi
		: kAtomEncoderModeDvi;
	stream.lanenum = 4;
	stream.pclk_10khz = t.pixelKHz / 10;
	status_t status = dcn21_run_table(kTableDigEncoderControl, &stream,
		sizeof(stream));
	HEADLOG("digxencodercontrol stream setup: %s\n", strerror(status));
	if (status != B_OK)
		return status;
	dcn21_log_chain(head, "after encoder");
	dcn21_update(DCN21_DIG_FE_CNTL + dig, DCN21_DIG_TMDS_PIXEL_ENCODING
		| DCN21_DIG_TMDS_COLOR_FORMAT_MASK, 0);

	if (!dcn21_step("hdmi-signal"))	// round 8
		return B_IO_ERROR;
	// Real HDMI signalling + AVI infoframe + optional HDMI 2.0 scrambling.
	if (head.hdmiSignal)
		dcn21_program_hdmi_signal(head);

	// enable_link_hdmi(): setup_dio_stream_encoder() connects the back end
	// to this front end (dcn10_link_encoder_connect_dig_be_to_fe); the
	// DCN 2.1 stream encoder has no enable_stream, map_stream_to_link,
	// set_input_mode or enable_fifo.
	dcn21_update(DCN21_DIG_BE_CNTL + dig, DCN21_DIG_FE_SOURCE_SELECT_MASK,
		dcn21_read(DCN21_DIG_BE_CNTL + dig) | ((1u << head.dig)
			<< DCN21_DIG_FE_SOURCE_SELECT_SHIFT));
	head.beConnected = true;
	if (sAccessLost)
		return B_IO_ERROR;

	if (!dcn21_step("transmitter-on"))	// round 8
		return B_IO_ERROR;
	// dcn10_link_encoder_enable_tmds_output(): VBIOS transmitter enable.
	dcn21_dig_transmitter_control_v1_6 tx;
	memset(&tx, 0, sizeof(tx));
	tx.phyid = (uint8)head.dig;
	tx.action = kAtomTransmitterEnable;
	tx.digmode = head.hdmiSignal ? kAtomDigModeV6Hdmi : kAtomDigModeV6Dvi;
	tx.lanenum = 4;
	tx.symclk_10khz = t.pixelKHz / 10;
	tx.hpdsel = (uint8)(head.hpd + 1);
	tx.digfe_sel = 0;	// dig_encoder_sel_to_atom() is 0 after DCE 8
	// Round 9 (D6): the trace's DMUB command has connobj_id 0 for HDMI-A-1
	// (dcn10_link_encoder_enable_tmds_output() leaves connector_obj_id
	// unset); only the eDP commands carry 0x14.
	tx.connobj_id = 0;
	status = dcn21_run_table(kTableTransmitterControl, &tx, sizeof(tx));
	HEADLOG("dig1transmittercontrol enable: %s\n", strerror(status));
	if (status != B_OK)
		return status;
	head.phyOn = true;
	dcn21_log_chain(head, "after transmitter");

	// Round 9 (D14): enable_link_hdmi() -> write_scdc_data() / read_scdc_
	// data() over DDC (the trace does it right after the transmitter).
	if (head.hdmiSignal) {
		if (!dcn21_step("scdc"))
			return B_IO_ERROR;
		status_t dcn21_scdc_write_tmds_config(int32 ddcPad, uint8 value,
			uint8* _status);
		uint8 scramblerStatus = 0;
		status_t scdc = dcn21_scdc_write_tmds_config(head.ddcPad,
			head.timing.pixelKHz > kHdmiScrambleThresholdKHz ? 3 : 0,
			&scramblerStatus);
		HEADLOG("scdc tmds_config: %s (status 0x%02x; no answer is normal"
			" for an HDMI 1.4 sink)\n", strerror(scdc), scramblerStatus);
	}

	// Round 9: the transmitter table leaves DIG_BE_CNTL without a front end
	// (round 8: be 0x10020000 / 0x10030000, FE_SOURCE_SELECT 0, so no pixels
	// reach the PHY). Linux v6.12 link_set_dpms_on() after enable_link():
	// "This second call is needed to reconfigure the DIG as a workaround
	// for the incorrect value being applied from transmitter control" ->
	// link_enc->funcs->setup() (dcn10_link_encoder_setup, DIG_MODE), then
	// dc->hwss.enable_stream() -> dcn20_enable_stream() ->
	// setup_dio_stream_encoder() -> connect_dig_be_to_fe(). The trace ends
	// with DIG1_DIG_BE_CNTL 0x10030000 -> 0x10030200 after the transmitter.
	if (!dcn21_step("dig-reconnect"))
		return B_IO_ERROR;
	uint32 beAfterTx = dcn21_read(DCN21_DIG_BE_CNTL + dig);
	dcn21_update(DCN21_DIG_BE_CNTL + dig, DCN21_DIG_MODE_MASK,
		(head.hdmiSignal ? DCN21_DIG_MODE_HDMI : DCN21_DIG_MODE_DVI)
			<< DCN21_DIG_MODE_SHIFT);
	dcn21_update(DCN21_DIG_BE_CNTL + dig, DCN21_DIG_FE_SOURCE_SELECT_MASK,
		dcn21_read(DCN21_DIG_BE_CNTL + dig) | ((1u << head.dig)
			<< DCN21_DIG_FE_SOURCE_SELECT_SHIFT));
	HEADLOG("dig%" B_PRIu32 " be after transmitter 0x%08" B_PRIx32
		" -> 0x%08" B_PRIx32 " (setup + connect_dig_be_to_fe)\n", head.dig,
		beAfterTx, dcn21_read(DCN21_DIG_BE_CNTL + dig));
	if (sAccessLost)
		return B_IO_ERROR;
	dcn21_log_chain(head, "after reconnect");

	return B_OK;
}


// Round 10: the head of the last start, for dcn21_head_stop().
static dcn21_head sHead;
static bool sHeadOn = false;

void dcn21_head_stop();


status_t
dcn21_head_start_internal(const dcn_connector_state* state,
	const edid1_info* edid, r5_display_output_buffer* buffer);


status_t
dcn21_head_start(const dcn_connector_state* state, const edid1_info* edid,
	r5_display_output_buffer* buffer)
{
	if (sHeadOn)
		dcn21_head_stop();
	return dcn21_head_start_internal(state, edid, buffer);
}


// Round 10: stop the head app_server started (unplug, or a new mode): the
// two HUBPs blank (the plane), then dcn21_head_off() turns the PHY, the
// back end, the OTG, the DPG, the clocks and the PLL off in reverse order.
void
dcn21_head_stop()
{
	atomic_add(&sPlaneEpoch, 1);
	if (!sHeadOn)
		return;
	// Round 14: after the panel guard tripped the core stays lost, and the
	// head is only marked off (each read could take 139 ms).
	sAccessLost = sGuardTripped;
	if (sGuardTripped) {
		sHeadOn = false;
		HEADLOG("head marked off without register access (panel guard)\n");
		return;
	}
	dcn_step("stop");
	dcn21_dmub_notify_stream_mask(0x1, "the HDMI head stops");
	if (sHead.planeOn) {
		for (uint32 p = 0; p < 2; p++) {
			uint32 reg = DCN21_HUBP1_DCHUBP_CNTL_BYTES
				+ p * DCN21_HUBP_PIPE_BYTES;
			uint32 cntl = Read32(OUT, reg);
			if (cntl != 0xffffffff)
				Write32(OUT, reg, cntl | DCN21_HUBP_BLANK_EN);
		}
	}
	dcn21_head_off(sHead);
	sHeadOn = false;
	HEADLOG("head stopped (otg%" B_PRIu32 " dig%" B_PRIu32 ")\n", sHead.otg,
		sHead.dig);
}


status_t
dcn21_head_start_internal(const dcn_connector_state* state,
	const edid1_info* edid, r5_display_output_buffer* buffer)
{
	if (state == NULL || edid == NULL
		|| state->connector >= ATOM_MAX_SUPPORTED_DEVICE)
		return B_BAD_VALUE;
	connector_info* connector = gConnector[state->connector];
	HEADLOG("connector %" B_PRIu32 " start (dcn_hdmi_modeset true)\n",
		state->connector);

	dcn21_head head;
	memset(&head, 0, sizeof(head));
	// Round 9 (D7): HDMI signalling by default on an HDMI connector, as the
	// trace; dcn_hdmi_signal false is the DVI fallback.
	head.hdmiSignal = dcn_setting("dcn_hdmi_signal", true);
	head.hdmiAvi = dcn_setting("dcn_hdmi_avi", head.hdmiSignal);
	head.hdmiLimited = dcn_setting("dcn_hdmi_limited_range", false);
	head.hdmiScramble = dcn_setting("dcn_hdmi_scrambling", false);
	head.realPlane = buffer != NULL || dcn_setting("dcn_hdmi_plane", false);
	head.bootTest = buffer == NULL;
	head.ddcPad = state->ddcPad;
	// Round 14: after the panel guard tripped the core stays lost.
	sAccessLost = sGuardTripped;
	if (sGuardTripped) {
		HEADLOG("not started: the panel guard tripped earlier this boot\n");
		return B_IO_ERROR;
	}

	// Round 9 (D2): the VBIOS tables run only in the DMCUB.
	if (!sDmubReady) {
		HEADLOG("DMUB is not running (cntl 0x%08" B_PRIx32 "): the VBIOS"
			" tables run only there, not started\n",
			dcn21_read(DCN21_DMCUB_CNTL));
		return B_NOT_ALLOWED;
	}
	uint32 maxKHz = head.hdmiSignal ? kHdmi20MaxKHz : kDviSingleLinkKHz;
	if (!dcn_timing_from_edid(edid, maxKHz, &head.timing)) {
		HEADLOG("no EDID timing up to %" B_PRIu32 " kHz, not started\n",
			maxKHz);
		return B_NOT_SUPPORTED;
	}
	int32 transmitter = dcn21_transmitter(connector->encoder);
	if (transmitter < 0 || (uint32)transmitter >= DCN21_DIG_COUNT) {
		HEADLOG("encoder 0x%x enum %" B_PRIu32 " has no DCN 2.1 DIG, not"
			" started\n", (unsigned)connector->encoder.objectID,
			connector->encoder.linkEnumeration);
		return B_NOT_SUPPORTED;
	}
	if (state->hpd < 0) {
		HEADLOG("no HPD pin, not started\n");
		return B_NOT_SUPPORTED;
	}
	head.dig = (uint32)transmitter;
	head.pll = head.dig;
	HEADLOG("connector %" B_PRIu32 " encoder 0x%x enum %" B_PRIu32
		" -> transmitter %" B_PRIu32 ", pll combophy%" B_PRIu32 "\n",
		state->connector, (unsigned)connector->encoder.objectID,
		connector->encoder.linkEnumeration, head.dig, head.pll);
	head.hpd = state->hpd;
	head.encoderObject = (uint8)connector->encoder.objectID;
	head.connectorObject = (uint8)connector->objectID;

	// command_table2.c picks these implementations by revision.
	uint8 frev;
	uint8 crev;
	if (atom_parse_cmd_header(gAtomContext, kTableSetPixelClock, &frev, &crev)
			!= B_OK || crev != 7
		|| atom_parse_cmd_header(gAtomContext, kTableDigEncoderControl, &frev,
			&crev) != B_OK || crev != 5
		|| atom_parse_cmd_header(gAtomContext, kTableTransmitterControl, &frev,
			&crev) != B_OK || crev != 6) {
		HEADLOG("VBIOS tables are not setpixelclock 7, digxencodercontrol 5"
			" and dig1transmittercontrol 6, not started\n");
		return B_NOT_SUPPORTED;
	}

	// The DIG of this connector must be free: no front end routed to it.
	uint32 beCntl = dcn21_read(DCN21_DIG_BE_CNTL + head.dig * DCN21_DIG_STRIDE);
	if ((beCntl & DCN21_DIG_FE_SOURCE_SELECT_MASK) != 0) {
		HEADLOG("dig%" B_PRIu32 " be 0x%08" B_PRIx32 " is in use, not started\n",
			head.dig, beCntl);
		return B_BUSY;
	}

	// The first OTG the firmware left off; the panel's OTG is on.
	bool found = false;
	for (uint32 i = 0; i < DCN21_OTG_COUNT; i++) {
		uint32 control = dcn21_read(DCN21_OTG_CONTROL + i * DCN21_OTG_STRIDE);
		if ((control & (DCN21_OTG_MASTER_EN | DCN21_OTG_CURRENT_MASTER_EN))
				== 0) {
			head.otg = i;
			found = true;
			break;
		}
	}
	if (!found) {
		HEADLOG("no free OTG, not started\n");
		return B_BUSY;
	}

	HEADLOG("connector %" B_PRIu32 " otg%" B_PRIu32 " dig%" B_PRIu32 " phy %"
		B_PRIu32 " pll combophy%" B_PRIu32 " hpd%" B_PRId32 " mode %" B_PRIu32
		"x%" B_PRIu32 " total %" B_PRIu32 "x%" B_PRIu32 " %" B_PRIu32
		" kHz %s\n", state->connector, head.otg, head.dig, head.dig, head.pll,
		head.hpd + 1,
		head.timing.hActive, head.timing.vActive, head.timing.hTotal,
		head.timing.vTotal, head.timing.pixelKHz,
		head.hdmiSignal ? "hdmi" : "dvi");

	// Round 8: the panel's PHY (the DIG whose back end has a front end)
	// and its PLL are never touched.
	for (uint32 i = 0; i < DCN21_DIG_COUNT; i++) {
		uint32 be = dcn21_read(DCN21_DIG_BE_CNTL + i * DCN21_DIG_STRIDE);
		if (be != 0xffffffff && (be & DCN21_DIG_FE_SOURCE_SELECT_MASK) != 0
			&& i == head.pll) {
			HEADLOG("pll combophy%" B_PRIu32 " belongs to the lit dig%" B_PRIu32
				", not started\n", head.pll, i);
			return B_BUSY;
		}
	}

	uint32 opp = head.otg * DCN21_OPP_STRIDE;
	uint32 otg = head.otg * DCN21_OTG_STRIDE;

	// Round 9: what Linux's dc init does for this link and PLL only (never
	// the panel's). D8: dcn10 link encoder hw_init sets TMDS_CTL0 on every
	// DIG (the trace reads DIG1_TMDS_CTL_BITS 0x1, writes 0x1). D9: the
	// clock sources power down at init (DMUB SET_PIXEL_CLOCK pixclk 0 for
	// PLLs 0x14..0x18, encoder mode 0x0f, miscinfo 0x01 FORCE_PROG_PPLL,
	// crtc 0xff, dce110_clock_source_power_down()); here only ours.
	if (!dcn21_step("init"))
		return B_IO_ERROR;
	// Round 13: Linux's first VBIOS SMU messages at init (trace 70.8935,
	// 70.8942), before any link: GetSmuVersion and, as dcn21 has
	// disable_48mhz_pwrdwn false, EnableTmdp48MHzRefclkPwrDown(1). Once.
	static bool sSmuInit = false;
	if (!sSmuInit) {
		sSmuInit = true;
		dcn21_vbios_smu_report("GetSmuVersion", kVbiosSmuGetSmuVersion, 0);
		// Round 13 (scripts/dcn21-diff-linux.py): the query Linux sends
		// next (70.894125; this SMU answers 0xfe, not supported), then
		// the refclk power-down, then display count 1 (71.552253).
		dcn21_vbios_smu_report("IsPeriodicRetrainingDisabled",
			kVbiosSmuIsPeriodicRetrainingDisabled, 1);
		dcn21_vbios_smu_report("EnableTmdp48MHzRefclkPwrDown",
			kVbiosSmuEnableTmdp48MHzRefclkPwrDown, 1);
		dcn21_vbios_smu_report("SetDisplayCount", kVbiosSmuSetDisplayCount, 1);
		// Round 14: the dc-init globals Linux writes and R5 did not
		// (scripts/dcn21-diff-linux.py on stick 69 boot 1; the values of
		// the trace, which Linux's state dump keeps). "dcn_dc_init_globals
		// false" leaves them as the firmware set them.
		if (dcn_setting("dcn_dc_init_globals", true))
			dcn21_dc_init_globals();
		if (!dcn21_panel_guard("the dc-init globals"))
			return B_IO_ERROR;
	}
	dcn21_update(DCN21_TMDS_CTL_BITS + head.dig * DCN21_DIG_STRIDE,
		DCN21_TMDS_CTL0, DCN21_TMDS_CTL0);
	{
		dcn21_set_pixel_clock_v1_7 off;
		memset(&off, 0, sizeof(off));
		off.pll_id = (uint8)(kAtomComboPhyPll0 + head.pll);
		off.encoder_mode = 0x0f;
		off.miscinfo = kPixelClockForceProgPpll;
		off.crtc_id = kAtomCrtcInvalid;
		status_t offStatus = dcn21_run_table(kTableSetPixelClock, &off,
			sizeof(off));
		HEADLOG("pll combophy%" B_PRIu32 " power down first: %s\n", head.pll,
			strerror(offStatus));
		if (offStatus != B_OK)
			return offStatus;
	}
	dcn21_log_chain(head, "init");

	if (!dcn21_step("fmt"))	// round 8
		return B_IO_ERROR;
	// dce110_apply_single_controller_ctx_to_hw(), in its order.
	// disable_stream_gating: DSC only; no DSC on this stream.
	dcn21_program_fmt(opp, head.hdmiSignal);
	status_t status = dcn21_enable_stream_timing(head);
	if (status != B_OK) {
		dcn21_head_off(head);
		return status;
	}
	// dcn20_setup_vupdate_interrupt(): start line from
	// dcn10_get_vupdate_offset_from_vsync().
	int32 asicBlankEnd = (int32)(head.timing.vTotal
		- (head.timing.vActive + head.timing.vFrontPorch));
	int32 vstartup = (int32)(dcn21_read(DCN21_OTG_VSTARTUP_PARAM + otg)
		& DCN21_OTG_VSTARTUP_MASK);
	int32 startLine = asicBlankEnd - vstartup + 1;
	if (startLine < 0)
		startLine = 0;
	dcn21_write(DCN21_OTG_VERTICAL_INTERRUPT2_POSITION + otg,
		(uint32)startLine & DCN21_OTG_FIELD15_MASK);
	// set_drr and set_static_screen_control again, as the caller does.
	dcn21_drr_and_static_screen(head.otg);
	if (!dcn21_step("dig-connect"))	// round 8
		return B_IO_ERROR;
	// enc1_dig_connect_to_otg().
	dcn21_update(DCN21_DIG_FE_CNTL + head.dig * DCN21_DIG_STRIDE,
		DCN21_DIG_SOURCE_SELECT_MASK, head.otg);

	status = dcn21_dpms_on(head);
	if (status != B_OK) {
		dcn21_head_off(head);
		return status;
	}

	if (!dcn21_step("plane"))	// round 8
		return B_IO_ERROR;
	if (head.realPlane) {
		status = dcn21_enable_real_plane(head);
		if (status != B_OK)
			HEADLOG("real plane failed (%s); keeping DPG output\n",
				strerror(status));
	}
	// Round 14: the panel guard tripped in the plane: stop here, without
	// the chain reads and without a buffer for app_server.
	if (sGuardTripped) {
		head.planeOn = false;
		return B_IO_ERROR;
	}

	snooze(100000);
	// Round 9 (D3, D4, D16): every link Linux has running, checked before
	// "head on". The head stays on either way, so the monitor can still be
	// looked at; the line names the first link that does not run.
	const char* broken = dcn21_check_chain(head);
	dcn21_log_chain(head, "head on");
	if (broken != NULL)
		HEADLOG("chain broken: %s\n", broken);
	else {
		HEADLOG("chain ok: pixel clock on, back end has its front end, DIG"
			" enabled with symbol clock, no DIO FIFO error\n");
	}
	uint32 dig = head.dig * DCN21_DIG_STRIDE;
	HEADLOG("head on: otg%" B_PRIu32 " control 0x%08" B_PRIx32 " frame %"
		B_PRIu32 " pixel rate 0x%08" B_PRIx32 " dig%" B_PRIu32 " fe 0x%08"
		B_PRIx32 " be 0x%08" B_PRIx32 " dpg 0x%08" B_PRIx32 "\n", head.otg,
		dcn21_read(DCN21_OTG_CONTROL + otg),
		dcn21_read(DCN21_OTG_STATUS_FRAME_COUNT + otg)
			& DCN21_OTG_FRAME_COUNT_MASK,
		dcn21_read_seg1(DCN21_OTG_PIXEL_RATE_CNTL + head.otg * 4), head.dig,
		dcn21_read(DCN21_DIG_FE_CNTL + dig), dcn21_read(DCN21_DIG_BE_CNTL + dig),
		dcn21_read(DCN21_DPG_CONTROL + opp));
	sHead = head;
	sHeadOn = true;
	if (buffer != NULL) {
		// app_server draws the desktop into the plane.
		if (!head.planeOn || head.planeCpu == NULL)
			return B_ERROR;
		buffer->bits = head.planeCpu;
		buffer->bytesPerRow = head.planePitchBytes;
		buffer->width = head.timing.hActive;
		buffer->height = head.timing.vActive;
		buffer->space = B_RGB32;
	}
	return B_OK;
}
