/*
 * Copyright 2008, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Oliver Ruiz Dorantes, oliver.ruiz.dorantes_at_gmail.com
 */

#include <new>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include <KernelExport.h>
#include <lock.h>
#include <SupportDefs.h>
#include <util/AutoLock.h>
#include <util/DoublyLinkedList.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <stddef.h>
#include <util/list.h>
// SPDX-SnippetEnd

#include <net_buffer.h>
#include <net_device.h>
#include <net_stack.h>
#include <NetBufferUtilities.h>

#include <btDebug.h>
#include <btCoreData.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <R5BluetoothLE.h>
// SPDX-SnippetEnd
#include <btModules.h>
#include <CodeHandler.h>
#define KERNEL_LAND
#include <PortListener.h>
#undef KERNEL_LAND

#include <bluetooth/HCI/btHCI.h>
#include <bluetooth/HCI/btHCI_acl.h>
#include <bluetooth/HCI/btHCI_command.h>
#include <bluetooth/HCI/btHCI_event.h>
#include <bluetooth/HCI/btHCI_transport.h>
#include <bluetooth/HCI/btHCI_sco.h>
#include <bluetooth/bdaddrUtils.h>

#include "acl.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include "hci_assemble.h"
// SPDX-SnippetEnd


int32 api_version = B_CUR_DRIVER_API_VERSION;


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// 128 messages: the transport writes here from its USB completions without
// waiting (PostTransportPacket()), so a full port drops packets instead of
// holding up the USB controller. 24 filled up whenever the server was slow.
typedef PortListener<void,
	HCI_MAX_FRAME_SIZE, // Event Body can hold max 255 + 2 header
	128
	> BluetoothRawDataPort;
// SPDX-SnippetEnd


// Modules references
net_buffer_module_info* gBufferModule = NULL;
struct bluetooth_core_data_module_info* btCoreData = NULL;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// Recursive: the RX thread holds it while a packet is assembled and posted,
// and that path may look a device up again.
static recursive_lock sListLock;
// SPDX-SnippetEnd
static sem_id sLinkChangeSemaphore;
static DoublyLinkedList<bluetooth_device> sDeviceList;

BluetoothRawDataPort* BluetoothRXPort;

// forward declarations
status_t HciPacketHandler(void* data, int32 code, size_t size);


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-License-Identifier: MIT
// From air/OS 59969a7993, 341e51c799 and 1fa2d28f58 by jmgasper, fitted to
// R5's PostACL() and kept per radio here instead of in bluetooth_device.
// The receive port, written without waiting, and the packets dropped
// because it was full.
static port_id sRXPort = -1;
static int32 sRXDropped = 0;

// Host to controller ACL flow control (Core 6.0, Vol 4, Part E, 4.1.1): the
// controller has a fixed number of ACL data buffers and gives them back with
// Number Of Completed Packets events. Sending more than it has room for
// loses data. Fragments wait here in order until there is a buffer. Until
// the counts are known (no Read Buffer Size answer seen yet) everything
// goes straight through, as before. One per radio, by hci id.
#define R5_ACL_MAX_RADIOS		8
#define R5_ACL_LE_FLAG			0x10000
	// in a queued fragment's type, next to its handle

struct r5_acl_flow {
	mutex		lock;
	int32		aclMax;
		// -1: not known, no flow control
	int32		aclFree;
	int32		leMax;
		// 0: LE links use the ACL buffers
	int32		leFree;
	bigtime_t	aclExhausted;
	bigtime_t	leExhausted;
	struct list	queue;
	int32		queued;
	struct {
		uint16	handle;
		bool	le;
		int32	count;
	}			outstanding[16];
};

static r5_acl_flow sACLFlow[R5_ACL_MAX_RADIOS];
static const int32 kMaxQueuedFragments = 1024;
static const bigtime_t kCreditStallTimeout = 10000000;


static r5_acl_flow*
r5_acl_flow_of(hci_id index)
{
	const int slot = (int)index - HCI_DEVICE_INDEX_OFFSET;
	return slot >= 0 && slot < R5_ACL_MAX_RADIOS ? &sACLFlow[slot] : NULL;
}


static void
r5_acl_flow_reset(r5_acl_flow* flow)
{
	flow->aclMax = flow->aclFree = -1;
	flow->leMax = flow->leFree = 0;
	flow->aclExhausted = flow->leExhausted = 0;
	list_init_etc(&flow->queue, offsetof(net_buffer, link));
	flow->queued = 0;
	memset(flow->outstanding, 0, sizeof(flow->outstanding));
}


