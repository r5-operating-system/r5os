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


static int sSetups;
static int sStatusStages;
static bool sStallStatus;
// the data descriptor of a request, counted from 1, that the device refuses
static int sStallData;
// the device answers once with an empty packet
static bool sSendEmpty;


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
		const uint32 direction = descriptor->flags
			& OHCI_TD_DIRECTION_PID_MASK;
		uint32 result = OHCI_TD_CONDITION_NO_ERROR;
		if (direction == OHCI_TD_DIRECTION_PID_SETUP)
			sSetups++;
		else if (length == 0) {
			sStatusStages++;
			if (sStallStatus)
				result = OHCI_TD_CONDITION_STALL;
		} else if (direction == OHCI_TD_DIRECTION_PID_IN) {
			if (sStallData > 0 && --sStallData == 0) {
				result = OHCI_TD_CONDITION_STALL;
				done = 0;
			} else {
				done = receive(buffer, length);
				if (done == 0 && !sSendEmpty)
					return;
				if (done == 0)
					sSendEmpty = false;
			}
			if (result == OHCI_TD_CONDITION_NO_ERROR && done < length
				&& (descriptor->flags & OHCI_TD_BUFFER_ROUNDING) == 0) {
				result = OHCI_TD_CONDITION_DATA_UNDERRUN;
			}
		} else
			send(buffer, length);
		// the number is in the descriptor, or the endpoint carries it on
		const uint32 carry = OHCI_ENDPOINT_TOGGLE_CARRY;
		const uint32 toggle = descriptor->flags & OHCI_TD_TOGGLE_MASK;
		const bool first = toggle == OHCI_TD_TOGGLE_CARRY
			? (endpoint->head_physical_descriptor & carry) != 0
			: toggle == OHCI_TD_TOGGLE_1;
		// a request starts anew with each stage
		const bool isControl = (endpoint->flags & OHCI_ENDPOINT_DIRECTION_MASK)
			== OHCI_ENDPOINT_DIRECTION_DESCRIPTOR;
		const bool next = isControl ? first ^ (((done + 63) / 64) & 1)
			: count_packets(
				(endpoint->flags & OHCI_ENDPOINT_DIRECTION_IN) != 0, first,
				done);

		if (done == length)
			descriptor->buffer_physical = 0;
		else
			descriptor->buffer_physical += done;
		descriptor->flags = (descriptor->flags & ~OHCI_TD_CONDITION_CODE_MASK)
			| OHCI_TD_SET_CONDITION_CODE(result);
		endpoint->head_physical_descriptor
			= descriptor->next_physical_descriptor | (next ? carry : 0);
		// the controller uses this field for its list of what is done
		descriptor->next_physical_descriptor = 0xdeadbee0;
		if (result != OHCI_TD_CONDITION_NO_ERROR)
			endpoint->head_physical_descriptor |= OHCI_ENDPOINT_HALTED;
		// Not at once after an error, as in QEMU.
		if ((descriptor->flags & OHCI_TD_INTERRUPT_MASK)
				!= OHCI_TD_SET_DELAY_INTERRUPT(OHCI_TD_INTERRUPT_NONE)) {
			release_sem(sController->fFinishTransfersSem);
		}
	}
}


static void
run_list(ohci_endpoint_descriptor* first)
{
	for (ohci_endpoint_descriptor* endpoint = first; endpoint != NULL;
			endpoint = (ohci_endpoint_descriptor*)(addr_t)
				endpoint->next_physical_endpoint) {
		if (endpoint != first)
			run_endpoint(endpoint);
	}
}


static void
run_controller()
{
	run_list(sController->fDummyControl);
	run_list(sController->fDummyBulk);
}


static void
run_finisher()
{
	set_stopped(false);
	sController->_FinishTransfers();
	set_stopped(false);
}


static Pipe sControl(1, Pipe::Default, USB_OBJECT_CONTROL_PIPE);


static usb_request_data sRequestData = { USB_REQTYPE_DEVICE_IN, 6, 0, 0,
	20000 };


/*!	A request for 20000 bytes, that the device answers with \a length bytes. */
static void
test_request(size_t length, bool stall, const char* what)
{
	std::vector<uint8> data(20000);
	Request request;
	sToSend = pattern(length);
	sSent = 0;
	sSetups = sStatusStages = 0;
	sStallStatus = stall;
	Transfer* transfer = new Transfer(&sControl, &data[0], data.size(),
		transfer_done, &request);
	transfer->SetRequestData(&sRequestData);
	sController->SubmitTransfer(transfer);
	run_all();
	sStallStatus = false;
	const bool statusOK = stall ? request.status == B_DEV_STALLED
		: request.status == B_OK && request.length == length
			&& std::equal(sToSend.begin(), sToSend.end(), data.begin());
	check(request.callbacks == 1 && statusOK && sSetups == 1
		&& sStatusStages == 1, what);
	sController->CancelQueuedTransfers(&sControl, false);
	run_finisher();
}


