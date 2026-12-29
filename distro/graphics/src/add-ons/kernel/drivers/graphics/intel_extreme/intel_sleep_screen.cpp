/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * R5's own code. The registers, their order and the times are those of Linux
 * 7.3.11, drivers/gpu/drm/i915/display (MIT, Intel Corporation); the names of
 * Linux's functions stand where their order is followed.
 */


#include "intel_sleep_screen.h"

#include <KernelExport.h>

#include <string.h>

#include "driver.h"


#define SLEEP_LOG(x...) dprintf("intel_extreme: sleep: " x)


static const uint32 kOn = 1u << 31;

// power and clocks
static const uint32 kWellsFirmware = 0x45400;
static const uint32 kWells = 0x45404;
static const uint32 kFuses = 0x42000;
static const uint32 kResetWarning = 0x46408;
static const uint32 kDeepStates = 0x45504;
static const uint32 kBufferPower = 0x45008;
static const uint32 kClock = 0x46000;
static const uint32 kClockSelect = 3u << 26;
static const uint32 kClockOverride = 1u << 19;
static const uint32 kClockDecimal = 0x7ff;
static const uint32 kPll0 = 0x46010;
static const uint32 kPlls = 0x6c058;
static const uint32 kPllClocks = 0x6c05c;
static const uint32 kPllStatus = 0x6c060;
static const uint32 kPllConfig = 0x6c040;
static const uint32 kPllControl[4] = { kPll0, 0x46014, 0x46040, 0x46060 };
static const uint32 kSouthChicken = 0xc2000;
static const uint32 kSouthClockStops = 1u << 7;
static const uint32 kVga = 0x41000;
static const uint32 kCompression = 0x43208;
static const uint32 kSelfRefresh = 0x6f800;
static const uint32 kFirmwareMailbox = 0x138124;

// numbers of the power wells
enum {
	WELL_MISC = 0, WELL_PORT_A_E, WELL_PORT_B, WELL_PORT_C, WELL_PORT_D,
	WELL_1 = 14, WELL_2 = 15
};

// a pipe is 0x1000 further each time
static const uint32 kPipeSource = 0x6001c;
static const uint32 kPipeScanLine = 0x70000;
static const uint32 kPipeMisc = 0x70030;
static const uint32 kPipeBottomColor = 0x70034;
static const uint32 kPlane = 0x70180;
static const uint32 kCursor = 0x70080;
static const uint32 kLineTime = 0x45270;

static const uint32 kTranscoder[4] = { 0x60000, 0x61000, 0x62000, 0x6f000 };
static const uint32 kTranscoderConfig[4]
	= { 0x70008, 0x71008, 0x72008, 0x7f008 };
static const uint32 kTranscoderChicken = 0x420c0;
static const uint32 kTranscoderClock = 0x46140;
static const uint32 kConfigRuns = 1u << 30;

// from the start of a transcoder: the data and link rates, then the timing
static const uint16 kTimingOffsets[15] = { 0x30, 0x34, 0x38, 0x3c, 0x40, 0x44,
	0x48, 0x4c, 0x28, 0x00, 0x04, 0x08, 0x0c, 0x10, 0x14 };
static const uint32 kMultiplier = 0x2c;
static const uint32 kInfoControl = 0x200;
static const uint32 kInfoGeneral = 0x210;
static const uint32 kInfoData = 0x220;
static const uint32 kInfoAll = 1u << 20 | 1u << 16 | 1u << 12 | 1u << 8
	| 1u << 4 | 1u;
static const uint32 kFunction = 0x400;
static const uint32 kAttributes = 0x410;

// The last one written makes the others count.
static const uint16 kScalerOffsets[5] = { 0x80, 0x88, 0x94, 0x70, 0x74 };
// from the control register of a plane: place and size, its share of the
// buffer, and when it asks for more
static const uint16 kPlaneOffsets[19] = { 0x08, 0x0c, 0x10, 0x14, 0x18, 0x20,
	0x24, 0x40, 0x44, 0xc0, 0xc4, 0xc8, 0xcc, 0xd0, 0xd4, 0xd8, 0xdc, 0xe8,
	0xfc };
static const uint32 kPlaneSecondBuffer = 0xf8;
static const uint32 kPlaneSurface = 0x1c;
static const uint16 kCursorOffsets[11] = { 0xc0, 0xc4, 0xc8, 0xcc, 0xd0, 0xd4,
	0xd8, 0xdc, 0xe8, 0xfc, 0x20 };
static const uint16 kColorSpaceOffsets[12] = { 0x10, 0x14, 0x18, 0x1c, 0x20,
	0x24, 0x30, 0x34, 0x38, 0x40, 0x44, 0x48 };
static const uint32 kColorSpaceMode = 0x28;
static const uint32 kPlaneGamma = 1u << 30;
static const uint32 kCursorGamma = 1u << 26;

// ports, 0x100 further each time
static const uint32 kPortBuffer = 0x64000;
static const uint32 kPortIdle = 1u << 7;
static const uint32 kPortLevelShift = 24;
static const uint32 kPortTransport = 0x64040;
static const uint32 kPortTransportStatus = 0x64044;
static const uint32 kPortLevels = 0x64e00;
static const uint32 kPortAux = 0x64010;
static const uint32 kEnhancedFraming = 1u << 18;
static const uint32 kPatternMask = 7u << 8;
enum { SEND_PATTERN_1 = 0, SEND_PATTERN_2 = 1, SEND_IDLE = 2, SEND_NORMAL = 3,
	SEND_PATTERN_3 = 4 };

// the power sequencer of the panel, and its lamp
static const uint32 kPanelStatus = 0xc7200;
static const uint32 kPanelControl = 0xc7204;
static const uint32 kPanelOnDelays = 0xc7208;
static const uint32 kPanelOffDelays = 0xc720c;
static const uint32 kPanelDivisor = 0xc7210;
static const uint32 kPanelPower = 1u << 0;
static const uint32 kPanelReset = 1u << 1;
static const uint32 kPanelLight = 1u << 2;
static const uint32 kPanelForce = 1u << 3;
static const uint32 kLight = 0xc8250;

/*	What the firmware chose for chicken bits, arbitration and the strength of the
	ports. R5 has no list of its own for these: what worked before is right. */
static const uint32 kCommon[6] = { 0x42080, 0x42084, 0x46430, 0x45000, 0x45004,
	0x6c00c };
// The same in the PCH, with the detection of screens; the bits that say "one
// came" are cleared by writing a one, and never written.
static const struct {
	uint32	reg;
	uint32	keep;
} kSouth[6] = {
	{ 0xc2020, ~0u }, { kSouthChicken, ~kSouthClockStops }, { 0xc6204, ~0u },
	{ 0xc4038, ~0u }, { 0xc4030, ~0x03030303u }, { 0xc403c, ~0x00000003u }
};

// registers of a DisplayPort screen
enum {
	SINK_REVISION = 0x000, SINK_LANES = 0x002, SINK_SPREAD = 0x003,
	SINK_DELAY = 0x00e, SINK_RATES = 0x010, SINK_BANDWIDTH = 0x100,
	SINK_PATTERN = 0x102, SINK_DOWNSPREAD = 0x107, SINK_RATE_INDEX = 0x115,
	SINK_STATUS = 0x202, SINK_POWER = 0x600, SINK_PANEL_REVISION = 0x700
};