static int32
r5_acl_outstanding_slot(r5_acl_flow* flow, uint16 handle, bool create,
	bool le)
{
	int32 empty = -1;
	for (int32 i = 0; i < (int32)B_COUNT_OF(flow->outstanding); i++) {
		if (flow->outstanding[i].count > 0
			&& flow->outstanding[i].handle == handle)
			return i;
		if (flow->outstanding[i].count == 0 && empty < 0)
			empty = i;
	}
	if (create && empty >= 0) {
		flow->outstanding[empty].handle = handle;
		flow->outstanding[empty].le = le;
	}
	return create ? empty : -1;
}


static void
r5_acl_return_credits(r5_acl_flow* flow, bool le, int32 count)
{
	if (le && flow->leMax > 0) {
		flow->leFree = min_c(flow->leFree + count, flow->leMax);
		flow->leExhausted = 0;
	} else {
		flow->aclFree = min_c(flow->aclFree + count, flow->aclMax);
		flow->aclExhausted = 0;
	}
}


static void
r5_acl_drop_queued(r5_acl_flow* flow, uint16 handle, bool all)
{
	net_buffer* frame = (net_buffer*)list_get_first_item(&flow->queue);
	while (frame != NULL) {
		net_buffer* next = (net_buffer*)list_get_next_item(&flow->queue,
			frame);
		if (all || (frame->type & 0x0fff) == handle) {
			list_remove_item(&flow->queue, frame);
			flow->queued--;
			gBufferModule->free(frame);
		}
		frame = next;
	}
}


// Sends queued fragments while the controller has buffers for them. A
// fragment whose pool is empty holds back the rest of that pool, which
// keeps each link's fragments in order; the other pool may go on.
static void
r5_acl_drain(bluetooth_device* device, r5_acl_flow* flow)
{
	ASSERT_LOCKED_MUTEX(&flow->lock);

	const bigtime_t now = system_time();
	bool aclBlocked = false;
	bool leBlocked = false;
	net_buffer* frame = (net_buffer*)list_get_first_item(&flow->queue);
	while (frame != NULL) {
		net_buffer* next = (net_buffer*)list_get_next_item(&flow->queue,
			frame);
		const uint16 handle = frame->type & 0x0fff;
		const bool le = (frame->type & R5_ACL_LE_FLAG) != 0;
		const bool lePool = le && flow->leMax > 0;
		bool& blocked = lePool ? leBlocked : aclBlocked;
		int32& available = lePool ? flow->leFree : flow->aclFree;
		bigtime_t& exhausted = lePool ? flow->leExhausted
			: flow->aclExhausted;

		if (!blocked && available <= 0 && exhausted != 0
			&& now - exhausted > kCreditStallTimeout) {
			// No buffer came back for a long time while data waits: most
			// likely a Number Of Completed Packets event was lost. Carry on
			// rather than stall the links for good.
			dprintf("bluetooth: hci %" B_PRId32 " gave no %s buffers back"
				" for %" B_PRId64 " ms, assuming they are free\n",
				device->index, lePool ? "LE" : "ACL",
				(now - exhausted) / 1000);
			for (int32 i = 0; i < (int32)B_COUNT_OF(flow->outstanding);
					i++) {
				if (flow->outstanding[i].count > 0
					&& (flow->outstanding[i].le && flow->leMax > 0)
						== lePool)
					flow->outstanding[i].count = 0;
			}
			available = lePool ? flow->leMax : flow->aclMax;
			exhausted = 0;
		}

		if (blocked || available <= 0) {
			if (available <= 0 && exhausted == 0)
				exhausted = now;
			blocked = true;
			frame = next;
			continue;
		}

		const int32 slot = r5_acl_outstanding_slot(flow, handle, true, le);
		if (slot < 0) {
			// More links than are tracked; rare enough to just wait.
			blocked = true;
			frame = next;
			continue;
		}

		list_remove_item(&flow->queue, frame);
		flow->queued--;
		available--;
		flow->outstanding[slot].count++;
		frame->type = handle;
		if (device->hooks->SendACL(device->index, frame) != B_OK) {
			// The driver keeps a frame only when it queued it.
			gBufferModule->free(frame);
			flow->outstanding[slot].count--;
			available++;
		}
		frame = next;
	}
}


static void
r5_free_fragments(struct list* fragments)
{
	while (net_buffer* frame = (net_buffer*)list_remove_head_item(fragments))
		gBufferModule->free(frame);
}