/*!	The device refuses a request in its data stage. */
static void
test_data_stall(int descriptor, const char* what)
{
	std::vector<uint8> data(20000);
	Request request;
	sToSend = pattern(20000);
	sSent = 0;
	sSetups = sStatusStages = 0;
	sStallData = descriptor;
	Transfer* transfer = new Transfer(&sControl, &data[0], data.size(),
		transfer_done, &request);
	transfer->SetRequestData(&sRequestData);
	sController->SubmitTransfer(transfer);
	run_all();
	check(sStallData == 0 && request.callbacks == 1
		&& request.status == B_DEV_STALLED && sStatusStages == 0, what);
}


/*!	Two reads at once. The answer to the first one is short, and what comes
	after it is for the second one.
*/
static void
test_two_reads(size_t length, const char* what)
{
	std::vector<uint8> data(20000);
	std::vector<uint8> next(64);
	Request request;
	Request nextRequest;
	sToSend = pattern(length);
	sSent = 0;
	sSendEmpty = length == 0;
	const int wrongToggles = sWrongToggles;
	submit(sIn, data, request);
	submit(sIn, next, nextRequest);
	run_all();
	const bool first = request.callbacks == 1 && request.status == B_OK
		&& request.length == length && nextRequest.callbacks == 0;
	sToSend.resize(length + 64, 0x5a);
	run_all();
	check(first && nextRequest.callbacks == 1 && nextRequest.status == B_OK
			&& nextRequest.length == 64 && next[63] == 0x5a
			&& sWrongToggles == wrongToggles,
		what);
	sController->CancelQueuedTransfers(&sIn, false);
	run_finisher();
}


static void
extra_tests()
{
	test_two_reads(10, "two reads, one packet for the first");
	test_two_reads(100, "two reads, two packets for the first");
	test_two_reads(0, "two reads, an empty packet for the first");
	test_two_reads(8192 + 10, "two reads, the first one ends further on");
	{
		// another read waits behind the one with the short answer
		std::vector<uint8> data(20000);
		std::vector<uint8> next(64);
		Request request;
		Request nextRequest;
		sToSend = pattern(100);
		sSent = 0;
		submit(sIn, data, request);
		submit(sIn, next, nextRequest);
		run_all();
		check(request.callbacks == 1 && request.length == 100
				&& nextRequest.callbacks == 0,
			"a short answer does not end the read that waits behind it");
		sToSend.resize(164, 0x5a);
		run_all();
		check(nextRequest.callbacks == 1 && nextRequest.status == B_OK
				&& nextRequest.length == 64 && next[63] == 0x5a,
			"and that one goes on");
		sController->CancelQueuedTransfers(&sIn, false);
		run_finisher();
	}

	sController->NotifyPipeChange(&sControl, USB_CHANGE_CREATED);
	test_request(20000, false, "a large request");
	test_request(100, false, "a short answer to a large request");
	test_request(100, true, "an error at the end of that request");
	test_request(8192 + 100, false, "a short answer in the second part");
	test_request(17000, false, "a short answer in the last part");
	test_request(17000, true, "an error at the end of that request");
	sSendEmpty = true;
	test_request(0, false, "an empty answer to a large request");
	test_data_stall(1, "a request is refused in its data stage");
	test_data_stall(2, "a request is refused further on in its data stage");
	{
		// canceled after the short answer, before the status stage
		std::vector<uint8> data(20000);
		Request request;
		sToSend = pattern(100);
		sSent = 0;
		sStatusStages = 0;
		Transfer* transfer = new Transfer(&sControl, &data[0], data.size(),
			transfer_done, &request);
		transfer->SetRequestData(&sRequestData);
		sController->SubmitTransfer(transfer);
		run_controller();
		sController->CancelQueuedTransfers(&sControl, false);
		run_all();
		check(request.callbacks == 1 && request.status == B_CANCELED
				&& sStatusStages == 0,
			"a request is canceled before its status stage");
	}
	test_request(100, false, "the request after that");
}


void (*gExtraTests)() = extra_tests;