static void
change(intel_info& info, uint32 reg, uint32 clear, uint32 set)
{
	write32(info, reg, (read32(info, reg) & ~clear) | set);
}


static bool
wait_for(intel_info& info, uint32 reg, uint32 mask, uint32 value,
	bigtime_t timeout)
{
	const bigtime_t end = system_time() + timeout;
	while (true) {
		// the time first: this thread may not have run for a while
		const bool late = system_time() > end;
		if ((read32(info, reg) & mask) == value)
			return true;
		if (late)
			return false;
		snooze(50);
	}
}


// #pragma mark - power and clocks


static inline uint32
well_request(int well)
{
	return 2u << (well * 2);
}


static inline uint32
well_state(int well)
{
	return 1u << (well * 2);
}


static bool
well_is_on(intel_info& info, int well)
{
	return (read32(info, kWells) & well_state(well)) != 0;
}


/*!	hsw_power_well_enable(). The first two spread their power in steps, which
	other bits report.
*/
static bool
well_on(intel_info& info, int well)
{
	bool ok = true;
	if (well == WELL_1)
		ok = wait_for(info, kFuses, 1u << 27, 1u << 27, 5000);
	change(info, kWells, 0, well_request(well));
	ok = wait_for(info, kWells, well_state(well), well_state(well), 5000) && ok;
	if (well == WELL_1)
		ok = wait_for(info, kFuses, 1u << 26, 1u << 26, 5000) && ok;
	else if (well == WELL_2)
		ok = wait_for(info, kFuses, 1u << 25, 1u << 25, 5000) && ok;
	if (!ok) {
		SLEEP_LOG("power well %d did not come on: 0x%08" B_PRIx32 ", fuses 0x%08"
			B_PRIx32 "\n", well, read32(info, kWells), read32(info, kFuses));
	}
	return ok;
}


static void
well_off(intel_info& info, int well)
{
	change(info, kWells, well_request(well), 0);
	snooze(20);
}


/*!	hsw_power_well_sync_hw(): the firmware has a register of its own to ask for
	power. What it asks for becomes R5's wish, or nothing here could turn it off.
*/
static void
take_wells_over(intel_info& info)
{
	const uint32 all = well_request(WELL_MISC) | well_request(WELL_PORT_A_E)
		| well_request(WELL_PORT_B) | well_request(WELL_PORT_C)
		| well_request(WELL_PORT_D) | well_request(WELL_1)
		| well_request(WELL_2);
	const uint32 asked = read32(info, kWellsFirmware) & all;
	if (asked == 0)
		return;
	change(info, kWells, 0, asked);
	change(info, kWellsFirmware, asked, 0);
}


static int
port_well(int port)
{
	return port == 4 ? WELL_PORT_A_E : WELL_PORT_A_E + port;
}


//! The processor's own firmware, which gives the voltage for a clock.
static bool
firmware_call(intel_info& info, uint32 command, uint32 value, uint32* _answer)
{
	const uint32 ready = kOn;
	if (!wait_for(info, kFirmwareMailbox, ready, 0, 1000))
		return false;
	write32(info, kFirmwareMailbox + 4, value);
	write32(info, kFirmwareMailbox + 8, 0);
	write32(info, kFirmwareMailbox, ready | command);
	if (!wait_for(info, kFirmwareMailbox, ready, 0, 1000))
		return false;
	if ((read32(info, kFirmwareMailbox) & 0xff) != 0)
		return false;
	if (_answer != NULL)
		*_answer = read32(info, kFirmwareMailbox + 4);
	return true;
}


//! In kHz, 0 when this is not one of the clocks that these chips have.
static uint32
clock_rate(uint32 clock, uint32 plls)
{
	static const uint32 kRates[2][4] = {
		{ 450000, 540000, 337500, 675000 },
		{ 432000, 540000, 308571, 617143 }
	};
	const uint32 link = plls >> 1 & 7;
	if (link > 5)
		return 0;
	const uint32 rate = kRates[link >= 4][(clock & kClockSelect) >> 26];
	// the same number once more in the register, in halves of a MHz less one
	return (clock & kClockDecimal) == (rate - 1000 + 250) / 500 ? rate : 0;
}


static uint32
clock_voltage(uint32 rate)
{
	return rate > 540000 ? 3 : rate > 450000 ? 2 : rate > 337500 ? 1 : 0;
}


static bool
pll0_off(intel_info& info)
{
	change(info, kPll0, kOn, 0);
	return wait_for(info, kPll0, 1u << 30, 0, 5000);
}


/*!	skl_set_cdclk(). \a clock is the register as it has to be. \a plls has the
	speed of PLL 0 in its first bits; without \a run that PLL stays off, and the
	clock is the 24 MHz of the crystal.
*/
static bool
set_clock(intel_info& info, uint32 clock, uint32 plls, bool run, uint32 voltage)
{
	const bigtime_t end = system_time() + 50000;
	uint32 answer = 0;
	while (!firmware_call(info, 7, 3, &answer) || (answer & 1) == 0) {
		if (system_time() > end) {
			SLEEP_LOG("the processor does not allow another clock\n");
			return false;
		}
		snooze(100);
	}

	bool ok = true;
	if ((read32(info, kPll0) & kOn) != 0)
		ok = pll0_off(info);

	const uint32 frequency = clock & (kClockSelect | kClockDecimal);
	uint32 value = clock & ~(frequency | kClockOverride);
	if (run)
		write32(info, kClock, value | frequency);
	write32(info, kClock, value | frequency | kClockOverride);
	read32(info, kClock);
	if (run) {
		// skl_dpll0_enable()
		change(info, kPlls, 0x3f, (plls & 0x0e) | 1);
		read32(info, kPlls);
		change(info, kPll0, 0, kOn);
		ok = wait_for(info, kPll0, 1u << 30, 1u << 30, 5000) && ok;
	}
	write32(info, kClock, value | kClockOverride);
	write32(info, kClock, value | kClockOverride | frequency);
	write32(info, kClock, value | frequency);
	read32(info, kClock);
	ok = firmware_call(info, 7, voltage, NULL) && ok;
	if (!ok) {
		SLEEP_LOG("the clock did not change: 0x%08" B_PRIx32 ", pll 0 0x%08"
			B_PRIx32 "\n", read32(info, kClock), read32(info, kPll0));
	}
	return ok;
}


/*!	skl_sanitize_cdclk(): the firmware may have set the same clock already. */
static bool
clock_is(intel_info& info, const intel_saved_screens& saved)
{
	return (read32(info, kPll0) & (3u << 30)) == 3u << 30
		&& (read32(info, kPlls) & 0x0f) == (saved.plls & 0x0f)
		&& read32(info, kClock) == saved.clock;
}


static bool
buffer_power(intel_info& info, bool on)
{
	change(info, kBufferPower, kOn, on ? kOn : 0);
	read32(info, kBufferPower);
	const uint32 state = 1u << 30;
	return wait_for(info, kBufferPower, state, on ? state : 0, 1000);
}


// #pragma mark - the panel's power and its lamp


static bigtime_t
panel_delay(uint32 field)
{
	// in 100 us, and a register that nobody set is no reason to go too fast
	return (bigtime_t)(field & 0x1fff) * 100;
}


