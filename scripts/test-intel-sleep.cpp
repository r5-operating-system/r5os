/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * intel_extreme around sleep: the real driver sources on a model of one card
 * (scripts/intel-host/driver_model.h) with made-up screens: the panel, one on
 * DisplayPort and one on HDMI.
 *
 * The model has the rules that Linux 7.3's i915 keeps to: which register needs
 * which power, that a clock runs before what uses it and stops after it, how a
 * link is trained, how long a panel rests. A step against a rule is a fault.
 * Proven here: that the driver keeps to these rules, that after a loss of all
 * power every register has the value it had, and what it does when a part
 * fails. Not proven: that these are all the rules of a real card.
 */
#include "driver_model.h"

#include <sys/wait.h>

#include "../distro/graphics/src/add-ons/kernel/drivers/graphics/intel_extreme/power.cpp"
#undef TRACE
#undef ERROR
#undef CALLED
#include "../distro/graphics/src/add-ons/kernel/drivers/graphics/intel_extreme/intel_extreme.cpp"
#undef TRACE
#undef ERROR
#undef CALLED
#include "../distro/graphics/src/add-ons/kernel/drivers/graphics/intel_extreme/driver.cpp"
#undef TRACE
#undef ERROR
#undef CALLED
#include "../distro/graphics/src/add-ons/kernel/drivers/graphics/intel_extreme/device.cpp"
#include "../distro/graphics/src/add-ons/kernel/drivers/graphics/intel_extreme/intel_share.cpp"
#include "../distro/graphics/src/add-ons/kernel/drivers/graphics/intel_extreme/intel_sleep_screen.cpp"
#undef SLEEP_LOG
#include "../distro/graphics/src/add-ons/kernel/drivers/graphics/intel_extreme/intel_sleep.cpp"


static int sFailures = 0;
static const char* sCase = "";

