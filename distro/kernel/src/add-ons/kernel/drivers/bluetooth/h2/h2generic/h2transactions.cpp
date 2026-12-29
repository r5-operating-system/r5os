/*
 * Copyright 2007 Oliver Ruiz Dorantes, oliver.ruiz.dorantes_at_gmail.com
 * Copyright 2008 Mika Lindqvist, monni1995_at_gmail.com
 * All rights reserved. Distributed under the terms of the MIT License.
 */


#include "h2transactions.h"

#include <bluetooth/HCI/btHCI.h>
#include <bluetooth/HCI/btHCI_event.h>
#include <bluetooth/HCI/btHCI_acl.h>

#include <ByteOrder.h>
#include <kernel.h>
#include <string.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 atomozero (RenkuOS)
// SPDX-License-Identifier: MIT
#include <lock.h>
#include <util/AutoLock.h>
// SPDX-SnippetEnd

#include "Errors.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include "h2command.h"
#include "h2voice.h"
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "h2mediatek.h"
// SPDX-SnippetEnd
#include "h2debug.h"
#include "h2generic.h"
#include "h2upper.h"
#include "h2util.h"


//#define DUMP_BUFFERS

/* Forward declaration */

void sco_tx_complete(void* cookie, status_t status, void* data, size_t actual_len);
void sco_rx_complete(void* cookie, status_t status, void* data, size_t actual_len);
void acl_tx_complete(void* cookie, status_t status, void* data, size_t actual_len);
void acl_rx_complete(void* cookie, status_t status, void* data, size_t actual_len);
void command_complete(void* cookie, status_t status, void* data, size_t actual_len);
void event_complete(void* cookie, status_t status, void* data, size_t actual_len);


static status_t
assembly_rx(bt_usb_dev* bdev, bt_packet_t type, void* data, int count)
{
	bdev->stat.bytesRX += count;

	return btDevices->PostTransportPacket(bdev->hdev, type, data, count);

}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-License-Identifier: MIT
// From air/OS 59969a7993 by jmgasper. The driver keeps exactly one receive
// transfer queued per endpoint. One that failed (a CRC error on a noisy bus,
// a stall) was not queued again, so no events or ACL data came until the
// radio was opened again. A failed transfer is queued again now; a stall is
// cleared in the device first. After 16 failures in a row the endpoint is
// given up, with a log line.
static const int32 kMaxReceiveErrors = 16;
static int32 sReceiveErrors[MAX_BT_GENERIC_USB_DEVICES][2];
	// [device][0: events, 1: ACL], failures in a row


struct halt_request {
	bt_usb_dev*	bdev;
	void*		buffer;
	bool		events;
};


static int32&
receive_errors(bt_usb_dev* bdev, bool events)
{
	static int32 sNoSlot;
	if (bdev->num < 0 || bdev->num >= MAX_BT_GENERIC_USB_DEVICES)
		return sNoSlot;
	return sReceiveErrors[bdev->num][events ? 0 : 1];
}


static void
resubmit_receive(bt_usb_dev* bdev, bool events, void* buffer)
{
	status_t error;
	if (events) {
		error = usb->queue_interrupt(bdev->intr_in_ep->handle, buffer,
			max_c(HCI_MAX_EVENT_SIZE, bdev->max_packet_size_intr_in),
			event_complete, bdev);
	} else {
		error = usb->queue_bulk(bdev->bulk_in_ep->handle, buffer,
			max_c(HCI_MAX_FRAME_SIZE, bdev->max_packet_size_bulk_in),
			acl_rx_complete, bdev);
	}
	if (error != B_OK) {
		reuse_room(events ? &bdev->eventRoom : &bdev->aclRoom, buffer);
		bdev->stat.rejectedRX++;
		ERROR("%s: RX %s resubmittion failed %s\n", __func__,
			events ? "event" : "acl", strerror(error));
	} else {
		bdev->stat.acceptedRX++;
	}
}