static bigtime_t
panel_cycle(const intel_saved_screens& saved)
{
	// in 100 ms, one more than it is
	const uint32 field = saved.cannonPoint
		? saved.panelControl >> 4 & 0x1f : saved.panelDivisor & 0x1f;
	return field > 1 ? (field - 1) * 100000ll : 500000;
}


static bool
panel_is_on(intel_info& info)
{
	return (read32(info, kPanelStatus) & kOn) != 0;
}


//! intel_pps_on()
static bool
panel_power_on(intel_info& info, const intel_saved_screens& saved)
{
	if (panel_is_on(info)
		&& (read32(info, kPanelControl) & kPanelPower) != 0)
		return true;

	// it must have been off for a while, and only the driver knows since when
	if (saved.panelOff != 0) {
		const bigtime_t passed = system_time() - saved.panelOff;
		const bigtime_t cycle = panel_cycle(saved);
		if (passed < cycle)
			snooze(cycle - (passed > 0 ? passed : 0));
	}
	bool ok = wait_for(info, kPanelStatus, kOn | 3u << 28 | 1u << 27 | 0xf, 0,
		5000000);
	change(info, kPanelControl, 0, kPanelPower | kPanelReset);
	read32(info, kPanelControl);
	ok = wait_for(info, kPanelStatus, kOn | 3u << 28 | 0xf, kOn | 8, 5000000)
		&& ok;
	if (!ok) {
		SLEEP_LOG("the panel has no power: 0x%08" B_PRIx32 "\n",
			read32(info, kPanelStatus));
	}
	return ok;
}


//! intel_pps_off()
static void
panel_power_off(intel_info& info, intel_saved_screens& saved)
{
	change(info, kPanelControl,
		kPanelPower | kPanelReset | kPanelForce | kPanelLight, 0);
	read32(info, kPanelControl);
	if (!wait_for(info, kPanelStatus, kOn | 3u << 28, 0, 5000000)) {
		SLEEP_LOG("the panel keeps its power: 0x%08" B_PRIx32 "\n",
			read32(info, kPanelStatus));
	}
	saved.panelOff = system_time();
}


static void
light_off(intel_info& info, const intel_saved_screens& saved)
{
	change(info, kPanelControl, kPanelLight, 0);
	read32(info, kPanelControl);
	snooze(panel_delay(saved.panelOffDelays));
	change(info, kLight, kOn, 0);
}


//! cnp_enable_backlight(), lpt_enable_backlight()
static void
light_on(intel_info& info, const intel_saved_screens& saved)
{
	change(info, kLight, kOn, 0);
	if (saved.cannonPoint) {
		write32(info, kLight + 4, saved.light[1]);
		write32(info, kLight + 8, saved.light[2]);
	} else
		write32(info, kLight + 4, saved.light[1] & 0xffff0000);
	write32(info, kLight, saved.light[0] & ~kOn);
	read32(info, kLight);
	write32(info, kLight, saved.light[0]);
	if (!saved.cannonPoint)
		write32(info, kLight + 4, saved.light[1]);
	if ((saved.panelControl & kPanelLight) == 0)
		return;
	snooze(panel_delay(saved.panelOnDelays));
	change(info, kPanelControl, 0, kPanelLight);
	read32(info, kPanelControl);
}


// #pragma mark - talking to a DisplayPort screen


/*!	One message, intel_dp_aux_xfer(). Answers how many bytes came back, or an
	error.
*/
static int
aux_message(intel_info& info, int port, const uint8* send, int sendBytes,
	uint8* receive, int receiveBytes)
{
	const uint32 control = kPortAux + port * 0x100;
	const uint32 done = 1u << 30, late = 1u << 28, garbled = 1u << 25;
	if (!wait_for(info, control, kOn, 0, 3000))
		return -1;

	uint32 status = 0;
	for (int i = 0; i < 5; i++) {
		for (int k = 0; k < sendBytes; k += 4) {
			uint32 word = 0;
			for (int byte = 0; byte < 4 && k + byte < sendBytes; byte++)
				word |= (uint32)send[k + byte] << (24 - byte * 8);
			write32(info, control + 4 + k, word);
		}
		write32(info, control, kOn | done | 1u << 29 | late | 3u << 26 | garbled
			| sendBytes << 20 | (18 - 1) << 5 | (32 - 1));
		wait_for(info, control, kOn, 0, 10000);
		status = read32(info, control);
		write32(info, control, status | done | late | garbled);
		if ((status & late) != 0)
			continue;
		if ((status & garbled) != 0) {
			snooze(400);
			continue;
		}
		if ((status & done) != 0)
			break;
	}
	if ((status & done) == 0 || (status & (late | garbled)) != 0)
		return -1;
	const int bytes = status >> 20 & 0x1f;
	if (bytes == 0 || bytes > 20)
		return -1;
	for (int i = 0; i < bytes && i < receiveBytes; i++)
		receive[i] = read32(info, control + 4 + (i & ~3)) >> (24 - i % 4 * 8);
	return bytes;
}


/*!	Reads or writes up to 16 bytes, drm_dp_dpcd_access(). A screen may ask to
	come back later, and often does when it was asleep.
*/
static bool
sink_access(intel_info& info, int port, bool write, uint32 address, uint8* data,
	int bytes, int tries = 32)
{
	uint8 send[20];
	uint8 receive[20];
	send[0] = (write ? 0x8 : 0x9) << 4 | (address >> 16 & 0xf);
	send[1] = address >> 8;
	send[2] = address;
	send[3] = bytes - 1;
	if (write)
		memcpy(send + 4, data, bytes);
	for (int i = 0; i < tries; i++) {
		if (i > 0)
			snooze(500);
		const int came = aux_message(info, port, send, write ? 4 + bytes : 4,
			receive, sizeof(receive));
		if (came < 1 || (receive[0] >> 4 & 3) != 0)
			continue;
		if (write) {
			// a second byte says that it took less than all
			if (came == 1)
				return true;
		} else if (came == bytes + 1) {
			memcpy(data, receive + 1, bytes);
			return true;
		}
	}
	return false;
}


static bool
sink_read(intel_info& info, int port, uint32 address, uint8* data, int bytes)
{
	return sink_access(info, port, false, address, data, bytes);
}


static bool
sink_write(intel_info& info, int port, uint32 address, const uint8* data,
	int bytes)
{
	return sink_access(info, port, true, address, (uint8*)data, bytes);
}


static bool
sink_write_byte(intel_info& info, int port, uint32 address, uint8 value)
{
	return sink_write(info, port, address, &value, 1);
}


//! In 100 kHz of the link, as DPLL_CTRL1 names it.
static uint32
link_rate(const intel_saved_screens& saved, int pll)
{
	static const uint16 kRates[] = { 54000, 27000, 16200, 32400, 21600, 43200 };
	const uint32 code = saved.plls >> (pll * 6 + 1) & 7;
	return code < B_COUNT_OF(kRates) ? kRates[code] : 0;
}