#define CHECK(x) \
	do { \
		if (!(x)) { \
			printf("FAIL %s: line %d: %s\n", sCase, __LINE__, #x); \
			sFailures++; \
		} \
	} while (0)

static intel_share_module_info* sShare = (intel_share_module_info*)modules[0];


// #pragma mark - the made-up screens


struct sink {
	bool	plugged;
	uint8	dpcd[0x800];
	uint8	wants;			/* the strength at which it understands the port */
	bool	clock, good;	/* what it says about the link */
	int		deaf;			/* so many messages get no answer */
	bool	never;			/* it never understands */
};

static sink sSinks[5];
static bigtime_t sPanelOff = 0;
static uint32 sPanelCycle = 0;		/* in us */
static bool sPllBroken = false;
static bool sClockBroken = false;
static bool sPipeStands = false;
static int sTrainings = 0;
static bool sInside = false;		/* the model itself looks */
static bool sPowerLost = false;		/* the driver has not been told yet */

static uint32& reg(uint32 offset) { return gModel.registers[offset]; }


static void
against(const char* rule, uint32 offset)
{
	printf("FAIL %s: %s (0x%x)\n", sCase, rule, offset);
	sFailures++;
}


static bool well(int index) { return (reg(0x45404) >> (index * 2) & 1) != 0; }
static int port_power(int port) { return port == 4 ? 1 : port + 1; }


static bool
needs_second_well(uint32 at)
{
	return (at >= 0x60000 && at < 0x63000 && at != 0x6001c)
		|| (at >= 0x64100 && at < 0x64500) || (at >= 0x64e60 && at < 0x65000)
		|| (at >= 0x71000 && at < 0x73000) || (at >= 0x68900 && at < 0x69200)
		|| (at >= 0x4a800 && at < 0x4b800) || (at >= 0x49100 && at < 0x49300)
		|| at == 0x41000;
}


static bool
needs_first_well(uint32 at)
{
	switch (at) {
		case 0x42000: case 0x45400: case 0x45404: case 0x45504: case 0x46408:
			return false;
	}
	/* the interrupts are the model's own */
	return at >= 0x40000 && at < 0x80000 && (at < 0x44200 || at >= 0x44500);
}


/* the PLL that a port has, or -1 */
static int
port_pll(int port)
{
	const uint32 clocks = reg(0x6c05c);
	if ((clocks >> (port + 15) & 1) != 0 || (clocks >> (port * 3) & 1) == 0)
		return -1;
	return clocks >> (port * 3 + 1) & 3;
}


static uint32
pll_control(int pll)
{
	static const uint32 kControl[] = { 0x46010, 0x46014, 0x46040, 0x46060 };
	return kControl[pll];
}


static bool
port_has_clock(int port)
{
	const int pll = port_pll(port);
	return pll >= 0 && (reg(pll_control(pll)) >> 30) == 3
		&& (reg(0x6c058) >> (pll * 6) & 1) != 0;
}


static int
port_of(int transcoder)
{
	return transcoder == 3 ? 0
		: reg(0x60400 + transcoder * 0x1000) >> 28 & 7;
}


static int
pipe_of(int transcoder)
{
	if (transcoder < 3)
		return transcoder;
	const uint32 input = reg(0x6f400) >> 12 & 7;
	return input == 5 ? 1 : input == 6 ? 2 : 0;
}


static uint32
config_of(int transcoder)
{
	return transcoder == 3 ? 0x7f008 : 0x70008 + transcoder * 0x1000;
}


static uint32
function_of(int transcoder)
{
	return transcoder == 3 ? 0x6f400 : 0x60400 + transcoder * 0x1000;
}


static bool
pipe_runs(int pipe)
{
	for (int i = 0; i < 4; i++) {
		if (pipe_of(i) == pipe && (reg(config_of(i)) >> 30 & 1) != 0)
			return true;
	}
	return false;
}


static void
look_at_link(int port)
{
	sink& other = sSinks[port];
	const uint32 buffer = reg(0x64000 + port * 0x100);
	const uint32 transport = reg(0x64040 + port * 0x100);
	if ((buffer & 1u << 31) == 0 || (transport & 1u << 31) == 0
		|| !port_has_clock(port) || (other.dpcd[0x600] & 3) != 1) {
		other.clock = other.good = false;
		return;
	}
	const uint32 sends = transport >> 8 & 7;
	const uint32 hears = other.dpcd[0x102] & 3;
	static const uint8 kRows[4] = { 0, 4, 7, 9 };
	const uint8 strength = other.dpcd[0x103];
	const uint32 row = kRows[strength & 3] + (strength >> 3 & 3);
	const int lanes = other.dpcd[0x101] & 0x1f;
	const bool same = (strength & 0x1b) == other.wants
		&& (buffer >> 24 & 0xf) == row && !other.never
		&& lanes == (int)(buffer >> 1 & 7) + 1
		&& ((other.dpcd[0x101] & 0x80) != 0) == ((transport & 1 << 18) != 0);
	static const uint8 kSpeeds[] = { 20, 10, 6, 12, 8, 16 };
	const uint32 speed = kSpeeds[reg(0x6c058) >> (port_pll(port) * 6 + 1) & 7];
	const bool agreed = other.dpcd[0x100] != 0
		? other.dpcd[0x100] == speed
		: (other.dpcd[0x10 + other.dpcd[0x115] * 2]
			| other.dpcd[0x11 + other.dpcd[0x115] * 2] << 8) == (int)speed * 1350;
	if (sends == 0 && hears == 1)
		other.clock = same && agreed;
	if ((sends == 1 && hears == 2) || (sends == 4 && hears == 3))
		other.good = other.clock && same && agreed;
	if (hears == 0 && sends != 2 && sends != 3)
		other.clock = other.good = false;
}


static uint8
sink_byte(sink& other, uint32 address)
{
	const int lanes = other.dpcd[0x101] & 0x1f;
	const uint8 lane = (other.clock ? 1 : 0) | (other.good ? 6 : 0);
	switch (address) {
		case 0x202:
			return lane | (lanes > 1 ? lane << 4 : 0);
		case 0x203:
			return lanes > 2 ? lane | lane << 4 : 0;
		case 0x204:
			return other.good ? 1 : 0;
		case 0x206: case 0x207:
		{
			const uint8 asks = (other.wants & 3) | (other.wants >> 3 & 3) << 2;
			return asks | asks << 4;
		}
	}
	return address < sizeof(other.dpcd) ? other.dpcd[address] : 0;
}


static void
message(int port, uint32 control)
{
	const uint32 at = 0x64010 + port * 0x100;
	sink& other = sSinks[port];
	const bool power = port != 0 || (reg(0xc7200) >> 31) != 0
		|| (reg(0xc7204) & 8) != 0;
	const int bytes = control >> 20 & 0x1f;
	uint8 data[20];
	for (int i = 0; i < 20; i++)
		data[i] = reg(at + 4 + (i & ~3)) >> (24 - i % 4 * 8);
	reg(at) = control & ~(1u << 31 | 1u << 30 | 1u << 28 | 1u << 25);
	if (!other.plugged || !power) {
		reg(at) |= 1u << 30 | 1u << 28;
		return;
	}
	uint8 answer[20] = {};
	int length = 1;
	if (other.deaf > 0) {
		other.deaf--;
		answer[0] = 2 << 4;		/* later */
	} else {
		const uint32 address = (data[0] & 0xf) << 16 | data[1] << 8 | data[2];
		const int count = data[3] + 1;
		if (data[0] >> 4 == 8) {
			if (bytes != count + 4)
				against("a message of a wrong length", at);
			for (int i = 0; i < count; i++)
				other.dpcd[(address + i) % sizeof(other.dpcd)] = data[4 + i];
			if (address == 0x102 && (data[4] & 3) == 1)
				sTrainings++;
			look_at_link(port);
		} else if (data[0] >> 4 == 9) {
			look_at_link(port);
			for (int i = 0; i < count; i++)
				answer[1 + i] = sink_byte(other, address + i);
			length = 1 + count;
		} else
			against("a message of an unknown kind", at);
	}
	for (int i = 0; i < 20; i += 4) {
		reg(at + 4 + i) = answer[i] << 24 | answer[i + 1] << 16
			| answer[i + 2] << 8 | answer[i + 3];
	}
	reg(at) = (reg(at) & ~(0x1fu << 20)) | length << 20 | 1u << 30;
}


static void
before_read(uint32 at)
{
	if (sInside)
		return;
	if ((needs_first_well(at) && !well(14))
		|| (needs_second_well(at) && !well(15)))
		against("read without power", at);
	if (sPowerLost && at >= 0x800000)
		against("the table is read after the power was gone", at);
	if (at >= 0x70000 && at < 0x73000 && at % 0x1000 == 0) {
		if (pipe_runs((at - 0x70000) / 0x1000) && !sPipeStands)
			reg(at) = (reg(at) + 1) % 1100;
	}
	if (at == 0x42000) {
		reg(at) = 1u << 27 | (well(14) ? 1u << 26 : 0)
			| (well(15) ? 1u << 25 : 0);
	}
}


static void
wells_written()
{
	const uint32 all = 0xf00003ff;
	const uint32 asked = (reg(0x45400) | reg(0x45404)) & all & 0xaaaaaaaa;
	const bool first = well(14), second = well(15);
	reg(0x45404) = (reg(0x45404) & 0xaaaaaaaa) | asked >> 1;
	if (second && !well(15)) {
		for (int i = 0; i < 3; i++) {
			if ((reg(config_of(i)) >> 30) != 0)
				against("the second well goes off under a pipe", config_of(i));
		}
		for (auto& entry : gModel.registers) {
			if (needs_second_well(entry.first))
				entry.second = 0;
		}
	}
	if (first && !well(14)) {
		if (well(15) || (reg(0x45404) & 0x2a8) != 0)
			against("the first well goes off under another", 0x45404);
		if ((reg(0x45008) >> 30) != 0)
			against("the first well goes off under the buffer", 0x45008);
		if ((reg(0x46010) >> 30) != 0)
			against("the first well goes off under the clock", 0x46010);
		for (auto& entry : gModel.registers) {
			if (needs_first_well(entry.first))
				entry.second = 0;
		}
	}
	if (well(15) && (!well(14) || (reg(0x46010) >> 30) != 3))
		against("the second well comes before the first or the clock", 0x45404);
}


static void
after_write(uint32 at, uint32 value, uint32 before)
{
	if ((needs_first_well(at) && !well(14))
		|| (needs_second_well(at) && !well(15)))
		against("written without power", at);

	const bool goesOn = (value >> 31) != 0 && (before >> 31) == 0;
	const bool goesOff = (value >> 31) == 0 && (before >> 31) != 0;
	if (at == 0x45400 || at == 0x45404)
		wells_written();
	else if (at == 0x45008)
		reg(at) = (value & ~(1u << 30)) | (value >> 31) << 30;
	else if (at == 0x138124 && (value >> 31) != 0) {
		if (value == (1u << 31 | 7) && reg(0x138128) == 3)
			reg(0x138128) = 1;
		reg(at) = 0;
	}
	for (int pll = 0; pll < 4; pll++) {
		if (at != pll_control(pll))
			continue;
		const bool broken = pll == 0 ? sClockBroken : sPllBroken;
		reg(at) = (value & ~(1u << 30))
			| ((value >> 31) != 0 && !broken ? 1u << 30 : 0);
		reg(0x6c060) = (reg(0x6c060) & ~(1u << (pll * 8)))
			| (reg(at) >> 30 & 1) << (pll * 8);
		if (goesOff) {
			for (int port = 0; port < 5; port++) {
				if (port_pll(port) == pll && pll != 0)
					against("a clock stops under a port", at);
			}
		}
		if (goesOn && pll == 0 && (reg(0x46000) & 1 << 19) == 0)
			against("the first clock starts without the workaround", at);
	}

	for (int port = 0; port < 5; port++) {
		const uint32 buffer = 0x64000 + port * 0x100;
		if (at == buffer) {
			reg(at) = (value & ~(1u << 7)) | ((value >> 31) == 0 ? 1u << 7 : 0);
			if (goesOn && (!port_has_clock(port) || !well(port_power(port))))
				against("a port without a clock or power", at);
			if (goesOff) {
				for (int i = 0; i < 4; i++) {
					if (port_of(i) == port && (reg(function_of(i)) >> 31) != 0
						&& (reg(config_of(i)) >> 30) != 0)
						against("a port goes off under a pipe", at);
				}
			}
			look_at_link(port);
		} else if (at == buffer + 0x40) {
			if ((value >> 8 & 7) == 2)
				reg(buffer + 0x44) |= 1u << 25;
			else
				reg(buffer + 0x44) &= ~(1u << 25);
			look_at_link(port);
		} else if (at == buffer + 0x10 && (value >> 31) != 0)
			message(port, value);
	}

	for (int i = 0; i < 4; i++) {
		if (at == config_of(i)) {
			reg(at) = (value & ~(1u << 30)) | (value >> 31) << 30;
			if (goesOn) {
				const int port = port_of(i);
				const bool link = (reg(function_of(i)) >> 24 & 7) == 2;
				if ((reg(function_of(i)) >> 31) == 0 || !port_has_clock(port))
					against("a pipe without a port or a clock", at);
				if (i < 3 && reg(0x46140 + i * 4) >> 29 != (uint32)port + 1)
					against("a pipe without its clock", at);
				if (link && (reg(0x64000 + port * 0x100) >> 31) == 0)
					against("a pipe before its link", at);
				if (reg(0x6001c + pipe_of(i) * 0x1000) == 0)
					against("a pipe without a size", at);
			}
			if (goesOff) {
				const uint32 pipe = pipe_of(i) * 0x1000;
				for (int k = 0; k < 3; k++) {
					if ((reg(0x70180 + pipe + k * 0x100) >> 31) != 0)
						against("a pipe goes off under a plane", at);
				}
				if (i == 3 && (reg(0xc7204) & 4) != 0)
					against("a pipe goes off with the lamp on", at);
			}
		}
		if (at == function_of(i) && goesOff && (reg(config_of(i)) >> 30) != 0)
			against("a port is taken from a pipe that runs", at);
	}

	/* what a plane shows must be in the table */
	for (int pipe = 0; pipe < 3; pipe++) {
		for (int k = 0; k < 3; k++) {
			const uint32 plane = 0x70180 + pipe * 0x1000 + k * 0x100;
			if (at != plane + 0x1c || (reg(plane) >> 31) == 0)
				continue;
			if ((reg(0x800000 + (value >> 12) * 8) & 1) == 0)
				against("a plane shows what is not in the table", at);
			if (!pipe_runs(pipe))
				against("a plane without a pipe", at);
			if (reg(plane + 0xfc) == 0)
				against("a plane without a place in the buffer", at);
		}
	}

	if (at == 0xc7204) {
		if ((value & 1) != 0 && (before & 1) == 0) {
			if (reg(0xc7208) == 0 || reg(0xc720c) == 0)
				against("the panel goes on without its times", at);
			if (sPanelOff != 0 && system_time() - sPanelOff < sPanelCycle)
				against("the panel goes on too soon", at);
			reg(0xc7200) = 0x80000008;
		} else if ((value & 1) == 0 && (before & 1) != 0) {
			reg(0xc7200) = 0;
			sPanelOff = system_time();
			memset(sSinks[0].dpcd + 0x100, 0, 0x700);
			sSinks[0].clock = sSinks[0].good = false;
		}
		if ((value & 4) != 0 && (before & 4) == 0
			&& ((reg(0xc8250) >> 31) == 0 || !pipe_runs(pipe_of(3))))
			against("the lamp goes on without a picture", at);
	}
	if (at == 0xc8250 && goesOn && (reg(0xc8254) == 0 || reg(0xc8258) == 0))
		against("the lamp without a strength", at);
}


// #pragma mark - the computer


enum { PANEL = 1, DISPLAY_PORT = 2, HDMI = 4 };


static void
fill_pipe(int pipe, int transcoder, uint32 surface)
{
	const uint32 base = transcoder == 3 ? 0x6f000 : 0x60000 + transcoder * 0x1000;
	for (uint32 i = 0; i <= 0x14; i += 4)
		reg(base + i) = 0x01230000 + transcoder * 0x100 + i;
	for (uint32 i = 0x30; i <= 0x4c; i += 4)
		reg(base + i) = 0x7e000000 + transcoder * 0x100 + i;
	reg(base + 0x28) = 0x44;
	if (transcoder != 2)
		reg(base + 0x410) = 0x21;	/* not for HDMI */
	if (transcoder < 3)
		reg(base + 0x2c) = 1;
	const uint32 at = pipe * 0x1000;
	reg(0x6001c + at) = 1919 << 16 | 1079;
	reg(0x70030 + at) = 0x50 + pipe;
	reg(0x70034 + at) = 0x111 * (pipe + 1);
	reg(0x45270 + pipe * 4) = 0x77 + pipe;
	reg(0x420c0 + (transcoder == 3 ? 3 : transcoder) * 4) = 0x80 << transcoder;
	for (int i = 0; i < 256; i++)
		reg(0x4a000 + pipe * 0x800 + i * 4) = i * 0x10101;
	for (uint32 i = 0x10; i <= 0x48; i += 4) {
		if (i != 0x2c && i != 0x3c)
			reg(0x49000 + pipe * 0x100 + i) = 0x3000 + i;
	}
	/* a picture that is made larger */
	reg(0x68180 + pipe * 0x800) = 1u << 31 | 1 << 25;
	reg(0x68170 + pipe * 0x800) = 5;
	reg(0x68174 + pipe * 0x800) = 1900 << 16 | 1000;
	const uint32 plane = 0x70180 + at;
	reg(plane + 0x08) = 0x1e0;
	reg(plane + 0x10) = 1079 << 16 | 1919;
	for (uint32 i = 0xc0; i <= 0xe8; i += 4)
		reg(plane + i) = 0x80004000 + i + pipe;
	reg(plane + 0xf8) = 0;
	reg(plane + 0xe0) = reg(plane + 0xe4) = 0;
	reg(plane + 0xfc) = 0x01f40000;
	reg(plane) = 0x84000000;
	reg(plane + 0x1c) = surface;
	reg(0x70080 + at) = 0x27;
	reg(0x70084 + at) = 0x7000;
	reg(0x70088 + at) = 0x300020;
	reg(0x7017c + at) = 0x03ff03e0;
}


static void
fill_sink(int port, uint8 revision, uint8 wants, uint8 speed, int lanes)
{
	sink& other = sSinks[port];
	memset(&other, 0, sizeof(other));
	other.plugged = true;
	other.wants = wants;
	other.dpcd[0x000] = revision;
	other.dpcd[0x001] = 0x14;
	other.dpcd[0x002] = 0xc4;
	other.dpcd[0x600] = 1;
	other.dpcd[0x100] = speed;
	other.dpcd[0x101] = 0x80 | lanes;
	other.clock = other.good = true;
}


/* as the firmware and R5's accelerant leave it; the numbers of the panel are
 * those of a real Comet Lake (docs/GRAPHICS.md) */
static void
light_up(uint32 screens)
{
	sInside = true;
	sModelAfterWrite = NULL;
	gModel.registers.clear();
	sPanelOff = 0;
	reg(0x45400) = 2;
	reg(0x45404) = 0xf0000003 | 0xc | ((screens & DISPLAY_PORT) ? 0x30 : 0)
		| ((screens & HDMI) ? 0xc0 : 0);
	reg(0x46010) = 0xc0000000;
	reg(0x46000) = 2u << 26 | 673;
	reg(0x6c058) = 0x5;
	reg(0x6c060) = 1;
	reg(0x6c05c) = 0xf8000;
	reg(0x45008) = 0xc0000000;
	reg(0x42080) = 0x8000; reg(0x42084) = 0x4000; reg(0x46430) = 0x2000;
	reg(0x45000) = 0x20; reg(0x45004) = 0x40; reg(0x6c00c) = 0x100;
	reg(0x41000) = 1u << 31;
	reg(0xc2020) = 0x1000; reg(0xc6204) = 24; reg(0xc4038) = 0x1f2;
	reg(0xc4030) = 0x10001010; reg(0xc403c) = 0x10;
	/* the screen's part of the table */
	for (uint32 i = 0; i < 65536; i += 1) {
		reg(0x800000 + i * 8) = i << 12 | 1;
		reg(0x800004 + i * 8) = i & 0x3f;
	}
	if ((screens & PANEL) != 0) {
		reg(0x6c058) |= 0x13 << 6;
		reg(0x46014) = 0xc0000000;
		reg(0x6c060) |= 1 << 8;
		reg(0x6c05c) = (reg(0x6c05c) & ~(1u << 15)) | 3;
		reg(0x64000) = 0x80000000 | 1 << 1 | 1 << 4;
		reg(0x64040) = 0x80040300;
		for (int i = 0; i < 20; i++)
			reg(0x64e00 + i * 4) = 0x5000 + i;
		reg(0xc7200) = 0x80000008;
		reg(0xc7204) = 7 | 2 << 4;
		reg(0xc7208) = 100 << 16 | 10;
		reg(0xc720c) = 100 << 16 | 10;
		sPanelCycle = 100000;
		reg(0xc8250) = 0x80000000; reg(0xc8254) = 0x5dc0; reg(0xc8258) = 0x3000;
		fill_pipe(0, 3, 0x100000);
		reg(0x6f400) = 0x82010002;
		reg(0x7f008) = 0xc0000000;
		fill_sink(0, 0x12, 0x01, 10, 2);
	}
	if ((screens & DISPLAY_PORT) != 0) {
		/* another speed: PLL 2 at 5.4 Gb/s, four lanes, on pipe B */
		reg(0x6c058) |= 1u << 12;
		reg(0x46040) = 0xc0000000;
		reg(0x6c060) |= 1 << 16;
		reg(0x6c05c) = (reg(0x6c05c) & ~(1u << 16)) | (2 << 1 | 1) << 3;
		reg(0x64100) = 0x80000000 | 3 << 1;
		reg(0x64140) = 0x80040300;
		for (int i = 0; i < 18; i++)
			reg(0x64e60 + i * 4) = 0x6000 + i;
		fill_pipe(1, 1, 0x400000);
		reg(0x46144) = 2u << 29;
		reg(0x61400) = 0x80000000 | 1 << 28 | 2 << 24 | 3 << 1;
		reg(0x71008) = 0xc0000000;
		fill_sink(1, 0x14, 0x0a, 20, 4);
	}
	if ((screens & HDMI) != 0) {
		reg(0x6c058) |= 0x21u << 18;
		reg(0x6c050) = 0x80400173; reg(0x6c054) = 0x3a5;
		reg(0x46060) = 0xc0000000;
		reg(0x6c060) |= 1 << 24;
		reg(0x6c05c) = (reg(0x6c05c) & ~(1u << 17)) | (3 << 1 | 1) << 6;
		reg(0x64200) = 0x80000000;
		for (int i = 0; i < 20; i++)
			reg(0x64ec0 + i * 4) = 0x7000 + i;
		fill_pipe(2, 2, 0x800000);
		reg(0x46148) = 3u << 29;
		reg(0x62400) = 0x80000000 | 2 << 28;
		reg(0x72008) = 0xc0000000;
		reg(0x62200) = 0x1001; reg(0x62210) = 3;
		for (uint32 i = 0; i < 32; i++)
			reg(0x62220 + i / 8 * 0x40 + i % 8 * 4) = 0xd0d + i;
	}
	sModelBeforeRead = before_read;
	sModelAfterWrite = after_write;
	sInside = false;
}


/* how the firmware leaves the card after S3 */
enum { DARK, FIRMWARE_PICTURE };


static void
lose_power(int after)
{
	std::map<uint32, uint32> old;
	old.swap(gModel.registers);
	for (int i = 0; i < 5; i++) {
		if (i != 0)
			sSinks[i].dpcd[0x600] = 1;
		memset(sSinks[i].dpcd + 0x100, 0, 0x100);
		sSinks[i].clock = sSinks[i].good = false;
	}
	if (after == DARK)
		return;
	/* its own picture on the panel, with another clock and power of its own */
	sink panel = sSinks[0];
	std::map<uint32, uint32> kept;
	const bigtime_t off = sPanelOff;
	light_up(PANEL);
	sPanelOff = off;
	const uint8 wants = panel.wants;
	sSinks[0].wants = wants;
	reg(0x45400) = reg(0x45404) & 0xaaaaaaaa;
	reg(0x45404) &= 0x55555555;
	reg(0x46000) = 0u << 26 | 898;
	for (uint32 i = 0; i < 65536; i++)
		reg(0x800000 + i * 8) = 0;
	reg(0x7019c) = 0x55000;
}


static void*
start_computer(uint32 screens)
{
	gModel.deviceID = 0x9b41;
	gModel.pchID = 0x0284;
	gModel.maps = gModel.installs = gModel.released = 0;
	gModel.wrong = 0;
	sModelRestarts = 0;
	sPllBroken = sClockBroken = sPipeStands = false;
	memset(sSinks, 0, sizeof(sSinks));
	light_up(screens);
	CHECK(init_driver() == B_OK);
	CHECK(sModelSleepHook != NULL && sModelSleepCheck != NULL);
	void* cookie = NULL;
	CHECK(gDeviceHooks.open(gDeviceNames[0], 0, &cookie) == B_OK);
	return cookie;
}


static void
stop_computer(void* cookie)
{
	gDeviceHooks.close(cookie);
	gDeviceHooks.free(cookie);
	uninit_driver();
	CHECK(sModelSleepHook == NULL && sModelSleepCheck == NULL);
	CHECK(gModel.wrong == 0);
	CHECK(gModel.modules == 0);
	sModelBeforeRead = NULL;
	sModelAfterWrite = NULL;
}


/* what may differ after a wake: what counts, reports or was only on its way */
static bool
may_differ(uint32 at)
{
	if (at >= 0x70000 && at < 0x73000 && at % 0x1000 == 0)
		return true;
	if (at >= 0x64000 && at < 0x64500) {
		const uint32 own = at & 0xff;
		return (own >= 0x10 && own < 0x40) || own == 0x44;
	}
	if ((at >= 0x44200 && at < 0x44500) || (at >= 0xc4000 && at < 0xc4010))
		return at % 0x10 == 8 || at == 0xc4008;
	return at == 0x42000 || at == 0x45400 || at == 0x46408 || at == 0x101008
		|| (at >= 0x138124 && at <= 0x13812c);
}


static void
compare(std::map<uint32, uint32>& before)
{
	int shown = 0;
	for (auto& entry : before) {
		uint32 now = reg(entry.first);
		uint32 then = entry.second;
		if (entry.first >= 0x64000 && entry.first < 0x64500
			&& (entry.first & 0xff) == 0) {
			now &= ~0x0f000000;		/* the strength is that of this link */
			then &= ~0x0f000000;
		}
		if (entry.first == 0x45404)
			then |= before[0x45400] & 0xaaaaaaaa;
		if (now == then || may_differ(entry.first))
			continue;
		if (shown++ < 12)
			printf("     0x%x was 0x%x, is 0x%x\n", entry.first, then, now);
	}
	CHECK(shown == 0);
}


static status_t hook(bool resume) { return sModelSleepHook(sModelSleepCookie, resume); }


static status_t
check(std::string* _reason = NULL)
{
	char reason[256] = "";
	status_t status = sModelSleepCheck(sModelSleepCookie, reason,
		sizeof(reason));
	if (_reason != NULL)
		*_reason = reason;
	CHECK((status == B_OK) == (reason[0] == '\0'));
	return status;
}


static void
check_dark()
{
	CHECK((reg(0x45404) & 0xf00003fc) == 0);
	CHECK((reg(0x46010) >> 30) == 0);
	CHECK((reg(0x44200) >> 31) == 0);
	CHECK((reg(0xc7204) & 0xf) == 0);
	CHECK((reg(0xc2000) & 1 << 7) != 0);
	CHECK(sModelWatchPaused);
}


static void
check_lit(uint32 screens)
{
	CHECK(!sModelWatchPaused);
	CHECK((reg(0x44200) >> 31) == 1);
	if ((screens & PANEL) != 0) {
		CHECK(pipe_runs(0) && sSinks[0].good);
		CHECK((reg(0xc7204) & 7) == 7);
	}
	if ((screens & DISPLAY_PORT) != 0)
		CHECK(pipe_runs(1) && sSinks[1].good);
	if ((screens & HDMI) != 0)
		CHECK(pipe_runs(2) && (reg(0x64200) >> 31) == 1);
	/* a blank reaches the program again */
	int released = gModel.released;
	model_event(0x44404, 1);
	CHECK(model_run_interrupts());
	CHECK(gModel.released > released);
}


enum { S0IX = 2 };


static void
one_sleep(const char* name, uint32 screens, int after, int rounds = 2)
{
	sCase = name;
	void* cookie = start_computer(screens);
	std::map<uint32, uint32> before = gModel.registers;
	for (int i = 0; i < rounds; i++) {
		CHECK(check() == B_OK);
		CHECK(hook(false) == B_OK);
		check_dark();
		if (after != S0IX) {
			lose_power(after);
			sPowerLost = true;
		}
		CHECK(hook(true) == B_OK);
		sPowerLost = false;
		CHECK(sModelRestarts == 0);
		check_lit(screens);
		compare(before);
		CHECK(gDeviceInfo[0]->sleep->table == NULL);
	}
	stop_computer(cookie);
}


// #pragma mark - with another driver on the drawing engines


struct core {
	int		calls;
	bool	refuses, stays;
	bool	asleep;
};


static status_t
core_hook(void* cookie, bool resume)
{
	core& other = *(core*)cookie;
	other.calls++;
	/* the screens are off, and the interrupts still come */
	CHECK(!pipe_runs(0) && !pipe_runs(1) && !pipe_runs(2));
	CHECK((reg(0x44200) >> 31) == 1);
	if (!resume) {
		if (other.refuses)
			return B_BUSY;
		other.asleep = true;
		return B_OK;
	}
	CHECK(other.asleep);
	CHECK(well(14));
	other.asleep = false;
	return other.stays ? B_ERROR : B_OK;
}


static int32 no_interrupts(void*, uint32) { return B_HANDLED_INTERRUPT; }


static void
with_core()
{
	sCase = "another driver has the engines";
	light_up(PANEL);
	gModel.deviceID = 0x9b41;
	gModel.pchID = 0x0284;
	sModelRestarts = 0;
	CHECK(init_driver() == B_OK);
	intel_share_info info;
	core other = {};
	CHECK(sShare->set_power_hook(0, core_hook, &other) == B_NOT_ALLOWED);
	CHECK(sShare->set_power_hook(1, core_hook, &other) == B_BAD_INDEX);
	CHECK(sShare->acquire(0, &info) == B_OK);
	CHECK(sShare->set_interrupt_hook(0, no_interrupts, NULL) == B_OK);
	void* cookie;
	CHECK(gDeviceHooks.open(gDeviceNames[0], 0, &cookie) == B_OK);
	std::map<uint32, uint32> before = gModel.registers;

	std::string reason;
	CHECK(check(&reason) == B_NOT_SUPPORTED);
	CHECK(reason == "the graphics card 8086:9b41 has no driver that can sleep: "
		"its drawing side cannot");
	CHECK(hook(false) == B_NOT_SUPPORTED);
	compare(before);
	CHECK(sShare->set_power_hook(0, core_hook, &other) == B_OK);
	CHECK(sShare->set_power_hook(0, core_hook, &other) == B_BUSY);

	CHECK(check() == B_OK);
	CHECK(hook(false) == B_OK && other.asleep && other.calls == 1);
	check_dark();
	lose_power(DARK);
	CHECK(hook(true) == B_OK && !other.asleep && other.calls == 2);
	check_lit(PANEL);
	compare(before);

	/* it does not go to sleep: the picture comes back, and nothing slept */
	other.refuses = true;
	CHECK(hook(false) == B_BUSY && other.calls == 3);
	check_lit(PANEL);
	compare(before);
	CHECK(hook(true) == B_OK && other.calls == 3);

	/* it does not wake up: the picture does */
	other.refuses = false;
	other.stays = true;
	CHECK(hook(false) == B_OK);
	lose_power(DARK);
	CHECK(hook(true) == B_ERROR);
	check_lit(PANEL);
	compare(before);
	CHECK(sModelRestarts == 0);

	CHECK(sShare->set_power_hook(0, NULL, NULL) == B_OK);
	CHECK(check() == B_NOT_SUPPORTED);
	CHECK(sShare->set_power_hook(0, core_hook, &other) == B_OK);
	CHECK(sShare->release(0) == B_OK);
	CHECK(gDeviceInfo[0]->power_hook == NULL);
	stop_computer(cookie);
}


// #pragma mark - refusals and faults


static void
refused(const char* name, uint32 screens, const char* expected,
	void (*change)())
{
	sCase = name;
	void* cookie = start_computer(screens);
	std::map<uint32, uint32> values = gModel.registers;
	change();
	std::map<uint32, uint32> before = gModel.registers;
	std::string reason;
	CHECK(check(&reason) != B_OK);
	if (reason.find(expected) == std::string::npos)
		printf("     %s: %s\n", name, reason.c_str());
	CHECK(reason.find(expected) != std::string::npos);
	CHECK(hook(false) != B_OK);
	compare(before);
	CHECK(!sModelWatchPaused);
	gModel.registers = values;
	stop_computer(cookie);
}


static void
refusals()
{
	refused("several screens on one cable", DISPLAY_PORT, "several screens",
		[] { reg(0x61400) = (reg(0x61400) & ~(7u << 24)) | 3 << 24; });
	refused("fast HDMI", HDMI, "340 MHz", [] { reg(0x62400) |= 0x10; });
	refused("self refresh", PANEL, "refreshes itself",
		[] { reg(0x6f800) = 1u << 31; });
	refused("an unknown clock", PANEL, "another clock",
		[] { reg(0x46000) = 2u << 26 | 600; });
	refused("no screen", PANEL, "no screen is on",
		[] { reg(0x6f400) &= 0x7fffffff; });
	refused("other colors", PANEL, "color table",
		[] { reg(0x4a480) = 1; reg(0x70180) |= 1 << 30; });

	/* the check cannot see this one, as it does not wait */
	sCase = "a panel that does not answer";
	void* cookie = start_computer(PANEL);
	std::map<uint32, uint32> before = gModel.registers;
	sSinks[0].deaf = 100000;
	CHECK(check() == B_OK);
	CHECK(hook(false) != B_OK);
	compare(before);
	check_lit(PANEL);
	stop_computer(cookie);

	/* cards that this file does not know */
	static const uint16 kOthers[] = { 0x5a84, 0x3185, 0x1616, 0x8a52, 0x9a49 };
	for (uint16 id : kOthers) {
		sCase = "another card";
		sModelBeforeRead = NULL;
		sModelAfterWrite = NULL;
		gModel.registers.clear();
		gModel.deviceID = id;
		CHECK(init_driver() == B_OK);
		CHECK(sModelSleepHook == NULL && sModelSleepCheck == NULL);
		uninit_driver();
	}
	gModel.deviceID = 0x9b41;

	sCase = "no place for a hook";
	sModelHookFails = true;
	CHECK(init_driver() == B_OK);
	CHECK(sModelSleepHook == NULL && sModelSleepCheck == NULL);
	uninit_driver();
	sModelHookFails = false;

	sCase = "the card is not in use";
	light_up(PANEL);
	CHECK(init_driver() == B_OK);
	std::string reason;
	CHECK(check(&reason) != B_OK);
	CHECK(reason.find("not started") != std::string::npos);
	CHECK(gModel.wrong == 0);
	uninit_driver();
}


static void
faults()
{
	sCase = "a link that is never good";
	void* cookie = start_computer(PANEL);
	CHECK(hook(false) == B_OK);
	lose_power(DARK);
	sSinks[0].never = true;
	int before = sTrainings;
	hook(true);
	CHECK(sTrainings - before == 3);
	CHECK(sModelRestarts == 1);
	stop_computer(cookie);

	sCase = "a clock that does not run";
	cookie = start_computer(PANEL);
	CHECK(hook(false) == B_OK);
	lose_power(DARK);
	sPipeStands = true;
	hook(true);
	CHECK(sModelRestarts == 1);
	stop_computer(cookie);

	sCase = "the second screen was pulled out";
	cookie = start_computer(PANEL | DISPLAY_PORT);
	CHECK(hook(false) == B_OK);
	lose_power(DARK);
	sSinks[1].plugged = false;
	CHECK(hook(true) == B_OK);
	CHECK(sModelRestarts == 0);
	check_lit(PANEL);
	stop_computer(cookie);

	sCase = "a screen that is slow to answer";
	cookie = start_computer(PANEL | DISPLAY_PORT);
	std::map<uint32, uint32> registers = gModel.registers;
	CHECK(hook(false) == B_OK);
	lose_power(DARK);
	sSinks[1].deaf = 20;
	CHECK(hook(true) == B_OK);
	check_lit(PANEL | DISPLAY_PORT);
	compare(registers);
	stop_computer(cookie);

	sCase = "the panel was dark";
	cookie = start_computer(PANEL);
	reg(0xc7204) &= ~7u;
	reg(0xc7200) = 0;
	reg(0xc8250) = 0;
	sSinks[0].clock = sSinks[0].good = false;
	memset(sSinks[0].dpcd + 0x100, 0, 0x700);
	CHECK(hook(false) == B_OK);
	check_dark();
	lose_power(DARK);
	CHECK(hook(true) == B_OK);
	CHECK(sModelRestarts == 0);
	CHECK((reg(0xc7204) & 7) == 0 && (reg(0xc7200) >> 31) == 0);
	stop_computer(cookie);
}


static void
panel_with_list()
{
	/* eDP 1.4: the speed is a place in the panel's own list */
	sCase = "a panel with a list of speeds";
	void* cookie = start_computer(PANEL);
	sink& panel = sSinks[0];
	panel.dpcd[0x00d] = 1 << 3;
	panel.dpcd[0x700] = 3;
	const uint16 speeds[] = { 8100, 13500, 27000 };
	memcpy(panel.dpcd + 0x10, speeds, sizeof(speeds));
	panel.dpcd[0x100] = 0;
	panel.dpcd[0x115] = 1;
	/* the last time it was off forgets the revision, too, in the model */
	std::map<uint32, uint32> before = gModel.registers;
	CHECK(hook(false) == B_OK);
	lose_power(DARK);
	CHECK(hook(true) == B_OK);
	check_lit(PANEL);
	CHECK(panel.dpcd[0x115] == 1 && panel.dpcd[0x100] == 0);
	compare(before);
	stop_computer(cookie);
}


/* Every part in a process of its own, all at the same time. */
static void
apart(void (*part)())
{
	if (fork() != 0)
		return;
	part();
	exit(sFailures != 0 ? 1 : 0);
}


int
main()
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	static const uint32 kAll = PANEL | DISPLAY_PORT | HDMI;
	apart([] { one_sleep("panel, S3", PANEL, DARK); });
	apart([] { one_sleep("panel, S0ix", PANEL, S0IX); });
	apart([] { one_sleep("panel, the firmware shows its own", PANEL,
		FIRMWARE_PICTURE); });
	apart([] { one_sleep("DisplayPort, S3", DISPLAY_PORT, DARK); });
	apart([] { one_sleep("HDMI, S3", HDMI, DARK); });
	apart([] { one_sleep("three screens, S3", kAll, DARK); });
	apart([] { one_sleep("three screens, S0ix", kAll, S0IX); });
	apart([] { one_sleep("three screens, the firmware shows its own", kAll,
		FIRMWARE_PICTURE); });
	apart(with_core);
	apart(refusals);
	apart(faults);
	apart(panel_with_list);
	int failed = 0;
	int status;
	while (wait(&status) > 0)
		failed += status != 0;
	if (failed != 0) {
		printf("test-intel-sleep: %d parts failed\n", failed);
		return 1;
	}
	printf("test-intel-sleep: all passed\n");
	return 0;
}