static void
halt_cleared(void* cookie, status_t status, void* data, size_t actualLength)
{
	halt_request* request = (halt_request*)cookie;
	bt_usb_dev* bdev = request->bdev;
	void* buffer = request->buffer;
	bool events = request->events;
	free(request);

	if (status == B_CANCELED) {
		// The device is going away and may be gone already. Nothing uses
		// the buffer again.
		free(buffer);
		return;
	}

	if (status != B_OK) {
		ERROR("%s: the %s endpoint could not be cleared: %s\n", __func__,
			events ? "event" : "ACL", strerror(status));
	}

	if ((bdev->state & RUNNING) == 0) {
		// Closed meanwhile: its rooms were emptied, and a buffer given back
		// now would be listed twice after the next open.
		free(buffer);
		return;
	}

	// Even when clearing failed: the next failure counts too, and the count
	// gives the endpoint up in the end.
	resubmit_receive(bdev, events, buffer);
}


// A receive transfer failed. Returns whether to queue it again now; when not,
// the buffer is taken care of: it waits for the endpoint's halt to be
// cleared, or the endpoint is given up.
static bool
receive_failed(bt_usb_dev* bdev, bool events, void* buffer, status_t status)
{
	int32& errors = receive_errors(bdev, events);
	const usb_endpoint_info* endpoint
		= events ? bdev->intr_in_ep : bdev->bulk_in_ep;

	bdev->stat.errorRX++;

	if (++errors > kMaxReceiveErrors) {
		ERROR("%s: %" B_PRId32 " %s transfers failed in a row (the last: "
			"%s), no longer receiving\n", __func__, errors - 1,
			events ? "event" : "ACL", strerror(status));
		reuse_room(events ? &bdev->eventRoom : &bdev->aclRoom, buffer);
		return false;
	}

	if (status != B_DEV_STALLED) {
		// A CRC error or babble: the host controller recovers the endpoint
		// (xhci.cpp), so the transfer is queued again. Said once per run of
		// errors, so a receive path that stops is never silent.
		if (errors == 1) {
			ERROR("%s: a %s transfer failed (%s); receiving again\n",
				__func__, events ? "event" : "ACL", strerror(status));
		}
		return true;
	}

	// The device halted the endpoint, and it stays halted until the host
	// clears that: receiving again at once would only stall again. Clear
	// it, and receive again once that is done. This runs on the host
	// controller's completion thread, which must not wait.
	halt_request* request = (halt_request*)malloc(sizeof(halt_request));
	if (request == NULL)
		return true;
	request->bdev = bdev;
	request->buffer = buffer;
	request->events = events;

	status_t error = usb->queue_request(bdev->dev,
		USB_REQTYPE_STANDARD | USB_REQTYPE_ENDPOINT_OUT,
		USB_REQUEST_CLEAR_FEATURE, USB_FEATURE_ENDPOINT_HALT,
		endpoint->descr->endpoint_address, 0, NULL, halt_cleared, request);
	if (error != B_OK) {
		ERROR("%s: clearing the %s endpoint's halt failed: %s\n", __func__,
			events ? "event" : "ACL", strerror(error));
		free(request);
		return true;
	}

	return false;
}
// SPDX-SnippetEnd


#if 0
#pragma mark --- RX Complete ---
#endif