/*!	What the screen can do, and how to tell it the speed of the link. A panel
	from eDP 1.4 on has a list of speeds, and the place in it is the answer.
*/
static bool
read_sink(intel_info& info, const intel_saved_screens& saved,
	intel_saved_screen& screen)
{
	uint8 facts[16];
	if (!sink_read(info, screen.port, SINK_REVISION, facts, sizeof(facts))
		|| facts[SINK_REVISION] == 0
		|| (facts[SINK_LANES] & 0x1f) < screen.lanes) {
		return false;
	}
	screen.revision = facts[SINK_REVISION];
	screen.trainingDelay = facts[SINK_DELAY] & 0x7f;
	screen.pattern3 = screen.revision >= 0x12
		&& (facts[SINK_LANES] & 0x40) != 0;

	const uint32 rate = link_rate(saved, screen.pll);
	screen.bandwidth = rate / 2700;
	screen.rateIndex = 0;
	uint8 panelRevision = 0;
	uint8 rates[16];
	if (screen.panel && (facts[0x00d] & 1 << 3) != 0
		&& sink_read(info, screen.port, SINK_PANEL_REVISION, &panelRevision, 1)
		&& panelRevision >= 3
		&& sink_read(info, screen.port, SINK_RATES, rates, sizeof(rates))) {
		// in 200 kHz
		for (int i = 0; i < 8; i++) {
			const uint32 number = rates[i * 2] | rates[i * 2 + 1] << 8;
			if (number != 0 && number * 2 == rate) {
				screen.bandwidth = 0;
				screen.rateIndex = i;
				return true;
			}
		}
	}
	return rate % 2700 == 0;
}


// #pragma mark - the training of a link


struct link_status {
	uint8	bytes[6];
};


static uint8
lane_status(const link_status& status, int lane)
{
	return status.bytes[lane / 2] >> (lane % 2 * 4) & 0xf;
}


static bool
clock_is_followed(const link_status& status, int lanes)
{
	for (int lane = 0; lane < lanes; lane++) {
		if ((lane_status(status, lane) & 1) == 0)
			return false;
	}
	return true;
}


static bool
link_works(const link_status& status, int lanes)
{
	if ((status.bytes[2] & 1) == 0)
		return false;
	for (int lane = 0; lane < lanes; lane++) {
		if ((lane_status(status, lane) & 7) != 7)
			return false;
	}
	return true;
}


static void
send_pattern(intel_info& info, int port, uint32 pattern)
{
	change(info, kPortTransport + port * 0x100, kPatternMask, pattern << 8);
}


/*!	The strength that the screen asks for: the highest one of all lanes, as this
	port has one strength for all (intel_dp_get_adjust_train()). In the bits of
	DP_TRAINING_LANE0_SET.
*/
static uint8
asked_strength(const link_status& status, int lanes, uint8 maxVoltage)
{
	uint8 voltage = 0;
	uint8 emphasis = 0;
	for (int lane = 0; lane < lanes; lane++) {
		const uint8 asked = status.bytes[4 + lane / 2] >> (lane % 2 * 4);
		if ((asked & 3) > voltage)
			voltage = asked & 3;
		if ((asked >> 2 & 3) > emphasis)
			emphasis = asked >> 2 & 3;
	}
	if (voltage > 3 - emphasis)
		voltage = 3 - emphasis;
	uint8 strength = voltage | emphasis << 3;
	if (emphasis == 3)
		strength |= 1 << 5;
	if (voltage >= maxVoltage)
		strength = (strength & ~3) | maxVoltage | 1 << 2;
	return strength;
}


static void
set_strength(intel_info& info, int port, uint8 strength)
{
	// index_to_dp_signal_levels[]: which row of DDI_BUF_TRANS it is
	static const uint8 kFirstRow[4] = { 0, 4, 7, 9 };
	const uint32 row = kFirstRow[strength & 3] + (strength >> 3 & 3);
	const uint32 reg = kPortBuffer + port * 0x100;
	change(info, reg, 0xf << kPortLevelShift, row << kPortLevelShift);
	read32(info, reg);
}


static bool
write_strength(intel_info& info, const intel_saved_screen& screen,
	const uint8* pattern, uint8 strength)
{
	uint8 data[5];
	data[0] = pattern != NULL ? *pattern : 0;
	memset(data + 1, strength, 4);
	return pattern != NULL
		? sink_write(info, screen.port, SINK_PATTERN, data, 1 + screen.lanes)
		: sink_write(info, screen.port, SINK_PATTERN + 1, data + 1,
			screen.lanes);
}


/*!	intel_dp_start_link_train() to intel_dp_stop_link_train(), for the speed and
	the lanes that the screen had. The port sends when this returns, also after a
	failure: some screens show a picture all the same.
*/
static bool
train_link(intel_info& info, const intel_saved_screen& screen)
{
	const int port = screen.port;
	const uint32 transport = kPortTransport + port * 0x100;
	const uint32 framing = screen.enhancedFraming ? kEnhancedFraming : 0;

	// intel_ddi_prepare_link_retrain()
	write32(info, transport, kOn | framing | SEND_PATTERN_1 << 8);
	read32(info, transport);
	change(info, kPortBuffer + port * 0x100, 0, kOn);
	read32(info, kPortBuffer + port * 0x100);
	snooze(600);

	const uint8 spread[2] = { 0, 1 };
	sink_write(info, port, SINK_DOWNSPREAD, spread, 2);
	const uint8 lanes = screen.lanes | (screen.enhancedFraming ? 0x80 : 0);
	if (screen.bandwidth != 0) {
		const uint8 link[2] = { screen.bandwidth, lanes };
		sink_write(info, port, SINK_BANDWIDTH, link, 2);
	} else {
		uint8 rates[16];
		sink_read(info, port, SINK_RATES, rates, sizeof(rates));
			// some panels look whether somebody asked
		sink_write_byte(info, port, SINK_BANDWIDTH + 1, lanes);
		sink_write_byte(info, port, SINK_RATE_INDEX, screen.rateIndex);
	}

	// Ports A and E have a tenth row in their table, when somebody filled it.
	const bool tenRows = (port == 0 || port == 4)
		&& (screen.levels[18] | screen.levels[19]) != 0;
	const uint8 maxVoltage = tenRows ? 3 : 2;

	// the clock first
	uint8 strength = 0;
	uint8 pattern = 1 | 0x20;
	set_strength(info, port, strength);
	bool ok = write_strength(info, screen, &pattern, strength);
	link_status status = {};
	bool followed = false;
	uint8 before[2] = { 0, 0 };
	int same = 1;
	const int tries = screen.revision >= 0x14 ? 10 : 80;
	for (int i = 0; ok && i < tries; i++) {
		snooze(screen.revision >= 0x14 || screen.trainingDelay == 0
			? 100 : screen.trainingDelay * 4000);
		ok = sink_read(info, port, SINK_STATUS, status.bytes, 6);
		if (!ok)
			break;
		followed = clock_is_followed(status, screen.lanes);
		if (followed || same == 5 || (strength & 1 << 2) != 0)
			break;
		strength = asked_strength(status, screen.lanes, maxVoltage);
		set_strength(info, port, strength);
		ok = write_strength(info, screen, NULL, strength);
		if (memcmp(before, status.bytes + 4, 2) == 0)
			same++;
		else
			same = 1;
		memcpy(before, status.bytes + 4, 2);
	}

	// then the rest of the signal
	bool trained = false;
	if (ok && followed) {
		send_pattern(info, port, screen.pattern3 ? SEND_PATTERN_3
			: SEND_PATTERN_2);
		pattern = (screen.pattern3 ? 3 : 2) | 0x20;
		ok = write_strength(info, screen, &pattern, strength);
		for (int i = 0; ok && i < 5; i++) {
			snooze(screen.trainingDelay == 0 ? 400
				: screen.trainingDelay * 4000);
			ok = sink_read(info, port, SINK_STATUS, status.bytes, 6);
			if (!ok || !clock_is_followed(status, screen.lanes))
				break;
			trained = link_works(status, screen.lanes);
			if (trained)
				break;
			strength = asked_strength(status, screen.lanes, maxVoltage);
			set_strength(info, port, strength);
			ok = write_strength(info, screen, NULL, strength);
		}
	}

	send_pattern(info, port, SEND_IDLE);
	if (port != 0)
		wait_for(info, kPortTransportStatus + port * 0x100, 1u << 25, 1u << 25,
			2000);
	sink_write_byte(info, port, SINK_PATTERN, 0);
	send_pattern(info, port, SEND_NORMAL);

	if (!trained) {
		SLEEP_LOG("port %c: no link: %s, status %02x %02x %02x %02x %02x %02x, "
			"strength 0x%02x\n", 'A' + port, !ok ? "the screen does not answer"
				: followed ? "the signal is not good" : "no clock",
			status.bytes[0], status.bytes[1], status.bytes[2], status.bytes[3],
			status.bytes[4], status.bytes[5], strength);
	}
	return trained;
}


