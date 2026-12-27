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


static void write_status_back() {}


static void
set_stopped(bool stopped)
{
	sController->fStopThreads = stopped;
}


/*!	Runs the transfer of one queue head until it has nothing to do. The
	controller copies a descriptor into the queue head, works from there, and
	writes the descriptor when it is done with it.
*/
static void
run_queue_head(ehci_qh* head)
{
	while ((head->overlay.token & EHCI_QTD_STATUS_HALTED) == 0) {
		if ((head->overlay.token & EHCI_QTD_STATUS_ACTIVE) == 0) {
			if ((head->overlay.next_phy & EHCI_ITEM_TERMINATE) != 0)
				return;
			ehci_qtd* next
				= (ehci_qtd*)(addr_t)(head->overlay.next_phy & ~0x1f);
			if ((next->token & EHCI_QTD_STATUS_ACTIVE) == 0)
				return;
			head->current_qtd_phy = head->overlay.next_phy & ~0x1f;
			head->overlay.next_phy = next->next_phy;
			head->overlay.alt_next_phy = next->alt_next_phy;
			head->overlay.token = next->token;
			head->overlay.buffer_phy[0] = next->buffer_phy[0];
		}

		uint32 token = head->overlay.token;
		const size_t length = (token >> EHCI_QTD_BYTES_SHIFT)
			& EHCI_QTD_BYTES_MASK;
		uint8* buffer = (uint8*)(addr_t)head->overlay.buffer_phy[0];
		size_t done = length;
		const bool in = ((token >> EHCI_QTD_PID_SHIFT)
			& EHCI_QTD_PID_MASK) == EHCI_QTD_PID_IN;
		const bool stalls = sStallPacket;
		sStallPacket = false;
		const bool fails = !stalls && sFailPacket > 0
			&& (size_t)sFailPacket <= (length + 63) / 64;
		if (stalls)
			done = 0;
		else if (fails) {
			// the packets before it go through
			done = (sFailPacket - 1) * 64;
			sFailPacket = 0;
			send(buffer, done);
		} else if (in) {
			done = receive(buffer, length);
			if (done == 0)
				return;
		} else
			send(buffer, length);

		bool toggle = (token & EHCI_QTD_DATA_TOGGLE) != 0;
		if (done > 0)
			toggle = count_packets(in, toggle, done);
		token &= ~EHCI_QTD_DATA_TOGGLE;
		if (toggle)
			token |= EHCI_QTD_DATA_TOGGLE;
		token -= done << EHCI_QTD_BYTES_SHIFT;
		token &= ~EHCI_QTD_STATUS_ACTIVE;
		if (fails) {
			// three tries, and no answer
			token &= ~(EHCI_QTD_ERRCOUNT_MASK << EHCI_QTD_ERRCOUNT_SHIFT);
			token |= EHCI_QTD_STATUS_TERROR;
		}
		if (fails || stalls)
			token |= EHCI_QTD_STATUS_HALTED;
		if (fails || stalls || done < length
			|| (token & EHCI_QTD_IOC) != 0) {
			release_sem(sController->fFinishTransfersSem);
		}
		head->overlay.token = token;
		((ehci_qtd*)(addr_t)head->current_qtd_phy)->token = token;
		if (done < length)
			head->overlay.next_phy = head->overlay.alt_next_phy;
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


static ehci_qh* sUnlinked;
static uint32 sUnlinkedAddress;
static bigtime_t sWaited;
static bool sFreedTooEarly;


static bool
is_freed(const ehci_qh* head)
{
	// (see Stack::FreeChunk())
	return head->this_phy != sUnlinkedAddress;
}


static void
note_wait(bigtime_t time)
{
	if (is_freed(sUnlinked))
		sFreedTooEarly = true;
	sWaited += time;
}


/*!	Cancels the last transfer of \a pipe while the controller is reading its
	queue head. Returns where the controller goes from there; \a _next is where
	it went before.
*/
static uint32
cancel_while_reading(Pipe& pipe, uint32* _next)
{
	sUnlinked = sController->fLastTransfer->queue_head;
	sUnlinkedAddress = sUnlinked->this_phy;
	*_next = sUnlinked->next_phy;
	sController->CancelQueuedTransfers(&pipe, false);
	set_stopped(false);
	sController->FinishTransfers();
	set_stopped(false);
	const uint32 next = sUnlinked->next_phy;

	sWaited = 0;
	sFreedTooEarly = false;
	sSnoozeHook = note_wait;
	run_finisher();
	sSnoozeHook = NULL;
	return next;
}


static void
extra_tests()
{
	test_error();
	test_submit_during_cancel();
	test_stall();

	static Pipe keyboard(1, Pipe::In, USB_OBJECT_INTERRUPT_PIPE);
	static Pipe mouse(2, Pipe::In, USB_OBJECT_INTERRUPT_PIPE);
	std::vector<uint8> data(8);
	Request requests[3];
	sToSend.clear();
	sSent = 0;

	submit(keyboard, data, requests[0]);
	const uint32 other = sController->fLastTransfer->queue_head->this_phy;
	submit(mouse, data, requests[1]);
	uint32 before;
	uint32 next = cancel_while_reading(mouse, &before);
	check(next == before && next == other,
		"the controller stays in the periodic list");
	check(!sFreedTooEarly && sWaited >= 1000 && is_freed(sUnlinked),
		"a queue head of that list is freed after a frame");
	cancel_while_reading(keyboard, &before);
	check(requests[0].callbacks == 1 && requests[1].callbacks == 1
			&& is_freed(sUnlinked),
		"nothing is left of the two transfers");

	submit(sIn, data, requests[2]);
	next = cancel_while_reading(sIn, &before);
	check(next == sController->fAsyncQueueHead->this_phy && sWaited == 0
			&& is_freed(sUnlinked),
		"the asynchronous list only waits for the doorbell");

	// a controller that does not answer three times
	sErrorLines = 0;
	for (int i = 0; i < 2; i++) {
		Request request;
		submit(sIn, data, request);
		sUnlinked = sController->fLastTransfer->queue_head;
		sUnlinkedAddress = sUnlinked->this_phy;
		sSilentDoorbells = 1;
		sController->CancelQueuedTransfers(&sIn, false);
		check(request.callbacks == 1, "a cancel ends without an answer");
		set_stopped(false);
		sController->FinishTransfers();
		set_stopped(false);
		sWaited = 0;
		sFreedTooEarly = false;
		sSnoozeHook = note_wait;
		sSilentDoorbells = 2;
		sController->Cleanup();
		sSnoozeHook = NULL;
		set_stopped(false);
		check(!sFreedTooEarly && sWaited > 0 && is_freed(sUnlinked),
			"the cleanup asks again until there is an answer");
	}
	check(sErrorLines == 1, "it is logged once");
}


void (*gExtraTests)() = extra_tests;
