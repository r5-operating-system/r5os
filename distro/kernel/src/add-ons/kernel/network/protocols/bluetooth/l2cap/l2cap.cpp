/*
 * Copyright 2007, Oliver Ruiz Dorantes. All rights reserved.
 * Copyright 2024, Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 */

#include <net_datalink.h>
#include <net_protocol.h>
#include <net_stack.h>
#include <NetBufferUtilities.h>

#include <new>

#include "l2cap_command.h"
#include "l2cap_internal.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include "l2cap_parse.h"

#include <R5BluetoothLE.h>
#include <stddef.h>
// SPDX-SnippetEnd
#include "l2cap_signal.h"
#include "L2capEndpoint.h"
#include "L2capEndpointManager.h"

#include <bluetooth/HCI/btHCI_acl.h>
#include <btModules.h>
#include <btDebug.h>


extern net_protocol_module_info gL2CAPModule;

// module references
bluetooth_core_data_module_info* btCoreData;
bt_hci_module_info* btDevices;

net_buffer_module_info* gBufferModule;
net_stack_module_info* gStackModule;
net_socket_module_info* gSocketModule;
module_info* gBluetoothModuleInfo;


net_protocol*
l2cap_init_protocol(net_socket* socket)
{
	CALLED();

	L2capEndpoint* protocol = new(std::nothrow) L2capEndpoint(socket);
	if (protocol == NULL)
		return NULL;

	return protocol;
}


status_t
l2cap_uninit_protocol(net_protocol* protocol)
{
	CALLED();

	L2capEndpoint* endpoint = static_cast<L2capEndpoint*>(protocol);
	delete endpoint;

	return B_OK;
}


status_t
l2cap_open(net_protocol* protocol)
{
	return ((L2capEndpoint*)protocol)->Open();
}


status_t
l2cap_close(net_protocol* protocol)
{
	return ((L2capEndpoint*)protocol)->Close();
}


void
l2cap_free(net_protocol* protocol)
{
	((L2capEndpoint*)protocol)->Free();
}


status_t
l2cap_connect(net_protocol* protocol, const struct sockaddr* address)
{
	return ((L2capEndpoint*)protocol)->Connect(address);
}


status_t
l2cap_accept(net_protocol* protocol, struct net_socket** _acceptedSocket)
{
	return ((L2capEndpoint*)protocol)->Accept(_acceptedSocket);
}


status_t
l2cap_control(net_protocol* protocol, int level, int option, void* value,
	size_t* _length)
{
	CALLED();
	return EOPNOTSUPP;
}


status_t
l2cap_getsockopt(net_protocol* protocol, int level, int option,
	void* value, int* _length)
{
	CALLED();
	return gSocketModule->get_option(protocol->socket, level, option, value,
		_length);
}


status_t
l2cap_setsockopt(net_protocol* protocol, int level, int option,
	const void* _value, int length)
{
	CALLED();
	return gSocketModule->set_option(protocol->socket, level, option,
		_value, length);
}


status_t
l2cap_bind(net_protocol* protocol, const struct sockaddr* address)
{
	return ((L2capEndpoint*)protocol)->Bind(address);
}


status_t
l2cap_unbind(net_protocol* protocol, struct sockaddr* address)
{
	return ((L2capEndpoint*)protocol)->Unbind();
}


status_t
l2cap_listen(net_protocol* protocol, int count)
{
	return ((L2capEndpoint*)protocol)->Listen(count);
}


status_t
l2cap_shutdown(net_protocol* protocol, int direction)
{
	if (direction != SHUT_RDWR)
		return EOPNOTSUPP;
	return ((L2capEndpoint*)protocol)->Shutdown();
}


status_t
l2cap_send_data(net_protocol* protocol, net_buffer* buffer)
{
	return ((L2capEndpoint*)protocol)->SendData(buffer);
}


status_t
l2cap_send_routed_data(net_protocol* protocol, struct net_route* route,
	net_buffer* buffer)
{
	CALLED();
	return EOPNOTSUPP;
}


ssize_t
l2cap_send_avail(net_protocol* protocol)
{
	return ((L2capEndpoint*)protocol)->Sendable();
}


status_t
l2cap_read_data(net_protocol* protocol, size_t numBytes, uint32 flags,
	net_buffer** _buffer)
{
	return ((L2capEndpoint*)protocol)->ReadData(numBytes, flags, _buffer);
}