// Takes the fragments of one PDU, in order. They are sent at once while the
// buffer counts are not known.
static status_t
r5_acl_queue(bluetooth_device* device, struct list* fragments, bool le)
{
	r5_acl_flow* flow = r5_acl_flow_of(device->index);
	if (flow == NULL) {
		status_t status = B_OK;
		while (net_buffer* frame
				= (net_buffer*)list_remove_head_item(fragments)) {
			status_t sent = status == B_OK
				? device->hooks->SendACL(device->index, frame) : B_ERROR;
			if (sent != B_OK) {
				gBufferModule->free(frame);
				if (status == B_OK)
					status = sent;
			}
		}
		return status;
	}

	MutexLocker locker(flow->lock);
	if (flow->aclMax <= 0) {
		status_t status = B_OK;
		while (net_buffer* frame
				= (net_buffer*)list_remove_head_item(fragments)) {
			frame->type &= 0x0fff;
			status_t sent = status == B_OK
				? device->hooks->SendACL(device->index, frame) : B_ERROR;
			if (sent != B_OK) {
				gBufferModule->free(frame);
				if (status == B_OK)
					status = sent;
			}
		}
		return status;
	}

	if (flow->queued >= kMaxQueuedFragments) {
		r5_acl_drain(device, flow);
		if (flow->queued >= kMaxQueuedFragments) {
			// The controller does not keep up at all. Drop the PDU, as a
			// radio out of range would.
			while (net_buffer* frame
					= (net_buffer*)list_remove_head_item(fragments))
				gBufferModule->free(frame);
			return B_OK;
		}
	}

	while (net_buffer* frame = (net_buffer*)list_remove_head_item(fragments)) {
		if (le)
			frame->type |= R5_ACL_LE_FLAG;
		list_add_item(&flow->queue, frame);
		flow->queued++;
	}

	r5_acl_drain(device, flow);
	return B_OK;
}