void
event_complete(void* cookie, status_t status, void* data, size_t actual_len)
{
	bt_usb_dev* bdev = (bt_usb_dev*)cookie;
	// bt_usb_dev* bdev = fetch_device(cookie, 0); -> safer / slower option
	status_t error;

	TRACE("%s: cookie@%p status=%s len=%" B_PRIuSIZE "\n", __func__, cookie,
		strerror(status), actual_len);

	if (bdev == NULL)
		return;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	if (status == B_CANCELED || (bdev->state & RUNNING) == 0)
		return; // or not running anymore...

	// A failed transfer is queued again too (receive_failed()).
	if (status != B_OK) {
		if (!receive_failed(bdev, true, data, status))
			return;
		goto resubmit;
	}
	receive_errors(bdev, true) = 0;

	// An empty answer ends nothing: queue the transfer again.
	if (actual_len == 0)
		goto resubmit;
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// Late answers to commands that already timed out are taken out, event
	// by event (h2command.h). What is left can be nothing: only a late
	// answer, or the start of an event that the next transfer completes.
	{
		size_t size;
		const uint8* events = h2_command_events(bdev, (const uint8*)data,
			actual_len, &size);
		// What Linux drops for a MediaTek radio (h2mediatek.h).
		if (size != 0 && mediatek_filtered_event(bdev, events, size))
			size = 0;
		// Whether the radio reports a device's page at all (#5549): on
		// stick 1 of GPU round 1 a DualSense pressed back on reached
		// bluetooth_server only once, and its log cannot tell a page the
		// radio never heard from an event lost on the way up. Both events
		// are rare and carry no address here.
		if (size >= 12 && events[0] == HCI_EVENT_CONN_REQUEST
			&& events[1] == 10) {
			ERROR("%s: the radio reports a connection request (link type"
				" %#x)\n", __func__, events[11]);
		} else if (size >= 13 && events[0] == HCI_EVENT_CONN_COMPLETE
			&& events[1] == 11) {
			ERROR("%s: the radio reports a connection complete (status %#x,"
				" link type %#x)\n", __func__, events[2], events[11]);
		}
		if (size != 0) {
			// Step 7c: a voice link that comes or goes (only with bt_voice;
			// it only reads the bytes).
			if (h2_voice_enabled())
				h2_voice_event_bytes(bdev, events, size);
			if (assembly_rx(bdev, BT_EVENT, (void*)events, size) == B_OK) {
				// A received event; this counted as sent.
				bdev->stat.successfulRX++;
			} else {
				bdev->stat.errorRX++;
			}
		}
	}
	// SPDX-SnippetEnd

resubmit:

	error = usb->queue_interrupt(bdev->intr_in_ep->handle, data,
		max_c(HCI_MAX_EVENT_SIZE, bdev->max_packet_size_intr_in),
		event_complete, bdev);

	if (error != B_OK) {
		reuse_room(&bdev->eventRoom, data);
		bdev->stat.rejectedRX++;
		ERROR("%s: RX event resubmittion failed %s\n", __func__,
			strerror(error));
	} else {
		bdev->stat.acceptedRX++;
	}
}


void
acl_rx_complete(void* cookie, status_t status, void* data, size_t actual_len)
{
	bt_usb_dev* bdev = (bt_usb_dev*)cookie;
	// bt_usb_dev* bdev = fetch_device(cookie, 0); -> safer / slower option
	status_t error;

	if (bdev == NULL)
		return;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	if (status == B_CANCELED || (bdev->state & RUNNING) == 0)
		return; // or not running anymore...

	// A failed transfer is queued again too (receive_failed()).
	if (status != B_OK) {
		if (!receive_failed(bdev, false, data, status))
			return;
		goto resubmit;
	}
	receive_errors(bdev, false) = 0;

	// An empty answer ends nothing: queue the transfer again.
	if (actual_len == 0)
		goto resubmit;
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// MediaTek firmware logs and dumps are no link's data (h2mediatek.h).
	// Passed on, an unknown handle makes the stack add a connection for it.
	if (mediatek_diagnostic_acl(bdev, (const uint8*)data, actual_len))
		goto resubmit;
	// SPDX-SnippetEnd

	if (assembly_rx(bdev, BT_ACL, data, actual_len) == B_OK) {
		bdev->stat.successfulRX++;
	} else {
		bdev->stat.errorRX++;
	}

resubmit:

	error = usb->queue_bulk(bdev->bulk_in_ep->handle, data,
		max_c(HCI_MAX_FRAME_SIZE, bdev->max_packet_size_bulk_in),
		acl_rx_complete, (void*) bdev);

	if (error != B_OK) {
		reuse_room(&bdev->aclRoom, data);
		bdev->stat.rejectedRX++;
		ERROR("%s: RX acl resubmittion failed %s\n", __func__, strerror(error));
	} else {
		bdev->stat.acceptedRX++;
	}
}


