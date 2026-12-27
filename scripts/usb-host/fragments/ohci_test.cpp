/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * OHCI for fragment_test.h.
 */


// The threads are not started: the test calls their functions itself.
#define private public
#include "ohci.cpp"
#undef private

typedef OHCI Controller;
#include "fragment_test.h"


OHCIRootHub::OHCIRootHub(Object*, int8) {}
status_t OHCIRootHub::ProcessTransfer(OHCI*, Transfer*) { return B_ERROR; }


static void
init_registers(pci_info&, pci_device_module_info&)
{
	sRegisters[OHCI_REVISION / 4] = 0x10;
	sRegisters[OHCI_RH_DESCRIPTOR_A / 4] = 2;
}


static void
controller_was_reset()
{
	sRegisters[OHCI_COMMAND_STATUS / 4] &= ~OHCI_HOST_CONTROLLER_RESET;
}


static void
set_stopped(bool stopped)
{
	sController->fStopFinishThread = stopped;
}


/*!	Runs one endpoint until it has nothing to do. */
static void
run_endpoint(ohci_endpoint_descriptor* endpoint)
{
	while ((endpoint->flags & OHCI_ENDPOINT_SKIP) == 0
		&& (endpoint->head_physical_descriptor & OHCI_ENDPOINT_HALTED) == 0
		&& (endpoint->head_physical_descriptor & OHCI_ENDPOINT_HEAD_MASK)
			!= endpoint->tail_physical_descriptor) {
		ohci_general_td* descriptor = (ohci_general_td*)(addr_t)
			(endpoint->head_physical_descriptor & OHCI_ENDPOINT_HEAD_MASK);
		size_t length = descriptor->buffer_physical == 0 ? 0
			: descriptor->last_physical_byte_address
				- descriptor->buffer_physical + 1;
		uint8* buffer = (uint8*)(addr_t)descriptor->buffer_physical;
		size_t done = length;
		if ((endpoint->flags & OHCI_ENDPOINT_DIRECTION_IN) != 0) {
			done = receive(buffer, length);
			if (done == 0)
				return;
		} else
			send(buffer, length);
		// the number is in the descriptor, or the endpoint carries it on
		const uint32 carry = OHCI_ENDPOINT_TOGGLE_CARRY;
		const uint32 toggle = descriptor->flags & OHCI_TD_TOGGLE_MASK;
		const bool next = count_packets(
			(endpoint->flags & OHCI_ENDPOINT_DIRECTION_IN) != 0,
			toggle == OHCI_TD_TOGGLE_CARRY
				? (endpoint->head_physical_descriptor & carry) != 0
				: toggle == OHCI_TD_TOGGLE_1, done);

		if (done == length)
			descriptor->buffer_physical = 0;
		else
			descriptor->buffer_physical += done;
		descriptor->flags &= ~OHCI_TD_CONDITION_CODE_MASK;
		endpoint->head_physical_descriptor
			= descriptor->next_physical_descriptor | (next ? carry : 0);
		release_sem(sController->fFinishTransfersSem);
	}
}


static void
run_controller()
{
	for (ohci_endpoint_descriptor* endpoint = sController->fDummyBulk;
			endpoint != NULL;
			endpoint = (ohci_endpoint_descriptor*)(addr_t)
				endpoint->next_physical_endpoint) {
		if (endpoint != sController->fDummyBulk)
			run_endpoint(endpoint);
	}
}


static void
run_finisher()
{
	set_stopped(false);
	sController->_FinishTransfers();
	set_stopped(false);
}


void (*gExtraTests)() = NULL;