// Picks out of the events on their way to bluetooth_server what the ACL
// path needs: the controller's packet sizes and counts, and which buffers
// it gave back. event is the whole event, header first.
static void
r5_acl_snoop_event(bluetooth_device* device, const uint8* event, size_t size)
{
	if (size < HCI_EVENT_HDR_SIZE || size < (size_t)HCI_EVENT_HDR_SIZE + event[1])
		return;
	r5_acl_flow* flow = r5_acl_flow_of(device->index);
	if (flow == NULL)
		return;

	if (event[0] == HCI_EVENT_NUM_COMP_PKTS && event[1] >= 1) {
		// Number Of Completed Packets (7.7.19): handle and count pairs.
		const uint8 count = event[2];
		if (event[1] < 1 + 4 * count)
			return;
		MutexLocker locker(flow->lock);
		for (uint8 i = 0; i < count; i++) {
			const uint8* pair = event + 3 + 4 * i;
			const uint16 handle = (pair[0] | (pair[1] << 8)) & 0x0fff;
			int32 completed = pair[2] | (pair[3] << 8);
			const int32 slot = r5_acl_outstanding_slot(flow, handle, false,
				false);
			// Packets of a link this does not track went out before the
			// buffer counts were known, outside the pools: giving them
			// back to the BR/EDR pool would count an LE link's packets
			// there.
			if (slot < 0)
				continue;
			completed = min_c(completed, flow->outstanding[slot].count);
			flow->outstanding[slot].count -= completed;
			r5_acl_return_credits(flow, flow->outstanding[slot].le,
				completed);
		}
		r5_acl_drain(device, flow);
		return;
	}

	if (event[0] == HCI_EVENT_DISCONNECTION_COMPLETE && event[1] >= 4) {
		// The controller drops what it still had for the link and does not
		// report it as completed (4.3).
		if (event[2] != 0)
			return;
		const uint16 handle = (event[3] | (event[4] << 8)) & 0x0fff;
		MutexLocker locker(flow->lock);
		const int32 slot = r5_acl_outstanding_slot(flow, handle, false,
			false);
		if (slot >= 0) {
			r5_acl_return_credits(flow, flow->outstanding[slot].le,
				flow->outstanding[slot].count);
			flow->outstanding[slot].count = 0;
		}
		r5_acl_drop_queued(flow, handle, false);
		r5_acl_drain(device, flow);
		return;
	}

	// Command Complete: commands, opcode, then the return parameters, which
	// start with a status (7.7.14).
	if (event[0] != HCI_EVENT_CMD_COMPLETE || event[1] < 4)
		return;
	const uint16 opcode = event[3] | (event[4] << 8);
	const uint8* result = event + 5;
	const size_t resultSize = event[1] - 3;
	if (result[0] != 0)
		return;

	MutexLocker locker(flow->lock);
	if (opcode == PACK_OPCODE(OGF_CONTROL_BASEBAND, OCF_RESET)) {
		// The controller forgot every link and buffer.
		for (int32 i = 0; i < (int32)B_COUNT_OF(flow->outstanding); i++)
			flow->outstanding[i].count = 0;
		r5_acl_drop_queued(flow, 0, true);
		if (flow->aclMax > 0)
			flow->aclFree = flow->aclMax;
		flow->leFree = flow->leMax;
		flow->aclExhausted = flow->leExhausted = 0;
	} else if (opcode
			== PACK_OPCODE(OGF_INFORMATIONAL_PARAM, OCF_READ_BUFFER_SIZE)
		&& resultSize >= 8) {
		// Read Buffer Size (7.4.5): ACL data packet length, SCO length,
		// ACL and SCO packet counts. Programs ask again whenever they open
		// the radio; only a change matters.
		const uint16 aclMtu = result[1] | (result[2] << 8);
		const int32 aclPackets = result[4] | (result[5] << 8);
		if (aclMtu >= 27 && aclMtu != device->mtu) {
			dprintf("bluetooth: hci %" B_PRId32 " ACL packets up to %u"
				" bytes, %" B_PRId32 " buffers\n", device->index, aclMtu,
				aclPackets);
			device->mtu = aclMtu;
		}
		if (aclPackets > 0 && aclPackets != flow->aclMax) {
			if (flow->aclMax <= 0)
				flow->aclFree = aclPackets;
			else
				flow->aclFree += aclPackets - flow->aclMax;
			flow->aclMax = aclPackets;
			r5_acl_drain(device, flow);
		}
	} else if ((opcode == 0x2002 || opcode == 0x2060) && resultSize >= 4) {
		// LE Read Buffer Size v1 and v2 (7.8.2): LE ACL length and count; a
		// length of 0 means LE links use the ACL buffers. btCoreData keeps
		// the length for the LE link (BTCoreData.cpp).
		const uint16 leMtu = result[1] | (result[2] << 8);
		const int32 lePackets = leMtu != 0 ? result[3] : 0;
		if (lePackets != flow->leMax) {
			dprintf("bluetooth: hci %" B_PRId32 " LE packets up to %u bytes,"
				" %" B_PRId32 " buffers\n", device->index, leMtu, lePackets);
			flow->leFree += lePackets - flow->leMax;
			flow->leMax = lePackets;
			r5_acl_drain(device, flow);
		}
	}
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Once a second, the queue of every radio that holds fragments is drained
// again, so the 10 s rescue in r5_acl_drain() also runs when no event
// comes: a lost Number Of Completed Packets event on an input-only link,
// where nothing else is sent, kept its queued L2CAP configuration until
// connect() gave up.
static sem_id sACLWatchdogSem = -1;
static thread_id sACLWatchdogThread = -1;


static status_t
r5_acl_watchdog(void*)
{
	while (acquire_sem_etc(sACLWatchdogSem, 1, B_RELATIVE_TIMEOUT, 1000000)
			== B_TIMED_OUT) {
		RecursiveLocker locker(&sListLock);
		DoublyLinkedList<bluetooth_device>::Iterator iterator
			= sDeviceList.GetIterator();
		while (iterator.HasNext()) {
			bluetooth_device* device = iterator.Next();
			r5_acl_flow* flow = r5_acl_flow_of(device->index);
			if (flow == NULL)
				continue;
			MutexLocker flowLocker(flow->lock);
			if (flow->queued > 0)
				r5_acl_drain(device, flow);
		}
	}
	return B_OK;
}
// SPDX-SnippetEnd


bluetooth_device*
FindDeviceByID(hci_id hid)
{
	bluetooth_device* device;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	RecursiveLocker locker(&sListLock);
	// SPDX-SnippetEnd

	DoublyLinkedList<bluetooth_device>::Iterator iterator
		= sDeviceList.GetIterator();

	while (iterator.HasNext()) {
		device = iterator.Next();
		if (device->index == hid)
			return device;
	}

	return NULL;
}


status_t
PostTransportPacket(hci_id hid, bt_packet_t type, void* data, size_t count)
{
	uint32 code = 0;

	Bluetooth::CodeHandler::SetDevice(&code, hid);
	Bluetooth::CodeHandler::SetProtocol(&code, type);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The USB transport calls this from its completions, on the thread that
	// completes the transfers of every device on that USB controller.
	// Trigger() waited without a limit when the port was full, so a slow or
	// stopped bluetooth_server held up the keyboard, the mouse and the rest
	// of that controller (air/OS 59969a7993). Never wait: drop and count.
	if (data == NULL)
		return B_ERROR;
	status_t status = write_port_etc(sRXPort, code, data, count,
		B_RELATIVE_TIMEOUT, 0);
	if (status != B_OK) {
		const int32 dropped = atomic_add(&sRXDropped, 1) + 1;
		if (dropped == 1 || dropped % 100 == 0) {
			dprintf("bluetooth: receive port full, %" B_PRId32 " packets"
				" dropped (%s)\n", dropped, strerror(status));
		}
		return B_BUSY;
	}
	return B_OK;
	// SPDX-SnippetEnd
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// The reassembly itself is hci_assemble.h, which scripts/fuzz-bt.sh also
// runs on the host. The old code here panicked on an event header split
// over two transfers and on every event that arrived in pieces, looped
// forever on SCO, and did not check the ACL allocation.
struct NetBufferAssembleOps {
	typedef net_buffer* Buffer;

	bluetooth_device* device;

	Buffer Current(uint8 type)
	{
		return device->fBuffersRx[type];
	}

	void SetCurrent(uint8 type, Buffer buffer)
	{
		device->fBuffersRx[type] = buffer;
		if (buffer == NULL)
			device->fExpectedPacketSize[type] = 0;
	}

	Buffer Create()
	{
		net_buffer* buffer = gBufferModule->create(0);
		return buffer;
	}

	bool Append(Buffer buffer, const uint8* data, size_t size)
	{
		return gBufferModule->append(buffer, data, size) == B_OK;
	}

	size_t Size(Buffer buffer)
	{
		return buffer->size;
	}

	bool Read(Buffer buffer, size_t offset, uint8* data, size_t size)
	{
		return gBufferModule->read(buffer, offset, data, size) == B_OK;
	}

	void Destroy(Buffer buffer)
	{
		gBufferModule->free(buffer);
	}

	void PostEvent(const uint8* event, size_t size)
	{
		TRACE("%s: EVENT posted in HCI\n", __func__);
		r5_acl_snoop_event(device, event, size);
		btCoreData->PostEvent(device, (void*)event, size);
	}

	void PostAcl(Buffer buffer)
	{
		buffer->protocol = BT_ACL;
		AclAssembly(buffer, device->index);
	}
};


status_t
Assemble(bluetooth_device* bluetoothDevice, bt_packet_t type, void* data,
	size_t count)
{
	NetBufferAssembleOps ops = { bluetoothDevice };
	status_t status = hci_assemble(ops, (uint8)type, (const uint8*)data,
		count);
	if (status == B_BAD_VALUE)
		ERROR("%s: unknown packet type %d\n", __func__, type);
	else if (status != B_OK)
		ERROR("%s: dropped a packet of type %d: %s\n", __func__, type,
			strerror(status));
	return status;
// SPDX-SnippetEnd
}


status_t
HciPacketHandler(void* data, int32 code, size_t size)
{
	hci_id deviceId = Bluetooth::CodeHandler::Device(code);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// Held until the packet is posted, so UnregisterDriver() cannot free the
	// device in between.
	RecursiveLocker locker(&sListLock);
	// SPDX-SnippetEnd
	bluetooth_device* bluetoothDevice = FindDeviceByID(deviceId);

	TRACE("%s: to assemble %" B_PRIuSIZE " bytes of 0x%" B_PRIx32 "\n",
		__func__, size, deviceId);

	if (bluetoothDevice != NULL) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		// Assemble() logs and drops a bad packet. Its status is not returned:
		// PortListener ends the receive thread on anything but B_OK, and
		// then the transport blocks on the full port (review of #4288).
		Assemble(bluetoothDevice, Bluetooth::CodeHandler::Protocol(code),
		// SPDX-SnippetEnd
			data, size);
	} else {
		ERROR("%s: Device 0x%" B_PRIx32 " could not be matched\n", __func__,
			deviceId);
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// A packet for a radio that is gone (a command timeout posted after it
	// was unplugged) is dropped, for the same reason.
	return B_OK;
	// SPDX-SnippetEnd
}


//	#pragma mark -


status_t
RegisterDriver(bt_hci_transport_hooks* hooks, bluetooth_device** _device)
{

	bluetooth_device* device = new (std::nothrow) bluetooth_device;
	if (device == NULL)
		return B_NO_MEMORY;

	for (int index = 0; index < HCI_NUM_PACKET_TYPES; index++) {
		device->fBuffersRx[index] = NULL;
		device->fExpectedPacketSize[index] = 0;
	}

	device->info = NULL; // not yet used
	device->hooks = hooks;
	device->supportedPacketTypes = (HCI_DM1 | HCI_DH1 | HCI_HV1);
	device->linkMode = (HCI_LM_ACCEPT);
	device->mtu = L2CAP_MTU_MINIMUM; // TODO: ensure specs min value

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	RecursiveLocker _(&sListLock);
	// SPDX-SnippetEnd

	if (sDeviceList.IsEmpty())
		device->index = HCI_DEVICE_INDEX_OFFSET; // REVIEW: dev index
	else {
		device->index = (sDeviceList.Tail())->index + 1; // REVIEW!
		TRACE("%s: List not empty\n", __func__);
	}

	sDeviceList.Add(device);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// No flow control and 48-byte fragments until the server's Read Buffer
	// Size tells this radio's counts and length.
	r5_acl_flow* flow = r5_acl_flow_of(device->index);
	if (flow != NULL) {
		MutexLocker flowLocker(flow->lock);
		r5_acl_drop_queued(flow, 0, true);
		r5_acl_flow_reset(flow);
	}
	// SPDX-SnippetEnd

	TRACE("%s: Device %" B_PRIx32 "\n", __func__, device->index);

	*_device = device;

	return B_OK;
}


status_t
UnregisterDriver(hci_id id)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// The RX thread uses the list too (HciPacketHandler).
	RecursiveLocker locker(&sListLock);
	// SPDX-SnippetEnd
	bluetooth_device* device = FindDeviceByID(id);

	if (device == NULL)
		return B_ERROR;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// A packet that was half assembled when the radio went away.
	for (int index = 0; index < HCI_NUM_PACKET_TYPES; index++) {
		if (device->fBuffersRx[index] != NULL)
			gBufferModule->free(device->fBuffersRx[index]);
		device->fBuffersRx[index] = NULL;
	}
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Fragments that waited for a buffer of this radio.
	r5_acl_flow* flow = r5_acl_flow_of(device->index);
	if (flow != NULL) {
		MutexLocker flowLocker(flow->lock);
		r5_acl_drop_queued(flow, 0, true);
		r5_acl_flow_reset(flow);
	}
	// SPDX-SnippetEnd

	if (device->GetDoublyLinkedListLink()->next != NULL
		|| device->GetDoublyLinkedListLink()->previous != NULL
		|| device == sDeviceList.Head())
		sDeviceList.Remove(device);

	delete device;

	return B_OK;
}


status_t
PostCommand(hci_id hciId, net_buffer* buffer)
{
	if (buffer == NULL)
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		return B_BAD_VALUE;

	// Held through the hook, so UnregisterDriver() cannot delete the device
	// in between (review of #4288). The hooks do not take this lock.
	RecursiveLocker locker(&sListLock);
		// SPDX-SnippetEnd

	bluetooth_device* device = FindDeviceByID(hciId);
	if (device == NULL) {
		ERROR("%s: No device 0x%" B_PRIx32 "\n", __func__, hciId);
		return B_ERROR;
	}

	buffer->protocol = BT_COMMAND;

	return device->hooks->SendCommand(hciId, buffer);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// The frame itself when its bytes are one block, else a copy that is (the
// frame is then freed). NULL when there is no memory; the frame is freed.
static net_buffer*
r5_contiguous_frame(net_buffer* frame)
{
	void* data;
	if (gBufferModule->direct_access(frame, 0, frame->size, &data) == B_OK)
		return frame;

	const size_t size = frame->size;
	net_buffer* copy = gBufferModule->create(0);
	void* bytes = malloc(size);
	if (copy == NULL || bytes == NULL
		|| gBufferModule->read(frame, 0, bytes, size) != B_OK
		|| gBufferModule->append(copy, bytes, size) != B_OK
		|| gBufferModule->direct_access(copy, 0, size, &data) != B_OK) {
		free(bytes);
		if (copy != NULL)
			gBufferModule->free(copy);
		gBufferModule->free(frame);
		return NULL;
	}
	free(bytes);
	copy->type = frame->type;
	gBufferModule->free(frame);
	return copy;
}
// SPDX-SnippetEnd


// PostACL
status_t
PostACL(hci_id hciId, net_buffer* buffer)
{
	net_buffer* curr_frame = NULL;
	net_buffer* next_frame = buffer;
	uint8 flag = HCI_ACL_PACKET_START;

	if (buffer == NULL)
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		return B_BAD_VALUE;

	// PostACL() owns the buffer, also when it fails: after a split, part of
	// it may already be sent, so a caller cannot free or resend it. Held
	// through the hooks, as in PostCommand().
	RecursiveLocker locker(&sListLock);
		// SPDX-SnippetEnd

	uint16 handle = buffer->type; // TODO: CodeHandler

	bluetooth_device* device = FindDeviceByID(hciId);

	if (device == NULL) {
		ERROR("%s: No device 0x%" B_PRIx32 "\n", __func__, hciId);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		gBufferModule->free(buffer);
		// SPDX-SnippetEnd
		return B_ERROR;
	}

	TRACE("%s: index 0x%" B_PRIx32 " try to send bt packet of %" B_PRIu32
		" bytes (flags 0x%" B_PRIx32 "):\n", __func__, device->index,
		buffer->size, buffer->flags);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// An LE link may have smaller buffers of its own (LE Read Buffer Size,
	// read by bluetooth_server; btCoreData keeps it in the connection).
	uint32 fragment = device->mtu;
	HciConnection* connection = btCoreData != NULL
		? btCoreData->ConnectionByHandle(handle, hciId) : NULL;
	if (connection != NULL && connection->type == R5_HCI_LINK_LE
		&& connection->mtu != 0 && connection->mtu < fragment)
		fragment = connection->mtu;
	// From host to controller an LE packet starts with Packet_Boundary
	// 00 (first, not automatically flushable); 10 is BR/EDR only (Core 6.0,
	// Vol 4, Part E, 5.4.2). Every LE start went out as 10.
	if (connection != NULL && connection->type == R5_HCI_LINK_LE)
		flag = 0x00;
	// The whole PDU is cut first and then handed to the flow control
	// (r5_acl_queue()), so a failure leaves nothing half sent.
	const bool le = connection != NULL && connection->type == R5_HCI_LINK_LE;
	struct list fragments;
	list_init_etc(&fragments, offsetof(net_buffer, link));
	// SPDX-SnippetEnd

	// TODO: ATOMIC! any other thread should stop here
	do {
		// Divide packet if big enough
		curr_frame = next_frame;

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		if (curr_frame->size > fragment) {
		// SPDX-SnippetEnd
			next_frame = curr_frame;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			// SPDX-License-Identifier: MIT
			curr_frame = gBufferModule->split(next_frame, fragment);
			if (curr_frame == NULL) {
				gBufferModule->free(next_frame);
				r5_free_fragments(&fragments);
				return B_NO_MEMORY;
			}
			// SPDX-SnippetEnd
		} else {
			next_frame = NULL;
		}

		// Attach acl header
		{
			NetBufferPrepend<struct hci_acl_header> bufferHeader(curr_frame);
			status_t status = bufferHeader.Status();
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			// SPDX-License-Identifier: MIT
			// The frame was leaked here, and the rest went out without it.
			// SPDX-SnippetEnd
			if (status < B_OK) {
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
				// SPDX-License-Identifier: MIT
				gBufferModule->free(curr_frame);
				if (next_frame != NULL)
					gBufferModule->free(next_frame);
				r5_free_fragments(&fragments);
				return status;
			}

			// The ACL header is little-endian (Core 6.0, Vol 4, Part E,
			// 5.4.2).
			bufferHeader->handle = B_HOST_TO_LENDIAN_INT16(
				pack_acl_handle_flags(handle, flag, 0));
			bufferHeader->alen = B_HOST_TO_LENDIAN_INT16(
				curr_frame->size - sizeof(struct hci_acl_header));
		}

		// The USB transport sends a frame as one block and panics on one
		// in pieces (h2generic, nb_get_whole_buffer()). A frame in pieces
		// is copied into one buffer first, whoever built it.
		curr_frame = r5_contiguous_frame(curr_frame);
		if (curr_frame == NULL) {
			if (next_frame != NULL)
				gBufferModule->free(next_frame);
			r5_free_fragments(&fragments);
			return B_NO_MEMORY;
				// SPDX-SnippetEnd
		}

		// Send to driver
		curr_frame->protocol = BT_ACL;

		TRACE("%s: Tolower nbuf %p!\n", __func__, curr_frame);
		// We could pass a cookie and avoid the driver fetch the Id
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// Sent once the whole PDU is cut, when the radio has buffers for it.
		curr_frame->type = handle;
		list_add_item(&fragments, curr_frame);
		// SPDX-SnippetEnd
		flag = HCI_ACL_PACKET_FRAGMENT;

	} while (next_frame != NULL);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	return r5_acl_queue(device, &fragments, le);
	// SPDX-SnippetEnd
}


status_t
PostSCO(hci_id hciId, net_buffer* buffer)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	if (buffer == NULL)
		return B_BAD_VALUE;
	RecursiveLocker locker(&sListLock);
	// SPDX-SnippetEnd
	bluetooth_device* device = FindDeviceByID(hciId);

	if (device == NULL) {
		ERROR("%s: No device 0x%" B_PRIx32 "\n", __func__, hciId);
		return B_ERROR;
	}

	buffer->protocol = BT_SCO;

	return device->hooks->SendSCO(hciId, buffer);
}


status_t
PostESCO(hci_id hciId, net_buffer* buffer)
{
	return B_ERROR;
}


static int
dump_bluetooth_devices(int argc, char** argv)
{
	bluetooth_device*	device;

	DoublyLinkedList<bluetooth_device>::Iterator iterator
		= sDeviceList.GetIterator();

	while (iterator.HasNext()) {
		device = iterator.Next();
		kprintf("\tindex=%" B_PRIx32 " @%p hooks=%p\n", device->index,
			device, device->hooks);
	}

	return 0;
}


static status_t
bluetooth_std_ops(int32 op, ...)
{
	switch (op) {
		case B_MODULE_INIT:
		{
			status_t status;

			status = get_module(NET_BUFFER_MODULE_NAME,
				(module_info**)&gBufferModule);

			if (status < B_OK) {
				panic("no way Dude we need that!");
				return status;
			}

			status = get_module(BT_CORE_DATA_MODULE_NAME,
				(module_info**)&btCoreData);
			if (status < B_OK) {
				ERROR("%s: problem getting bt core data module\n", __func__);
				return status;
			}

			new (&sDeviceList) DoublyLinkedList<bluetooth_device>;
				// static C++ objects are not initialized in the module startup

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			for (int32 i = 0; i < R5_ACL_MAX_RADIOS; i++) {
				mutex_init(&sACLFlow[i].lock, "bluetooth acl flow");
				r5_acl_flow_reset(&sACLFlow[i]);
			}
			sRXDropped = 0;
			// SPDX-SnippetEnd

			BluetoothRXPort = new BluetoothRawDataPort(BT_RX_PORT_NAME,
				(BluetoothRawDataPort::port_listener_func)&HciPacketHandler);

			if (BluetoothRXPort->Launch() != B_OK) {
				ERROR("%s: RX thread creation failed!\n", __func__);
				// we Cannot do much here ... avoid registering
			} else {
				TRACE("%s: RX thread launched!\n", __func__);
			}
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// PostTransportPacket() writes to it without waiting.
			sRXPort = find_port(BT_RX_PORT_NAME);
			if (sRXPort < 0) {
				ERROR("%s: no receive port (%s): nothing from the radios"
					" reaches the stack\n", __func__, strerror(sRXPort));
			}
			// SPDX-SnippetEnd

			sLinkChangeSemaphore = create_sem(0, "bt sem");
			if (sLinkChangeSemaphore < B_OK) {
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
				// SPDX-License-Identifier: MIT
				// NET_STACK_MODULE_NAME was never taken here.
				put_module(BT_CORE_DATA_MODULE_NAME);
				put_module(NET_BUFFER_MODULE_NAME);
				// SPDX-SnippetEnd
				ERROR("%s: Link change semaphore failed\n", __func__);
				return sLinkChangeSemaphore;
			}

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			// SPDX-License-Identifier: MIT
			recursive_lock_init(&sListLock, "bluetooth devices");
			// SPDX-SnippetEnd
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			sACLWatchdogSem = create_sem(0, "bluetooth acl watchdog");
			if (sACLWatchdogSem >= 0) {
				sACLWatchdogThread = spawn_kernel_thread(r5_acl_watchdog,
					"bluetooth acl watchdog", B_LOW_PRIORITY, NULL);
				if (sACLWatchdogThread >= 0)
					resume_thread(sACLWatchdogThread);
			}
			if (sACLWatchdogSem < 0 || sACLWatchdogThread < 0) {
				ERROR("%s: no ACL watchdog; a lost buffer report is only"
					" noticed with the next event\n", __func__);
			}
			// SPDX-SnippetEnd

			// status = InitializeAclConnectionThread();
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			// SPDX-License-Identifier: MIT
			// That thread was never started, so the "Connection Thread
			// error" logged here on every boot said nothing.
			// SPDX-SnippetEnd

			add_debugger_command("btLocalDevices", &dump_bluetooth_devices,
				"Lists Bluetooth LocalDevices registered in the Stack");

			return B_OK;
		}

		case B_MODULE_UNINIT:
		{
			delete_sem(sLinkChangeSemaphore);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// The watchdog uses the list lock and the flows: it ends first.
			if (sACLWatchdogSem >= 0)
				delete_sem(sACLWatchdogSem);
			if (sACLWatchdogThread >= 0) {
				status_t exitValue;
				wait_for_thread(sACLWatchdogThread, &exitValue);
			}
			sACLWatchdogSem = -1;
			sACLWatchdogThread = -1;
			// SPDX-SnippetEnd

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			// SPDX-License-Identifier: MIT
			recursive_lock_destroy(&sListLock);
			for (int32 i = 0; i < R5_ACL_MAX_RADIOS; i++) {
				mutex_lock(&sACLFlow[i].lock);
				r5_acl_drop_queued(&sACLFlow[i], 0, true);
				mutex_destroy(&sACLFlow[i].lock);
			}
			// SPDX-SnippetEnd
			put_module(NET_BUFFER_MODULE_NAME);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			// SPDX-License-Identifier: MIT
			// NET_STACK_MODULE_NAME was never taken, so it is not put.
			// SPDX-SnippetEnd
			put_module(BT_CORE_DATA_MODULE_NAME);
			remove_debugger_command("btLocalDevices", &dump_bluetooth_devices);
			// status_t status = QuitAclConnectionThread();

			return B_OK;
		}

		default:
			return B_ERROR;
	}
}


bt_hci_module_info sBluetoothModule = {
	{
		BT_HCI_MODULE_NAME, 
		B_KEEP_LOADED, 
		bluetooth_std_ops
	}, 
	RegisterDriver, 
	UnregisterDriver,
	FindDeviceByID, 
	PostTransportPacket, 
	PostCommand, 
	PostACL, 
	PostSCO, 
	PostESCO
};


module_info* modules[] = {
	(module_info*)&sBluetoothModule,
	NULL
};