void
sco_rx_complete(void* cookie, status_t status, void* data, size_t actual_len)
{
	sco_rx_transfer_t* ctx = (sco_rx_transfer_t*)cookie;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	if (status == B_CANCELED)
		return;
	// SPDX-SnippetEnd

	if (ctx == NULL)
		return;

	bt_usb_dev* bdev = ctx->bdev;
	status_t error;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	if ((bdev->state & RUNNING) == 0)
	// SPDX-SnippetEnd
		return;

	size_t packetSize = bdev->max_packet_size_iso_in;

	if (status != B_OK || actual_len == 0)
		goto resubmit;
	{
		bool frame_errors = false;
		uint8* frame_ptr = (uint8*)data;

		for (uint32 i = 0; i < SCO_PACKETS_PER_BUFFER; i++) {
			if (ctx->descriptors[i].status == B_OK && ctx->descriptors[i].actual_length > 0) {
				if (assembly_rx(bdev, BT_SCO, frame_ptr, ctx->descriptors[i].actual_length) != B_OK)
					frame_errors = true;
			}
			frame_ptr += packetSize;
		}

		if (!frame_errors)
			bdev->stat.successfulRX++;
		else
			bdev->stat.errorRX++;
	}

resubmit:

	for (uint32 i = 0; i < SCO_PACKETS_PER_BUFFER; i++) {
		ctx->descriptors[i].request_length = packetSize;
		ctx->descriptors[i].actual_length = 0;
		ctx->descriptors[i].status = B_OK;
	}

	uint32 startingFrame = 0;
	error = usb->queue_isochronous(bdev->iso_in_ep->handle, data,
		SCO_PACKETS_PER_BUFFER * packetSize, ctx->descriptors, SCO_PACKETS_PER_BUFFER,
		&startingFrame, USB_ISO_ASAP, sco_rx_complete, (void*)ctx);

	if (error != B_OK) {
		reuse_room(&bdev->scoRoom, ctx);
		bdev->stat.rejectedRX++;
		ERROR("%s: RX sco resubmittion failed %s\n", __func__, strerror(error));
	} else {
		bdev->stat.acceptedRX++;
	}
}


#if 0
#pragma mark --- RX ---
#endif