// #pragma mark - looking


/*!	Fills what the registers of \a transcoder alone say. False: it is off. */
static bool
find_screen(intel_info& info, int transcoder, intel_screen& screen)
{
	const uint32 function = read32(info, kTranscoder[transcoder] + kFunction);
	if ((function & kOn) == 0)
		return false;
	screen.transcoder = transcoder;
	screen.function = function;
	screen.displayPort = (function >> 24 & 7) == 2;
	screen.lanes = (function >> 1 & 7) + 1;
	screen.port = transcoder == 3 ? 0 : function >> 28 & 7;
	screen.pipe = transcoder;
	if (transcoder == 3) {
		const uint32 input = function >> 12 & 7;
		screen.pipe = input == 5 ? 1 : input == 6 ? 2 : 0;
	}
	screen.pll = read32(info, kPllClocks) >> (screen.port * 3 + 1) & 3;
	return true;
}


//! NULL, or what cannot be brought back.
static const char*
what_is_unknown(intel_info& info, const intel_screen& screen)
{
	const uint32 mode = screen.function >> 24 & 7;
	const uint32 plls = read32(info, kPlls) >> (screen.pll * 6);
	if (mode > 2)
		return "several screens on one cable";
	if (screen.port > 4 || (screen.port == 4 && screen.displayPort))
		return "a port that is not known";
	if ((read32(info, kPllClocks) & 1u << (screen.port + 15)) != 0)
		return "a port without a clock";
	if (screen.displayPort) {
		if (screen.lanes != 1 && screen.lanes != 2 && screen.lanes != 4)
			return "a link with another number of lanes";
		if ((plls & 1u << 5) != 0 || (plls >> 1 & 7) > 5)
			return "a link with another speed";
	} else {
		if ((screen.function & 0x11) != 0)
			return "HDMI at more than 340 MHz";
		if (screen.pll == 0 || (plls & 1u << 5) == 0)
			return "HDMI with another clock";
	}

	const uint32 pipe = screen.pipe * 0x1000;
	if ((read32(info, 0x4a480 + screen.pipe * 0x800) & 3) != 0) {
		bool used = (read32(info, kCursor + pipe) & kCursorGamma) != 0;
		for (int i = 0; i < 3; i++) {
			used = used || (read32(info, kPlane + pipe + i * 0x100)
				& kPlaneGamma) != 0;
		}
		if (used)
			return "another kind of color table";
	}
	return NULL;
}


bool
intel_screens_known(intel_info& info, const char** _why)
{
	*_why = NULL;
	const uint32 wells = read32(info, kWells);
	if (wells == 0xffffffff)
		*_why = "the card does not answer";
	else if ((wells & well_state(WELL_1)) == 0)
		*_why = "the screens have no power";
	else if (clock_rate(read32(info, kClock), read32(info, kPlls)) == 0
		|| (read32(info, kPlls) & 1) == 0
		|| (read32(info, kPll0) & kOn) == 0)
		*_why = "another clock for the screens";
	else if ((read32(info, kSelfRefresh) & kOn) != 0)
		*_why = "a panel that refreshes itself";
	if (*_why != NULL)
		return false;

	bool any = false;
	for (int i = 0; i < 4 && *_why == NULL; i++) {
		intel_screen screen;
		if ((i == 3 || (wells & well_state(WELL_2)) != 0)
			&& find_screen(info, i, screen)) {
			any = true;
			*_why = what_is_unknown(info, screen);
		}
	}
	const bool known = *_why == NULL && any;
	if (*_why == NULL && !any)
		*_why = "no screen is on";
	return known;
}


static void
read_plane(intel_info& info, uint32 base, intel_saved_plane& plane)
{
	for (uint32 i = 0; i < B_COUNT_OF(kPlaneOffsets); i++)
		plane.values[i] = read32(info, base + kPlaneOffsets[i]);
	plane.control = read32(info, base);
	plane.surface = read32(info, base + kPlaneSurface);
}


static void
read_screen(intel_info& info, intel_saved_screen& screen)
{
	const uint32 base = kTranscoder[screen.transcoder];
	const uint32 pipe = screen.pipe * 0x1000;
	const uint32 port = screen.port * 0x100;

	screen.config = read32(info, kTranscoderConfig[screen.transcoder]);
	screen.chicken = read32(info, kTranscoderChicken + screen.transcoder * 4);
	screen.multiplier = screen.transcoder < 3
		? read32(info, base + kMultiplier) : 0;
	screen.attributes = read32(info, base + kAttributes);
	for (uint32 i = 0; i < B_COUNT_OF(kTimingOffsets); i++)
		screen.timing[i] = read32(info, base + kTimingOffsets[i]);
	screen.source = read32(info, kPipeSource + pipe);
	screen.pipeMisc = read32(info, kPipeMisc + pipe);
	screen.bottomColor = read32(info, kPipeBottomColor + pipe);
	screen.lineTime = read32(info, kLineTime + screen.pipe * 4);

	memset(screen.scaler, 0, sizeof(screen.scaler));
	for (int id = 0; id < (screen.pipe == 2 ? 1 : 2); id++) {
		const uint32 scaler = 0x68100 + id * 0x100 + screen.pipe * 0x800;
		for (uint32 i = 0; i < B_COUNT_OF(kScalerOffsets); i++)
			screen.scaler[id][i] = read32(info, scaler + kScalerOffsets[i]);
	}

	for (int i = 0; i < 256; i++)
		screen.colors[i] = read32(info, 0x4a000 + screen.pipe * 0x800 + i * 4);
	screen.gammaMode = read32(info, 0x4a480 + screen.pipe * 0x800);
	const uint32 colorSpace = 0x49000 + screen.pipe * 0x100;
	for (uint32 i = 0; i < B_COUNT_OF(kColorSpaceOffsets); i++) {
		screen.colorSpace[i] = read32(info,
			colorSpace + kColorSpaceOffsets[i]);
	}
	screen.colorSpaceMode = read32(info, colorSpace + kColorSpaceMode);

	for (int i = 0; i < 3; i++)
		read_plane(info, kPlane + pipe + i * 0x100, screen.planes[i]);
	const uint32 cursor = kCursor + pipe;
	for (uint32 i = 0; i < B_COUNT_OF(kCursorOffsets); i++)
		screen.cursorValues[i] = read32(info, cursor + kCursorOffsets[i]);
	screen.cursorControl = read32(info, cursor);
	screen.cursorBase = read32(info, cursor + 4);
	screen.cursorPosition = read32(info, cursor + 8);

	screen.buffer = read32(info, kPortBuffer + port);
	for (int i = 0; i < 20; i++) {
		screen.levels[i] = read32(info,
			kPortLevels + screen.port * 0x60 + i * 4);
	}
	screen.enhancedFraming = screen.displayPort
		&& (read32(info, kPortTransport + port) & kEnhancedFraming) != 0;
	screen.infoControl = 0;
	if (!screen.displayPort) {
		screen.infoControl = read32(info, base + kInfoControl);
		screen.infoGeneral = read32(info, base + kInfoGeneral);
		for (int i = 0; i < 4; i++) {
			for (int k = 0; k < 8; k++) {
				screen.infoData[i][k] = read32(info,
					base + kInfoData + i * 0x40 + k * 4);
			}
		}
	}
	screen.answers = true;
}