ssize_t
l2cap_read_avail(net_protocol* protocol)
{
	return ((L2capEndpoint*)protocol)->Receivable();
}


struct net_domain*
l2cap_get_domain(net_protocol* protocol)
{
	return gStackModule->get_domain(AF_BLUETOOTH);
}


size_t
l2cap_get_mtu(net_protocol* protocol, const struct sockaddr* address)
{
	CALLED();
	return protocol->next->module->get_mtu(protocol->next, address);
}


static HciConnection*
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
connection_for(net_buffer* buffer, net_interface_address* interfaceAddress)
{
	// l2cap_receive_data() has already taken the address off the buffer.
	if (interfaceAddress == NULL || interfaceAddress->local == NULL)
		return NULL;
// SPDX-SnippetEnd
	const sockaddr_l2cap* l2capAddr = (sockaddr_l2cap*)buffer->source;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	const sockaddr_dl* interfaceAddr = (sockaddr_dl*)interfaceAddress->local;

	// acl.cpp and btCoreData point interface_address into the connection
	// the packet came on. Searching by address found the first link to that
	// device, which is the wrong one when a device has a BR/EDR and an LE
	// link (review of steps 1c and 6). The connection is taken from there,
	// and only used when btCoreData still knows it by its handle.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Winvalid-offsetof"
	HciConnection* owner = (HciConnection*)((uint8*)interfaceAddress
		- offsetof(HciConnection, interface_address));
#pragma GCC diagnostic pop
	if (btCoreData->ConnectionByHandle(owner->handle,
			interfaceAddr->sdl_index) == owner)
		return owner;
	// SPDX-SnippetEnd
	struct HciConnection* connection = btCoreData->ConnectionByDestination(
		l2capAddr->l2cap_bdaddr, interfaceAddr->sdl_index);
	return connection;
}


