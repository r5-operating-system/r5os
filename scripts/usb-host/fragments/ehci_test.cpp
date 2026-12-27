/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * EHCI for fragment_test.h.
 */


// The threads are not started: the test calls their functions itself.
#define PIPE_SPEED USB_SPEED_HIGHSPEED
#define private public
#include "ehci.cpp"
#undef private

typedef EHCI Controller;
#include "fragment_test.h"


EHCIRootHub::EHCIRootHub(Object*, int8) {}
status_t EHCIRootHub::ProcessTransfer(EHCI*, Transfer*) { return B_ERROR; }


static const size_t kCapabilityLength = 0x20;


static void
init_registers(pci_info&, pci_device_module_info&)
{
	sRegisters[0] = kCapabilityLength;
	sRegisters[EHCI_HCSPARAMS / 4] = 2;
	controller_was_reset();
}


static void
controller_was_reset()
{
	sRegisters[(kCapabilityLength + EHCI_USBCMD) / 4] &= ~EHCI_USBCMD_HCRESET;
	sRegisters[(kCapabilityLength + EHCI_USBSTS) / 4] |= EHCI_USBSTS_HCHALTED;
}


static void
set_stopped(bool stopped)
{
	sController->fStopThreads = stopped;
}


/*!	Runs the transfer of one queue head until it has nothing to do. */
static void
run_queue_head(ehci_qh* head)
{
	while ((head->overlay.next_phy & EHCI_ITEM_TERMINATE) == 0) {
		ehci_qtd* descriptor
			= (ehci_qtd*)(addr_t)(head->overlay.next_phy & ~0x1f);
		if ((descriptor->token & EHCI_QTD_STATUS_ACTIVE) == 0)
			return;

		const size_t length = (descriptor->token >> EHCI_QTD_BYTES_SHIFT)
			& EHCI_QTD_BYTES_MASK;
		uint8* buffer = (uint8*)(addr_t)descriptor->buffer_phy[0];
		size_t done = length;
		const bool in = ((descriptor->token >> EHCI_QTD_PID_SHIFT)
			& EHCI_QTD_PID_MASK) == EHCI_QTD_PID_IN;
		if (in) {
			done = receive(buffer, length);
			if (done == 0)
				return;
		} else
			send(buffer, length);

		const bool toggle = count_packets(in,
			(descriptor->token & EHCI_QTD_DATA_TOGGLE) != 0, done);
		descriptor->token &= ~EHCI_QTD_DATA_TOGGLE;
		if (toggle)
			descriptor->token |= EHCI_QTD_DATA_TOGGLE;
		descriptor->token -= done << EHCI_QTD_BYTES_SHIFT;
		descriptor->token &= ~EHCI_QTD_STATUS_ACTIVE;
		if (done < length || (descriptor->token & EHCI_QTD_IOC) != 0)
			release_sem(sController->fFinishTransfersSem);
		head->overlay.next_phy = done < length
			? descriptor->alt_next_phy : descriptor->next_phy;
	}
}


static void
run_controller()
{
	const uint32 first = sController->fAsyncQueueHead->this_phy;
	uint32 link = sController->fAsyncQueueHead->next_phy;
	while (link != first) {
		ehci_qh* head = (ehci_qh*)(addr_t)(link & ~0x1f);
		run_queue_head(head);
		link = head->next_phy;
	}
}


static void
run_finisher()
{
	set_stopped(false);
	sController->FinishTransfers();
	set_stopped(false);
	// the controller no longer uses what was taken off the list
	release_sem(sController->fAsyncAdvanceSem);
	sController->Cleanup();
	set_stopped(false);
}


void (*gExtraTests)() = NULL;