status_t
intel_screens_read(intel_info& info, intel_saved_screens& saved,
	const char** _why)
{
	const bigtime_t panelOff = saved.panelOff;
	memset(&saved, 0, sizeof(saved));
	saved.panelOff = panelOff;
	if (!intel_screens_known(info, _why))
		return B_NOT_SUPPORTED;

	saved.cannonPoint = info.pch_info == INTEL_PCH_CNP;
	take_wells_over(info);
	const uint32 wells = read32(info, kWells);
	saved.wells = wells;
	saved.clock = read32(info, kClock);
	saved.plls = read32(info, kPlls);
	saved.pllClocks = read32(info, kPllClocks);
	for (int i = 0; i < 3; i++) {
		for (int k = 0; k < 2; k++)
			saved.pllConfig[i][k] = read32(info, kPllConfig + i * 8 + k * 4);
	}
	for (uint32 i = 0; i < B_COUNT_OF(kCommon); i++)
		saved.common[i] = read32(info, kCommon[i]);
	for (uint32 i = 0; i < B_COUNT_OF(kSouth); i++)
		saved.south[i] = read32(info, kSouth[i].reg) & kSouth[i].keep;
	saved.vga = read32(info, kVga);
	saved.panelControl = read32(info, kPanelControl);
	saved.panelPower = panel_is_on(info);
	saved.panelOnDelays = read32(info, kPanelOnDelays);
	saved.panelOffDelays = read32(info, kPanelOffDelays);
	saved.panelDivisor = saved.cannonPoint ? 0 : read32(info, kPanelDivisor);
	for (int i = 0; i < 3; i++) {
		saved.light[i] = i < 2 || saved.cannonPoint
			? read32(info, kLight + i * 4) : 0;
	}

	bool answers = false;
	for (int i = 0; i < 4; i++) {
		intel_saved_screen& screen = saved.screens[saved.count];
		if ((i < 3 && (wells & well_state(WELL_2)) == 0)
			|| !find_screen(info, i, screen))
			continue;
		read_screen(info, screen);
		// Only port A has the sequencer. Somebody set its times, or there is no
		// panel behind it.
		screen.panel = screen.port == 0 && screen.displayPort
			&& (saved.panelPower || saved.panelOnDelays != 0);
		if (screen.displayPort) {
			// The person may have let the panel go dark first.
			if (screen.panel && !saved.panelPower) {
				panel_power_on(info, saved);
				sink_write_byte(info, screen.port, SINK_POWER, 1);
			}
			screen.answers = read_sink(info, saved, screen);
			if (!screen.answers) {
				SLEEP_LOG("the screen on port %c does not answer\n",
					'A' + screen.port);
				if (screen.panel) {
					*_why = "the panel does not answer";
					if (!saved.panelPower)
						panel_power_off(info, saved);
					return B_DEV_NOT_READY;
				}
			}
		}
		answers = answers || screen.answers;
		saved.count++;
	}
	if (!answers) {
		*_why = "no screen answers";
		return B_DEV_NOT_READY;
	}
	return B_OK;
}


// #pragma mark - off


//! hsw_crtc_disable(), intel_ddi_post_disable()
static void
screen_off(intel_info& info, intel_saved_screens& saved,
	const intel_screen& screen)
{
	const uint32 base = kTranscoder[screen.transcoder];
	const uint32 config = kTranscoderConfig[screen.transcoder];
	const uint32 pipe = screen.pipe * 0x1000;
	const uint32 buffer = kPortBuffer + screen.port * 0x100;

	if (screen.panel)
		light_off(info, saved);

	for (int i = 2; i >= 0; i--) {
		write32(info, kPlane + pipe + i * 0x100, 0);
		write32(info, kPlane + pipe + i * 0x100 + kPlaneSurface, 0);
	}
	write32(info, kCursor + pipe, 0);
	write32(info, kCursor + pipe + 4, 0);

	change(info, config, kOn, 0);
	if (!wait_for(info, config, kConfigRuns, 0, 100000)) {
		SLEEP_LOG("the pipe of port %c does not stop: 0x%08" B_PRIx32 "\n",
			'A' + screen.port, read32(info, config));
	}
	change(info, base + kFunction,
		kOn | 7u << 28 | 7u << 24 | 3u << 18 | 1u << 15, 0);
	for (int id = 0; id < (screen.pipe == 2 ? 1 : 2); id++) {
		const uint32 scaler = 0x68100 + id * 0x100 + screen.pipe * 0x800;
		write32(info, scaler + 0x80, 0);
		write32(info, scaler + 0x70, 0);
		write32(info, scaler + 0x74, 0);
	}

	if (screen.displayPort) {
		if (screen.answers)
			sink_write_byte(info, screen.port, SINK_POWER, 2);
	} else
		change(info, base + kInfoControl, kInfoAll, 0);
	if (screen.transcoder < 3)
		write32(info, kTranscoderClock + screen.transcoder * 4, 0);
	change(info, buffer, kOn, 0);
	if (screen.displayPort)
		change(info, kPortTransport + screen.port * 0x100, kOn, 0);
	if (!wait_for(info, buffer, kPortIdle, kPortIdle, 10000))
		SLEEP_LOG("port %c does not stop\n", 'A' + screen.port);
	if (screen.panel)
		panel_power_off(info, saved);
	change(info, kPllClocks, 0, 1u << (screen.port + 15));
}


void
intel_screens_off(intel_info& info, intel_saved_screens& saved)
{
	for (uint32 i = 0; i < saved.count; i++)
		screen_off(info, saved, saved.screens[i]);
	// Two screens can share a clock, and ports A and E their power.
	for (int well = WELL_PORT_A_E; well <= WELL_PORT_D; well++) {
		if (well_is_on(info, well))
			well_off(info, well);
	}
	for (uint32 i = 0; i < saved.count; i++) {
		if (saved.screens[i].pll != 0)
			change(info, kPllControl[saved.screens[i].pll], kOn, 0);
	}
	change(info, kCompression, kOn, 0);
}