status_t
l2cap_receive_data(net_buffer* buffer)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// acl.cpp points interface_address at the plain struct inside the
	// HciConnection, not at a reference-counted InterfaceAddress. Freeing the
	// buffer with it set calls ReleaseReference() on that struct, so it is
	// taken off before any path can free the buffer (review of #4291).
	// FIXME: We probably should have an alternate interface for passing
	// along data.
	net_interface_address* interfaceAddress = buffer->interface_address;
	buffer->interface_address = NULL;
	// SPDX-SnippetEnd

	if (buffer->size < sizeof(l2cap_basic_header)) {
		ERROR("%s: invalid L2CAP packet: too small. len=%" B_PRIu32 "\n",
			__func__, buffer->size);
		gBufferModule->free(buffer);
		return EMSGSIZE;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// This module owns the buffer (acl.cpp does not free it). Every error
	// return below leaked it, a signalling packet without a connection
	// panicked, and the connectionless header was used without checking
	// that it was there.
	// SPDX-SnippetEnd
	NetBufferHeaderReader<l2cap_basic_header> bufferHeader(buffer);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	if (bufferHeader.Status() != B_OK) {
		gBufferModule->free(buffer);
	// SPDX-SnippetEnd
		return ENOBUFS;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	}
	// SPDX-SnippetEnd

	uint16 length = le16toh(bufferHeader->length);
	uint16 dcid = le16toh(bufferHeader->dcid);

	TRACE("%s: len=%d cid=%x\n", __func__, length, dcid);

	bufferHeader.Remove();

	if (length != buffer->size) {
		ERROR("l2cap: payload length mismatch, packetlen=%d, bufferlen=%" B_PRIu32 "\n",
			length, buffer->size);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		gBufferModule->free(buffer);
		// SPDX-SnippetEnd
		return EMSGSIZE;
	}

	status_t status = B_ERROR;
	switch (dcid) {
		case L2CAP_SIGNALING_CID:
		{
			// We need to find the connection this packet is associated with.
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			// SPDX-License-Identifier: MIT
			struct HciConnection* connection = connection_for(buffer,
				interfaceAddress);
			// SPDX-SnippetEnd
			if (connection == NULL) {
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
				// SPDX-License-Identifier: MIT
				ERROR("l2cap: no connection for a received signalling packet\n");
				gBufferModule->free(buffer);
				// SPDX-SnippetEnd
				return ENOTCONN;
			}

			status = l2cap_handle_signaling_command(connection, buffer);
			break;
		}

		case L2CAP_CONNECTIONLESS_CID:
		{
			NetBufferHeaderReader<l2cap_connectionless_header> connlessHeader(buffer);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			// SPDX-License-Identifier: MIT
			if (connlessHeader.Status() != B_OK) {
				gBufferModule->free(buffer);
				return EMSGSIZE;
			}
			// SPDX-SnippetEnd
			const uint16 psm = le16toh(connlessHeader->psm);
			L2capEndpoint* endpoint = gL2capEndpointManager.GetForPSM(psm);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			// SPDX-License-Identifier: MIT
			if (endpoint == NULL) {
				gBufferModule->free(buffer);
			// SPDX-SnippetEnd
				return ECONNRESET;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			// SPDX-License-Identifier: MIT
			}
			// SPDX-SnippetEnd

			connlessHeader.Remove();
			buffer->interface_address = NULL;

			status = endpoint->ReceiveData(buffer);
			gSocketModule->release_socket(endpoint->socket);
			break;
		}

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		case R5_L2CAP_CID_LE_SIGNALING:
		case R5_L2CAP_CID_ATT:
		case R5_L2CAP_CID_SMP:
		{
			// The LE fixed channels, only on an LE link (step 1c and 6 of
			// docs/BLUETOOTH.md): signalling here, ATT and SMP to the one
			// socket bluetooth_server bound for each, with the link's
			// sockaddr_l2cap_le as the source.
			struct HciConnection* connection = connection_for(buffer,
				interfaceAddress);
			if (connection == NULL || connection->type != R5_HCI_LINK_LE) {
				gBufferModule->free(buffer);
				return ENOTCONN;
			}
			if (dcid == R5_L2CAP_CID_LE_SIGNALING) {
				status = l2cap_handle_signaling_command(connection, buffer);
				break;
			}

			L2capEndpoint* endpoint = gL2capEndpointManager.GetForFixed(dcid);
			if (endpoint == NULL) {
				TRACE("%s: fixed channel %#x not bound, %" B_PRIu32 " bytes"
					" dropped\n", __func__, dcid, buffer->size);
				gBufferModule->free(buffer);
				return B_OK;
			}
			status = endpoint->ReceiveData(buffer);
			gSocketModule->release_socket(endpoint->socket);
			break;
		}
		// SPDX-SnippetEnd

		default:
		{
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			// SPDX-License-Identifier: MIT
			// The other fixed channels (BR/EDR SMP 0x0007 and the reserved
			// ones) are not served.
			if (l2cap_parse_is_fixed_channel(dcid)) {
				TRACE("%s: fixed channel %#x not served, %" B_PRIu32 " bytes"
					" dropped\n", __func__, dcid, buffer->size);
				gBufferModule->free(buffer);
				return B_OK;
			}
			// SPDX-SnippetEnd

			L2capEndpoint* endpoint = gL2capEndpointManager.GetForChannel(dcid);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			// SPDX-License-Identifier: MIT
			if (endpoint == NULL) {
				gBufferModule->free(buffer);
			// SPDX-SnippetEnd
				return ECONNRESET;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			// SPDX-License-Identifier: MIT
			}

			// A channel takes frames only from its own link: a device on
			// another link (an LE one guessing the CID of a Classic HID
			// channel) could put data into it.
			if (endpoint->Connection() != NULL && endpoint->Connection()
					!= connection_for(buffer, interfaceAddress)) {
				gSocketModule->release_socket(endpoint->socket);
				gBufferModule->free(buffer);
				return ECONNRESET;
			}
			// SPDX-SnippetEnd

			buffer->interface_address = NULL;
			status = endpoint->ReceiveData(buffer);
			gSocketModule->release_socket(endpoint->socket);
			break;
		}
	}

	return status;
}