status_t
submit_rx_event(bt_usb_dev* bdev)
{
	size_t size = max_c(HCI_MAX_EVENT_SIZE, bdev->max_packet_size_intr_in);
	void* buf = alloc_room(&bdev->eventRoom, size);
	status_t status;

	if (buf == NULL)
		return ENOMEM;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	receive_errors(bdev, true) = 0;
	// SPDX-SnippetEnd

	status = usb->queue_interrupt(bdev->intr_in_ep->handle,	buf, size,
		event_complete, (void*)bdev);

	if (status != B_OK) {
		reuse_room(&bdev->eventRoom, buf); // reuse allocated one
		bdev->stat.rejectedRX++;
	} else {
		bdev->stat.acceptedRX++;
		TRACE("%s: Accepted RX Event %d\n", __func__, bdev->stat.acceptedRX);
	}

	return status;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 atomozero (RenkuOS)
// SPDX-License-Identifier: MIT
static void acl_tx_reset(bt_usb_dev* bdev);
// SPDX-SnippetEnd


status_t
submit_rx_acl(bt_usb_dev* bdev)
{
	size_t size = max_c(HCI_MAX_FRAME_SIZE, bdev->max_packet_size_bulk_in);
	void* buf = alloc_room(&bdev->aclRoom, size);
	status_t status;

	if (buf == NULL)
		return ENOMEM;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	receive_errors(bdev, false) = 0;
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 atomozero (RenkuOS)
	// SPDX-License-Identifier: MIT
	acl_tx_reset(bdev);
	// SPDX-SnippetEnd

	status = usb->queue_bulk(bdev->bulk_in_ep->handle, buf, size,
		acl_rx_complete, bdev);

	if (status != B_OK) {
		reuse_room(&bdev->aclRoom, buf); // reuse allocated
		bdev->stat.rejectedRX++;
	} else {
		bdev->stat.acceptedRX++;
	}

	return status;
}


status_t
submit_rx_sco(bt_usb_dev* bdev)
{

	size_t packetSize = bdev->max_packet_size_iso_in;
	if (packetSize == 0)
		return B_ERROR;

	size_t dataSize = SCO_PACKETS_PER_BUFFER * packetSize;
	size_t roomSize = sizeof(sco_rx_transfer_t) + dataSize;

	sco_rx_transfer_t* ctx = (sco_rx_transfer_t*)alloc_room(&bdev->scoRoom, roomSize);
	if (ctx == NULL)
		return B_NO_MEMORY;

	ctx->bdev = bdev;

	for (uint32 i = 0; i < SCO_PACKETS_PER_BUFFER; i++) {
		ctx->descriptors[i].request_length = packetSize;
		ctx->descriptors[i].actual_length = 0;
		ctx->descriptors[i].status = B_OK;
	}

	void* dataBuffer = (uint8*)ctx + sizeof(sco_rx_transfer_t);

	uint32 startingFrame = 0;
	status_t status
		= usb->queue_isochronous(bdev->iso_in_ep->handle, dataBuffer, dataSize, ctx->descriptors,
			SCO_PACKETS_PER_BUFFER, &startingFrame, USB_ISO_ASAP, sco_rx_complete, ctx);

	if (status != B_OK) {
		reuse_room(&bdev->scoRoom, ctx);
		bdev->stat.rejectedRX++;
	} else {
		bdev->stat.acceptedRX++;
	}

	return status;
}


#if 0
#pragma mark --- TX Complete ---
#endif

void
command_complete(void* cookie, status_t status, void* data, size_t actual_len)
{
	snet_buffer* snbuf = (snet_buffer*)cookie;
	bt_usb_dev* bdev = (bt_usb_dev*)snb_cookie(snbuf);

	TRACE("%s: len = %" B_PRIuSIZE " @%p\n", __func__, actual_len, data);

	if (status == B_OK) {
		bdev->stat.successfulTX++;
		bdev->stat.bytesTX += actual_len;
	} else {
		bdev->stat.errorTX++;
		// the packet has been lost, too late to requeue it
	}

	snb_park(&bdev->snetBufferRecycleTrash, snbuf);

#ifdef BT_RESCHEDULING_AFTER_COMPLETITIONS
	// TODO: check just the empty queues
	schedTxProcessing(bdev);
#endif
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 atomozero (RenkuOS)
// SPDX-License-Identifier: MIT
// After RenkuOS ef86c203f6 and b95df95386 by atomozero. An ACL packet the
// radio refused with a stall is not lost, and neither is the order of what
// follows it: the packets already queued behind it stall too (the device's
// endpoint stays halted until the host clears it), and are held in the order
// they were sent. So is every packet sent meanwhile. Once nothing is in
// flight any more the halt is cleared, and the held packets go out again in
// that order. After three rounds of stalls in a row they are dropped. All
// of it asynchronous: the completions run on the USB completion thread.
static const int32 kMaxACLStallRounds = 3;
static const int32 kMaxHeldACL = 64;

struct acl_tx_state {
	bt_usb_dev*	bdev;
	net_buffer*	held[kMaxHeldACL];
	int32		heldCount;
	int32		inFlight;
	int32		stallRounds;
	bool		holding;
	bool		clearing;
};

static acl_tx_state sACLTx[MAX_BT_GENERIC_USB_DEVICES];
static mutex sACLTxLock = MUTEX_INITIALIZER("h2generic acl tx");


static acl_tx_state*
acl_tx_state_of(bt_usb_dev* bdev)
{
	if (bdev->num < 0 || bdev->num >= MAX_BT_GENERIC_USB_DEVICES)
		return NULL;
	return sACLTx + bdev->num;
}


// Called with sACLTxLock held.
static void
acl_tx_drop_held(acl_tx_state* state, const char* why)
{
	if (state->heldCount > 0) {
		ERROR("%s: %" B_PRId32 " ACL packets dropped (%s)\n", __func__,
			state->heldCount, why);
	}
	for (int32 i = 0; i < state->heldCount; i++)
		nb_destroy(state->held[i]);
	state->heldCount = 0;
	state->holding = false;
}


// Called with sACLTxLock held. Takes nbuf.
static void
acl_tx_hold(acl_tx_state* state, net_buffer* nbuf)
{
	if (state->heldCount >= kMaxHeldACL) {
		ERROR("%s: ACL packet of %" B_PRIu32 " bytes lost: %" B_PRId32
			" already wait for the halt to be cleared\n", __func__,
			nbuf->size, state->heldCount);
		nb_destroy(nbuf);
		return;
	}
	state->held[state->heldCount++] = nbuf;
}


static void acl_tx_halt_cleared(void* cookie, status_t status, void* data,
	size_t actualLength);
void acl_tx_complete(void* cookie, status_t status, void* data,
	size_t actual_len);


// Called with sACLTxLock held: clear the halt once nothing is in flight.
static void
acl_tx_clear_when_idle(acl_tx_state* state)
{
	bt_usb_dev* bdev = state->bdev;
	if (!state->holding || state->clearing || state->inFlight > 0)
		return;
	if (bdev == NULL || (bdev->state & RUNNING) == 0) {
		acl_tx_drop_held(state, "the radio is closing");
		return;
	}
	state->clearing = true;
	status_t error = usb->queue_request(bdev->dev,
		USB_REQTYPE_STANDARD | USB_REQTYPE_ENDPOINT_OUT,
		USB_REQUEST_CLEAR_FEATURE, USB_FEATURE_ENDPOINT_HALT,
		bdev->bulk_out_ep->descr->endpoint_address, 0, NULL,
		acl_tx_halt_cleared, (void*)(addr_t)bdev->num);
	if (error != B_OK) {
		state->clearing = false;
		ERROR("%s: clearing the ACL out endpoint's halt failed: %s\n",
			__func__, strerror(error));
		acl_tx_drop_held(state, "the halt stays");
	}
}


// Called with sACLTxLock held. Takes nbuf, also when it fails.
static status_t
acl_tx_queue(acl_tx_state* state, bt_usb_dev* bdev, net_buffer* nbuf)
{
	state->inFlight++;
	status_t error = usb->queue_bulk(bdev->bulk_out_ep->handle,
		nb_get_whole_buffer(nbuf), nbuf->size, acl_tx_complete, nbuf);
	if (error != B_OK)
		state->inFlight--;
	return error;
}


static void
acl_tx_halt_cleared(void* cookie, status_t status, void* data,
	size_t actualLength)
{
	const addr_t index = (addr_t)cookie;
	if (index >= MAX_BT_GENERIC_USB_DEVICES)
		return;
	MutexLocker locker(sACLTxLock);
	acl_tx_state* state = sACLTx + index;
	state->clearing = false;
	bt_usb_dev* bdev = state->bdev;
	if (status == B_CANCELED || bdev == NULL
		|| (bdev->state & RUNNING) == 0) {
		acl_tx_drop_held(state, "the radio is closing");
		return;
	}
	if (status != B_OK) {
		ERROR("%s: the ACL out endpoint could not be cleared: %s\n",
			__func__, strerror(status));
	}
	if (++state->stallRounds > kMaxACLStallRounds) {
		acl_tx_drop_held(state, "refused three times");
		state->stallRounds = 0;
		return;
	}

	// In the order they were sent. A packet that stalls again starts the
	// next round; the ones queued after it follow it into the hold.
	const int32 count = state->heldCount;
	state->heldCount = 0;
	state->holding = false;
	ERROR("%s: the ACL out halt is cleared; sending %" B_PRId32 " held"
		" packets again (round %" B_PRId32 ")\n", __func__, count,
		state->stallRounds);
	for (int32 i = 0; i < count; i++) {
		net_buffer* nbuf = state->held[i];
		if (state->holding) {
			acl_tx_hold(state, nbuf);
			continue;
		}
		status_t error = acl_tx_queue(state, bdev, nbuf);
		if (error != B_OK) {
			ERROR("%s: ACL packet of %" B_PRIu32 " bytes lost: %s\n",
				__func__, nbuf->size, strerror(error));
			nb_destroy(nbuf);
		}
	}
}


// A new session of the radio: nothing held, nothing in flight.
static void
acl_tx_reset(bt_usb_dev* bdev)
{
	acl_tx_state* state = acl_tx_state_of(bdev);
	if (state == NULL)
		return;
	MutexLocker locker(sACLTxLock);
	acl_tx_drop_held(state, "the radio was opened again");
	state->bdev = bdev;
	state->inFlight = 0;
	state->stallRounds = 0;
	state->clearing = false;
}
// SPDX-SnippetEnd


void
acl_tx_complete(void* cookie, status_t status, void* data, size_t actual_len)
{
	net_buffer* nbuf = (net_buffer*)cookie;
	bt_usb_dev* bdev = GET_DEVICE(nbuf);

	//debugf("fetched=%p type %lx %p\n", bdev, nbuf->type, data);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 atomozero (RenkuOS)
	// SPDX-License-Identifier: MIT
	// A refused packet is held, with everything behind it, until the halt
	// is cleared (acl_tx_halt_cleared()).
	acl_tx_state* state = acl_tx_state_of(bdev);
	if (state != NULL) {
		MutexLocker locker(sACLTxLock);
		if (state->inFlight > 0)
			state->inFlight--;
		if (status == B_OK) {
			state->stallRounds = 0;
		} else if (status == B_DEV_STALLED && (bdev->state & RUNNING) != 0) {
			bdev->stat.errorTX++;
			if (!state->holding) {
				ERROR("%s: the radio refused an ACL packet of %" B_PRIu32
					" bytes; holding the ACL data until its halt is"
					" cleared\n", __func__, nbuf->size);
			}
			state->holding = true;
			acl_tx_hold(state, nbuf);
			acl_tx_clear_when_idle(state);
			return;
		}
		acl_tx_clear_when_idle(state);
	}
	// SPDX-SnippetEnd

	if (status == B_OK) {
		bdev->stat.successfulTX++;
		bdev->stat.bytesTX += actual_len;
	} else {
		bdev->stat.errorTX++;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 atomozero (RenkuOS)
		// SPDX-License-Identifier: MIT
		ERROR("%s: ACL packet of %" B_PRIu32 " bytes lost: %s\n", __func__,
			nbuf->size, strerror(status));
		// SPDX-SnippetEnd
	}

	nb_destroy(nbuf);

#ifdef BT_RESCHEDULING_AFTER_COMPLETITIONS
	schedTxProcessing(bdev);
#endif
}


void
sco_tx_complete(void* cookie, status_t status, void* data, size_t actual_len)
{
	sco_tx_transfer_t* transfer = (sco_tx_transfer_t*)cookie;
	bt_usb_dev* bdev = transfer->bdev;

	if (status == B_OK) {
		bdev->stat.successfulTX++;
		bdev->stat.bytesTX += actual_len;
	} else {
		bdev->stat.errorTX++;
	}

	nb_destroy(transfer->nbuf);

	free(transfer->packet_descriptors);
	free(transfer);

#ifdef BT_RESCHEDULING_AFTER_COMPLETITIONS
	schedTxProcessing(bdev);
#endif
}

#if 0
#pragma mark --- TX ---
#endif

status_t
submit_tx_command(bt_usb_dev* bdev, snet_buffer* snbuf)
{
	uint8 bRequestType = bdev->ctrl_req;
	uint8 bRequest = 0;
	uint16 wIndex = 0;
	uint16 value = 0;
	uint16 wLength = B_HOST_TO_LENDIAN_INT16(snb_size(snbuf));
	status_t error;

	if ((bdev->state & RUNNING) == 0) {
		return B_DEV_NOT_READY;
	}

	// set cookie
	snb_set_cookie(snbuf, bdev);

	TRACE("%s: @%p\n", __func__, snb_get(snbuf));

	error = usb->queue_request(bdev->dev, bRequestType, bRequest,
		value, wIndex, wLength,	snb_get(snbuf),
		command_complete, (void*) snbuf);

	if (error != B_OK) {
		bdev->stat.rejectedTX++;
	} else {
		bdev->stat.acceptedTX++;
	}

	return error;
}


status_t
submit_tx_acl(bt_usb_dev* bdev, net_buffer* nbuf)
{
	status_t error;

	// set cookie
	SET_DEVICE(nbuf, bdev->hdev);

	if ((bdev->state & RUNNING) == 0) {
		return B_DEV_NOT_READY;
	}
	/*
	debugf("### Outgoing ACL: len = %ld\n", nbuf->size);
	for (uint32 index = 0 ; index < nbuf->size; index++ ) {
		dprintf("%x:",((uint8*)nb_get_whole_buffer(nbuf))[index]);
	}
	*/

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 atomozero (RenkuOS)
	// SPDX-License-Identifier: MIT
	// While a refused packet waits for its halt to be cleared, this one
	// waits behind it, so the radio gets them in order.
	acl_tx_state* state = acl_tx_state_of(bdev);
	if (state != NULL) {
		MutexLocker locker(sACLTxLock);
		if (state->holding) {
			acl_tx_hold(state, nbuf);
			bdev->stat.acceptedTX++;
			return B_OK;
		}
		error = acl_tx_queue(state, bdev, nbuf);
	} else {
		error = usb->queue_bulk(bdev->bulk_out_ep->handle,
			nb_get_whole_buffer(nbuf), nbuf->size, acl_tx_complete,
			(void*)nbuf);
	}
	// SPDX-SnippetEnd

	if (error != B_OK) {
		bdev->stat.rejectedTX++;
	} else {
		bdev->stat.acceptedTX++;
	}

	return error;
}


status_t
submit_tx_sco(bt_usb_dev* bdev, net_buffer* nbuf)
{
	status_t error;

	if ((bdev->state & RUNNING) == 0)
		return B_DEV_NOT_READY;

	SET_DEVICE(nbuf, bdev->hdev);

	size_t maxPacketSize = bdev->max_packet_size_iso_out;
	if (maxPacketSize == 0)
		return B_ERROR;

	uint32 packetCount = (nbuf->size + maxPacketSize - 1) / maxPacketSize;

	sco_tx_transfer_t* transfer = (sco_tx_transfer_t*)malloc(sizeof(sco_tx_transfer_t));
	usb_iso_packet_descriptor* descriptors
		= (usb_iso_packet_descriptor*)malloc(sizeof(usb_iso_packet_descriptor) * packetCount);

	if (transfer == NULL || descriptors == NULL) {
		free(transfer);
		free(descriptors);
		return B_NO_MEMORY;
	}

	size_t remaining = nbuf->size;
	for (uint32 i = 0; i < packetCount; i++) {
		descriptors[i].request_length = (remaining > maxPacketSize) ? maxPacketSize : remaining;
		descriptors[i].actual_length = 0;
		descriptors[i].status = B_OK;

		remaining -= descriptors[i].request_length;
	}


	transfer->bdev = bdev;
	transfer->nbuf = nbuf;
	transfer->packet_descriptors = descriptors;

	uint32 startingFrameNumber = 0;
	error = usb->queue_isochronous(bdev->iso_out_ep->handle, nb_get_whole_buffer(nbuf), nbuf->size,
		descriptors, packetCount, &startingFrameNumber, USB_ISO_ASAP, sco_tx_complete,
		(void*)transfer);

	if (error != B_OK) {
		free(descriptors);
		free(transfer);
		bdev->stat.rejectedTX++;
	} else {
		bdev->stat.acceptedTX++;
	}

	return error;
}