//! skl_display_core_uninit(), intel_display_power_suspend_late()
void
intel_screens_power_off(intel_info& info, intel_saved_screens& saved)
{
	if (well_is_on(info, WELL_2))
		well_off(info, WELL_2);
	write32(info, kDeepStates, 0);
	if (!buffer_power(info, false))
		SLEEP_LOG("the buffer of the screens keeps its power\n");
	// 24 MHz: the crystal itself, with the slowest of the four beside it
	set_clock(info, (saved.clock & ~(kClockSelect | kClockDecimal)) | 2u << 26
		| (24000 - 1000) / 500, saved.plls, false, 0);
	// Linux leaves the well "misc" on, as Intel asks.
	well_off(info, WELL_1);
	if (saved.cannonPoint)
		change(info, kSouthChicken, 0, kSouthClockStops);
}


// #pragma mark - on


status_t
intel_screens_power_on(intel_info& info, intel_saved_screens& saved)
{
	if (saved.cannonPoint)
		change(info, kSouthChicken, kSouthClockStops, 0);
	take_wells_over(info);

	// What the firmware shows on its own comes from other memory, and its clocks
	// may be other ones.
	if (well_is_on(info, WELL_1)) {
		const bool second = well_is_on(info, WELL_2);
		for (int i = 0; i < 4; i++) {
			intel_screen screen = {};
			if ((i < 3 && !second) || !find_screen(info, i, screen))
				continue;
			SLEEP_LOG("the firmware turned port %c on\n", 'A' + screen.port);
			screen.panel = screen.port == 0 && panel_is_on(info);
			screen_off(info, saved, screen);
			if (screen.pll != 0)
				change(info, kPllControl[screen.pll], kOn, 0);
		}
	}

	// skl_display_core_init()
	write32(info, kDeepStates, 0);
	change(info, kResetWarning, 0, 1u << 4);
	bool ok = well_on(info, WELL_1);
	ok = well_on(info, WELL_MISC) && ok;
	if (!clock_is(info, saved)) {
		ok = set_clock(info, saved.clock, saved.plls, true,
			clock_voltage(clock_rate(saved.clock, saved.plls))) && ok;
	}
	if (!buffer_power(info, true)) {
		SLEEP_LOG("the buffer of the screens has no power\n");
		ok = false;
	}
	if ((saved.wells & well_request(WELL_2)) != 0) {
		ok = well_on(info, WELL_2) && ok;
		write32(info, kVga, saved.vga | kOn);
	}

	for (uint32 i = 0; i < B_COUNT_OF(kCommon); i++)
		write32(info, kCommon[i], saved.common[i]);
	for (uint32 i = 0; i < B_COUNT_OF(kSouth); i++)
		write32(info, kSouth[i].reg, saved.south[i]);
	uint32 clocks = saved.pllClocks;
	for (uint32 i = 0; i < saved.count; i++)
		clocks |= 1u << (saved.screens[i].port + 15);
	write32(info, kPllClocks, clocks);
	// the power itself comes with the screen
	write32(info, kPanelOnDelays, saved.panelOnDelays);
	write32(info, kPanelOffDelays, saved.panelOffDelays);
	if (!saved.cannonPoint)
		write32(info, kPanelDivisor, saved.panelDivisor);
	write32(info, kPanelControl, saved.panelControl
		& ~(kPanelPower | kPanelReset | kPanelForce | kPanelLight));
	return ok ? B_OK : B_ERROR;
}


//! skl_ddi_pll_enable()
static bool
pll_on(intel_info& info, const intel_saved_screens& saved, int pll)
{
	if (pll == 0 || (read32(info, kPllControl[pll]) & kOn) != 0)
		return true;
	const uint32 mine = 0x3fu << (pll * 6);
	change(info, kPlls, mine, saved.plls & mine);
	read32(info, kPlls);
	for (int k = 0; k < 2; k++) {
		write32(info, kPllConfig + (pll - 1) * 8 + k * 4,
			saved.pllConfig[pll - 1][k]);
	}
	read32(info, kPllConfig + (pll - 1) * 8);
	read32(info, kPllConfig + (pll - 1) * 8 + 4);
	change(info, kPllControl[pll], 0, kOn);
	if (wait_for(info, kPllStatus, 1u << (pll * 8), 1u << (pll * 8), 5000))
		return true;
	SLEEP_LOG("pll %d does not run: 0x%08" B_PRIx32 "\n", pll,
		read32(info, kPllStatus));
	return false;
}


static void
write_pipe(intel_info& info, const intel_saved_screen& screen)
{
	const uint32 base = kTranscoder[screen.transcoder];
	const uint32 pipe = screen.pipe * 0x1000;

	write32(info, kPipeSource + pipe, screen.source);
	write32(info, kPipeMisc + pipe, screen.pipeMisc);
	for (uint32 i = 0; i < B_COUNT_OF(kTimingOffsets); i++)
		write32(info, base + kTimingOffsets[i], screen.timing[i]);
	if (screen.transcoder < 3)
		write32(info, base + kMultiplier, screen.multiplier);
	write32(info, kTranscoderChicken + screen.transcoder * 4, screen.chicken);
	write32(info, kTranscoderConfig[screen.transcoder],
		screen.config & ~(kOn | kConfigRuns));

	for (int id = 0; id < (screen.pipe == 2 ? 1 : 2); id++) {
		if ((screen.scaler[id][0] & kOn) == 0)
			continue;
		const uint32 scaler = 0x68100 + id * 0x100 + screen.pipe * 0x800;
		for (uint32 i = 0; i < B_COUNT_OF(kScalerOffsets); i++)
			write32(info, scaler + kScalerOffsets[i], screen.scaler[id][i]);
	}

	write32(info, kPipeBottomColor + pipe, screen.bottomColor);
	const uint32 colorSpace = 0x49000 + screen.pipe * 0x100;
	for (uint32 i = 0; i < B_COUNT_OF(kColorSpaceOffsets); i++) {
		write32(info, colorSpace + kColorSpaceOffsets[i],
			screen.colorSpace[i]);
	}
	write32(info, colorSpace + kColorSpaceMode, screen.colorSpaceMode);
	write32(info, 0x4a480 + screen.pipe * 0x800, screen.gammaMode);
	for (int i = 0; i < 256; i++)
		write32(info, 0x4a000 + screen.pipe * 0x800 + i * 4, screen.colors[i]);
	write32(info, kLineTime + screen.pipe * 4, screen.lineTime);
}