status_t
l2cap_error_received(net_error error, net_error_data* errorData, net_buffer* data)
{
	CALLED();

	if (error == B_NET_ERROR_UNREACH_HOST) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		// The same not-really-an-InterfaceAddress as in l2cap_receive_data().
		net_interface_address* interfaceAddress = data->interface_address;
		data->interface_address = NULL;
		struct HciConnection* connection = connection_for(data,
			interfaceAddress);
		// RemoveConnection() takes the HciConnection off the list and only
		// then calls this, and deletes the object after we return. The
		// list check in connection_for() therefore never finds it, the
		// endpoints stay OPEN, and a send timer later uses the freed
		// connection (page fault at a small offset, thread "net timer").
		// The pointer in the buffer is that object, and it is still alive.
		if (connection == NULL && interfaceAddress != NULL
			&& interfaceAddress->local != NULL) {
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Winvalid-offsetof"
			connection = (HciConnection*)((uint8*)interfaceAddress
				- offsetof(HciConnection, interface_address));
#pragma GCC diagnostic pop
		}
		// SPDX-SnippetEnd
		if (connection == NULL) {
			ERROR("Couldn't find the connection to complete l2cap disconnection\n");
			return ENOTCONN;
		}

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// That the old link was taken out before the next one came (#5550).
		dprintf("l2cap: link %#x gone, its channels close\n",
			connection->handle);
		// SPDX-SnippetEnd
		// Disconnect all connections with this HciConnection.
		gL2capEndpointManager.Disconnected(connection);

		gBufferModule->free(data);
		return B_OK;
	}

	return B_ERROR;
}


status_t
l2cap_error_reply(net_protocol* protocol, net_buffer* cause, net_error error,
	net_error_data* errorData)
{
	CALLED();
	return B_ERROR;
}


// #pragma mark -


static status_t
l2cap_std_ops(int32 op, ...)
{
	status_t error;

	CALLED();

	switch (op) {
		case B_MODULE_INIT:
		{
			new(&gL2capEndpointManager) L2capEndpointManager;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			// SPDX-License-Identifier: MIT
			error = l2cap_tx_init();
			if (error != B_OK)
				return error;
			// SPDX-SnippetEnd

			error = gStackModule->register_domain_protocols(AF_BLUETOOTH,
				SOCK_SEQPACKET, BLUETOOTH_PROTO_L2CAP,
				NET_BLUETOOTH_L2CAP_NAME,
				NULL);
			if (error != B_OK)
				return error;

			error = gStackModule->register_domain_receiving_protocol(AF_BLUETOOTH,
				BLUETOOTH_PROTO_L2CAP, NET_BLUETOOTH_L2CAP_NAME);
			if (error != B_OK)
				return error;

			return B_OK;
		}

		case B_MODULE_UNINIT:
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			// SPDX-License-Identifier: MIT
			l2cap_tx_uninit();
			// SPDX-SnippetEnd
			gL2capEndpointManager.~L2capEndpointManager();
			return B_OK;

		default:
			return B_ERROR;
	}
}


net_protocol_module_info gL2CAPModule = {
	{
		NET_BLUETOOTH_L2CAP_NAME,
		0,
		l2cap_std_ops
	},
	NET_PROTOCOL_ATOMIC_MESSAGES,

	l2cap_init_protocol,
	l2cap_uninit_protocol,
	l2cap_open,
	l2cap_close,
	l2cap_free,
	l2cap_connect,
	l2cap_accept,
	l2cap_control,
	l2cap_getsockopt,
	l2cap_setsockopt,
	l2cap_bind,
	l2cap_unbind,
	l2cap_listen,
	l2cap_shutdown,
	l2cap_send_data,
	l2cap_send_routed_data,
	l2cap_send_avail,
	l2cap_read_data,
	l2cap_read_avail,
	l2cap_get_domain,
	l2cap_get_mtu,
	l2cap_receive_data,
	NULL,		// deliver_data()
	l2cap_error_received,
	l2cap_error_reply,
	NULL,		// add_ancillary_data()
	NULL,		// process_ancillary_data()
	NULL,		// process_ancillary_data_no_container()
	NULL,		// send_data_no_buffer()
	NULL		// read_data_no_buffer()
};

module_dependency module_dependencies[] = {
	{NET_STACK_MODULE_NAME, (module_info**)&gStackModule},
	{NET_BUFFER_MODULE_NAME, (module_info**)&gBufferModule},
	{NET_SOCKET_MODULE_NAME, (module_info**)&gSocketModule},
	{BT_CORE_DATA_MODULE_NAME, (module_info**)&btCoreData},
	{BT_HCI_MODULE_NAME, (module_info**)&btDevices},
	{NET_BLUETOOTH_CORE_NAME, &gBluetoothModuleInfo},
	{}
};

module_info* modules[] = {
	(module_info*)&gL2CAPModule,
	NULL
};
