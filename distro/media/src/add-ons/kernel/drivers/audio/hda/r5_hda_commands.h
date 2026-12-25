/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Stops the commands to the codecs before the controller is reset.
 *
 * scripts/test-sleep-order.sh compiles this on a host.
 */
#ifndef _R5_HDA_COMMANDS_H
#define _R5_HDA_COMMANDS_H


#include <SupportDefs.h>

#include "hda_controller_defs.h"


/*!	Stops the two rings, and then clears what they still report. An answer can
	have come of which the interrupt was not handled yet, and the reset would
	take that report away. The controller of QEMU (up to 10.2 at least) counts
	the answers until the report is cleared, and keeps that count over a reset,
	and over S3: it then waits for ever and reads no command any more. Linux
	clears the report before a reset, too.

	The order matters: a cleared report lets a running ring go on with the next
	command, which gives a new report.

	\a wait is called with a register, and returns whether it became 0 in time.
*/
template<typename Controller, typename Wait>
static inline status_t
r5_hda_stop_commands(Controller* controller, const Wait& wait)
{
	controller->ReadModifyWrite8(HDAC_CORB_CONTROL, HDAC_CORB_CONTROL_MASK, 0);
	controller->ReadModifyWrite8(HDAC_RIRB_CONTROL, HDAC_RIRB_CONTROL_MASK, 0);
	if (!wait(HDAC_CORB_CONTROL) || !wait(HDAC_RIRB_CONTROL))
		return B_BUSY;

	// a bit is cleared by writing it
	controller->Write8(HDAC_RIRB_STATUS,
		RIRB_STATUS_RESPONSE | RIRB_STATUS_OVERRUN);
	controller->Write8(HDAC_CORB_STATUS, CORB_STATUS_MEMORY_ERROR);
	return B_OK;
}


#endif	// _R5_HDA_COMMANDS_H