static void
write_planes(intel_info& info, const intel_saved_screen& screen)
{
	const uint32 pipe = screen.pipe * 0x1000;
	for (int i = 0; i < 3; i++) {
		const uint32 plane = kPlane + pipe + i * 0x100;
		const intel_saved_plane& saved = screen.planes[i];
		write32(info, plane + kPlaneSecondBuffer, 0);
		for (uint32 k = 0; k < B_COUNT_OF(kPlaneOffsets); k++)
			write32(info, plane + kPlaneOffsets[k], saved.values[k]);
		write32(info, plane, saved.control);
		write32(info, plane + kPlaneSurface, saved.surface);
	}
	const uint32 cursor = kCursor + pipe;
	for (uint32 i = 0; i < B_COUNT_OF(kCursorOffsets); i++)
		write32(info, cursor + kCursorOffsets[i], screen.cursorValues[i]);
	write32(info, cursor, screen.cursorControl);
	write32(info, cursor + 8, screen.cursorPosition);
	write32(info, cursor + 4, screen.cursorBase);
}


/*!	Workaround 1143: before HDMI starts, the port sends a training signal for a
	moment. The bits of a port are in the register of a transcoder.
*/
static void
hdmi_first_signal(intel_info& info, int port)
{
	// gen9_chicken_trans_reg_by_port()
	static const uint8 kRegister[5] = { 3, 0, 1, 2, 0 };
	const uint32 reg = kTranscoderChicken + kRegister[port] * 4;
	const uint32 bits = port == 4 ? 3u << 16 : 3u << 18;
	change(info, reg, 0, bits);
	read32(info, reg);
	snooze(1);
	change(info, reg, bits, 0);
}


//! hsw_crtc_enable(). False: a part said that it does not work.
static bool
screen_on(intel_info& info, const intel_saved_screens& saved,
	const intel_saved_screen& screen)
{
	const uint32 base = kTranscoder[screen.transcoder];
	const uint32 buffer = kPortBuffer + screen.port * 0x100;
	const uint32 transport = kPortTransport + screen.port * 0x100;
	const uint32 clocks = 7u << (screen.port * 3);

	// what a failed try left behind
	change(info, buffer, kOn, 0);
	change(info, transport, kOn, 0);

	bool ok = pll_on(info, saved, screen.pll);
	if (screen.panel)
		ok = panel_power_on(info, saved) && ok;
	change(info, kPllClocks, 1u << (screen.port + 15) | clocks,
		(uint32)screen.pll << (screen.port * 3 + 1) | 1u << (screen.port * 3));
	ok = well_on(info, port_well(screen.port)) && ok;

	for (int i = 0; i < 20; i++)
		write32(info, kPortLevels + screen.port * 0x60 + i * 4, screen.levels[i]);
	write32(info, buffer, screen.buffer & ~(kOn | kPortIdle));
	if (screen.displayPort) {
		bool awake = false;
		for (int i = 0; i < 3 && !awake; i++) {
			if (i > 0)
				snooze(1000);
			awake = sink_write_byte(info, screen.port, SINK_POWER, 1);
		}
		ok = train_link(info, screen) && ok;
	}
	if (screen.transcoder < 3) {
		write32(info, kTranscoderClock + screen.transcoder * 4,
			(uint32)(screen.port + 1) << 29);
	}

	write_pipe(info, screen);
	if (screen.displayPort)
		write32(info, base + kAttributes, screen.attributes);
	else {
		// hsw_set_infoframes()
		write32(info, base + kInfoGeneral, screen.infoGeneral);
		write32(info, base + kInfoControl, screen.infoControl & ~kInfoAll);
		for (int i = 0; i < 4; i++) {
			for (int k = 0; k < 8; k++) {
				write32(info, base + kInfoData + i * 0x40 + k * 4,
					screen.infoData[i][k]);
			}
		}
		write32(info, base + kInfoControl, screen.infoControl);
	}
	write32(info, base + kFunction, screen.function);
	if ((screen.config & kOn) != 0) {
		write32(info, kTranscoderConfig[screen.transcoder],
			screen.config & ~kConfigRuns);
		read32(info, kTranscoderConfig[screen.transcoder]);
	}
	if (screen.panel && saved.panelPower)
		light_on(info, saved);
	if (!screen.displayPort) {
		hdmi_first_signal(info, screen.port);
		write32(info, buffer, (screen.buffer & ~kPortIdle) | kOn);
		read32(info, buffer);
		snooze(600);
	}
	write_planes(info, screen);
	return ok;
}


//! Looks at the result, as nobody can say that the screen is dark.
static bool
screen_works(intel_info& info, const intel_saved_screen& screen)
{
	const uint32 config = kTranscoderConfig[screen.transcoder];
	const uint32 line = kPipeScanLine + screen.pipe * 0x1000;
	const char* why = NULL;
	if ((read32(info, kPortBuffer + screen.port * 0x100) & (kOn | kPortIdle))
			!= kOn)
		why = "the port is idle";
	else if ((screen.config & kOn) != 0) {
		if (!wait_for(info, config, kConfigRuns, kConfigRuns, 100000))
			why = "the pipe does not run";
		else {
			const uint32 first = read32(info, line) & 0x1fff;
			const bigtime_t end = system_time() + 100000;
			while ((read32(info, line) & 0x1fff) == first) {
				if (system_time() > end) {
					why = "the pipe stands still";
					break;
				}
				snooze(100);
			}
		}
	}
	link_status status;
	if (why == NULL && screen.displayPort) {
		if (!sink_read(info, screen.port, SINK_STATUS, status.bytes, 6)
			|| !link_works(status, screen.lanes))
			why = "the link is lost";
	}
	if (why != NULL) {
		SLEEP_LOG("port %c has no picture: %s (pipe 0x%08" B_PRIx32 ", port 0x%08"
			B_PRIx32 ")\n", 'A' + screen.port, why, read32(info, config),
			read32(info, kPortBuffer + screen.port * 0x100));
	}
	return why == NULL;
}


/*!	A screen that was pulled out or turned off while the computer slept is no
	fault. HDMI does not say.
*/
static bool
screen_is_there(intel_info& info, const intel_saved_screen& screen)
{
	uint8 revision;
	return screen.panel || !screen.displayPort
		|| (screen.answers
			&& sink_read(info, screen.port, SINK_REVISION, &revision, 1));
}


status_t
intel_screens_on(intel_info& info, intel_saved_screens& saved)
{
	bool works[4] = {};
	uint32 there = 0;
	uint32 good = 0;
	for (uint32 i = 0; i < saved.count; i++) {
		const intel_saved_screen& screen = saved.screens[i];
		for (int round = 0; round < 3 && !works[i]; round++) {
			if (round > 0) {
				if (!screen_is_there(info, screen))
					break;
				SLEEP_LOG("port %c once more\n", 'A' + screen.port);
				screen_off(info, saved, screen);
				snooze(300000);
			}
			const bigtime_t start = system_time();
			screen_on(info, saved, screen);
			works[i] = screen_works(info, screen);
			SLEEP_LOG("port %c is on after %" B_PRId64 " ms%s\n",
				'A' + screen.port, (system_time() - start) / 1000,
				works[i] ? "" : ", without a picture");
		}
		// the person had let it go dark
		if (screen.panel && !saved.panelPower)
			panel_power_off(info, saved);
		if (works[i])
			good++;
		if (works[i] || screen_is_there(info, screen))
			there++;
	}
	// ports without a picture, as they were
	for (int well = WELL_PORT_A_E; well <= WELL_PORT_D; well++) {
		if ((saved.wells & well_request(well)) != 0 && !well_is_on(info, well))
			well_on(info, well);
	}
	return there > 0 && good == 0 ? B_ERROR : B_OK;
}
