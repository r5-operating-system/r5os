/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * UHCI for fragment_test.h.
 */


// The threads are not started: the test calls their functions itself.
#define private public
#include "uhci.cpp"
#undef private

typedef UHCI Controller;
#include "fragment_test.h"


UHCIRootHub::UHCIRootHub(Object*, int8) {}
status_t UHCIRootHub::ProcessTransfer(UHCI*, Transfer*) { return B_ERROR; }


static uint16
read_io_16(pci_device*, addr_t reg)
{
	return (reg & 0x1f) == UHCI_FRNUM ? sFrame : 0;
}


static uint8 read_io_8(pci_device*, addr_t) { return 0; }
static uint32 read_io_32(pci_device*, addr_t) { return 0; }
static void write_io_8(pci_device*, addr_t, uint8) {}
static void write_io_16(pci_device*, addr_t, uint16) {}
static void write_io_32(pci_device*, addr_t, uint32) {}


static void
init_registers(pci_info&, pci_device_module_info& pci)
{
	pci.read_io_8 = read_io_8;
	pci.read_io_16 = read_io_16;
	pci.read_io_32 = read_io_32;
	pci.write_io_8 = write_io_8;
	pci.write_io_16 = write_io_16;
	pci.write_io_32 = write_io_32;
}


static void controller_was_reset() {}


static void
set_stopped(bool stopped)
{
	sController->fStopThreads = stopped;
}


// The controller reads a descriptor, asks the device and writes the status back.
// Here the device had nothing, and the status is still to be written.
static uhci_td* sReading;
static uint32 sReadStatus;


static void
write_status_back()
{
	if (sReading != NULL)
		sReading->status = sReadStatus | TD_STATUS_ERROR_NAK;
	sReading = NULL;
}


/*!	Runs the transfer of one queue head until it has nothing to do. */
static void
run_queue_head(uhci_qh* head)
{
	while ((head->element_phy & QH_TERMINATE) == 0) {
		uhci_td* descriptor
			= (uhci_td*)(addr_t)(head->element_phy & TD_LINK_MASK);
		if ((descriptor->status & TD_STATUS_ACTIVE) == 0)
			return;

		const size_t length = ((descriptor->token >> 21) + 1) & 0x7ff;
		uint8* buffer = (uint8*)(addr_t)descriptor->buffer_phy;
		if (sFailPacket > 0 && --sFailPacket == 0) {
			// three tries, and no answer
			descriptor->status &= ~(TD_STATUS_ACTIVE | TD_STATUS_ACTLEN_MASK
				| (TD_ERROR_COUNT_MASK << TD_ERROR_COUNT_SHIFT));
			descriptor->status |= TD_STATUS_ERROR_STALLED
				| TD_STATUS_ERROR_TIMEOUT | TD_STATUS_ACTLEN_MASK;
			release_sem(sController->fFinishTransfersSem);
			return;
		}
		if (sStallPacket) {
			sStallPacket = false;
			descriptor->status &= ~TD_STATUS_ACTIVE;
			descriptor->status |= TD_STATUS_ERROR_STALLED
				| TD_STATUS_ACTLEN_MASK;
			release_sem(sController->fFinishTransfersSem);
			return;
		}
		size_t done = length;
		if ((descriptor->token & 0xff) == TD_TOKEN_IN) {
			done = receive(buffer, length);
			if (done == 0) {
				write_status_back();
				sReading = descriptor;
				sReadStatus = descriptor->status;
				return;
			}
		} else
			send(buffer, length);
		count_packets((descriptor->token & 0xff) == TD_TOKEN_IN,
			(descriptor->token & TD_TOKEN_DATA1) != 0, done);

		descriptor->status = (descriptor->status
			& ~(TD_STATUS_ACTIVE | TD_STATUS_ACTLEN_MASK))
			| ((done - 1) & TD_STATUS_ACTLEN_MASK);
		const bool isShort = done < length
			&& (descriptor->status & TD_CONTROL_SPD) != 0;
		if (isShort || (descriptor->status & TD_CONTROL_IOC) != 0)
			release_sem(sController->fFinishTransfersSem);
		if (isShort)
			return;
		head->element_phy = descriptor->link_phy;
	}
}


static void
run_controller()
{
	write_status_back();
	uint32 link = sController->fQueues[UHCI_BULK_QUEUE]->fQueueHead->element_phy;
	// the queue behind it
	uint32 debug = sController->fQueues[UHCI_DEBUG_QUEUE]->fQueueHead->this_phy;
	while ((link & QH_TERMINATE) == 0 && (link & QH_NEXT_IS_QH) != 0) {
		if ((link & TD_LINK_MASK) == (debug & TD_LINK_MASK))
			break;
		uhci_qh* head = (uhci_qh*)(addr_t)(link & TD_LINK_MASK);
		run_queue_head(head);
		link = head->link_phy;
	}
}


static void
run_finisher()
{
	set_stopped(false);
	sController->FinishTransfers();
	set_stopped(false);
	sController->Cleanup();
	set_stopped(false);
}


/*!	The controller halts after one packet of a read. */
static void
test_halt()
{
	std::vector<uint8> data(128);
	std::vector<uint8> next(64);
	Request request;
	Request nextRequest;
	const int wrongToggles = sWrongToggles;
	sToSend = pattern(64);
	sSent = 0;
	submit(sIn, data, request);
	run_controller();
	write_status_back();
	sController->RecoverFromHalt();
	submit(sIn, next, nextRequest);
	sToSend.resize(128, 0x5a);
	run_all();
	check(request.callbacks == 1 && request.status == B_CANCELED
			&& nextRequest.callbacks == 1 && nextRequest.status == B_OK
			&& sWrongToggles == wrongToggles,
		"the packet after a halt has the right number");
	sWrongToggles = wrongToggles;
}


static void
extra_tests()
{
	test_error();
	test_submit_during_cancel();
	test_stall();
	test_halt();
}


void (*gExtraTests)() = extra_tests;
