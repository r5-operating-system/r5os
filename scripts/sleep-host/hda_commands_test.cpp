/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Runs r5_hda_stop_commands() of the HD Audio driver with a controller that is
 * played. It does what the one of QEMU 10.2.1 does with the rings: it counts
 * the answers, reads no command while the count is reached, and starts to
 * count again when the report of an answer is cleared. A reset clears the
 * registers, but not that count.
 */


#include <stdio.h>
#include <string.h>

#include "r5_hda_commands.h"


static int sFailures = 0;


static void
check(bool good, const char* what)
{
	printf("%s %s\n", good ? "PASS" : "FAIL", what);
	if (!good)
		sFailures++;
}


struct played_controller {
	uint8	corbControl;
	uint8	rirbControl;
	uint8	rirbStatus;
	uint32	readPosition;
	uint32	writePosition;
	uint32	count;
		// not a register
	uint32	answers;

	played_controller()
	{
		memset(this, 0, sizeof(*this));
	}

	void Reset()
	{
		const uint32 kept = count;
		memset(this, 0, sizeof(*this));
		count = kept;
	}

	void Start()
	{
		rirbControl = RIRB_CONTROL_DMA_ENABLE | RIRB_CONTROL_RESPONSE_INTR;
		corbControl = CORB_CONTROL_RUN;
		Run();
	}

	void Send(uint32 commands)
	{
		writePosition += commands;
		Run();
	}

	void Run()
	{
		while ((corbControl & CORB_CONTROL_RUN) != 0
			&& readPosition != writePosition && count != 1) {
			readPosition++;
			answers++;
			count++;
			rirbStatus |= RIRB_STATUS_RESPONSE;
		}
	}

	uint8 Read8(uint32 reg)
	{
		return reg == HDAC_CORB_CONTROL ? corbControl
			: reg == HDAC_RIRB_CONTROL ? rirbControl
			: reg == HDAC_RIRB_STATUS ? rirbStatus : 0;
	}

	void Write8(uint32 reg, uint8 value)
	{
		if (reg == HDAC_CORB_CONTROL) {
			corbControl = value;
			Run();
		} else if (reg == HDAC_RIRB_CONTROL)
			rirbControl = value;
		else if (reg == HDAC_RIRB_STATUS) {
			const uint8 old = rirbStatus;
			rirbStatus &= ~value;
			if ((old & ~rirbStatus & RIRB_STATUS_RESPONSE) != 0) {
				count = 0;
				Run();
			}
		}
	}

	void ReadModifyWrite8(uint32 reg, uint8 mask, uint8 value)
	{
		Write8(reg, (Read8(reg) & ~mask) | value);
	}
};


static status_t
stop(played_controller& controller)
{
	return r5_hda_stop_commands(&controller,
		[&controller](uint32 reg) { return controller.Read8(reg) == 0; });
}


static bool
answers_after_reset(played_controller& controller)
{
	controller.Reset();
	controller.Start();
	controller.Send(1);
	return controller.answers == 1;
}


int
main()
{
	{
		// what the driver did before: the played controller has the fault
		played_controller controller;
		controller.Start();
		controller.Send(1);
		controller.Write8(HDAC_CORB_CONTROL, 0);
		controller.Write8(HDAC_RIRB_CONTROL, 0);
		check(!answers_after_reset(controller)
				&& !answers_after_reset(controller),
			"a reset with an answer nobody handled: silent, and stays so");
	}
	{
		played_controller controller;
		controller.Start();
		controller.Send(1);
		check(stop(controller) == B_OK && controller.rirbStatus == 0
				&& answers_after_reset(controller),
			"with the report cleared first it answers after the reset");
	}
	{
		played_controller controller;
		controller.Start();
		controller.Send(3);
		check(stop(controller) == B_OK && controller.answers == 1
				&& controller.rirbStatus == 0
				&& answers_after_reset(controller),
			"commands that still wait give no new report");
	}
	{
		played_controller controller;
		controller.Start();
		controller.Send(1);
		controller.Write8(HDAC_RIRB_STATUS, RIRB_STATUS_RESPONSE);
		check(stop(controller) == B_OK && answers_after_reset(controller),
			"with everything handled nothing changes");
	}
	{
		played_controller controller;
		controller.Start();
		check(r5_hda_stop_commands(&controller,
				[](uint32) { return false; }) == B_BUSY,
			"a ring that does not stop is an error");
	}
	printf("the commands of HD Audio: %s\n",
		sFailures == 0 ? "all passed" : "FAILED");
	return sFailures == 0 ? 0 : 1;
}
