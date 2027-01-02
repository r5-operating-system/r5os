/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5 Operating System Contributors
 *
 * Host test of the I2C controller around a sleep: the real
 * pch_i2c_transfer.cpp on registers that are only memory. Their order, and
 * what a real controller does with them, cannot be seen here.
 */


#include "pch_i2c_transfer.cpp"


bigtime_t gNow = 1000000;
int gLogLines;
bigtime_t gSignalTime = INT64_MAX;
acpi_module_info* gACPI;

static int sFailures;

static const size_t kRegisterSpace = 0x300;


static void
check(bool ok, const char* what)
{
	printf("%s %s\n", ok ? "PASS" : "FAIL", what);
	if (!ok)
		sFailures++;
}


static void
test_wake(bool lpss)
{
	uint32 registers[kRegisterSpace / 4] = {};
	pch_i2c_controller controller = {};
	controller.registers = (addr_t)registers;
	pch_i2c_controller_init(&controller);
	controller.lpss = lpss;
	controller.privateRegisters = lpss;
	controller.lpssBase = 0x4012345000ULL;
	controller.version = 0x3132312a;
	controller.ssHigh = 0x10;
	controller.ssLow = 0x20;
	controller.fsHigh = 0x30;
	controller.fsLow = 0x40;
	controller.hsHigh = 0x50;
	controller.hsLow = 0x60;
	controller.sdaHold = 0x1001c;
	controller.masterConfig = PCH_IC_CON_MASTER | PCH_IC_CON_SLAVE_DISABLE
		| PCH_IC_CON_RESTART_EN | PCH_IC_CON_SPEED_FAST;
	controller.txDepth = 64;
	controller.rxDepth = 64;

	// as init_bus() leaves it
	registers[PCH_IC_COMP_VERSION / 4] = controller.version;
	if (lpss) {
		pch_i2c_lpss_start(&controller);
		registers[PCH_SUP_ACTIVELTR_VALUE / 4] = 0x8c64;
		registers[PCH_SUP_IDLELTR_VALUE / 4] = 0x8c65;
		registers[PCH_SUP_CLOCK_GATE / 4] = 3;
	}
	pch_i2c_setup(&controller);
	pch_i2c_write(&controller, PCH_IC_INTR_MASK, 0);
	uint32 before[kRegisterSpace / 4];
	memcpy(before, registers, sizeof(before));
	check(registers[PCH_IC_CON / 4] == controller.masterConfig,
		"the start writes the configuration");

	pch_i2c_sleep(&controller);
	check(controller.asleep, "it is asleep");
	check(!lpss || registers[PCH_SUP_RESETS / 4] == 0,
		"an LPSS function is in reset while it sleeps");

	// Another device on the line: a look at a register would crash here.
	controller.registers = 0;
	check(pch_i2c_handle_interrupt(&controller) == B_UNHANDLED_INTERRUPT,
		"the interrupt handler leaves a sleeping controller alone");
	controller.registers = (addr_t)registers;

	// S3: everything is gone but what the hardware itself says
	memset(registers, 0, sizeof(registers));
	registers[PCH_IC_COMP_VERSION / 4] = controller.version;
	check(pch_i2c_wake(&controller) == B_OK, "it comes back");
	check(!controller.asleep, "it is awake");
	check(memcmp(before, registers, sizeof(before)) == 0,
		"every register is as the start left it");

	// a controller without power reads as ones
	pch_i2c_sleep(&controller);
	memset(registers, 0xff, sizeof(registers));
	check(pch_i2c_wake(&controller) != B_OK,
		"one that does not come back is an error");
	check(pch_i2c_handle_interrupt(&controller) == B_UNHANDLED_INTERRUPT,
		"and its interrupt is still nobody's");
	const bigtime_t start = gNow;
	uint8 byte;
	check(pch_i2c_transfer(&controller, I2C_OP_READ_STOP, 0x2c, NULL, 0, &byte,
			1) != B_OK && gNow == start,
		"and a transfer fails at once, without waiting for it");
}


int
main()
{
	test_wake(true);
	test_wake(false);
	return sFailures == 0 ? 0 : 1;
}
