/*
 * Copyright 2008 Oliver Ruiz Dorantes, oliver.ruiz.dorantes_at_gmail.com
 * Copyright 2008 Mika Lindqvist, monni1995_at_gmail.com
 * All rights reserved. Distributed under the terms of the MIT License.
 *
 */

#include "BluetoothServer.h"

#include "CommandManager.h"
#include "Debug.h"
#include "LocalDeviceImpl.h"
#include "bluetooth/HCI/btHCI_command.h"

#include <bluetooth/bdaddrUtils.h>
#include <bluetooth/bluetooth_error.h>
#include <bluetooth/LinkKeyUtils.h>
#include <bluetooth/HCI/btHCI_event.h>

#include <ConnectionIncoming.h>
#include <PincodeWindow.h>

#include <FindDirectory.h>
#include <stdio.h>
#include <string.h>
#include <new>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <File.h>
#include <sys/stat.h>
#include <syslog.h>
#include <unistd.h>

#include "PasskeyWindow.h"
#include <R5Admin.h>
#include "HFPGateway.h"
#include "LEManager.h"
#include "PairingNotice.h"
#include "SDPRecords.h"
#include <R5Chassis.h>

// Write Inquiry Mode (Core 5.4, Vol 4, Part E, 7.3.50).
static const uint16 kOpWriteInquiryMode = 0x0c45;
// Write Default Link Policy Settings (7.2.12).
static const uint16 kOpWriteDefaultLinkPolicy = 0x080f;
// Write Connection Accept Timeout (7.3.14), already a status-only answer.
static const uint16 kOpWriteAcceptTimeout
	= PACK_OPCODE(OGF_CONTROL_BASEBAND, OCF_WRITE_CA_TIMEOUT);
// Write Class of Device (7.3.26), also a status-only answer.
static const uint16 kOpWriteClassOfDevice
	= PACK_OPCODE(OGF_CONTROL_BASEBAND, OCF_WRITE_CLASS_OF_DEV);
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-License-Identifier: MIT
// Write Page Scan Activity (7.3.20) and Write Page Scan Type (7.3.52),
// status-only answers (air/OS 2de146d688).
static const uint16 kOpWritePageScanActivity = 0x0c1c;
static const uint16 kOpWritePageScanType = 0x0c47;
// SPDX-SnippetEnd


#if 0
#pragma mark - Class methods -
#endif


// Factory methods
LocalDeviceImpl*
LocalDeviceImpl::CreateControllerAccessor(BPath* path)
{
	HCIDelegate* delegate = new(std::nothrow) HCIControllerAccessor(path);
	if (delegate == NULL)
		return NULL;

	LocalDeviceImpl* device = new(std::nothrow) LocalDeviceImpl(delegate);
	if (device == NULL) {
		delete delegate;
		return NULL;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	device->fPath = path->Path();
	// SPDX-SnippetEnd

	return device;
}


LocalDeviceImpl*
LocalDeviceImpl::CreateTransportAccessor(BPath* path)
{
	HCIDelegate* delegate = new(std::nothrow) HCITransportAccessor(path);
	if (delegate == NULL)
		return NULL;

	LocalDeviceImpl* device = new(std::nothrow) LocalDeviceImpl(delegate);
	if (device == NULL) {
		delete delegate;
		return NULL;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	device->fPath = path->Path();
	// SPDX-SnippetEnd

	return device;
}


LocalDeviceImpl::LocalDeviceImpl(HCIDelegate* hd) : LocalDeviceHandler(hd)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	memset(fFeatures, 0, sizeof(fFeatures));
	fHasSSP = false;
	fScanMode = 0;
	memset(&fPasskeyAddress, 0, sizeof(fPasskeyAddress));
	fPasskeyUsed = false;
	memset(&fRemoteIOAddress, 0, sizeof(fRemoteIOAddress));
	fRemoteIOCapability = 0x03;
	memset(&fVoiceAddress, 0, sizeof(fVoiceAddress));
	fVoiceWanted = false;
	fVoicePending = false;
	fVoiceCodec = 0;
	fVoiceCount = 0;
	fVoiceIndex = 0;
	fVoiceHandle = 0xffff;
	fVoiceAcl = 0xffff;
	fLE = new(std::nothrow) LEManager(this);
	// SPDX-SnippetEnd
	LoadRemoteDevices();
}


LocalDeviceImpl::~LocalDeviceImpl()
{
	SaveRemoteDevices();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	delete fLE;
	fLE = NULL;
	// SPDX-SnippetEnd
}


void
LocalDeviceImpl::Unregister()
{
	BMessage* msg =	new	BMessage(BT_MSG_REMOVE_DEVICE);

	msg->AddInt32("hci_id", fHCIDelegate->Id());
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The server takes it only from this team (#5323).
	r5_admin_mark_local(msg);
	// SPDX-SnippetEnd

	TRACE_BT("LocalDeviceImpl: Unregistering %" B_PRId32 "\n",
		fHCIDelegate->Id());

	be_app_messenger.SendMessage(msg);
}


void
LocalDeviceImpl::SaveRemoteDevices()
{
	BMessage devices;

	for (int32 i = 0; i < fRemoteDevicesList.CountItems(); i++) {
		ServerRemoteDevice* rd = fRemoteDevicesList.ItemAt(i);
		BMessage device;
		bdaddr_t bdaddr = rd->bdaddr;
		linkkey_t link_key = rd->link_key;
		device.AddData("bdaddr", B_ANY_TYPE, &bdaddr, sizeof(bdaddr_t));
		device.AddString("name", rd->friendly_name);
		device.AddUInt16("clock_offset", rd->clock_offset);
		device.AddUInt8("pscan_rep_mode", rd->pscan_rep_mode);
		device.AddData("class_of_device", B_RAW_TYPE, rd->classOfDevice,
			sizeof(rd->classOfDevice));
		device.AddData("link key", B_ANY_TYPE, &link_key, sizeof(linkkey_t));
		device.AddUInt8("link type", rd->link_type);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// A paired device keeps its service records, as BlueZ keeps them in
		// the "ServiceRecords" group of its cache file (src/device.c,
		// store_sdp_record()). A reconnect uses them instead of a new SDP
		// query: the DualSense opened its HID channels at once and did not
		// answer SDP in time, so the second link got no report descriptor
		// (stick 2, #5549).
		linkkey_t nullKey = LinkKeyUtils::NullKey();
		if (!LinkKeyUtils::Compare(&rd->link_key, &nullKey)
			&& rd->services.HasMessage("service"))
			device.AddMessage("services", &rd->services);
		// SPDX-SnippetEnd

		devices.AddMessage("remote", &device);
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// The file holds every link key. It was created with the default mode
	// (0644 under umask 022), readable by every account that can reach the
	// directory (review of #4286). It is now 0600 before anything is
	// written, and replaced through a rename so a crash never leaves half a
	// file. Since the server is a system service (uid 0) the file is in its
	// own 0700 directory, shared by everyone who signs in, not in the
	// settings of whoever happened to start the server.
	BPath path;
	if (r5_bluetooth_settings_path(path, true) != B_OK)
		return;
	BPath temporary(path);
	if (path.Append("paired_devices") != B_OK
		|| temporary.Append("paired_devices.new") != B_OK)
		return;

	BFile file(temporary.Path(), B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	if (file.InitCheck() != B_OK
		|| file.SetPermissions(S_IRUSR | S_IWUSR) != B_OK
		|| devices.Flatten(&file) != B_OK) {
		file.Unset();
		unlink(temporary.Path());
		return;
	}
	file.Sync();
	file.Unset();
	if (rename(temporary.Path(), path.Path()) != 0) {
		unlink(temporary.Path());
		return;
	}
	// SPDX-SnippetEnd
}


void
LocalDeviceImpl::LoadRemoteDevices()
{
	BPath path;
	BMessage devices;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// The same file as SaveRemoteDevices(), in the server's 0700 directory.
	if (r5_bluetooth_settings_path(path, false) == B_OK
		&& path.Append("paired_devices") == B_OK) {
		BFile file(path.Path(), B_READ_ONLY);
		if (file.InitCheck()==B_OK)
			devices.Unflatten(&file);
	}
	// SPDX-SnippetEnd

	BMessage device;
	for (int32 i = 0; devices.FindMessage("remote", i, &device) == B_OK; i++) {
		ssize_t size;
		bdaddr_t* bdaddr;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		// A damaged settings file skips the entry instead of crashing.
		if (device.FindData("bdaddr", B_ANY_TYPE, (const void**)&bdaddr,
				&size) != B_OK || size != (ssize_t)sizeof(bdaddr_t))
			continue;
		ServerRemoteDevice* rd = new ServerRemoteDevice();
		// SPDX-SnippetEnd
		rd->bdaddr = *bdaddr;
		device.FindString("name", &rd->friendly_name);
		device.FindUInt16("clock_offset", &rd->clock_offset);
		device.FindUInt8("pscan_rep_mode", &rd->pscan_rep_mode);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// SaveRemoteDevices() writes the class as three raw bytes, which
		// FindUInt8() never found: after a restart every class was 0, and
		// the SDP thread's headset check saw an unknown class. A file with
		// three uint8 fields is still read.
		const void* deviceClass;
		ssize_t classSize;
		if (device.FindData("class_of_device", B_RAW_TYPE, &deviceClass,
				&classSize) == B_OK
			&& classSize == (ssize_t)sizeof(rd->classOfDevice)) {
			memcpy(rd->classOfDevice, deviceClass, sizeof(rd->classOfDevice));
		} else {
			for (int32 i = 0; i < 3; i++) {
				if (device.FindUInt8("class_of_device", i,
						&rd->classOfDevice[i]) != B_OK)
					rd->classOfDevice[i] = 0;
			}
		}
		// SPDX-SnippetEnd
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		// FindData() hands out a pointer; it was written into the key itself,
		// so every saved link key came back as garbage.
		const void* key;
		if (device.FindData("link key", B_ANY_TYPE, &key, &size) == B_OK
			&& size == (ssize_t)sizeof(linkkey_t))
			memcpy(&rd->link_key, key, sizeof(linkkey_t));
		else
			rd->link_key = LinkKeyUtils::NullKey();
		// SPDX-SnippetEnd
		device.FindUInt8("link type", &rd->link_type);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// The records SaveRemoteDevices() kept, as BlueZ restores them from
		// its cache file and marks the services resolved (src/device.c,
		// load_info()). Only with a link key: without one they are not
		// kept.
		linkkey_t nullKey = LinkKeyUtils::NullKey();
		if (!LinkKeyUtils::Compare(&rd->link_key, &nullKey)
			&& device.FindMessage("services", &rd->services) != B_OK)
			rd->services.MakeEmpty();
		// SPDX-SnippetEnd
		rd->conn_state = RemoteDevice::DISCONNECTED;

		fRemoteDevicesList.AddItem(rd);
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
LocalDeviceImpl::R5SetServices(ServerRemoteDevice* rd,
	const BMessage& services)
{
	rd->services = services;
	// A paired device keeps them for its next link (SaveRemoteDevices()).
	linkkey_t nullKey = LinkKeyUtils::NullKey();
	if (!LinkKeyUtils::Compare(&rd->link_key, &nullKey))
		SaveRemoteDevices();
}
// SPDX-SnippetEnd


ServerRemoteDevice*
LocalDeviceImpl::RemoteDeviceByAddr(bdaddr_t bdaddr)
{
	for (int32 i = 0; i < fRemoteDevicesList.CountItems(); i++) {
		ServerRemoteDevice* rd = fRemoteDevicesList.ItemAt(i);
		if (bdaddrUtils::Compare(rd->bdaddr, bdaddr))
			return rd;
	}
	return NULL;
}


ServerRemoteDevice*
LocalDeviceImpl::RemoteDeviceByHandle(uint16 handle)
{
	for (int32 i = 0; i < fRemoteDevicesList.CountItems(); i++) {
		ServerRemoteDevice* rd = fRemoteDevicesList.ItemAt(i);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		// Only a device whose link is up has this handle.
		if (handle != ServerRemoteDevice::kNoHandle && rd->handle == handle
			&& rd->conn_state != RemoteDevice::DISCONNECTED)
			return rd;
		// SPDX-SnippetEnd
	}
	return NULL;
}


void
LocalDeviceImpl::AddRemoteDevice(ServerRemoteDevice* rd)
{
	fRemoteDevicesList.AddItem(rd);
}


void
LocalDeviceImpl::RemoveRemoteDevice(ServerRemoteDevice* rd)
{
	fRemoteDevicesList.RemoveItem(rd);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// The list does not own its records, and a removed one was never
	// freed. Nothing keeps a record past the event that uses it: every
	// later lookup goes through the list.
	delete rd;
	// SPDX-SnippetEnd
}


RemoteDevicesList*
LocalDeviceImpl::GetRemoteDevicesList()
{
	return &fRemoteDevicesList;
}


#if 0
#pragma mark - Event handling methods -
#endif

template<typename T, typename Header>
inline T*
JumpEventHeader(Header* event)
{
	return (T*)(event + 1);
}


void
LocalDeviceImpl::HandleUnexpectedEvent(struct hci_event_header* event)
{
	// Events here might have not been initated by us
	// TODO: ML mark as handled pass a reply by parameter and reply in common
	switch (event->ecode) {
		case HCI_EVENT_HARDWARE_ERROR:
			HardwareError(
				JumpEventHeader<struct hci_ev_hardware_error>(event));
			break;

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		// An inquiry answer that no scan request waits for (after a cancel,
		// or when the request is gone): not sent to the list.
		case HCI_EVENT_INQUIRY_RESULT:
		case HCI_EVENT_INQUIRY_RESULT_WITH_RSSI:
		case HCI_EVENT_EXTENDED_INQUIRY_RESULT:
			_R5LogInquiryDropped(event->ecode);
			break;
		// SPDX-SnippetEnd

		case HCI_EVENT_CONN_REQUEST:
			ConnectionRequest(
				JumpEventHeader<struct hci_ev_conn_request>(event), NULL);
			break;

		case HCI_EVENT_NUM_COMP_PKTS:
			NumberOfCompletedPackets(
				JumpEventHeader<struct hci_ev_num_comp_pkts>(event));
			break;

		case HCI_EVENT_DISCONNECTION_COMPLETE:
			DisconnectionComplete(
				JumpEventHeader<struct hci_ev_disconnection_complete_reply>(event));
			break;

		case HCI_EVENT_CONN_COMPLETE:
			ConnectionComplete(JumpEventHeader<struct hci_ev_conn_complete>(event));
			break;

		case HCI_EVENT_ENCRYPT_CHANGE:
			EncryptChange(JumpEventHeader<struct hci_ev_encrypt_change>(event));
			break;

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		// Secure Simple Pairing that no petition waited for, for example
		// a second pairing on the same link or one the remote started.
		// Dropped before, so that pairing hung until it timed out.
		// The Link Key Request that starts every authentication was one of
		// them: no petition waits for it, so on the 5625U pairing stopped
		// after "Incoming connection" (16 Nov 2026).
		case HCI_EVENT_LINK_KEY_REQ:
			LinkKeyRequested(
				JumpEventHeader<struct hci_ev_link_key_req>(event), NULL);
			break;

		case HCI_EVENT_LINK_KEY_NOTIFY:
			LinkKeyNotify(
				JumpEventHeader<struct hci_ev_link_key_notify>(event), NULL);
			break;

		case HCI_EVENT_PIN_CODE_REQ:
			PinCodeRequest(
				JumpEventHeader<struct hci_ev_pin_code_req>(event), NULL);
			break;

		case HCI_EVENT_AUTH_COMPLETE:
			AuthComplete(
				JumpEventHeader<struct hci_ev_auth_complete>(event), NULL);
			break;

		case HCI_EVENT_IO_CAPABILITY_REQUEST:
			IOCapabilityRequest(
				JumpEventHeader<struct hci_ev_io_capability_request>(event),
				NULL);
			break;

		// Also without a petition: Numeric Comparison needs the device's
		// IO capability (review of the third stick boot).
		case HCI_EVENT_IO_CAPABILITY_RESPONSE:
			IOCapabilityResponse(
				JumpEventHeader<struct hci_ev_io_capability_response>(event),
				NULL);
			break;

		case HCI_EVENT_USER_CONFIRMATION_REQUEST:
			UserConfirmationRequest(
				JumpEventHeader<struct hci_ev_user_confirmation_request>(event),
				NULL);
			break;

		case HCI_EVENT_USER_PASSKEY_REQUEST:
			UserPasskeyRequest(
				JumpEventHeader<struct r5_hci_ev_user_passkey_request>(event),
				NULL);
			break;

		case R5_HCI_EVENT_USER_PASSKEY_NOTIFICATION:
			UserPasskeyNotification(JumpEventHeader
				<struct r5_hci_ev_user_passkey_notification>(event), NULL);
			break;

		case R5_HCI_EVENT_KEYPRESS_NOTIFICATION:
			KeypressNotification(
				JumpEventHeader<struct r5_hci_ev_keypress_notification>(event),
				NULL);
			break;

		case HCI_EVENT_SIMPLE_PAIRING_COMPLETE:
			SimplePairingComplete(
				JumpEventHeader<struct hci_ev_simple_pairing_complete>(event),
				NULL);
			break;
		// SPDX-SnippetEnd

		default:
			TRACE_BT("Couldn't handle the unexpected event with code: %x", event->ecode);
			break;
	}
}


void
LocalDeviceImpl::HandleExpectedRequest(struct hci_event_header* event,
	BMessage* request)
{
	// we are waiting for a reply
	switch (event->ecode) {
		case HCI_EVENT_INQUIRY_COMPLETE:
			InquiryComplete(JumpEventHeader<uint8>(event), request);
			break;

		case HCI_EVENT_INQUIRY_RESULT:
			InquiryResult(JumpEventHeader<uint8>(event), request);
			break;

		case HCI_EVENT_AUTH_COMPLETE:
			AuthComplete(JumpEventHeader<struct hci_ev_auth_complete>(event), request);
			break;

		case HCI_EVENT_REMOTE_NAME_REQUEST_COMPLETE:
			RemoteNameRequestComplete(
				JumpEventHeader
					<struct hci_ev_remote_name_request_complete_reply>
				(event), request);
			break;

		case HCI_EVENT_CHANGE_CONN_LINK_KEY_COMPLETE:
			break;

		case HCI_EVENT_MASTER_LINK_KEY_COMPL:
			break;

		case HCI_EVENT_RMT_FEATURES:
			break;

		case HCI_EVENT_RMT_VERSION:
			break;

		case HCI_EVENT_QOS_SETUP_COMPLETE:
			break;

		case HCI_EVENT_FLUSH_OCCUR:
			break;

		case HCI_EVENT_ROLE_CHANGE:
			RoleChange(
				JumpEventHeader<struct hci_ev_role_change>(event), request);
			break;

		case HCI_EVENT_MODE_CHANGE:
			break;

		case HCI_EVENT_RETURN_LINK_KEYS:
			ReturnLinkKeys(
				JumpEventHeader<struct hci_ev_return_link_keys>(event));
			break;

		case HCI_EVENT_LINK_KEY_REQ:
			LinkKeyRequested(
				JumpEventHeader<struct hci_ev_link_key_req>(event), request);
			break;

		case HCI_EVENT_LINK_KEY_NOTIFY:
			LinkKeyNotify(
				JumpEventHeader<struct hci_ev_link_key_notify>(event), request);
			break;

		case HCI_EVENT_LOOPBACK_COMMAND:
			break;

		case HCI_EVENT_DATA_BUFFER_OVERFLOW:
			break;

		case HCI_EVENT_MAX_SLOT_CHANGE:
			MaxSlotChange(JumpEventHeader<struct hci_ev_max_slot_change>(event),
			request);
			break;

		case HCI_EVENT_READ_CLOCK_OFFSET_COMPL:
			break;

		case HCI_EVENT_CON_PKT_TYPE_CHANGED:
			break;

		case HCI_EVENT_QOS_VIOLATION:
			break;

		case HCI_EVENT_PAGE_SCAN_REP_MODE_CHANGE:
			PageScanRepetitionModeChange(
				JumpEventHeader<struct hci_ev_page_scan_rep_mode_change>(event),
				request);
			break;

		case HCI_EVENT_FLOW_SPECIFICATION:
			break;

		case HCI_EVENT_INQUIRY_RESULT_WITH_RSSI:
			InquiryResultWithRSSI(JumpEventHeader<uint8>(event), request);
			break;
		case HCI_EVENT_EXTENDED_INQUIRY_RESULT:
			ExtendedInquiryResult(JumpEventHeader<uint8>(event), request);
			break;

		case HCI_EVENT_REMOTE_EXTENDED_FEATURES:
			break;

		case HCI_EVENT_SYNCHRONOUS_CONNECTION_COMPLETED:
			break;

		case HCI_EVENT_SYNCHRONOUS_CONNECTION_CHANGED:
			break;

		case HCI_EVENT_IO_CAPABILITY_REQUEST:
			IOCapabilityRequest(JumpEventHeader<struct hci_ev_io_capability_request>(event),
				request);
			break;

		case HCI_EVENT_IO_CAPABILITY_RESPONSE:
			IOCapabilityResponse(JumpEventHeader<struct hci_ev_io_capability_response>(event),
				request);
			break;

		case HCI_EVENT_USER_CONFIRMATION_REQUEST:
			UserConfirmationRequest(JumpEventHeader<struct hci_ev_user_confirmation_request>(event),
				request);
			break;

		case HCI_EVENT_SIMPLE_PAIRING_COMPLETE:
			SimplePairingComplete(JumpEventHeader<struct hci_ev_simple_pairing_complete>(event),
				request);
			break;

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		case HCI_EVENT_USER_PASSKEY_REQUEST:
			UserPasskeyRequest(
				JumpEventHeader<struct r5_hci_ev_user_passkey_request>(event),
				request);
			break;

		case R5_HCI_EVENT_USER_PASSKEY_NOTIFICATION:
			UserPasskeyNotification(JumpEventHeader
				<struct r5_hci_ev_user_passkey_notification>(event), request);
			break;

		case R5_HCI_EVENT_KEYPRESS_NOTIFICATION:
			KeypressNotification(
				JumpEventHeader<struct r5_hci_ev_keypress_notification>(event),
				request);
			break;
		// SPDX-SnippetEnd

		case HCI_EVENT_PIN_CODE_REQ:
			PinCodeRequest(JumpEventHeader<struct hci_ev_pin_code_req>(event), NULL);
			break;
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
/*static*/ bool
LocalDeviceImpl::_EventFits(const struct hci_event_header* event, size_t size)
{
	if (event == NULL || size < sizeof(*event)
		|| size - sizeof(*event) < event->elen)
		return false;

	// Fixed-size events that the pairing code reads (7.7.40 to 7.7.49).
	size_t minimum = 0;
	switch (event->ecode) {
		case HCI_EVENT_IO_CAPABILITY_REQUEST:
			minimum = sizeof(struct hci_ev_io_capability_request);
			break;
		case HCI_EVENT_IO_CAPABILITY_RESPONSE:
			minimum = sizeof(struct hci_ev_io_capability_response);
			break;
		case HCI_EVENT_USER_CONFIRMATION_REQUEST:
			minimum = sizeof(struct hci_ev_user_confirmation_request);
			break;
		case HCI_EVENT_USER_PASSKEY_REQUEST:
			minimum = sizeof(struct r5_hci_ev_user_passkey_request);
			break;
		case HCI_EVENT_SIMPLE_PAIRING_COMPLETE:
			minimum = sizeof(struct hci_ev_simple_pairing_complete);
			break;
		case R5_HCI_EVENT_USER_PASSKEY_NOTIFICATION:
			minimum = sizeof(struct r5_hci_ev_user_passkey_notification);
			break;
		case R5_HCI_EVENT_KEYPRESS_NOTIFICATION:
			minimum = sizeof(struct r5_hci_ev_keypress_notification);
			break;
		case HCI_EVENT_LINK_KEY_REQ:
			minimum = sizeof(struct hci_ev_link_key_req);
			break;
		case HCI_EVENT_LINK_KEY_NOTIFY:
			minimum = sizeof(struct hci_ev_link_key_notify);
			break;
		case HCI_EVENT_PIN_CODE_REQ:
			minimum = sizeof(struct hci_ev_pin_code_req);
			break;
		case HCI_EVENT_AUTH_COMPLETE:
			minimum = sizeof(struct hci_ev_auth_complete);
			break;
		case HCI_EVENT_ENCRYPT_CHANGE:
			minimum = sizeof(struct hci_ev_encrypt_change);
			break;
		case HCI_EVENT_CONN_COMPLETE:
			minimum = sizeof(struct hci_ev_conn_complete);
			break;
	}
	if (event->elen < minimum)
		return false;

	// Events that carry a count of records (Core 6.0, Vol 4, Part E, 7.7):
	// the count and every record must lie within the event.
	const uint8* data = (const uint8*)(event + 1);
	size_t recordSize;
	switch (event->ecode) {
		case HCI_EVENT_INQUIRY_RESULT:
			// BD_ADDR, Page_Scan_Repetition_Mode, two reserved bytes,
			// Class_Of_Device, Clock_Offset (7.7.2)
			recordSize = 6 + 1 + 2 + 3 + 2;
			break;
		case HCI_EVENT_INQUIRY_RESULT_WITH_RSSI:
			// BD_ADDR, Page_Scan_Repetition_Mode, reserved, Class_Of_Device,
			// Clock_Offset, RSSI (7.7.33)
			recordSize = 6 + 1 + 1 + 3 + 2 + 1;
			break;
		case HCI_EVENT_EXTENDED_INQUIRY_RESULT:
			recordSize = sizeof(hci_ev_extended_inquiry_info);
			break;
		case HCI_EVENT_RETURN_LINK_KEYS:
			// BD_ADDR, Link_Key (7.7.21)
			recordSize = 6 + 16;
			break;
		case HCI_EVENT_NUM_COMP_PKTS:
			// Connection_Handle, Num_Completed_Packets (7.7.19)
			recordSize = 2 + 2;
			break;
		default:
			return true;
	}

	if (event->elen < 1)
		return false;
	return 1 + (size_t)data[0] * recordSize <= event->elen;
}
// SPDX-SnippetEnd


void
LocalDeviceImpl::HandleEvent(struct hci_event_header* event, size_t size)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// The radio's own lengths and counts were trusted, so an Inquiry Result
	// with 255 responses read 14 * 255 bytes from a 260-byte buffer (review
	// of #4286). Skip an event that does not fit what was received.
	// Every inquiry answer the radio sends, counted before it is checked
	// or parsed, so the scan's last line shows where answers stop.
	if (size >= sizeof(*event)) {
		if (event->ecode == HCI_EVENT_INQUIRY_RESULT)
			fInquiryEvents[0]++;
		else if (event->ecode == HCI_EVENT_INQUIRY_RESULT_WITH_RSSI)
			fInquiryEvents[1]++;
		else if (event->ecode == HCI_EVENT_EXTENDED_INQUIRY_RESULT)
			fInquiryEvents[2]++;
	}
	if (!_EventFits(event, size)) {
		syslog(LOG_WARNING, "bluetooth_server: dropped event %#x: %"
			B_PRIuSIZE " bytes do not hold what it declares",
			size >= sizeof(*event) ? event->ecode : 0, size);
		return;
	}
	// Answers worth a log line while pairing does not work yet (outside
	// diagnosis of the first sticks). Only logged; they go on.
	if (event->ecode == HCI_EVENT_CMD_COMPLETE && event->elen >= 4) {
		const uint8* data = (const uint8*)(event + 1);
		const uint16 opcode = data[1] | (data[2] << 8);
		if (opcode == PACK_OPCODE(OGF_LINK_CONTROL,
				OCF_IO_CAPABILITY_REQUEST_REPLY)) {
			syslog(LOG_INFO, "bluetooth_server: io capability reply answered"
				" %#x", data[3]);
		}
	}
	// Step 7c: the voice link's events (a voice connection request, its
	// completion, its disconnection, a refused setup) never reach the ACL
	// code below, which took a voice request for a new ACL link.
	if (_R5VoiceEvent(event))
		return;
	// The server's own Remote Name Requests (LocalDeviceNames.cpp).
	if (_R5NameEvent(event))
		return;
	_SupportedCommandsEvent(event);
	// The size of a link's key, and a new key on a link.
	if (_KeySizeEvent(event))
		return;
	// The remote host features the server asked for itself.
	if (event->ecode == HCI_EVENT_REMOTE_EXTENDED_FEATURES
		&& event->elen >= sizeof(struct hci_ev_remote_extended_features)) {
		const struct hci_ev_remote_extended_features* features
			= JumpEventHeader<struct hci_ev_remote_extended_features>(event);
		const uint16 handle = B_LENDIAN_TO_HOST_INT16(features->handle)
			& 0x0fff;
		if (_TakeFeatureHandle(handle)) {
			const uint64 bits = B_LENDIAN_TO_HOST_INT64(
				features->extended_lmp_features);
			syslog(LOG_INFO, "bluetooth_server: remote host features read"
				" (%#x, page %u, ssp host %s)", features->status,
				features->page_number,
				features->status == BT_OK && features->page_number == 1
					? ((bits & 1) != 0 ? "yes" : "no") : "unknown");
			Authenticate(handle);
			return;
		}
	}
	// A refused Read Remote Extended Features: authenticate anyway.
	if (event->ecode == HCI_EVENT_CMD_STATUS
		&& event->elen >= sizeof(struct hci_ev_cmd_status)) {
		const struct hci_ev_cmd_status* status
			= JumpEventHeader<struct hci_ev_cmd_status>(event);
		if (status->opcode == PACK_OPCODE(OGF_LINK_CONTROL, 0x001c)
			&& status->status != BT_OK && !fFeatureHandles.empty()) {
			const uint16 handle = fFeatureHandles.front();
			fFeatureHandles.erase(fFeatureHandles.begin());
			syslog(LOG_NOTICE, "bluetooth_server: remote host features not"
				" read (%#x)", status->status);
			Authenticate(handle);
			return;
		}
		if (status->opcode == PACK_OPCODE(OGF_LINK_CONTROL, 0x001c))
			return;
	}
	// LE events and the answers to LE commands belong to LEManager. An
	// answer someone else also waits for (the kit asking the address
	// while LEManager does) goes on to them as well.
	if (fLE != NULL && fLE->HandleEvent(event, size)) {
		bool shared = false;
		if (event->ecode == HCI_EVENT_CMD_COMPLETE) {
			shared = FindPetition(event->ecode, JumpEventHeader<
				struct hci_ev_cmd_complete>(event)->opcode) != NULL;
		} else if (event->ecode == HCI_EVENT_CMD_STATUS) {
			const uint16 opcode = JumpEventHeader<
				struct hci_ev_cmd_status>(event)->opcode;
			shared = FindPetition(event->ecode, opcode) != NULL
				|| FindPetition(HCI_EVENT_CMD_COMPLETE, opcode) != NULL;
		}
		if (!shared)
			return;
	}
	// SPDX-SnippetEnd

/*
	printf("### Incoming event: len = %d\n", event->elen);
	for (int16 index = 0; index < event->elen + 2; index++) {
		printf("%x:", ((uint8*)event)[index]);
	}
	printf("### \n");
*/
	BMessage* request = NULL;
	int32 eventIndexLocation;

	// Check if it is a requested one
	switch (event->ecode) {
		case HCI_EVENT_CMD_COMPLETE:
		{
			struct hci_ev_cmd_complete* commandComplete
				= JumpEventHeader<struct hci_ev_cmd_complete>(event);

			TRACE_BT("LocalDeviceImpl: Incoming CommandComplete(%d) for %s\n", commandComplete->ncmd,
				BluetoothCommandOpcode(commandComplete->opcode));

			request = FindPetition(event->ecode, commandComplete->opcode,
				&eventIndexLocation);

			if (request != NULL)
				CommandComplete(commandComplete, request, eventIndexLocation);

			break;
		}
		case HCI_EVENT_CMD_STATUS:
		{
			struct hci_ev_cmd_status* commandStatus
				= JumpEventHeader<struct hci_ev_cmd_status>(event);

			TRACE_BT("LocalDeviceImpl: Incoming CommandStatus(%d)(%s) for %s\n", commandStatus->ncmd,
				BluetoothError(commandStatus->status),
				BluetoothCommandOpcode(commandStatus->opcode));

			request = FindPetition(event->ecode, commandStatus->opcode,
				&eventIndexLocation);
			if (request != NULL)
				CommandStatus(commandStatus, request, eventIndexLocation);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			// SPDX-License-Identifier: MIT
			else if (commandStatus->status != BT_OK) {
				// A command that waits for Command Complete was refused with
				// Command Status instead: unknown to this radio (Core 6.0,
				// Vol 4, Part E, 4.5), or the 2 s timeout of h2generic. The
				// one who asked waited forever (the kit has no timeout), and
				// on the 5625U the Settings page hung on "Starting
				// Bluetooth". Answer with the error.
				request = FindPetition(HCI_EVENT_CMD_COMPLETE,
					commandStatus->opcode, &eventIndexLocation);
				if (request != NULL
					&& commandStatus->opcode == PACK_OPCODE(
						OGF_CONTROL_BASEBAND, OCF_READ_STORED_LINK_KEY)
					&& commandStatus->status == 0x01) {
					// 0x0c0d is Read Stored Link Key. Write Link Policy
					// Settings is 0x080d and is not sent. The kit asks for
					// the controller's key store when a LocalDevice opens.
					// The MT7961 answers Unknown Command. Keys stay in the
					// server, so the waiter is told there is nothing to add.
					syslog(LOG_INFO, "bluetooth_server: hci%" B_PRId32
						" does not store link keys; they stay on the"
						" computer", GetID());
					bool own = request->HasBool("r5_setup");
					if (!own) {
						BMessage reply;
						reply.AddUInt8("status", BT_OK);
						request->SendReply(&reply);
					}
					ClearWantedEvent(request);
					if (own)
						delete request;
				} else if (request != NULL)
					_RefuseRequest(request, commandStatus->opcode,
						commandStatus->status);
			}
			// SPDX-SnippetEnd

			break;
		}
		default:
			TRACE_BT("LocalDeviceImpl: Incoming %s event\n", BluetoothEvent(event->ecode));

			request = FindPetition(event->ecode);
			if (request != NULL)
				HandleExpectedRequest(event, request);

			break;
	}

	if (request == NULL) {
		TRACE_BT("LocalDeviceImpl: Event %s could not be understood or delivered\n",
			BluetoothEvent(event->ecode));
		HandleUnexpectedEvent(event);
	}
}


#if 0
#pragma mark -
#endif


void
LocalDeviceImpl::CommandComplete(struct hci_ev_cmd_complete* event,
	BMessage* request, int32 index)
{
	int16 opcodeExpected;
	BMessage reply;
	status_t status;

	// Handle command complete information
	request->FindInt16("opcodeExpected", index, &opcodeExpected);

	if (request->IsSourceWaiting() == false) {
		TRACE_BT("LocalDeviceImpl: Nobody waiting for the event\n");
	}

	switch ((uint16)opcodeExpected) {

		case PACK_OPCODE(OGF_INFORMATIONAL_PARAM, OCF_READ_LOCAL_VERSION):
		{
			struct hci_rp_read_loc_version* version
				= JumpEventHeader<struct hci_rp_read_loc_version,
				struct hci_ev_cmd_complete>(event);


			if (version->status == BT_OK) {

				if (!IsPropertyAvailable("hci_version"))
					fProperties->AddInt8("hci_version", version->hci_version);

				if (!IsPropertyAvailable("hci_revision")) {
					fProperties->AddInt16("hci_revision",
						version->hci_revision);
				}

				if (!IsPropertyAvailable("lmp_version"))
					fProperties->AddInt8("lmp_version", version->lmp_version);

				if (!IsPropertyAvailable("lmp_subversion")) {
					fProperties->AddInt16("lmp_subversion",
						version->lmp_subversion);
				}

				if (!IsPropertyAvailable("manufacturer")) {
					fProperties->AddInt16("manufacturer",
						version->manufacturer);
				}
			}

			TRACE_BT("LocalDeviceImpl: Reply for Local Version %x\n", version->status);

			reply.AddUInt8("status", version->status);
			status = request->SendReply(&reply);
			//printf("Sending reply... %ld\n", status);
			// debug reply.PrintToStream();

			// This request is not gonna be used anymore
			ClearWantedEvent(request);
			break;
		}

		case  PACK_OPCODE(OGF_CONTROL_BASEBAND, OCF_READ_PG_TIMEOUT):
		{
			struct hci_rp_read_page_timeout* pageTimeout
				= JumpEventHeader<struct hci_rp_read_page_timeout,
				struct hci_ev_cmd_complete>(event);

			if (pageTimeout->status == BT_OK) {
				fProperties->AddInt16("page_timeout",
					pageTimeout->page_timeout);

				TRACE_BT("LocalDeviceImpl: Page Timeout=%x\n", pageTimeout->page_timeout);
			}

			reply.AddUInt8("status", pageTimeout->status);
			reply.AddInt32("result", pageTimeout->page_timeout);
			status = request->SendReply(&reply);
			//printf("Sending reply... %ld\n", status);
			// debug reply.PrintToStream();

			// This request is not gonna be used anymore
			ClearWantedEvent(request);
			break;
		}

		case PACK_OPCODE(OGF_INFORMATIONAL_PARAM, OCF_READ_LOCAL_FEATURES):
		{
			struct hci_rp_read_loc_features* features
				= JumpEventHeader<struct hci_rp_read_loc_features,
				struct hci_ev_cmd_complete>(event);

			if (features->status == BT_OK) {

				if (!IsPropertyAvailable("features")) {
					fProperties->AddData("features", B_ANY_TYPE,
						&features->features, 8);

					uint16 packetType = HCI_DM1 | HCI_DH1 | HCI_HV1;

					bool roleSwitch
						= (features->features[0] & LMP_RSWITCH) != 0;
					bool encryptCapable
						= (features->features[0] & LMP_ENCRYPT) != 0;

					if (features->features[0] & LMP_3SLOT)
						packetType |= (HCI_DM3 | HCI_DH3);

					if (features->features[0] & LMP_5SLOT)
						packetType |= (HCI_DM5 | HCI_DH5);

					if (features->features[1] & LMP_HV2)
						packetType |= (HCI_HV2);

					if (features->features[1] & LMP_HV3)
						packetType |= (HCI_HV3);

					fProperties->AddInt16("packet_type", packetType);
					fProperties->AddBool("role_switch_capable", roleSwitch);
					fProperties->AddBool("encrypt_capable", encryptCapable);

					TRACE_BT("LocalDeviceImpl: Packet type %x role switch %d encrypt %d\n",
						packetType, roleSwitch, encryptCapable);
				}

			}

			TRACE_BT("LocalDeviceImpl: Reply for Local Features %x\n", features->status);

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			// SPDX-License-Identifier: MIT
			// SetupController(): the next step writes Simple Pairing Mode
			// or the Event Mask. Nobody waits for a reply.
			if (request->HasBool("r5_setup")) {
				ClearWantedEvent(request);
				delete request;
				if (features->status != BT_OK) {
					syslog(LOG_WARNING, "bluetooth_server: hci%" B_PRId32
						" read features failed (%#x), event mask unchanged",
						GetID(), features->status);
					break;
				}
				memcpy(fFeatures, features->features, sizeof(fFeatures));
				fHasSSP = r5_has_ssp(fFeatures);
				if (fHasSSP)
					_WriteSimplePairingMode();
				else
					_WriteEventMask();
				break;
			}
			// SPDX-SnippetEnd

			reply.AddUInt8("status", features->status);
			status = request->SendReply(&reply);
			//printf("Sending reply... %ld\n", status);
			// debug reply.PrintToStream();

			// This request is not gonna be used anymore
			ClearWantedEvent(request);
			break;
		}

		case PACK_OPCODE(OGF_INFORMATIONAL_PARAM, OCF_READ_BUFFER_SIZE):
		{
			struct hci_rp_read_buffer_size* buffer
				= JumpEventHeader<struct hci_rp_read_buffer_size,
				struct hci_ev_cmd_complete>(event);

			if (buffer->status == BT_OK) {

				if (!IsPropertyAvailable("acl_mtu"))
					fProperties->AddInt16("acl_mtu", buffer->acl_mtu);

				if (!IsPropertyAvailable("sco_mtu"))
					fProperties->AddInt8("sco_mtu", buffer->sco_mtu);

				if (!IsPropertyAvailable("acl_max_pkt"))
					fProperties->AddInt16("acl_max_pkt", buffer->acl_max_pkt);

				if (!IsPropertyAvailable("sco_max_pkt"))
					fProperties->AddInt16("sco_max_pkt", buffer->sco_max_pkt);

			}

			TRACE_BT("LocalDeviceImpl: Reply for Read Buffer Size %x\n", buffer->status);

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 jmgasper
			// SPDX-License-Identifier: MIT
			// The first step of SetupController(): the kernel took the ACL
			// length and buffer count out of this answer on its way here
			// (bluetooth.cpp). Nobody waits for a reply; the setup goes on
			// even when the radio refused it.
			if (request->HasBool("r5_setup")) {
				syslog(LOG_INFO, "bluetooth_server: hci%" B_PRId32 " ACL"
					" buffers %u of %u bytes (%#x)", GetID(),
					(unsigned)B_LENDIAN_TO_HOST_INT16(buffer->acl_max_pkt),
					(unsigned)B_LENDIAN_TO_HOST_INT16(buffer->acl_mtu),
					buffer->status);
				ClearWantedEvent(request);
				delete request;
				_ReadLocalFeaturesForSetup();
				break;
			}
			// SPDX-SnippetEnd


			reply.AddUInt8("status", buffer->status);
			status = request->SendReply(&reply);
			//printf("Sending reply... %ld\n", status);
			// debug reply.PrintToStream();

			// This request is not gonna be used anymore
			ClearWantedEvent(request);
			break;
		}

		case PACK_OPCODE(OGF_INFORMATIONAL_PARAM, OCF_READ_LOCAL_SUPPORTED_COMMANDS):
		{
			struct hci_rp_read_loc_supported_cmd* supported_commands
				= JumpEventHeader<struct hci_rp_read_loc_supported_cmd,
				struct hci_ev_cmd_complete>(event);

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// Asked by the server: _SupportedCommandsEvent() took it.
			if (request->HasBool("r5_setup")) {
				ClearWantedEvent(request);
				delete request;
				break;
			}
			// SPDX-SnippetEnd

			if (supported_commands->status == BT_OK) {

				if (!IsPropertyAvailable("supported_commands"))
					fProperties->AddData("supported_commands", B_ANY_TYPE,
						&supported_commands->supported_commands, 64);

			}

			TRACE_BT("LocalDeviceImpl: Reply for Supported Commands %x\n",
				supported_commands->status);

			reply.AddUInt8("status", supported_commands->status);
			status = request->SendReply(&reply);
			// printf("Sending reply... %d\n", status);
			// debug reply.PrintToStream();

			// This request is not gonna be used anymore
			ClearWantedEvent(request);
			break;
		}

		case PACK_OPCODE(OGF_INFORMATIONAL_PARAM, OCF_READ_BD_ADDR):
		{
			struct hci_rp_read_bd_addr* readbdaddr
				= JumpEventHeader<struct hci_rp_read_bd_addr,
				struct hci_ev_cmd_complete>(event);

			if (readbdaddr->status == BT_OK) {
				reply.AddData("bdaddr", B_ANY_TYPE, &readbdaddr->bdaddr,
					sizeof(bdaddr_t));
			}

			TRACE_BT("LocalDeviceImpl: Read bdaddr status = %x\n", readbdaddr->status);

			reply.AddUInt8("status", readbdaddr->status);
			status = request->SendReply(&reply);
			//printf("Sending reply... %ld\n", status);
			// debug reply.PrintToStream();

			// This request is not gonna be used anymore
			ClearWantedEvent(request);
			break;
		}

		case PACK_OPCODE(OGF_CONTROL_BASEBAND, OCF_READ_CLASS_OF_DEV):
		{
			struct hci_read_dev_class_reply* classDev
				= JumpEventHeader<struct hci_read_dev_class_reply,
				struct hci_ev_cmd_complete>(event);

			if (classDev->status == BT_OK) {
				reply.AddData("devclass", B_ANY_TYPE, &classDev->dev_class,
					sizeof(classDev->dev_class));
			}

			TRACE_BT("LocalDeviceImpl: Read DeviceClass status = %x DeviceClass = [%x][%x][%x]\n",
				classDev->status, classDev->dev_class[0],
				classDev->dev_class[1], classDev->dev_class[2]);


			reply.AddUInt8("status", classDev->status);
			status = request->SendReply(&reply);
			//printf("Sending reply... %ld\n", status);
			// debug reply.PrintToStream();

			// This request is not gonna be used anymore
			ClearWantedEvent(request);
			break;
		}

		case PACK_OPCODE(OGF_CONTROL_BASEBAND, OCF_READ_LOCAL_NAME):
		{
			struct hci_rp_read_local_name* readLocalName
				= JumpEventHeader<struct hci_rp_read_local_name,
				struct hci_ev_cmd_complete>(event);


			if (readLocalName->status == BT_OK) {
				reply.AddString("friendlyname",
					(const char*)readLocalName->local_name);
			}

			TRACE_BT("LocalDeviceImpl: Friendly name status %x\n", readLocalName->status);

			reply.AddUInt8("status", readLocalName->status);
			status = request->SendReply(&reply);
			//printf("Sending reply... %ld\n", status);
			// debug reply.PrintToStream();

			// This request is not gonna be used anymore
			ClearWantedEvent(request);
			break;
		}

		case PACK_OPCODE(OGF_LINK_CONTROL, OCF_PIN_CODE_REPLY):
		{
			uint8* statusReply = (uint8*)(event + 1);

			// TODO: This reply has to match the BDADDR of the outgoing message
			TRACE_BT("LocalDeviceImpl: pincode accept status %x\n", *statusReply);

			reply.AddUInt8("status", *statusReply);
			status = request->SendReply(&reply);
			//printf("Sending reply... %ld\n", status);
			// debug reply.PrintToStream();

			// This request is not gonna be used anymore
			//ClearWantedEvent(request, HCI_EVENT_CMD_COMPLETE, opcodeExpected);
			ClearWantedEvent(request);
			break;
		}

		case PACK_OPCODE(OGF_LINK_CONTROL, OCF_PIN_CODE_NEG_REPLY):
		{
			uint8* statusReply = (uint8*)(event + 1);

			// TODO: This reply might match the BDADDR of the outgoing message
			// => FindPetition should be expanded....
			TRACE_BT("LocalDeviceImpl: pincode reject status %x\n", *statusReply);

			reply.AddUInt8("status", *statusReply);
			status = request->SendReply(&reply);
			//printf("Sending reply... %ld\n", status);
			// debug reply.PrintToStream();

			// This request is not gonna be used anymore
			ClearWantedEvent(request, HCI_EVENT_CMD_COMPLETE, opcodeExpected);
			break;
		}

		case PACK_OPCODE(OGF_CONTROL_BASEBAND, OCF_READ_STORED_LINK_KEY):
		{
			struct hci_read_stored_link_key_reply* linkKeyRetrieval
				= JumpEventHeader<struct hci_read_stored_link_key_reply,
				struct hci_ev_cmd_complete>(event);

			TRACE_BT("LocalDeviceImpl: Status %s MaxKeys=%d, KeysRead=%d\n",
				BluetoothError(linkKeyRetrieval->status),
				linkKeyRetrieval->max_num_keys,
				linkKeyRetrieval->num_keys_read);

			reply.AddUInt8("status", linkKeyRetrieval->status);
			status = request->SendReply(&reply);
			//printf("Sending reply... %ld\n", status);
			// debug reply.PrintToStream();

			ClearWantedEvent(request);
			break;
		}

		case PACK_OPCODE(OGF_LINK_CONTROL, OCF_LINK_KEY_NEG_REPLY):
		case PACK_OPCODE(OGF_LINK_CONTROL, OCF_LINK_KEY_REPLY):
		{
			struct hci_cp_link_key_reply_reply* linkKeyReply
				= JumpEventHeader<struct hci_cp_link_key_reply_reply,
				struct hci_ev_cmd_complete>(event);

			TRACE_BT("LocalDeviceImpl: Status %s addresss=%s\n", BluetoothError(linkKeyReply->status),
				bdaddrUtils::ToString(linkKeyReply->bdaddr).String());

			ClearWantedEvent(request, HCI_EVENT_CMD_COMPLETE, opcodeExpected);
			break;
		}

		case  PACK_OPCODE(OGF_CONTROL_BASEBAND, OCF_READ_SCAN_ENABLE):
		{
			struct hci_read_scan_enable* scanEnable
				= JumpEventHeader<struct hci_read_scan_enable,
				struct hci_ev_cmd_complete>(event);

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// The server's own read-back (_ReadScanState()): what the radio
			// really has, not what was written.
			if (request->HasBool("r5_setup")) {
				syslog(LOG_INFO, "bluetooth_server: hci%" B_PRId32 " scan "
					"enable read back %#x (page scan %s, inquiry scan %s, "
					"status %#x)", GetID(), scanEnable->enable,
					(scanEnable->enable & 0x02) != 0 ? "on" : "off",
					(scanEnable->enable & 0x01) != 0 ? "on" : "off",
					scanEnable->status);
				ClearWantedEvent(request);
				delete request;
				break;
			}
			// SPDX-SnippetEnd

			if (scanEnable->status == BT_OK) {
				fProperties->AddInt8("scan_enable", scanEnable->enable);

				TRACE_BT("LocalDeviceImpl: enable = %x\n", scanEnable->enable);
			}

			reply.AddUInt8("status", scanEnable->status);
			reply.AddInt8("scan_enable", scanEnable->enable);
			status = request->SendReply(&reply);
			printf("Sending reply. scan_enable = %d\n", scanEnable->enable);
			// debug reply.PrintToStream();

			// This request is not gonna be used anymore
			ClearWantedEvent(request);
			break;
		}

		// without clearing all events, no reply
		case PACK_OPCODE(OGF_LINK_CONTROL, OCF_IO_CAPABILITY_REQUEST_REPLY):
		case PACK_OPCODE(OGF_LINK_CONTROL, OCF_USER_CONFIRM_REPLY):
		case PACK_OPCODE(OGF_LINK_CONTROL, OCF_USER_CONFIRM_NEG_REPLY):
		{
			TRACE_BT("LocalDeviceImpl: %s for %s status %x\n", __FUNCTION__,
				BluetoothCommandOpcode(opcodeExpected), *(uint8*)(event + 1));
			ClearWantedEvent(request, HCI_EVENT_CMD_COMPLETE, opcodeExpected);
			break;
		}

		case PACK_OPCODE(OGF_LINK_CONTROL, OCF_INQUIRY_CANCEL):
		{
			reply.AddUInt8("status", *(uint8*)(event + 1));

			TRACE_BT("LocalDeviceImpl: %s for %s status %x\n", __FUNCTION__,
				BluetoothCommandOpcode(opcodeExpected), *(uint8*)(event + 1));

			status = request->SendReply(&reply);
			printf("%s: Sending reply write...\n", __func__);
			if (status < B_OK)
				printf("%s: Error sending reply write!\n", __func__);

			BMessage* inquiry_request = FindPetition(HCI_EVENT_INQUIRY_COMPLETE);
			if (inquiry_request != NULL)
				ClearWantedEvent(inquiry_request);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			// SPDX-License-Identifier: MIT
			if (fLE != NULL)
				fLE->StopScan();
			_R5InquiryEnded();
			// SPDX-SnippetEnd

			ClearWantedEvent(request);
			break;
		}

		// place here all CC that just replies a uint8 status
		case PACK_OPCODE(OGF_LINK_CONTROL, OCF_SET_CONN_ENCRYPT):
		case PACK_OPCODE(OGF_LINK_CONTROL, OCF_CREATE_CONN_CANCEL):
		case PACK_OPCODE(OGF_CONTROL_BASEBAND, OCF_RESET):
		case PACK_OPCODE(OGF_CONTROL_BASEBAND, OCF_WRITE_SCAN_ENABLE):
		case PACK_OPCODE(OGF_CONTROL_BASEBAND, OCF_WRITE_CLASS_OF_DEV):
		case PACK_OPCODE(OGF_CONTROL_BASEBAND, OCF_WRITE_PG_TIMEOUT):
		case PACK_OPCODE(OGF_CONTROL_BASEBAND, OCF_WRITE_CA_TIMEOUT):
		case PACK_OPCODE(OGF_CONTROL_BASEBAND, OCF_WRITE_AUTH_ENABLE):
		case PACK_OPCODE(OGF_CONTROL_BASEBAND, OCF_WRITE_LOCAL_NAME):
		case PACK_OPCODE(OGF_VENDOR_CMD, OCF_WRITE_BCM2035_BDADDR):
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		case PACK_OPCODE(OGF_LINK_CONTROL, R5_OCF_USER_PASSKEY_REPLY):
		case PACK_OPCODE(OGF_LINK_CONTROL, R5_OCF_USER_PASSKEY_NEG_REPLY):
		case kOpWriteInquiryMode:
		case kOpWriteDefaultLinkPolicy:
		case kOpWritePageScanActivity:
		case kOpWritePageScanType:
		// SPDX-SnippetEnd
		{
			reply.AddUInt8("status", *(uint8*)(event + 1));

			TRACE_BT("LocalDeviceImpl: %s for %s status %x\n", __FUNCTION__,
				BluetoothCommandOpcode(opcodeExpected), *(uint8*)(event + 1));

			status = request->SendReply(&reply);
			printf("%s: Sending reply write...\n", __func__);
			if (status < B_OK)
				printf("%s: Error sending reply write!\n", __func__);

			ClearWantedEvent(request);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			// SPDX-License-Identifier: MIT
			// A reset clears the Event Mask and Simple Pairing Mode.
			// The server's own reset (ResetController()) goes on to the
			// setup even when refused.
			if ((uint16)opcodeExpected
					== PACK_OPCODE(OGF_CONTROL_BASEBAND, OCF_RESET)
				&& (*(uint8*)(event + 1) == BT_OK
					|| request->HasBool("r5_setup"))) {
				syslog(LOG_INFO, "bluetooth_server: hci%" B_PRId32 " reset"
					" (%#x)", GetID(), *(uint8*)(event + 1));
				SetupController();
			}
			// The server's own setup step (Write Scan Enable) has no sender.
			if ((uint16)opcodeExpected
					== PACK_OPCODE(OGF_CONTROL_BASEBAND, OCF_WRITE_SCAN_ENABLE)
				&& request->HasBool("r5_setup")) {
				syslog(LOG_INFO, "bluetooth_server: hci%" B_PRId32 " scan "
					"enable %#x (page scan %s, %#x)", GetID(), fScanMode,
					(fScanMode & 0x02) != 0 ? "on" : "off",
					*(uint8*)(event + 1));
			}
			if (request->HasBool("r5_setup")
				&& ((uint16)opcodeExpected == kOpWriteDefaultLinkPolicy
					|| (uint16)opcodeExpected == kOpWriteAcceptTimeout
					|| (uint16)opcodeExpected == kOpWriteClassOfDevice
					|| (uint16)opcodeExpected == kOpWritePageScanActivity
					|| (uint16)opcodeExpected == kOpWritePageScanType)) {
				const char* what = "class of device";
				if ((uint16)opcodeExpected == kOpWriteDefaultLinkPolicy)
					what = "default link policy";
				else if ((uint16)opcodeExpected == kOpWritePageScanActivity)
					what = "page scan every 320 ms";
				else if ((uint16)opcodeExpected == kOpWritePageScanType)
					what = "interlaced page scan";
				else if ((uint16)opcodeExpected == kOpWriteAcceptTimeout)
					what = "connection accept timeout";
				syslog(*(uint8*)(event + 1) == BT_OK ? LOG_INFO : LOG_WARNING,
					"bluetooth_server: hci%" B_PRId32 " %s (%#x)", GetID(),
					what, *(uint8*)(event + 1));
			}
			if (request->HasBool("r5_setup"))
				delete request;
			// SPDX-SnippetEnd
			break;
		}

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		case PACK_OPCODE(OGF_CONTROL_BASEBAND, R5_OCF_WRITE_SIMPLE_PAIRING_MODE):
		case PACK_OPCODE(OGF_CONTROL_BASEBAND, R5_OCF_SET_EVENT_MASK):
		{
			uint8 commandStatus = *(uint8*)(event + 1);
			bool simplePairing = (uint16)opcodeExpected
				== PACK_OPCODE(OGF_CONTROL_BASEBAND,
					R5_OCF_WRITE_SIMPLE_PAIRING_MODE);
			ClearWantedEvent(request);
			delete request;

			if (commandStatus != BT_OK) {
				syslog(LOG_WARNING, "bluetooth_server: hci%" B_PRId32
					" %s failed (%#x)", GetID(), simplePairing
						? "simple pairing mode" : "event mask", commandStatus);
				if (!simplePairing)
					break;
				// Without SSP on the host the pairing events do not come.
				fHasSSP = false;
			}
			if (simplePairing) {
				_WriteEventMask();
				break;
			}
			syslog(LOG_INFO, "bluetooth_server: hci%" B_PRId32 " event mask %#"
				B_PRIx64 " (secure simple pairing %s)", GetID(),
				_EventMask(), fHasSSP ? "on" : "not supported");
			// The LE part of the setup (step 6), after the Event Mask.
			if (commandStatus == BT_OK && fLE != NULL
				&& LEManager::Supported(fFeatures))
				fLE->Setup(fFeatures);

			// A reset leaves the radio unreachable (Scan Enable 0). A paired
			// controller or keyboard pages the computer to come back after
			// sleep, so the radio answers pages (0x02), without being
			// visible to a scan. Off by the radio switch stays 0x00.
			if (((BluetoothServer*)be_app)->RadioEnabled())
				WriteScanEnable(0x02);
			// What the radio really has, once per setup.
			_ReadScanState(true);
			// What Linux writes at every setup and R5 did not (#5549).
			_WriteLinkSettings();
			_WriteClassOfDevice();

			// Names and signal strength in the scan's answers: Extended
			// Inquiry Result where the controller has it (LMP feature
			// byte 6, bit 0), otherwise Inquiry Result with RSSI (byte 3,
			// bit 6). R5 never wrote it, and after a reset the mode is the
			// standard one, with neither (Core 5.4, Vol 4, Part E,
			// 7.3.50; Vol 2, Part C, 3.3).
			// The answers of that mode are in the event mask
			// (_EventMask(), scan_log.h).
			const uint8 mode = scan_inquiry_mode(fFeatures);
			if (mode != 0) {
				uint8 command[4] = { (uint8)kOpWriteInquiryMode,
					(uint8)(kOpWriteInquiryMode >> 8), 1, mode };
				_IssueSetupCommand(command, sizeof(command),
					kOpWriteInquiryMode);
				syslog(LOG_INFO, "bluetooth_server: hci%" B_PRId32 " inquiry"
					" mode %s", GetID(), mode == 2 ? "extended" : "rssi");
			}
			break;
		}
		// SPDX-SnippetEnd

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		case PACK_OPCODE(OGF_CONTROL_BASEBAND,
			R5_OCF_READ_PAGE_SCAN_ACTIVITY):
		{
			if (!request->HasBool("r5_setup")) {
				_RefuseRequest(request, (uint16)opcodeExpected,
					*(uint8*)(event + 1));
				break;
			}
			// Status, interval and window, both in slots of 0.625 ms
			// (Core 6.0, Vol 4, Part E, 7.3.19).
			const uint8* answer = (const uint8*)(event + 1);
			uint16 interval = answer[1] | (answer[2] << 8);
			uint16 window = answer[3] | (answer[4] << 8);
			syslog(LOG_INFO, "bluetooth_server: hci%" B_PRId32 " page scan "
				"activity: interval %#x (%" B_PRIu32 " ms), window %#x (%"
				B_PRIu32 " ms), status %#x", GetID(), interval,
				(uint32)interval * 625 / 1000, window,
				(uint32)window * 625 / 1000, answer[0]);
			ClearWantedEvent(request);
			delete request;
			break;
		}
		// SPDX-SnippetEnd

		default:
			TRACE_BT("LocalDeviceImpl: Command Complete not handled\n");
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			// SPDX-License-Identifier: MIT
			// Still answered, so a sender never waits forever.
			_RefuseRequest(request, (uint16)opcodeExpected,
				*(uint8*)(event + 1));
			// SPDX-SnippetEnd
			break;
	}
}


void
LocalDeviceImpl::CommandStatus(struct hci_ev_cmd_status* event,
	BMessage* request, int32 index)
{
	int16 opcodeExpected;
	BMessage reply;

	// Handle command complete information
	request->FindInt16("opcodeExpected", index, &opcodeExpected);

	if (request->IsSourceWaiting() == false) {
		TRACE_BT("LocalDeviceImpl: Nobody waiting for the event\n");
	}

	switch (opcodeExpected) {

		case PACK_OPCODE(OGF_LINK_CONTROL, OCF_INQUIRY):
		{
			reply.what = BT_MSG_INQUIRY_STARTED;

			TRACE_BT("LocalDeviceImpl: Inquiry status %x\n", event->status);

			reply.AddUInt8("status", event->status);
			request->SendReply(&reply);
			//printf("Sending reply... %ld\n", status);
			// debug reply.PrintToStream();
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			// SPDX-License-Identifier: MIT
			syslog(LOG_INFO, "bluetooth_server: hci%" B_PRId32 " inquiry"
				" command status %#x", GetID(), event->status);
			// LE devices join the same scan list (step 6).
			if (event->status == BT_OK && fLE != NULL)
				fLE->StartScan(request->ReturnAddress());
			// Names wait until the scan ends (LocalDeviceNames.cpp).
			if (event->status == BT_OK)
				_R5InquiryStarted(request->ReturnAddress());
			// SPDX-SnippetEnd

			ClearWantedEvent(request, HCI_EVENT_CMD_STATUS,
				PACK_OPCODE(OGF_LINK_CONTROL, OCF_INQUIRY));
		}
		break;

		case PACK_OPCODE(OGF_LINK_CONTROL, OCF_REMOTE_NAME_REQUEST):
		{
			TRACE_BT("LocalDeviceImpl: Command Status for remote friendly name %x\n",
				event->status);

			if (event->status != BT_OK) {
				reply.AddInt8("status", event->status);
				request->SendReply(&reply);
			}
			// printf("Sending reply... %ld\n", status);
			//  debug reply.PrintToStream();

			ClearWantedEvent(request, HCI_EVENT_CMD_STATUS, opcodeExpected);

		}
		break;
		case PACK_OPCODE(OGF_LINK_CONTROL, OCF_CREATE_CONN):
		{
			TRACE_BT("LocalDeviceImpl: Command Status for create connection %x\n", event->status);

			switch (event->status) {
				case BT_OK:
					ClearWantedEvent(request, HCI_EVENT_CMD_STATUS, opcodeExpected);
					break;

				case BT_ACL_CONNECTION_EXISTS:
					reply.what = BT_MSG_CONN_COMPLETED;
					reply.AddUInt8("status", BT_OK);
					request->SendReply(&reply);

					ClearWantedEvent(request);
					break;

				default:
				{
					reply.what = BT_MSG_CONN_FAILED;
					reply.AddUInt8("status", event->status);
					request->SendReply(&reply);

					// SPDX-SnippetBegin
					// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
					// SPDX-License-Identifier: MIT
					// The radio refused the connection for a pairing started
					// here: it ends now, not silently.
					const void* data;
					ssize_t size;
					if (request->FindData("r5_bdaddr", B_ANY_TYPE, &data,
							&size) == B_OK && size == (ssize_t)sizeof(bdaddr_t)) {
						ServerRemoteDevice* rd
							= RemoteDeviceByAddr(*(const bdaddr_t*)data);
						if (rd != NULL && rd->user_pairing) {
							rd->user_pairing = false;
							syslog(LOG_NOTICE, "bluetooth_server: connection"
								" refused (%#x)", event->status);
							r5_pairing_result(false, rd->friendly_name,
								&rd->pair_reply, rd->bdaddr);
						}
					}
					// SPDX-SnippetEnd

					ClearWantedEvent(request);
					break;
				}
			}
		}
		break;

		case PACK_OPCODE(OGF_LINK_CONTROL, OCF_DISCONNECT):
		{
			TRACE_BT("LocalDeviceImpl: Command Status for disconnect %x\n", event->status);

			ClearWantedEvent(request, HCI_EVENT_CMD_STATUS, opcodeExpected);
			if (event->status == BT_NO_CONNECTION) {
				reply.what = BT_MSG_DISCONN_COMPLETED;

				reply.AddUInt8("status", event->status);
				((BluetoothServer*)be_app)->NotifyWatchers(&reply);

				ClearWantedEvent(request);
			}
		}
		break;


		case PACK_OPCODE(OGF_LINK_CONTROL, OCF_ACCEPT_CONN_REQ):
		{
			TRACE_BT("LocalDeviceImpl: Command Status for accept connection request %x\n",
				event->status);
			ClearWantedEvent(request, HCI_EVENT_CMD_STATUS, opcodeExpected);
		}
		break;

		case PACK_OPCODE(OGF_LINK_CONTROL, OCF_REJECT_CONN_REQ):
		{
			TRACE_BT("LocalDeviceImpl: Command Status for reject connection request %x\n",
				event->status);
			ClearWantedEvent(request, HCI_EVENT_CMD_STATUS, opcodeExpected);
		} break;

		case PACK_OPCODE(OGF_LINK_CONTROL, OCF_AUTH_REQUESTED):
		{
			TRACE_BT("LocalDeviceImpl: Command Status for auth requested %x\n", event->status);
			ClearWantedEvent(request, HCI_EVENT_CMD_STATUS, opcodeExpected);
		} break;

		default:
			TRACE_BT("LocalDeviceImpl: Command Status not handled\n");
		break;
	}
}


void
LocalDeviceImpl::InquiryResult(uint8* numberOfResponses, BMessage* request)
{
	uint8 count = *numberOfResponses;
	TRACE_BT("LocalDeviceImpl: %s #responses=%d\n", __FUNCTION__, count);
	if (count == 0 || request == NULL)
		return;

	uint8* base_ptr = numberOfResponses + 1;

	// get pointers ready for the arrays
	bdaddr_t* bdaddr_array = (bdaddr_t*)base_ptr;
	uint8* page_repetition_mode_array = (uint8*)(bdaddr_array + count);
	uint8* scan_period_mode_array = page_repetition_mode_array + count;
	uint8* scan_mode_array = scan_period_mode_array + count;
	uint8* dev_class_array = scan_mode_array + count;
	uint16* clock_offset_array = (uint16*)(dev_class_array + (count * 3));

	BMessage reply(BT_MSG_INQUIRY_DEVICE);
	reply.AddUInt8("count", count);

	for (uint8 i = 0; i < count; i++) {
		TRACE_BT("LocalDeviceImpl: page_rep=%d scan_period=%d, scan=%d clock=%d\n",
			page_repetition_mode_array[i], scan_period_mode_array[i], scan_mode_array[i],
			clock_offset_array[i]);

		reply.AddData("bdaddr", B_ANY_TYPE, &bdaddr_array[i], sizeof(bdaddr_t));
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		// Found by Classic: Pair stays Classic for it (step 6).
		if (fLE != NULL)
			fLE->NoteClassic(bdaddr_array[i]);
		// SPDX-SnippetEnd
		reply.AddData("dev_class", B_ANY_TYPE, &dev_class_array[i * 3], 3);
		reply.AddUInt8("page_repetition_mode", page_repetition_mode_array[i]);
		reply.AddUInt8("scan_period_mode", scan_period_mode_array[i]);
		reply.AddUInt8("scan_mode", scan_mode_array[i]);
		reply.AddUInt16("clock_offset", clock_offset_array[i]);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		// A standard answer has no name: a known one, or it is asked for
		// after the scan.
		_R5AddInquiryName(reply, bdaddr_array[i],
			page_repetition_mode_array[i],
			B_LENDIAN_TO_HOST_INT16(clock_offset_array[i]),
			&dev_class_array[i * 3]);
		// SPDX-SnippetEnd
	}

	printf("%s: Sending reply...\n", __func__);
	status_t status = request->SendReply(&reply);
	if (status < B_OK)
		printf("%s: Error sending reply!\n", __func__);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	_R5LogInquiryReply(reply, status);
	// SPDX-SnippetEnd
}


void
LocalDeviceImpl::InquiryResultWithRSSI(uint8* numberOfResponses, BMessage* request)
{
	uint8 count = *numberOfResponses;
	TRACE_BT("LocalDeviceImpl: %s #responses=%d\n", __FUNCTION__, count);
	if (count == 0 || request == NULL)
		return;

	uint8* base_ptr = numberOfResponses + 1;

	// get pointers ready for the parallel arrays
	bdaddr_t* bdaddr_array = (bdaddr_t*)base_ptr;
	uint8* page_repetition_mode_array = (uint8*)(bdaddr_array + count);
	uint8* scan_period_mode_array = page_repetition_mode_array + count;
	uint8* dev_class_array = scan_period_mode_array + count;
	uint16* clock_offset_array = (uint16*)(dev_class_array + (count * 3));
	int8* rssi_array = (int8*)(clock_offset_array + count);

	BMessage reply(BT_MSG_INQUIRY_DEVICE);
	reply.AddUInt8("count", count);

	for (uint8 i = 0; i < count; i++) {
		TRACE_BT("LocalDeviceImpl: page_rep=%d scan_period=%d clock=%d rssi=%d\n",
			page_repetition_mode_array[i], scan_period_mode_array[i], clock_offset_array[i],
			rssi_array[i]);

		reply.AddData("bdaddr", B_ANY_TYPE, &bdaddr_array[i], sizeof(bdaddr_t));
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		// Found by Classic: Pair stays Classic for it (step 6).
		if (fLE != NULL)
			fLE->NoteClassic(bdaddr_array[i]);
		// SPDX-SnippetEnd
		reply.AddData("dev_class", B_ANY_TYPE, &dev_class_array[i * 3], 3);
		reply.AddUInt8("page_repetition_mode", page_repetition_mode_array[i]);
		reply.AddUInt8("scan_period_mode", scan_period_mode_array[i]);
		reply.AddUInt16("clock_offset", clock_offset_array[i]);
		reply.AddInt8("rssi", rssi_array[i]);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		_R5AddInquiryName(reply, bdaddr_array[i],
			page_repetition_mode_array[i],
			B_LENDIAN_TO_HOST_INT16(clock_offset_array[i]),
			&dev_class_array[i * 3]);
		// SPDX-SnippetEnd
	}

	printf("%s: Sending reply...\n", __func__);
	status_t status = request->SendReply(&reply);
	if (status < B_OK)
		printf("%s: Error sending reply!\n", __func__);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	_R5LogInquiryReply(reply, status);
	// SPDX-SnippetEnd
}


void
LocalDeviceImpl::ExtendedInquiryResult(uint8* numberOfResponses, BMessage* request)
{
	uint8 count = *numberOfResponses;
	TRACE_BT("LocalDeviceImpl: %s #responses=%d\n", __FUNCTION__, count);

	// the spec says count always equals 1
	if (count != 1 || request == NULL)
		return;

	hci_ev_extended_inquiry_info* info = (hci_ev_extended_inquiry_info*)(numberOfResponses + 1);

	BMessage reply(BT_MSG_INQUIRY_DEVICE);
	reply.AddUInt8("count", count);

	TRACE_BT("LocalDeviceImpl: page_rep=%d scan_period=%d clock=%d rssi=%d\n",
		info->page_repetition_mode, info->scan_period_mode, info->clock_offset, info->rssi);

	reply.AddData("bdaddr", B_ANY_TYPE, &info->bdaddr, sizeof(bdaddr_t));
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// Found by Classic: Pair stays Classic for it (step 6).
	if (fLE != NULL)
		fLE->NoteClassic(info->bdaddr);
	// SPDX-SnippetEnd
	reply.AddData("dev_class", B_ANY_TYPE, info->dev_class, 3);
	reply.AddUInt8("page_repetition_mode", info->page_repetition_mode);
	reply.AddUInt8("scan_period_mode", info->scan_period_mode);
	reply.AddUInt16("clock_offset", info->clock_offset);
	reply.AddInt8("rssi", info->rssi);

	ParseEIR(info->eir, reply);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// An answer without a name in its EIR: a known one, or it is asked for
	// after the scan.
	BString eirName;
	if (reply.FindString("friendly_name", &eirName) == B_OK
		&& eirName.Length() > 0)
		_R5NameHeard(info->bdaddr, eirName, NULL, false);
	else {
		reply.RemoveName("friendly_name");
		_R5AddInquiryName(reply, info->bdaddr, info->page_repetition_mode,
			B_LENDIAN_TO_HOST_INT16(info->clock_offset), info->dev_class);
	}
	// SPDX-SnippetEnd

	printf("%s: Sending reply...\n", __func__);
	status_t status = request->SendReply(&reply);
	if (status < B_OK)
		printf("%s: Error sending reply!\n", __func__);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	_R5LogInquiryReply(reply, status);
	// SPDX-SnippetEnd
}


void
LocalDeviceImpl::ParseEIR(const uint8* eir, BMessage& reply)
{
	if (eir == NULL)
		return;

	int offset = 0;
	BString completeName;
	BString shortName;

	while (offset < HCI_MAX_EIR_LENGTH) {
		uint8 length = eir[offset];
		// break either when finished reading buffer or when next data value is zero
		if (length == 0 || offset + length >= HCI_MAX_EIR_LENGTH)
			break;
		uint8 type = eir[offset + 1];
		const uint8* data = &eir[offset + 2];
		uint8 dataLen = length - 1;
		switch (type) {
			case EIR_FLAGS:
				if (dataLen >= 1) {
					reply.AddUInt8("eir_flags", data[0]);
					TRACE_BT("LocalDeviceImpl: Parsed EIR Flags: 0x%02X\n", data[0]);
				}
				break;
			case EIR_UUID16_INCOMPLETE:
				reply.AddBool("uuid16_complete", false);
			case EIR_UUID16_COMPLETE:
				for (uint8 i = 0; i + 1 < dataLen; i += 2) {
					uint16 uuid = B_LENDIAN_TO_HOST_INT16(*(const uint16*)(data + i));
					reply.AddUInt16("uuid16", uuid);
					TRACE_BT("LocalDeviceImpl: Parsed EIR UUID16: 0x%04X\n", uuid);
				}
				break;
			case EIR_UUID32_INCOMPLETE:
				reply.AddBool("uuid32_complete", false);
			case EIR_UUID32_COMPLETE:
				for (uint8 i = 0; i + 3 < dataLen; i += 4) {
					uint32 uuid = B_LENDIAN_TO_HOST_INT32(*(const uint32*)(data + i));
					reply.AddUInt32("uuid32", uuid);
					TRACE_BT("LocalDeviceImpl: Parsed EIR of UUID32: 0x%08" B_PRIx32 "\n", uuid);
				}
				break;
			case EIR_UUID128_INCOMPLETE:
				reply.AddBool("uuid128_complete", false);
			case EIR_UUID128_COMPLETE:
				for (uint8 i = 0; i + 15 < dataLen; i += 16) {
					// UUID128 is stored as 16 bytes in little-endian format
					reply.AddData("uuid128", B_ANY_TYPE, data + i, 16);
					TRACE_BT("LocalDeviceImpl: Parsed EIR UUID128 \n");
				}
				break;
			case EIR_NAME_SHORT:
				if (shortName.Length() == 0) {
					shortName.SetTo((const char*)data, dataLen);
					TRACE_BT("LocalDeviceImpl: Parsed EIR Short Name: '%s'\n", shortName.String());
				}
				break;
			case EIR_NAME_COMPLETE:
				if (completeName.Length() == 0) {
					completeName.SetTo((const char*)data, dataLen);
					TRACE_BT("LocalDeviceImpl: Parsed EIR Complete Name: '%s'\n",
						completeName.String());
				}
				break;
			case EIR_TX_POWER:
				if (dataLen >= 1) {
					reply.AddInt8("tx_power", (int8)data[0]);
					TRACE_BT("LocalDeviceImpl: Parsed EIR TX Power: %d dBm\n", (int8)data[0]);
				}
				break;
			case EIR_CLASS_OF_DEVICE:
				if (dataLen >= 3) {
					reply.AddData("dev_class", B_ANY_TYPE, data, 3);
					TRACE_BT("LocalDeviceImpl: Parsed EIR Class of Device: "
							 "0x%02X 0x%02X 0x%02X\n",
						data[0], data[1], data[2]);
				}
				break;
			case EIR_MANUFACTURER_DATA:
				if (dataLen >= 2) {
					reply.AddData("manufacturer_data", B_ANY_TYPE, data, dataLen);
					uint16 company = data[0] | (data[1] << 8);
					TRACE_BT("LocalDeviceImpl: Parsed EIR Manufacturer Data: "
							 "company=0x%04X len=%d\n",
						company, dataLen);
				}
				break;
			default:
				TRACE_BT("LocalDeviceImpl: Ignored EIR Type: 0x%02X (Length: %d)\n", type, dataLen);
				break;
		}

		offset += length + 1;
	}

	if (completeName.Length() > 0) {
		reply.AddString("friendly_name", completeName.String());
		reply.AddBool("friendly_name_is_complete", true);
	} else if (shortName.Length() > 0) {
		reply.AddString("friendly_name", shortName.String());
		reply.AddBool("friendly_name_is_complete", false);
	}
}


void
LocalDeviceImpl::InquiryComplete(uint8* status, BMessage* request)
{
	BMessage reply(BT_MSG_INQUIRY_COMPLETED);

	reply.AddUInt8("status", *status);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	syslog(LOG_INFO, "bluetooth_server: hci%" B_PRId32 " inquiry complete,"
		" status %#x", GetID(), *status);
	if (fLE != NULL)
		fLE->StopScan();
	_R5InquiryEnded();
	// SPDX-SnippetEnd

	printf("%s: Sending reply...\n", __func__);
	status_t stat = request->SendReply(&reply);
	if (stat < B_OK)
		printf("%s: Error sending reply!\n", __func__);

	ClearWantedEvent(request);
}


void
LocalDeviceImpl::RemoteNameRequestComplete(
	struct hci_ev_remote_name_request_complete_reply* remotename,
	BMessage* request)
{
	BMessage reply;

	if (remotename->status == BT_OK) {
		reply.AddString("friendlyname", (const char*)remotename->remote_name );
	}

	reply.AddUInt8("status", remotename->status);

	TRACE_BT("LocalDeviceImpl: %s for %s with status %s\n",
		BluetoothEvent(HCI_EVENT_REMOTE_NAME_REQUEST_COMPLETE),
		bdaddrUtils::ToString(remotename->bdaddr).String(),
		BluetoothError(remotename->status));

	status_t status = request->SendReply(&reply);
	if (status < B_OK)
		printf("%s: Error sending reply to BMessage request: %s!\n",
			__func__, strerror(status));

	// This request is not gonna be used anymore
	ClearWantedEvent(request);
}


void
LocalDeviceImpl::ConnectionRequest(struct hci_ev_conn_request* event,
	BMessage* request)
{
	size_t size;
	void* command;

	TRACE_BT("LocalDeviceImpl: Connection Incoming type %x from %s...\n",
		event->link_type, bdaddrUtils::ToString(event->bdaddr).String());

	// TODO: add a possible request in the queue
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// The radio switch is off (BT_MSG_R5_SET_RADIO): turn the request down.
	if (!((BluetoothServer*)be_app)->RadioEnabled()) {
		syslog(LOG_INFO, "bluetooth_server: connection request refused, the "
			"radio switch is off");
		command = buildRejectConnectionRequest(event->bdaddr, &size);
		if (command == NULL)
			return;
		// buildRejectConnectionRequest() leaves the reason unset.
		struct hci_cp_reject_conn_req* param = (struct hci_cp_reject_conn_req*)
			((uint8*)command + sizeof(struct hci_command_header));
		param->reason = BT_REJECTED_LIMITED_RESOURCES;
		if (fHCIDelegate->IssueCommand(command, size) == B_ERROR)
			TRACE_BT("LocalDeviceImpl: Command issued error for rejecting\n");
		free(command);
		return;
	}
	// SPDX-SnippetEnd

	if (true) { // Check Preferences if we are to accept this connection

		ServerRemoteDevice* serverRd;
		serverRd = RemoteDeviceByAddr(event->bdaddr);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		// A known device was added to the list again at every connection
		// it started itself, and Forget removed only one copy.
		const bool newDevice = serverRd == NULL;
		// Every page that reaches the server, without the address: whether a
		// paired device came back at all (G4, #5549). Logged once the accept
		// is sent, so "accepted" is only written when it was.
		linkkey_t nullKey = LinkKeyUtils::NullKey();
		const char* requestFrom = newDevice ? "a new"
			: !LinkKeyUtils::Compare(&serverRd->link_key, &nullKey)
				? "a paired" : "a known";
		// SPDX-SnippetEnd

		if (serverRd == NULL) {
			serverRd = new ServerRemoteDevice();
			serverRd->bdaddr = event->bdaddr;
			serverRd->link_key = LinkKeyUtils::NullKey();
		}

		serverRd->link_type = event->link_type;
		serverRd->conn_state = RemoteDevice::CONNECTING;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		serverRd->device_started = true;
		// SPDX-SnippetEnd
		memcpy(serverRd->classOfDevice, event->dev_class, 3 * sizeof(uint8));

		BMessage notice(BT_MSG_NEW_REMOTE_DEVICE);
		notice.AddData("bdaddr", B_ANY_TYPE, &serverRd->bdaddr, sizeof(bdaddr_t));
		notice.AddData("class_of_device", B_RAW_TYPE, serverRd->classOfDevice,
			sizeof(serverRd->classOfDevice));

		((BluetoothServer*)be_app)->NotifyWatchers(&notice);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		if (newDevice)
			AddRemoteDevice(serverRd);
		// SPDX-SnippetEnd

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 jmgasper
		// SPDX-License-Identifier: MIT
		// From air/OS 8ea458f47f by jmgasper. Become the master (0x00) of a
		// link a device starts, as Linux and macOS hosts do for HID devices:
		// a device that reconnects by itself pages us and would stay the
		// master, and its link then shares the radio with our page and LE
		// scans as a slave's (an Apple keyboard's reports came every 500
		// ms). A device that refuses the switch keeps the roles; the link
		// still comes up (Core 6.0, Vol 4, Part E, 7.1.8).
		command = buildAcceptConnectionRequest(event->bdaddr, 0x00, &size);
		// SPDX-SnippetEnd

		BMessage* newrequest = new BMessage;
		newrequest->AddInt16("eventExpected", HCI_EVENT_CMD_STATUS);
		newrequest->AddInt16("opcodeExpected", PACK_OPCODE(OGF_LINK_CONTROL,
			OCF_ACCEPT_CONN_REQ));

		newrequest->AddInt16("eventExpected", HCI_EVENT_PAGE_SCAN_REP_MODE_CHANGE);

		newrequest->AddInt16("eventExpected", HCI_EVENT_LINK_KEY_REQ);
		newrequest->AddInt16("eventExpected", HCI_EVENT_ROLE_CHANGE);

#if 0
		newrequest->AddInt16("eventExpected", HCI_EVENT_MAX_SLOT_CHANGE);
		newrequest->AddInt16("eventExpected", HCI_EVENT_DISCONNECTION_COMPLETE);
#endif

		AddWantedEvent(newrequest);

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		status_t sent = fHCIDelegate->IssueCommand(command, size);
		syslog(sent == B_ERROR ? LOG_WARNING : LOG_INFO,
			"bluetooth_server: connection request from %s device (link type "
			"%#x), %s", requestFrom, event->link_type,
			sent == B_ERROR ? "the accept was not sent" : "accepted");
		if (sent == B_ERROR) {
			TRACE_BT("LocalDeviceImpl: Command issued error for Accepting connection\n");
				// remove the request?
		} else {
			TRACE_BT("LocalDeviceImpl: Command issued for Accepting connection\n");
		}
		// SPDX-SnippetEnd
	}
}


void
LocalDeviceImpl::CreateConnection(BMessage* message)
{
	const bdaddr_t* bdaddr;
	ssize_t addr_size;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	if (message->FindData("bdaddr", B_ANY_TYPE, (const void**)&bdaddr,
			&addr_size) != B_OK || addr_size != (ssize_t)sizeof(bdaddr_t)) {
		TRACE_BT("LocalDeviceImpl: Create Connection without an address\n");
		return;
	}
	// A device the LE scan found pairs over LE (step 6). A reconnect of a
	// paired Classic headset (bluetooth_audio, step 5) never does: a
	// dual-mode headset is in the LE scan too.
	bool reconnect = message->GetBool("r5:reconnect", false);
	if (!reconnect && fLE != NULL
		&& fLE->Pair(*bdaddr, message->ReturnAddress()))
		return;
	bool added = false;
	// The page pairs now: a Remote Name Request would take its paging.
	if (!reconnect)
		_R5PairingStarts();
	// SPDX-SnippetEnd

	TRACE_BT("LocalDeviceImpl: Create Connection to %s...\n",
		bdaddrUtils::ToString(*bdaddr).String());

	ServerRemoteDevice* rdConn;
	rdConn = RemoteDeviceByAddr(*bdaddr);

	if (rdConn == NULL) {
		rdConn = new ServerRemoteDevice();
		rdConn->bdaddr = *bdaddr;
		rdConn->link_key = LinkKeyUtils::NullKey();
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		added = true;
		// SPDX-SnippetEnd
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// A dual-mode device chosen from its LE advertisement has that side's
	// name ("LE_WH-1000XM3"); its Classic name is asked once the link is up.
	if (fLE == NULL || !fLE->DualModeAdvert(*bdaddr))
	// SPDX-SnippetEnd
		message->FindString("name", &rdConn->friendly_name);
	message->FindUInt8("pscan_rep_mode", &rdConn->pscan_rep_mode);
	message->FindUInt16("clock_offset", &rdConn->clock_offset);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	uint32 record = 0;
	// SPDX-SnippetEnd
	message->FindUInt32("record", &record);
	rdConn->classOfDevice[0] = (record & 0x000000FF);
	rdConn->classOfDevice[1] = (record & 0x0000FF00) >> 8;
	rdConn->classOfDevice[2] = (record & 0x00FF0000) >> 16;

	rdConn->conn_state = RemoteDevice::CONNECTING;
	rdConn->link_type = HCI_ACL_CONN;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// A reconnect is no pairing: no pairing window or notification, and a
	// device that asks to pair again is refused as one started elsewhere.
	rdConn->user_pairing = !reconnect;
	rdConn->pair_reply = message->ReturnAddress();
	rdConn->pair_wait.Clear();
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	rdConn->device_started = false;
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// A device that was already known was added a second time.
	if (added)
		AddRemoteDevice(rdConn);
	// SPDX-SnippetEnd

	BluetoothCommand<typed_command(hci_cp_create_conn)>
		command(OGF_LINK_CONTROL, OCF_CREATE_CONN);

	command->bdaddr = *bdaddr;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// pkt_type is a packed member: read into an aligned value first.
	uint16 packetType = 0;
	message->FindUInt16("packet type", &packetType);
	command->pkt_type = packetType & ACL_PTYPE_MASK;
	// SPDX-SnippetEnd
	command->pscan_rep_mode = rdConn->pscan_rep_mode;
	message->FindUInt8("pscan_mode", &command->pscan_mode); // Reserved in spec 2.1
	command->clock_offset = rdConn->clock_offset;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	// Bit 15 says the offset is valid (7.1.5). It was set also for 0, the
	// offset of a device no inquiry told us, which steers the paging wrong
	// (air/OS 2ae50927ae, RenkuOS 66b5b2adfa).
	if (rdConn->clock_offset != 0)
		command->clock_offset |= 0x8000;
	// SPDX-SnippetEnd
	message->FindUInt8("role_switch", &command->role_switch);


	if (fHCIDelegate->IssueCommand(command.Data(), command.Size()) == B_ERROR) {
		TRACE_BT("LocalDeviceImpl: Command issued error for %s\n", __FUNCTION__);
		return;
	} else {
		TRACE_BT("LocalDeviceImpl: Command issued for %s\n", __FUNCTION__);
	}

	BMessage* newRequest = new BMessage;

	newRequest->AddInt32("hci_id", fHCIDelegate->Id());

	newRequest->AddInt16("eventExpected",  HCI_EVENT_CMD_STATUS);
	newRequest->AddInt16("opcodeExpected", PACK_OPCODE(OGF_LINK_CONTROL, OCF_CREATE_CONN));
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// So a refused Create Connection can end the pairing it was for.
	newRequest->AddData("r5_bdaddr", B_ANY_TYPE, bdaddr, sizeof(bdaddr_t));
	// SPDX-SnippetEnd

	newRequest->AddInt16("eventExpected", HCI_EVENT_LINK_KEY_REQ);
	newRequest->AddInt16("eventExpected", HCI_EVENT_ROLE_CHANGE);

	AddWantedEvent(newRequest);
}


void
LocalDeviceImpl::CancelConnection(BMessage* message)
{
	const bdaddr_t* bdaddr;
	ssize_t addr_size;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// An unchecked FindData() left bdaddr unset (review of #4286).
	if (message->FindData("bdaddr", B_ANY_TYPE, (const void**)&bdaddr,
			&addr_size) != B_OK || bdaddr == NULL
		|| addr_size != (ssize_t)sizeof(bdaddr_t))
		return;
	// SPDX-SnippetEnd

	TRACE_BT("LocalDeviceImpl: Cancel Connection to %s...\n",
		bdaddrUtils::ToString(*bdaddr).String());

	BluetoothCommand<typed_command(hci_cp_create_conn_cancel)> command(OGF_LINK_CONTROL,
		OCF_CREATE_CONN_CANCEL);

	command->bdaddr = *bdaddr;

	if (fHCIDelegate->IssueCommand(command.Data(), command.Size()) == B_ERROR) {
		TRACE_BT("LocalDeviceImpl: Command issued error for %s\n", __FUNCTION__);
		return;
	} else {
		TRACE_BT("LocalDeviceImpl: Command issued for %s\n", __FUNCTION__);
	}

	BMessage* newRequest = new BMessage(BT_MSG_HANDLE_SIMPLE_REQUEST);

	newRequest->AddInt32("hci_id", fHCIDelegate->Id());
	newRequest->AddInt16("eventExpected", HCI_EVENT_CMD_COMPLETE);
	newRequest->AddInt16("opcodeExpected", PACK_OPCODE(OGF_LINK_CONTROL, OCF_CREATE_CONN_CANCEL));

	AddWantedEvent(newRequest);
}


void
LocalDeviceImpl::Disconnect(BMessage* message)
{
	TRACE_BT("LocalDeviceImpl: %s...\n", __FUNCTION__);

	BluetoothCommand<typed_command(hci_disconnect)> command(OGF_LINK_CONTROL,
		OCF_DISCONNECT);

	const bdaddr_t* bdaddr;
	ssize_t addr_size;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// A missing or short address, or one this radio does not know, crashed
	// the server (review of #4286).
	if (message->FindData("bdaddr", B_ANY_TYPE, (const void**)&bdaddr,
			&addr_size) != B_OK || bdaddr == NULL
		|| addr_size != (ssize_t)sizeof(bdaddr_t))
		return;

	ServerRemoteDevice* rd = RemoteDeviceByAddr(*bdaddr);
	if (rd == NULL)
		return;
	// SPDX-SnippetEnd
	command->handle = rd->handle;
	message->FindUInt8("reason", &command->reason);

	if (fHCIDelegate->IssueCommand(command.Data(), command.Size()) == B_ERROR) {
		TRACE_BT("LocalDeviceImpl: Command issued error for %s\n", __FUNCTION__);
		return;
	} else {
		TRACE_BT("LocalDeviceImpl: Command issued for %s\n", __FUNCTION__);
	}
	BMessage* newRequest = new BMessage(BT_MSG_HANDLE_SIMPLE_REQUEST);

	newRequest->AddInt32("hci_id", fHCIDelegate->Id());

	newRequest->AddInt16("eventExpected", HCI_EVENT_CMD_STATUS);
	newRequest->AddInt16("opcodeExpected", PACK_OPCODE(OGF_LINK_CONTROL, OCF_DISCONNECT));

	AddWantedEvent(newRequest);
}


void
LocalDeviceImpl::SetConnEncryption(uint16 handle, bool encryption_enabled)
{
	TRACE_BT("LocalDeviceImpl: %s...\n", __FUNCTION__);

	BluetoothCommand<typed_command(hci_cp_set_conn_encrypt)> command(OGF_LINK_CONTROL,
		OCF_SET_CONN_ENCRYPT);

	command->handle = handle;
	command->encrypt = encryption_enabled;

	if (fHCIDelegate->IssueCommand(command.Data(), command.Size()) == B_ERROR) {
		TRACE_BT("LocalDeviceImpl: Command issued error for %s\n", __FUNCTION__);
		return;
	}
	TRACE_BT("LocalDeviceImpl: Command issued for %s\n", __FUNCTION__);

	BMessage* newRequest = new BMessage(BT_MSG_HANDLE_SIMPLE_REQUEST);

	newRequest->AddInt32("hci_id", fHCIDelegate->Id());

	newRequest->AddInt16("eventExpected", HCI_EVENT_CMD_STATUS);
	newRequest->AddInt16("opcodeExpected", PACK_OPCODE(OGF_LINK_CONTROL, OCF_SET_CONN_ENCRYPT));

	AddWantedEvent(newRequest);
}


void
LocalDeviceImpl::Authenticate(uint16 handle)
{
	TRACE_BT("LocalDeviceImpl: %s...\n", __FUNCTION__);

	BluetoothCommand<typed_command(hci_cp_auth_requested)> command(OGF_LINK_CONTROL,
		OCF_AUTH_REQUESTED);

	command->handle = handle;


	if (fHCIDelegate->IssueCommand(command.Data(), command.Size()) == B_ERROR) {
		TRACE_BT("LocalDeviceImpl: Command issued error for %s\n", __FUNCTION__);
		return;
	} else {
		TRACE_BT("LocalDeviceImpl: Command issued for %s\n", __FUNCTION__);
	}
	BMessage* newRequest = new BMessage();

	newRequest->AddInt32("hci_id", fHCIDelegate->Id());

	newRequest->AddInt16("eventExpected", HCI_EVENT_CMD_STATUS);
	newRequest->AddInt16("opcodeExpected", PACK_OPCODE(OGF_LINK_CONTROL, OCF_AUTH_REQUESTED));

	newRequest->AddInt16("eventExpected", HCI_EVENT_AUTH_COMPLETE);

	AddWantedEvent(newRequest);
}


void
LocalDeviceImpl::ConnectionComplete(struct hci_ev_conn_complete* event)
{
	BMessage reply;

	ServerRemoteDevice* rd = RemoteDeviceByAddr(event->bdaddr);
	if (rd != NULL)
		reply.AddData("bdaddr", B_ANY_TYPE, &event->bdaddr, sizeof(bdaddr_t));

	reply.AddUInt8("status", event->status);
	if (event->status == BT_OK) {
		if (rd != NULL) {
			rd->handle = event->handle;
			rd->link_type = event->link_type;
			rd->conn_state = RemoteDevice::CONNECTED;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// A link that is encrypted from its start counts as encrypted
			// once the size of its key is known, as in EncryptChange();
			// asked below, when the link is set up.
			rd->encryption_enabled = 0;
			// SPDX-SnippetEnd
		}

		// TODO: Review, this rDevice is leaked
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		// Haiku's "Incoming Connection" window showed at every connection,
		// also for a pairing started on the Bluetooth page, with a broken
		// name. The end of a pairing is a notification now
		// (PairingNotice.cpp).
		// SPDX-SnippetEnd

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		// The steps of connecting and pairing, without addresses or keys,
		// so a stick boot shows how far it got.
		syslog(LOG_INFO, "bluetooth_server: connection up");
		// A device whose name the server does not know yet is asked for
		// it on this link (LocalDeviceNames.cpp).
		_R5ConnectedWithoutName(rd);
		// SPDX-SnippetEnd
		TRACE_BT("LocalDeviceImpl: %s: Address %s handle=%#x type=%d encrypt=%d\n", __FUNCTION__,
				bdaddrUtils::ToString(event->bdaddr).String(), event->handle,
				event->link_type, event->encrypt_mode);

		BMessage* newrequest = new BMessage;
		newrequest->AddInt16("eventExpected", HCI_EVENT_IO_CAPABILITY_REQUEST);
		newrequest->AddInt16("eventExpected", HCI_EVENT_IO_CAPABILITY_RESPONSE);

		// this implies PAIRING complete
		newrequest->AddInt16("eventExpected", HCI_EVENT_LINK_KEY_NOTIFY);
		AddWantedEvent(newrequest);

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		// First the remote's extended features, page 1 (its host's Secure
		// Simple Pairing support), as BlueZ does; then authenticate. On
		// the 5625U (MT7922) an Authentication Requested right after the
		// connection ended in 0x37, "Simple Pairing Not Supported by
		// Host", before any pairing step (first BLE stick).
		_ReadRemoteHostFeatures(event->handle);
		// SPDX-SnippetEnd
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (rd != NULL && event->encrypt_mode != 0)
			_ReadKeySize(rd, true);
		// SPDX-SnippetEnd

		reply.what = BT_MSG_CONN_COMPLETED;
	} else {
		linkkey_t nullLinkKey = LinkKeyUtils::NullKey();
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		// rd is NULL for an address this radio did not know (review of
		// #4286).
		if (rd != NULL && rd->user_pairing) {
			// A pairing started here whose connection never came up.
			rd->user_pairing = false;
			r5_pairing_result(false, rd->friendly_name, &rd->pair_reply,
				rd->bdaddr);
		}
		if (rd != NULL) {
			if (LinkKeyUtils::Compare(&rd->link_key, &nullLinkKey))
				RemoveRemoteDevice(rd);
			else
				rd->conn_state = RemoteDevice::DISCONNECTED;
		}
		// SPDX-SnippetEnd

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		syslog(LOG_NOTICE, "bluetooth_server: connection failed (%#x)",
			event->status);
		// SPDX-SnippetEnd
		TRACE_BT("LocalDeviceImpl: %s: failed with error %s\n", __FUNCTION__,
			BluetoothError(event->status));

		reply.what = BT_MSG_CONN_FAILED;
	}

	((BluetoothServer*)be_app)->NotifyWatchers(&reply);
}


void
LocalDeviceImpl::DisconnectionComplete(hci_ev_disconnection_complete_reply* event)
{
	TRACE_BT("LocalDeviceImpl: %s: Handle=%#x, reason=%s status=%x\n", __FUNCTION__, event->handle,
		BluetoothError(event->reason), event->status);

	ServerRemoteDevice* rd;
	rd = RemoteDeviceByHandle(event->handle);
	BMessage reply(BT_MSG_DISCONN_COMPLETED);
	reply.AddUInt8("status", event->status);

	if (rd != NULL)
		reply.AddData("bdaddr", B_ANY_TYPE, &rd->bdaddr, sizeof(bdaddr_t));

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// Who ended a link, without its address (stick 51: a headset that
	// connected and dropped at once left no trace). Core 5.4, Vol 1,
	// Part F: 0x08 timeout, 0x13 the device ended it, 0x16 this computer
	// did.
	const char* who = event->reason == 0x13 || event->reason == 0x14
			|| event->reason == 0x15 ? "the device ended it"
		: event->reason == 0x16 ? "this computer ended it"
		: event->reason == 0x08 ? "timeout" : "other";
	syslog(LOG_INFO, "bluetooth_server: link down (reason %#x, %s, status "
		"%#x%s)", event->reason, who, event->status,
		rd == NULL ? ", unknown link" : "");
	// rd is NULL for an unknown handle (review of #4286).
	if (rd != NULL
		&& (event->status == BT_OK || event->status == BT_NO_CONNECTION)) {
		rd->conn_state = RemoteDevice::DISCONNECTED;
		rd->handle = ServerRemoteDevice::kNoHandle;
		rd->encryption_enabled = 0;
		rd->device_started = false;
		_DropKeySizeRequests(event->handle);
		// Classic HID forgets the report descriptor of this link, so a
		// device that takes the address later starts nothing (N4 of the
		// network audit, Dec 2026). Before the next link is accepted:
		// incoming connections are accepted by this same event thread.
		HIDHost* hid = ((BluetoothServer*)be_app)->GetHIDHost();
		if (hid != NULL)
			hid->LinkDown(rd->bdaddr);
	}
	// A pairing started here that lost its link before it ended.
	if (rd != NULL && (rd->user_pairing || rd->pair_wait.IsWaiting())) {
		rd->user_pairing = false;
		rd->pair_wait.Clear();
		r5_pairing_result(false, rd->friendly_name, &rd->pair_reply,
			rd->bdaddr);
	}
	// A device that is not paired keeps no record after its link: every
	// unknown device that connected stayed in the list and in the saved
	// file for good.
	linkkey_t nullKey = LinkKeyUtils::NullKey();
	if (rd != NULL && rd->conn_state == RemoteDevice::DISCONNECTED
		&& LinkKeyUtils::Compare(&rd->link_key, &nullKey)) {
		RemoveRemoteDevice(rd);
		rd = NULL;
	}
	// A paired device that left pages the computer to come back (a
	// DualSense turned on again, a keyboard after sleep): page scan is
	// written again, as BlueZ does after every ACL disconnection
	// (hci_disconn_complete_evt() calls hci_update_scan(),
	// net/bluetooth/hci_event.c). It is on already unless something turned
	// it off; the answer is logged either way.
	if (rd != NULL && rd->conn_state == RemoteDevice::DISCONNECTED
		&& ((BluetoothServer*)be_app)->RadioEnabled()) {
		WriteScanEnable(0x02);
		// What the radio really has after the write.
		_ReadScanState(false);
	}
	// SPDX-SnippetEnd


	((BluetoothServer*)be_app)->NotifyWatchers(&reply);
}


void
LocalDeviceImpl::PinCodeRequest(struct hci_ev_pin_code_req* event,
	BMessage* request)
{
	TRACE_BT("LocalDeviceImpl: Opening PincodeWindow...");
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	syslog(LOG_INFO, "bluetooth_server: pin code request (legacy pairing)");
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Haiku's window with this server's rule (root services audit R12)
	PincodeWindow* iPincode = new R5PincodeWindow(event->bdaddr, GetID());
	// SPDX-SnippetEnd
	iPincode->Show();
}


void
LocalDeviceImpl::RoleChange(hci_ev_role_change* event, BMessage* request)
{
	// TODO: we shall update the RemoteDevice
	TRACE_BT("LocalDeviceImpl: %s: Address %s role=%d status=%d\n", __FUNCTION__,
		bdaddrUtils::ToString(event->bdaddr).String(), event->role, event->status);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	// Whether the master role on a device's link was taken (air/OS
	// 8ea458f47f). No address.
	syslog(event->status == BT_OK ? LOG_INFO : LOG_NOTICE,
		"bluetooth_server: role on a link: %s (%#x)",
		event->role == 0 ? "master" : "slave", event->status);
	// SPDX-SnippetEnd
}


void
LocalDeviceImpl::PageScanRepetitionModeChange(
	struct hci_ev_page_scan_rep_mode_change* event, BMessage* request)
{
	// TODO: we shall update the RemoteDevice
	TRACE_BT("LocalDeviceImpl: %s: Address %s type=%d\n",	__FUNCTION__,
		bdaddrUtils::ToString(event->bdaddr).String(), event->page_scan_rep_mode);
}


void
LocalDeviceImpl::LinkKeyNotify(hci_ev_link_key_notify* event,
	BMessage* request)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// The link key went to the log of the shipped server (review of #4286).
	TRACE_BT("LocalDeviceImpl: %s: Address %s, type=%d\n", __FUNCTION__,
		bdaddrUtils::ToString(event->bdaddr).String(), event->key_type);
	// SPDX-SnippetEnd

	if (request != NULL)
		ClearWantedEvent(request);

	ServerRemoteDevice* rd = RemoteDeviceByAddr(event->bdaddr);
	if (rd == NULL)
		return;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// A Debug Combination Key (type 0x03) comes from the published debug
	// key pair: anyone listening can work it out. It serves this link but
	// is not kept, as in BlueZ.
	if (event->key_type == 0x03) {
		syslog(LOG_NOTICE, "bluetooth_server: debug link key not stored");
		return;
	}
	// SPDX-SnippetEnd

	rd->link_key = event->link_key;
	rd->link_type = event->key_type;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A new key is a new bonding: the records kept from the old one are
	// dropped, and Authentication Complete reads them again.
	rd->services.MakeEmpty();
	rd->pair_wait.KeyStored(rd->user_pairing);
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// Saved only when the radio went away, so an unclean shutdown lost
	// every new pairing (review of #4291).
	SaveRemoteDevices();
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The pairing is kept: the line that tells apart "no key was stored"
	// from a refusal later on (G4 of #5516). The type only, never the key.
	syslog(LOG_INFO, "bluetooth_server: link key stored (type %#x)",
		event->key_type);
	// SPDX-SnippetEnd
}


void
LocalDeviceImpl::LinkKeyRequested(struct hci_ev_link_key_req* keyRequested,
	BMessage* request)
{
	TRACE_BT("LocalDeviceImpl: %s: Address %s\n", __FUNCTION__,
		bdaddrUtils::ToString(keyRequested->bdaddr).String());

	ServerRemoteDevice* rd = RemoteDeviceByAddr(keyRequested->bdaddr);
	linkkey_t nullLinkKey = LinkKeyUtils::NullKey();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	syslog(LOG_INFO, "bluetooth_server: link key request (%s)",
		rd == NULL || LinkKeyUtils::Compare(&rd->link_key, &nullLinkKey)
			? "no key, pairing" : "paired before");
	// SPDX-SnippetEnd
	if (rd == NULL || LinkKeyUtils::Compare(&rd->link_key, &nullLinkKey)) {
		BluetoothCommand<typed_command(hci_cp_link_key_neg_reply)>
			linkKeyNegativeReply(OGF_LINK_CONTROL, OCF_LINK_KEY_NEG_REPLY);

		BMessage* newrequest = new BMessage;
		newrequest->AddInt16("eventExpected", HCI_EVENT_CMD_COMPLETE);
		newrequest->AddInt16("opcodeExpected",
			PACK_OPCODE(OGF_LINK_CONTROL, OCF_LINK_KEY_NEG_REPLY));
		// on neg reply we expect this
		newrequest->AddInt16("eventExpected", HCI_EVENT_PIN_CODE_REQ);
		AddWantedEvent(newrequest);
		bdaddrUtils::Copy(linkKeyNegativeReply->bdaddr, keyRequested->bdaddr);

		if ((fHCIDelegate)->IssueCommand(linkKeyNegativeReply.Data(),
			linkKeyNegativeReply.Size()) == B_ERROR) {
			TRACE_BT("LocalDeviceImpl: Command issued error for neg reply %s\n", __FUNCTION__);
		} else {
			TRACE_BT("LocalDeviceImpl: Command issued in neg reply of  %s\n", __FUNCTION__);
		}
	} else {

		BluetoothCommand<typed_command(hci_cp_link_key_reply)>
			linkKeyReply(OGF_LINK_CONTROL, OCF_LINK_KEY_REPLY);

		BMessage* newrequest = new BMessage;
		newrequest->AddInt16("eventExpected", HCI_EVENT_CMD_COMPLETE);
		newrequest->AddInt16("opcodeExpected", PACK_OPCODE(OGF_LINK_CONTROL, OCF_LINK_KEY_REPLY));
		// on neg reply we expect this
		newrequest->AddInt16("eventExpected", HCI_EVENT_PIN_CODE_REQ);
		AddWantedEvent(newrequest);

		bdaddrUtils::Copy(linkKeyReply->bdaddr, keyRequested->bdaddr);
		linkKeyReply->link_key = rd->link_key;

		if ((fHCIDelegate)->IssueCommand(linkKeyReply.Data(), linkKeyReply.Size()) == B_ERROR) {
			TRACE_BT("LocalDeviceImpl: Command issued error for reply %s\n", __FUNCTION__);
		} else {
			TRACE_BT("LocalDeviceImpl: Command issued in reply of  %s\n", __FUNCTION__);
		}
	}
	if (request != NULL)
		ClearWantedEvent(request, HCI_EVENT_LINK_KEY_REQ);

}


void
LocalDeviceImpl::ReturnLinkKeys(struct hci_ev_return_link_keys* returnedKeys)
{
	TRACE_BT("LocalDeviceImpl: %s: #keys=%d\n",
		__FUNCTION__, returnedKeys->num_keys);

	uint8 numKeys = returnedKeys->num_keys;

	struct link_key_info* linkKeys = &returnedKeys->link_keys;

	while (numKeys > 0) {

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		TRACE_BT("LocalDeviceImpl: Address=%s (key not logged)\n",
			bdaddrUtils::ToString(linkKeys->bdaddr).String());
		// SPDX-SnippetEnd

		linkKeys++;
		numKeys--;
	}
}


void
LocalDeviceImpl::MaxSlotChange(struct hci_ev_max_slot_change* event,
	BMessage* request)
{
	TRACE_BT("LocalDeviceImpl: %s: Handle=%#x, max slots=%d\n", __FUNCTION__,
		event->handle, event->lmp_max_slots);
}


void
LocalDeviceImpl::HardwareError(struct hci_ev_hardware_error* event)
{
	TRACE_BT("LocalDeviceImpl: %s: hardware code=%#x\n",	__FUNCTION__, event->hardware_code);
}


void
LocalDeviceImpl::NumberOfCompletedPackets(struct hci_ev_num_comp_pkts* event)
{
	TRACE_BT("LocalDeviceImpl: %s: #Handles=%d\n", __FUNCTION__, event->num_hndl);

	struct handle_and_number* numberPackets
		= JumpEventHeader<handle_and_number, hci_ev_num_comp_pkts>(event);

	for (uint8 i = 0; i < event->num_hndl; i++) {

		TRACE_BT("LocalDeviceImpl: %s: Handle=%d #packets=%d\n", __FUNCTION__, numberPackets->handle,
			numberPackets->num_completed);

			numberPackets++;
	}
}


void
LocalDeviceImpl::IOCapabilityRequest(struct hci_ev_io_capability_request* event, BMessage* request)
{
	size_t size;
	void* command;

	TRACE_BT("LocalDeviceImpl: IO Capability Request from %s...\n",
		bdaddrUtils::ToString(event->bdaddr).String());
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	syslog(LOG_INFO, "bluetooth_server: io capability request");
	// SPDX-SnippetEnd

	// TODO: this should be temporary, need to change this to HCI_IO_CAP_DISPLAY_YES_NO
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// DisplayYesNo, as BlueZ sends for BR/EDR: a keyboard (KeyboardOnly)
	// gets Passkey Entry with the passkey shown here, a phone gets
	// Numeric Comparison, a gamepad Just Works (Core 6.0, Vol 3, Part C,
	// 5.2.2.6). KeyboardDisplay (0x04) is an LE value only: BR/EDR takes
	// 0x00 to 0x03 (Vol 4, Part E, 7.1.29). The MT7922 refused our reply
	// with 0x12 (Invalid HCI Command Parameters) and every Classic pairing
	// then ended in 0x37 (third stick boot).
	command = buildIOCapabilityRequestReply(event->bdaddr,
		HCI_IO_CAP_DISPLAY_YES_NO, HCI_OOB_DATA_NOT_PRESENT,
		R5_HCI_AUTH_REQ_MITM_DEDICATED_BOND, &size);
	syslog(LOG_INFO, "bluetooth_server: io capability reply %#x %#x %#x",
		HCI_IO_CAP_DISPLAY_YES_NO, HCI_OOB_DATA_NOT_PRESENT,
		R5_HCI_AUTH_REQ_MITM_DEDICATED_BOND);
	if (command == NULL)
		return;
	// SPDX-SnippetEnd

	BMessage* newrequest = new BMessage;

	newrequest->AddInt16("eventExpected", HCI_EVENT_CMD_COMPLETE);
	newrequest->AddInt16("opcodeExpected",
		PACK_OPCODE(OGF_LINK_CONTROL, OCF_IO_CAPABILITY_REQUEST_REPLY));

	// TODO:Check if there are more events we need to look for
	newrequest->AddInt16("eventExpected", HCI_EVENT_USER_CONFIRMATION_REQUEST);
	newrequest->AddInt16("eventExpected", HCI_EVENT_USER_PASSKEY_REQUEST);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	newrequest->AddInt16("eventExpected",
		R5_HCI_EVENT_USER_PASSKEY_NOTIFICATION);
	newrequest->AddInt16("eventExpected", R5_HCI_EVENT_KEYPRESS_NOTIFICATION);
	// SPDX-SnippetEnd
	newrequest->AddInt16("eventExpected", HCI_EVENT_SIMPLE_PAIRING_COMPLETE);

	AddWantedEvent(newrequest);

	if ((fHCIDelegate)->IssueCommand(command, size) == B_ERROR)
		TRACE_BT("LocalDeviceImpl: Command issued error for reply %s\n", __FUNCTION__);
	else
		TRACE_BT("LocalDeviceImpl: Command issued in reply of  %s\n", __FUNCTION__);
}


void
LocalDeviceImpl::IOCapabilityResponse(struct hci_ev_io_capability_response* event,
	BMessage* request)
{
	TRACE_BT("LocalDeviceImpl: %s for %s - Capability: 0x%02x, OOB: 0x%02x, Auth: 0x%02x\n",
		__FUNCTION__, bdaddrUtils::ToString(event->bdaddr).String(), event->capability,
		event->oob_data, event->authentication);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	syslog(LOG_INFO, "bluetooth_server: io capability of the device %#x"
		" (auth %#x)", event->capability, event->authentication);
	fRemoteIOAddress = event->bdaddr;
	fRemoteIOCapability = event->capability;
	// SPDX-SnippetEnd
}


void
LocalDeviceImpl::UserConfirmationRequest(struct hci_ev_user_confirmation_request* event,
	BMessage* request)
{
	size_t size;
	void* command;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// The passkey is not logged.
	TRACE_BT("LocalDeviceImpl: User Confirmation Request for %s\n",
		bdaddrUtils::ToString(event->bdaddr).String());

	// The confirmation is answered without asking the person (Just Works
	// or Numeric Comparison without showing the number). That was also
	// done for a pairing a stranger started, who could then pair silently
	// and, from step 4 on, type as a keyboard. Refused unless the pairing
	// was asked for here.
	ServerRemoteDevice* rd = RemoteDeviceByAddr(event->bdaddr);
	if (rd == NULL || !rd->user_pairing) {
		syslog(LOG_NOTICE, "bluetooth_server: pairing refused, not started "
			"on this computer");
		BluetoothCommand<typed_command(hci_cp_user_confirm_neg_reply)>
			refuse(OGF_LINK_CONTROL, OCF_USER_CONFIRM_NEG_REPLY);
		refuse->bdaddr = event->bdaddr;
		fHCIDelegate->IssueCommand(refuse.Data(), refuse.Size());
		return;
	}
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// Numeric Comparison when the device can show a number and answer
	// (DisplayYesNo or KeyboardDisplay, Core 6.0, Vol 3, Part C, 5.2.2.6):
	// the person compares the six digits and says yes or no. Otherwise it
	// is Just Works, which has no number to show.
	if (bdaddrUtils::Compare(fRemoteIOAddress, event->bdaddr)
		&& (fRemoteIOCapability == 0x01 || fRemoteIOCapability == 0x04)) {
		syslog(LOG_INFO, "bluetooth_server: numeric comparison shown");
		_ClosePasskeyWindow();
		fPasskeyAddress = event->bdaddr;
		PasskeyWindow* window = new(std::nothrow) PasskeyWindow(
			event->bdaddr, GetID(), _PeerName(event->bdaddr),
			B_LENDIAN_TO_HOST_INT32(event->passkey) % 1000000, true, false);
		if (window != NULL) {
			fPasskeyWindow = BMessenger(window);
			window->Show();
			return;
		}
	}
	// SPDX-SnippetEnd
	command = buildUserConfirmReply(event->bdaddr, &size);


	BMessage* newrequest = new BMessage;
	newrequest->AddInt16("eventExpected", HCI_EVENT_CMD_COMPLETE);
	newrequest->AddInt16("opcodeExpected", PACK_OPCODE(OGF_LINK_CONTROL, OCF_USER_CONFIRM_REPLY));

	AddWantedEvent(newrequest);

	if ((fHCIDelegate)->IssueCommand(command, size) == B_ERROR)
		TRACE_BT("LocalDeviceImpl: Command issued error for reply %s\n", __FUNCTION__);
	else
		TRACE_BT("LocalDeviceImpl: Command issued in reply of  %s\n", __FUNCTION__);
}


void
LocalDeviceImpl::SimplePairingComplete(struct hci_ev_simple_pairing_complete* event,
	BMessage* request)
{
	if (event->status == BT_OK) {
		TRACE_BT("LocalDeviceImpl: %s successfull for %s!\n", __FUNCTION__,
			bdaddrUtils::ToString(event->bdaddr).String());

	} else {
		TRACE_BT("LocalDeviceImpl: %s failed for %s with error %s\n", __FUNCTION__,
			bdaddrUtils::ToString(event->bdaddr).String(), BluetoothError(event->status));
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// One pairing asked for here allows one confirmation: a later pairing
	// that the other side starts is refused again.
	ServerRemoteDevice* paired = RemoteDeviceByAddr(event->bdaddr);
	if (paired != NULL && paired->user_pairing) {
		if (event->status == BT_OK)
			_PairingWaits(paired);
		else {
			r5_pairing_result(false, paired->friendly_name,
				&paired->pair_reply, event->bdaddr);
		}
	}
	if (paired != NULL)
		paired->user_pairing = false;
	if (bdaddrUtils::Compare(fPasskeyAddress, event->bdaddr))
		_ClosePasskeyWindow();

	syslog(event->status == BT_OK ? LOG_INFO : LOG_NOTICE,
		"bluetooth_server: simple pairing %s (%#x)",
		event->status == BT_OK ? "ok" : "failed", event->status);

	// The pass line of step 4 (docs/BLUETOOTH.md); never the passkey.
	if (fPasskeyUsed && bdaddrUtils::Compare(fPasskeyAddress, event->bdaddr)) {
		if (event->status == BT_OK)
			syslog(LOG_INFO, "bluetooth_server: ssp passkey ok");
		else {
			syslog(LOG_NOTICE, "bluetooth_server: ssp passkey failed (%#x)",
				event->status);
		}
		fPasskeyUsed = false;
		_ClosePasskeyWindow();
	}
	// SPDX-SnippetEnd

	if (request != NULL)
		ClearWantedEvent(request);
}


void
LocalDeviceImpl::AuthComplete(struct hci_ev_auth_complete* eventData, BMessage* request)
{
	uint16 handle = B_LENDIAN_TO_HOST_INT16(eventData->handle);
	uint8 status = eventData->status;

	if (status == BT_OK) {
		TRACE_BT("LocalDeviceImpl: Authentication Successful for handle %d\n", handle);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		syslog(LOG_INFO, "bluetooth_server: authentication ok");
		// SPDX-SnippetEnd
		ServerRemoteDevice* rd = RemoteDeviceByHandle(eventData->handle);

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		// rd is NULL for an unknown handle (review of #4286).
		if (rd != NULL) {
			// A Pair on a device that already had a key: the stored key
			// authenticated it, and no Simple Pairing Complete follows, so
			// this is where that pairing ends well (stick 5 said "did not
			// work" for it).
			const bool pairedHere = rd->user_pairing;
			if (rd->user_pairing) {
				rd->user_pairing = false;
				_PairingWaits(rd);
			}
			// The device may have started encryption itself: asking again
			// could end in an error for a link that is encrypted.
			if (rd->encryption_enabled == 0 && !_KeySizePending(rd->handle))
				SetConnEncryption(rd->handle, true);
			// On its own thread: SDP waits for the device, up to seconds
			// per answer, and held up every HCI event meanwhile.
			// Records kept from an earlier link are used only for a
			// reconnect with the key that was already stored, as BlueZ's
			// HID profile takes the stored record (input_device_update_rec()
			// and input_device_connected() in profiles/input/device.c).
			// A pairing asked for here, or a new key (LinkKeyNotify()
			// clears them), reads them again, so a changed HID record or a
			// first answer that lacked it is not kept for ever.
			// Encryption Change then hands them to the profiles. When the
			// device started the link, the query waits a second, as
			// BlueZ's reverse discovery (DISCOVERY_TIMER), so both sides
			// do not run SDP at once.
			if (!pairedHere && rd->services.HasMessage("service")) {
				syslog(LOG_INFO, "bluetooth_server: sdp: the records kept "
					"from the pairing are used");
			} else if (!rd->sdp_running) {
				((BluetoothServer*)be_app)->R5DiscoverServices(GetID(),
					rd, pairedHere ? 0 : 1000000);
			}
		}
		// SPDX-SnippetEnd
	} else {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		syslog(LOG_NOTICE, "bluetooth_server: authentication failed (%#x)",
			status);
		// SPDX-SnippetEnd
		TRACE_BT("LocalDeviceImpl: Authentication Failed for handle %d with status 0x%02x\n",
			handle, status);

		ServerRemoteDevice* rd = RemoteDeviceByHandle(eventData->handle);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		// A pairing started here that ended before Simple Pairing
		// Complete (refused, or the device did not answer).
		if (rd != NULL && (rd->user_pairing || rd->pair_wait.IsWaiting())) {
			r5_pairing_result(false, rd->friendly_name, &rd->pair_reply,
				rd->bdaddr);
			rd->user_pairing = false;
			rd->pair_wait.Clear();
		}
		// SPDX-SnippetEnd
		if (rd != NULL) {
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 jmgasper
			// SPDX-License-Identifier: MIT
			// From air/OS 11dbba619c by jmgasper. Only Authentication
			// Failure (0x05) and PIN or Key Missing (0x06) say that the
			// stored key is wrong. A collision (0x23, 0x2a: the device
			// authenticated the link itself at the same time, as a waking
			// keyboard or controller does), a timeout or a refused command
			// erased the key all the same, so the device had to be paired
			// again (Core 6.0, Vol 1, Part F).
			if (status == 0x05 || status == 0x06)
				rd->link_key = LinkKeyUtils::NullKey();
			else {
				syslog(LOG_NOTICE, "bluetooth_server: the link key is kept"
					" (%#x is not a wrong key)", status);
			}
			// SPDX-SnippetEnd
			BMessage disconnReq;
			bdaddr_t bdaddr = rd->bdaddr;
			disconnReq.AddData("bdaddr", B_ANY_TYPE, &bdaddr, sizeof(bdaddr_t));
			disconnReq.AddUInt8("reason", BT_AUTHENTICATION_FAILURE);
			Disconnect(&disconnReq);
		}
	}

	if (request != NULL) {
		BMessage reply;
		reply.AddUInt8("status", status);
		reply.AddUInt16("handle", handle);

		request->SendReply(&reply);

		ClearWantedEvent(request);
	} else {
		TRACE_BT("LocalDeviceImpl: Auth Complete received but no local request was waiting.\n");
	}
}


void
LocalDeviceImpl::EncryptChange(struct hci_ev_encrypt_change* event)
{
	TRACE_BT("LocalDeviceImpl: %s: Handle=%#x, encrypt=%x, status=%x\n",
		__FUNCTION__, event->handle, event->encrypt, event->status);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	syslog(LOG_INFO, "bluetooth_server: encryption %s (%#x)",
		event->encrypt != 0 ? "on" : "off", event->status);
	// SPDX-SnippetEnd

	ServerRemoteDevice* rd = RemoteDeviceByHandle(event->handle);
	if (rd == NULL)
		return;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Encryption off (or failed) on a live link: Classic HID stops for it
	// until encryption is on again (N4 of the network audit, Dec 2026).
	if (event->status != BT_OK || event->encrypt == 0) {
		rd->encryption_enabled = 0;
		_DropKeySizeRequests(event->handle);
		HIDHost* hid = ((BluetoothServer*)be_app)->GetHIDHost();
		if (hid != NULL)
			hid->LinkDown(rd->bdaddr);
		return;
	}

	// On: the profiles start once the radio has told the size of the key.
	_ReadKeySize(rd, true);
	// SPDX-SnippetEnd
}


#if 0
#pragma mark - Request Methods -
#endif

status_t
LocalDeviceImpl::ProcessSimpleRequest(BMessage* request)
{
	ssize_t size;
	void* command = NULL;

	if (request->FindData("raw command", B_ANY_TYPE, 0,
		(const void **)&command, &size) == B_OK) {

		// Give the chance of just issuing the command
		int16 eventFound;
		if (request->FindInt16("eventExpected", &eventFound) == B_OK)
			AddWantedEvent(request);
		// LEAK: is command buffer freed within the Message?
		if (((HCITransportAccessor*)fHCIDelegate)->IssueCommand(command, size)
			== B_ERROR) {
			// TODO:
			// Reply the request with error!
			// Remove the just added request
			TRACE_BT("LocalDeviceImpl: ## ERROR Command issue, REMOVING!\n");
			ClearWantedEvent(request);

		} else {
			return B_OK;
		}
	} else {
		TRACE_BT("LocalDeviceImpl: No command specified for simple request\n");
	}

	return B_ERROR;
}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
status_t
LocalDeviceImpl::WriteScanEnable(uint8 mode)
{
	size_t size;
	void* command = buildWriteScan(mode, &size);
	if (command == NULL)
		return B_NO_MEMORY;

	// Through a petition of the server's own, so the answer is logged (the
	// Command Complete handler): on the 5625U (MT7922) a DualSense turned off
	// and on did not come back, and nothing showed whether the radio
	// answered pages (G4, #5549).
	fScanMode = mode;
	// B_ERROR only when the command was not sent, as before: the answer
	// comes later (all four callers ignore the result).
	status_t status = _IssueSetupCommand(command, size,
		PACK_OPCODE(OGF_CONTROL_BASEBAND, OCF_WRITE_SCAN_ENABLE));
	free(command);
	return status;
}


void
LocalDeviceImpl::_ReadScanState(bool pageScanActivity)
{
	// Through petitions of the server's own: the Command Complete handler
	// logs the answers (G4, #5549).
	BluetoothCommand<> readScan(OGF_CONTROL_BASEBAND, OCF_READ_SCAN_ENABLE);
	_IssueSetupCommand(readScan.Data(), readScan.Size(),
		PACK_OPCODE(OGF_CONTROL_BASEBAND, OCF_READ_SCAN_ENABLE));
	if (!pageScanActivity)
		return;
	BluetoothCommand<> readActivity(OGF_CONTROL_BASEBAND,
		R5_OCF_READ_PAGE_SCAN_ACTIVITY);
	_IssueSetupCommand(readActivity.Data(), readActivity.Size(),
		PACK_OPCODE(OGF_CONTROL_BASEBAND, R5_OCF_READ_PAGE_SCAN_ACTIVITY));
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#if 0
#pragma mark - R5 controller setup and Passkey Entry -
#endif


void
LocalDeviceImpl::SetupController()
{
	// Read Buffer Size first, after every reset, as air/OS 1fa2d28f58 does:
	// the kernel fragments ACL data at the radio's length and paces it by
	// its buffer count from this answer. Until then it sent 48-byte pieces
	// and as many as it had, whatever room the radio had.
	BluetoothCommand<> command(OGF_INFORMATIONAL_PARAM, OCF_READ_BUFFER_SIZE);
	if (_IssueSetupCommand(command.Data(), command.Size(),
			PACK_OPCODE(OGF_INFORMATIONAL_PARAM, OCF_READ_BUFFER_SIZE))
		!= B_OK)
		_ReadLocalFeaturesForSetup();
}


void
LocalDeviceImpl::_ReadLocalFeaturesForSetup()
{
	BluetoothCommand<> command(OGF_INFORMATIONAL_PARAM,
		OCF_READ_LOCAL_FEATURES);
	_IssueSetupCommand(command.Data(), command.Size(),
		PACK_OPCODE(OGF_INFORMATIONAL_PARAM, OCF_READ_LOCAL_FEATURES));
	_ReadSupportedCommands();
}


status_t
LocalDeviceImpl::_IssueSetupCommand(const void* command, size_t size,
	uint16 opcode)
{
	// The petition is in place before the command goes out, so the answer
	// cannot arrive first. "r5_setup" marks it as the server's own: the
	// Command Complete handler continues the setup instead of replying.
	BMessage* request = new(std::nothrow) BMessage;
	if (request == NULL)
		return B_NO_MEMORY;
	request->AddInt32("hci_id", fHCIDelegate->Id());
	request->AddInt16("eventExpected", HCI_EVENT_CMD_COMPLETE);
	request->AddInt16("opcodeExpected", opcode);
	request->AddBool("r5_setup", true);
	AddWantedEvent(request);

	if (fHCIDelegate->IssueCommand((void*)command, size) == B_ERROR) {
		syslog(LOG_WARNING, "bluetooth_server: hci%" B_PRId32
			" setup command %#x not sent", GetID(), opcode);
		ClearWantedEvent(request);
		delete request;
		return B_ERROR;
	}
	return B_OK;
}


void
LocalDeviceImpl::_WriteSimplePairingMode()
{
	BluetoothCommand<typed_command(r5_hci_cp_write_simple_pairing_mode)>
		command(OGF_CONTROL_BASEBAND, R5_OCF_WRITE_SIMPLE_PAIRING_MODE);
	command->mode = 1;
	_IssueSetupCommand(command.Data(), command.Size(),
		PACK_OPCODE(OGF_CONTROL_BASEBAND, R5_OCF_WRITE_SIMPLE_PAIRING_MODE));
}


void
LocalDeviceImpl::_WriteEventMask()
{
	// Only the bits this controller supports: the SSP events need its SSP
	// feature, and Simple Pairing Mode must have been accepted.
	uint64 mask = _EventMask();
	BluetoothCommand<typed_command(r5_hci_cp_set_event_mask)>
		command(OGF_CONTROL_BASEBAND, R5_OCF_SET_EVENT_MASK);
	for (int i = 0; i < 8; i++)
		command->mask[i] = (uint8)(mask >> (8 * i));
	_IssueSetupCommand(command.Data(), command.Size(),
		PACK_OPCODE(OGF_CONTROL_BASEBAND, R5_OCF_SET_EVENT_MASK));
}


void
LocalDeviceImpl::_WriteLinkSettings()
{
	// Linux's hci_setup_link_policy_sync() (net/bluetooth/hci_sync.c): role
	// switch, hold, sniff and park where the LMP features have them (Vol 2,
	// Part C, 3.3: octet 0 bits 5, 6, 7; octet 1 bit 0). After a reset the
	// default is none of them (7.2.12).
	uint16 policy = 0;
	if ((fFeatures[0] & 0x20) != 0)
		policy |= 0x0001;
	if ((fFeatures[0] & 0x40) != 0)
		policy |= 0x0002;
	if ((fFeatures[0] & 0x80) != 0)
		policy |= 0x0004;
	if ((fFeatures[1] & 0x01) != 0)
		policy |= 0x0008;
	uint8 linkPolicy[5] = { (uint8)kOpWriteDefaultLinkPolicy,
		(uint8)(kOpWriteDefaultLinkPolicy >> 8), 2, (uint8)policy,
		(uint8)(policy >> 8) };
	_IssueSetupCommand(linkPolicy, sizeof(linkPolicy),
		kOpWriteDefaultLinkPolicy);
	syslog(LOG_INFO, "bluetooth_server: hci%" B_PRId32 " default link policy"
		" %#x", GetID(), policy);

	// Linux's hci_write_ca_timeout_sync(): 0x7d00 slots, about 20 s. The
	// default after a reset is 0x1f40, 5 s (7.3.14).
	const uint16 timeout = 0x7d00;
	uint8 acceptTimeout[5] = { (uint8)kOpWriteAcceptTimeout,
		(uint8)(kOpWriteAcceptTimeout >> 8), 2, (uint8)timeout,
		(uint8)(timeout >> 8) };
	_IssueSetupCommand(acceptTimeout, sizeof(acceptTimeout),
		kOpWriteAcceptTimeout);

	// From air/OS 2de146d688 by jmgasper: page scan 11.25 ms every 320 ms,
	// interlaced (both page trains in each window). The reset default, 11.25
	// ms every 1.28 s, standard, made a waking keyboard page 8 to 10 s before
	// the link came up. 0x0200 and 0x0012 slots of 0.625 ms (7.3.20); type 1
	// is interlaced (7.3.52).
	const uint16 interval = 0x0200;
	const uint16 window = 0x0012;
	uint8 pageScan[7] = { (uint8)kOpWritePageScanActivity,
		(uint8)(kOpWritePageScanActivity >> 8), 4, (uint8)interval,
		(uint8)(interval >> 8), (uint8)window, (uint8)(window >> 8) };
	_IssueSetupCommand(pageScan, sizeof(pageScan), kOpWritePageScanActivity);
	uint8 pageScanType[4] = { (uint8)kOpWritePageScanType,
		(uint8)(kOpWritePageScanType >> 8), 1, 1 };
	_IssueSetupCommand(pageScanType, sizeof(pageScanType),
		kOpWritePageScanType);
}


// The Computer minor class for an SMBIOS System Enclosure type (SMBIOS
// 3.x, 7.4.1, "System Enclosure or Chassis Types"; the minor classes are
// Bluetooth Assigned Numbers, "Class of Device", Computer Major Class:
// 1 desktop workstation, 2 server-class computer, 3 laptop, 4 handheld,
// 7 tablet). The behaviour matched is Linux's: systemd-hostnamed names
// the chassis from the SMBIOS type and BlueZ's hostname plugin maps
// desktop, server, laptop, handset and tablet to these classes. A type
// not listed (a convertible, a detachable, an embedded PC) stays
// Miscellaneous there, and here.
struct ChassisClass {
	uint8	chassis;
	uint8	minor;
};

static const ChassisClass kChassisClasses[] = {
	{ B_CHASSIS_DESKTOP, 1 },
	{ B_CHASSIS_LOW_PROFILE_DESKTOP, 1 },
	{ B_CHASSIS_MINI_TOWER, 1 },
	{ B_CHASSIS_TOWER, 1 },
	{ B_CHASSIS_PORTABLE, 3 },
	{ B_CHASSIS_LAPTOP, 3 },
	{ B_CHASSIS_NOTEBOOK, 3 },
	{ B_CHASSIS_HAND_HELD, 4 },
	{ B_CHASSIS_ALL_IN_ONE, 1 },
	{ B_CHASSIS_SUB_NOTEBOOK, 3 },
	{ B_CHASSIS_MAIN_SERVER, 2 },
	{ B_CHASSIS_BLADE, 2 },
	{ B_CHASSIS_BLADE_ENCLOSURE, 2 },
	{ B_CHASSIS_TABLET, 7 },
	{ B_CHASSIS_MINI_PC, 1 },
	{ B_CHASSIS_STICK_PC, 1 },
};


void
LocalDeviceImpl::_WriteClassOfDevice()
{
	// R5 never wrote a Class of Device, so the radio kept 0 after every
	// reset (7.3.26). It now has one at every setup, as under Linux:
	// Major Device Class Computer (1) with the chassis's minor class, or
	// Miscellaneous (0), and the service bits of R5's SDP records. The
	// bytes are the minor class shifted by two (format type 0), the
	// major class, then the service bits (Assigned Numbers, "Class of
	// Device").
	uint8 chassis = 0;
	const status_t chassisStatus = r5_get_chassis_type(&chassis);
	uint8 major = 0x00;
	uint8 minor = 0x00;
	const size_t count = sizeof(kChassisClasses) / sizeof(kChassisClasses[0]);
	for (size_t i = 0; chassisStatus == B_OK && i < count; i++) {
		if (kChassisClasses[i].chassis == chassis) {
			major = 0x01;
			minor = kChassisClasses[i].minor;
			break;
		}
	}
	const uint8 services = r5sdp::service_classes();
	uint8 command[6] = { (uint8)kOpWriteClassOfDevice,
		(uint8)(kOpWriteClassOfDevice >> 8), 3, (uint8)(minor << 2), major,
		services };
	_IssueSetupCommand(command, sizeof(command), kOpWriteClassOfDevice);
	syslog(LOG_INFO, "bluetooth_server: hci%" B_PRId32 " class of device"
		" 0x%06x (chassis %#x%s, major %u, minor %u, services %#x)", GetID(),
		(unsigned)((uint32)services << 16 | (uint32)major << 8
			| (uint32)(minor << 2)),
		chassisStatus == B_OK ? chassis : 0,
		chassisStatus == B_OK ? "" : " not known", major, minor, services);
}


bool
LocalDeviceImpl::R5Forget(const bdaddr_t& address)
{
	bool forgotten = fLE != NULL && fLE->Forget(address);

	ServerRemoteDevice* rd = RemoteDeviceByAddr(address);
	if (rd != NULL) {
		_ForgetClassic(rd, 0x13);
		forgotten = true;
	}
	if (forgotten) {
		syslog(LOG_INFO, "bluetooth_server: hci%" B_PRId32 " a device was"
			" forgotten", GetID());
	}
	return forgotten;
}


/*!	Ends the link of \a rd with \a reason (Core 6.0, Vol 1, Part F), and
	drops the device, which is freed here.
*/
void
LocalDeviceImpl::_ForgetClassic(ServerRemoteDevice* rd, uint8 reason)
{
	const bdaddr_t address = rd->bdaddr;
	if (rd->conn_state == RemoteDevice::CONNECTED) {
		_DropKeySizeRequests(rd->handle);
		BMessage disconnect;
		disconnect.AddData("bdaddr", B_ANY_TYPE, &address, sizeof(address));
		disconnect.AddUInt8("reason", reason);
		Disconnect(&disconnect);
	}
	// That disconnection finds no record, so it cannot tell Classic HID
	// that the link went: done here, and the report descriptor and the
	// joystick of the forgotten device go now (G4 of #5516).
	HIDHost* hid = ((BluetoothServer*)be_app)->GetHIDHost();
	if (hid != NULL)
		hid->LinkDown(address);
	// Out of the list and the saved file, and freed: a disconnection
	// still on its way finds no record by its handle.
	RemoveRemoteDevice(rd);
	SaveRemoteDevices();
}


// #pragma mark - the key of an encrypted link


// The radio answers at once; the pulse looks every 5 seconds.
static const bigtime_t kKeySizeTimeout = 5000000;
// From the end of a pairing to an encrypted link: a few HCI commands. The
// device may take its LMP response timeout of 30 seconds (Core 6.0, Vol 2,
// Part C, 2.5) for an answer.
static const bigtime_t kPairingTimeout = 30000000;


/*!	Which commands the radio has, for _ReadKeySize(). No step of the setup
	waits for the answer.
*/
void
LocalDeviceImpl::_ReadSupportedCommands()
{
	BluetoothCommand<> command(OGF_INFORMATIONAL_PARAM,
		OCF_READ_LOCAL_SUPPORTED_COMMANDS);
	_IssueSetupCommand(command.Data(), command.Size(),
		PACK_OPCODE(OGF_INFORMATIONAL_PARAM,
			OCF_READ_LOCAL_SUPPORTED_COMMANDS));
}


/*!	Whether the radio has the command that tells the size of a key. The event
	goes on to the one who asked. A short answer, or an error other than
	Unknown Command, says nothing about it.
*/
void
LocalDeviceImpl::_SupportedCommandsEvent(const struct hci_event_header* event)
{
	const uint8* data = (const uint8*)(event + 1);
	const uint16 expected = PACK_OPCODE(OGF_INFORMATIONAL_PARAM,
		OCF_READ_LOCAL_SUPPORTED_COMMANDS);

	if (event->ecode == HCI_EVENT_CMD_COMPLETE) {
		// number of commands, opcode, status, 64 bytes of commands
		if (event->elen < 4 || (data[1] | (data[2] << 8)) != expected)
			return;
		if (data[3] == BT_UNKNOWN_COMMAND)
			fKeySizeCommand.SetCommands(NULL);
		else if (data[3] == BT_OK && event->elen >= 4 + 64)
			fKeySizeCommand.SetCommands(data + 4);
	} else if (event->ecode == HCI_EVENT_CMD_STATUS) {
		// status, number of commands, opcode
		if (event->elen >= 4 && (data[2] | (data[3] << 8)) == expected
			&& data[0] == BT_UNKNOWN_COMMAND)
			fKeySizeCommand.SetCommands(NULL);
	}
}


/*!	Asks the radio for the size of the key of this link (Core 6.0, Vol 4,
	Part E, 7.5.7). With a full key the link counts as encrypted, and with
	\a startServices the profiles start; otherwise the link ends. A radio
	without the command (older than Core 3.0 + HS) cannot tell: its links
	count as encrypted as they are. \a rd is not freed here.
*/
void
LocalDeviceImpl::_ReadKeySize(ServerRemoteDevice* rd, bool startServices)
{
	if (fKeySizeCommand.IsMissing()) {
		if (!fKeySizeLogged) {
			fKeySizeLogged = true;
			syslog(LOG_NOTICE, "bluetooth_server: hci%" B_PRId32 " cannot "
				"tell the size of an encryption key: it is not checked",
				GetID());
		}
		_LinkEncrypted(rd, startServices);
		return;
	}

	const uint16 opcode = PACK_OPCODE(OGF_STATUS_PARAM,
		R5_OCF_READ_ENCRYPTION_KEY_SIZE);
	const uint8 command[3 + 2] = { (uint8)opcode, (uint8)(opcode >> 8), 2,
		(uint8)rd->handle, (uint8)(rd->handle >> 8) };

	KeySizeRequest request;
	request.handle = rd->handle & 0x0fff;
	request.startServices = startServices;
	request.deadline = system_time() + kKeySizeTimeout;
	// Not sent: the next pulse ends the link, because the callers still use
	// rd, which _KeySizeRead() may free.
	if (R5IssueCommand(command, sizeof(command)) != B_OK)
		request.deadline = 0;
	fKeySizeRequests.push_back(request);
}


void
LocalDeviceImpl::_DropKeySizeRequests(uint16 handle)
{
	for (size_t i = 0; i < fKeySizeRequests.size(); i++) {
		// The place in the row stays: the answer still comes.
		if (fKeySizeRequests[i].handle == (handle & 0x0fff))
			fKeySizeRequests[i].handle = ServerRemoteDevice::kNoHandle;
	}
}


bool
LocalDeviceImpl::_KeySizePending(uint16 handle) const
{
	for (size_t i = 0; i < fKeySizeRequests.size(); i++) {
		if (fKeySizeRequests[i].handle == (handle & 0x0fff))
			return true;
	}
	return false;
}


bool
LocalDeviceImpl::_KeySizeEvent(const struct hci_event_header* event)
{
	const uint8* data = (const uint8*)(event + 1);
	const uint16 expected = PACK_OPCODE(OGF_STATUS_PARAM,
		R5_OCF_READ_ENCRYPTION_KEY_SIZE);
	uint8 status;
	uint8 keySize = 0;

	switch (event->ecode) {
		case HCI_EVENT_CMD_COMPLETE:
			// number of commands, opcode, status, handle, key size
			if (event->elen < 4 || (data[1] | (data[2] << 8)) != expected)
				return false;
			status = data[3];
			if (event->elen >= 7)
				keySize = data[6];
			else if (status == BT_OK)
				status = BT_ERROR;
			break;

		case HCI_EVENT_CMD_STATUS:
			// status, number of commands, opcode: refused, or no answer
			if (event->elen < 4 || (data[2] | (data[3] << 8)) != expected)
				return false;
			status = data[0] != BT_OK ? data[0] : (uint8)BT_ERROR;
			break;

		case R5_HCI_EVENT_ENCRYPTION_KEY_REFRESH:
		{
			// status, handle. LE links have handles of their own.
			if (event->elen < 3)
				return false;
			ServerRemoteDevice* rd = RemoteDeviceByHandle(
				(data[1] | (data[2] << 8)) & 0x0fff);
			if (rd == NULL)
				return false;
			// A new key while encryption stays on: the profiles go on, but
			// this key must have its full size too.
			if (data[0] == BT_OK)
				_ReadKeySize(rd, rd->encryption_enabled == 0);
			return true;
		}

		default:
			return false;
	}

	if (fKeySizeRequests.empty())
		return false;
	// The question this answers: the first one for the link it names, or
	// the oldest when it names none.
	size_t index = 0;
	if (event->ecode == HCI_EVENT_CMD_COMPLETE && event->elen >= 6) {
		const uint16 handle = (data[4] | (data[5] << 8)) & 0x0fff;
		while (index < fKeySizeRequests.size()
			&& fKeySizeRequests[index].handle != handle)
			index++;
		if (index == fKeySizeRequests.size()) {
			// A link that ended, or an answer that came too late.
			if (fKeySizeRequests.front().handle
					== ServerRemoteDevice::kNoHandle)
				fKeySizeRequests.erase(fKeySizeRequests.begin());
			return true;
		}
	}
	const KeySizeRequest request = fKeySizeRequests[index];
	fKeySizeRequests.erase(fKeySizeRequests.begin() + index);
	_KeySizeRead(request.handle, status, keySize, request.startServices);
	return true;
}


void
LocalDeviceImpl::_KeySizeRead(uint16 handle, uint8 status, uint8 keySize,
	bool startServices)
{
	ServerRemoteDevice* rd = RemoteDeviceByHandle(handle);
	if (rd == NULL) {
		// The link ended, or encryption went off, before the answer.
		return;
	}

	if (!R5KeySizeCommand::IsEnough(status, keySize)) {
		syslog(LOG_NOTICE, "bluetooth_server: link refused: encryption key "
			"of %u bytes (%#x)", keySize, status);
		_RefuseLink(rd);
		return;
	}

	syslog(LOG_INFO, "bluetooth_server: encryption key of %u bytes", keySize);
	_LinkEncrypted(rd, startServices);
}


/*!	The link of \a rd may be used. */
void
LocalDeviceImpl::_LinkEncrypted(ServerRemoteDevice* rd, bool startServices)
{
	rd->encryption_enabled = 1;
	if (rd->pair_wait.Encrypted()) {
		r5_pairing_result(true, rd->friendly_name, &rd->pair_reply,
			rd->bdaddr);
	}
	// While SDP still runs, its thread tells the profiles when it ends.
	if (startServices && !rd->sdp_running)
		((BluetoothServer*)be_app)->NotifyServices(rd);
}


/*!	Ends a link that may not be used. A pairing started here ends as one that
	did not work. A key that this pairing made is not kept, and \a rd is freed
	then; a device that was paired before stays paired.
*/
void
LocalDeviceImpl::_RefuseLink(ServerRemoteDevice* rd)
{
	rd->encryption_enabled = 0;
	const R5PairingWait::refusal refusal
		= rd->pair_wait.Refused(rd->user_pairing);
	rd->user_pairing = false;
	if (refusal != R5PairingWait::kNoPairing) {
		r5_pairing_result(false, rd->friendly_name, &rd->pair_reply,
			rd->bdaddr);
	}
	if (refusal == R5PairingWait::kNewKeyFailed) {
		_ForgetClassic(rd, BT_AUTHENTICATION_FAILURE);
		return;
	}

	_DropKeySizeRequests(rd->handle);
	HIDHost* hid = ((BluetoothServer*)be_app)->GetHIDHost();
	if (hid != NULL)
		hid->LinkDown(rd->bdaddr);
	BMessage disconnect;
	const bdaddr_t address = rd->bdaddr;
	disconnect.AddData("bdaddr", B_ANY_TYPE, &address, sizeof(address));
	disconnect.AddUInt8("reason", BT_AUTHENTICATION_FAILURE);
	Disconnect(&disconnect);
}


void
LocalDeviceImpl::_PairingWaits(ServerRemoteDevice* rd)
{
	if (rd->pair_wait.Authenticated(rd->encryption_enabled != 0,
			system_time() + kPairingTimeout)) {
		r5_pairing_result(true, rd->friendly_name, &rd->pair_reply,
			rd->bdaddr);
	}
}


void
LocalDeviceImpl::R5EncryptionPulse()
{
	const bigtime_t now = system_time();
	for (size_t i = 0; i < fKeySizeRequests.size();) {
		const KeySizeRequest request = fKeySizeRequests[i];
		if (now <= request.deadline) {
			i++;
			continue;
		}
		fKeySizeRequests.erase(fKeySizeRequests.begin() + i);
		_KeySizeRead(request.handle, BT_ERROR, 0, request.startServices);
	}

	// From the end: a refused pairing leaves the list.
	for (int32 i = fRemoteDevicesList.CountItems() - 1; i >= 0; i--) {
		ServerRemoteDevice* rd = fRemoteDevicesList.ItemAt(i);
		if (rd->pair_wait.IsLate(now)) {
			syslog(LOG_NOTICE, "bluetooth_server: the paired device's link "
				"was not encrypted in time");
			_RefuseLink(rd);
		}
	}
}


static bool
r5_paired_has_uuid(const BMessage& services, uint16 uuid)
{
	uint8 needle[3];
	needle[0] = 0x19;
	needle[1] = (uint8)(uuid >> 8);
	needle[2] = (uint8)uuid;
	BMessage record;
	for (int32 i = 0; services.FindMessage("service", i, &record) == B_OK;
			i++) {
		const void* data;
		ssize_t size;
		if (record.FindData("0x0001", B_RAW_TYPE, &data, &size) != B_OK
			|| size < 3)
			continue;
		const uint8* bytes = (const uint8*)data;
		for (ssize_t n = 0; n + 3 <= size; n++) {
			if (memcmp(bytes + n, needle, 3) == 0)
				return true;
		}
	}
	return false;
}


void
LocalDeviceImpl::R5AddPaired(BMessage& reply)
{
	linkkey_t nullKey = LinkKeyUtils::NullKey();
	for (int32 i = 0; i < fRemoteDevicesList.CountItems(); i++) {
		ServerRemoteDevice* rd = fRemoteDevicesList.ItemAt(i);
		if (LinkKeyUtils::Compare(&rd->link_key, &nullKey))
			continue;
		uint32 deviceClass = rd->classOfDevice[0]
			| (rd->classOfDevice[1] << 8) | (rd->classOfDevice[2] << 16);
		reply.AddData("bdaddr", B_ANY_TYPE, &rd->bdaddr, sizeof(bdaddr_t));
		reply.AddString("name", rd->friendly_name);
		reply.AddUInt32("class", deviceClass);
		reply.AddBool("le", false);
		reply.AddBool("hid", false);
		reply.AddBool("connected",
			rd->conn_state == RemoteDevice::CONNECTED);
		reply.AddBool("a2dp", r5_paired_has_uuid(rd->services, 0x110b));
		// A headset sends its battery over HFP (step 7b); a game controller
		// in its HID input reports (Battery Strength, bluetooth_hid).
		int32 battery = -1;
		if (rd->conn_state == RemoteDevice::CONNECTED) {
			BluetoothServer* server = (BluetoothServer*)be_app;
			HFPGateway* hfp = server->GetHFPGateway();
			if (hfp != NULL)
				battery = hfp->Battery(rd->bdaddr);
			HIDHost* hid = server->GetHIDHost();
			if (battery < 0 && hid != NULL)
				battery = hid->Battery(rd->bdaddr);
		}
		reply.AddInt32("battery", battery);
	}
	if (fLE != NULL)
		fLE->AddPaired(reply);
}


bool
LocalDeviceImpl::R5Disconnect(const bdaddr_t& address)
{
	bool disconnected = fLE != NULL && fLE->Disconnect(address);
	ServerRemoteDevice* rd = RemoteDeviceByAddr(address);
	if (rd != NULL && rd->conn_state == RemoteDevice::CONNECTED) {
		BMessage disconnect;
		disconnect.AddData("bdaddr", B_ANY_TYPE, &address, sizeof(address));
		disconnect.AddUInt8("reason", 0x13);
		Disconnect(&disconnect);
		disconnected = true;
	}
	// A link that Settings ended showed up only as "this computer ended
	// it", like one the server ended itself (G4 of #5516).
	if (disconnected) {
		syslog(LOG_INFO, "bluetooth_server: hci%" B_PRId32 " a device was"
			" disconnected on request", GetID());
	}
	return disconnected;
}


void
LocalDeviceImpl::ResetOnQuit()
{
	// Every link ends at once, so the devices look for a host again instead
	// of staying with one that is gone until their supervision timeout. No
	// petition: nothing reads the answer, and the next server resets the
	// radio as it starts anyway.
	BluetoothCommand<> command(OGF_CONTROL_BASEBAND, OCF_RESET);
	if (fHCIDelegate->IssueCommand(command.Data(), command.Size()) == B_ERROR)
		syslog(LOG_NOTICE, "bluetooth_server: hci%" B_PRId32 " not reset"
			" on the way out", GetID());
}


void
LocalDeviceImpl::ResetController()
{
	BluetoothCommand<> command(OGF_CONTROL_BASEBAND, OCF_RESET);
	_IssueSetupCommand(command.Data(), command.Size(),
		PACK_OPCODE(OGF_CONTROL_BASEBAND, OCF_RESET));
}


void
LocalDeviceImpl::_ReadRemoteHostFeatures(uint16 handle)
{
	// Read Remote Extended Features (OGF 0x01, OCF 0x001C; Core 6.0,
	// Vol 4, Part E, 7.1.22): handle, page 1.
	uint8 command[3 + 3];
	command[0] = 0x1c;
	command[1] = 0x04;
	command[2] = 3;
	command[3] = handle & 0xff;
	command[4] = (handle >> 8) & 0x0f;
	command[5] = 1;
	fFeatureHandles.push_back(handle);
	if (R5IssueCommand(command, sizeof(command)) != B_OK) {
		fFeatureHandles.pop_back();
		Authenticate(handle);
	}
}


bool
LocalDeviceImpl::_TakeFeatureHandle(uint16 handle)
{
	for (size_t i = 0; i < fFeatureHandles.size(); i++) {
		if (fFeatureHandles[i] == handle) {
			fFeatureHandles.erase(fFeatureHandles.begin() + i);
			return true;
		}
	}
	return false;
}


uint64
LocalDeviceImpl::_EventMask() const
{
	uint64 mask = r5_event_mask(fHasSSP ? fFeatures : NULL);
	// LE Meta (0x3E, bit 61) only when the controller has LE (step 6).
	if (LEManager::Supported(fFeatures))
		mask |= 1ULL << 61;
	// The answers of the inquiry mode written after it: Extended Inquiry
	// Result (bit 46) was never in the mask, so in extended mode the
	// controller dropped every answer with EIR data (stick 54).
	mask |= scan_inquiry_event_bits(scan_inquiry_mode(fFeatures));
	return mask;
}


status_t
LocalDeviceImpl::R5IssueCommand(const void* command, size_t size)
{
	return fHCIDelegate->IssueCommand((raw_command)command, size) == B_ERROR
		? B_ERROR : B_OK;
}


void
LocalDeviceImpl::_RefuseRequest(BMessage* request, uint16 opcode,
	uint8 status)
{
	syslog(LOG_NOTICE, "bluetooth_server: hci%" B_PRId32 " command %#06x "
		"answered with status %#x", GetID(), opcode, status);

	bool own = request->HasBool("r5_setup");
	if (!own) {
		BMessage reply;
		reply.AddUInt8("status", status == BT_OK ? BT_ERROR : status);
		request->SendReply(&reply);
	}
	ClearWantedEvent(request);
	if (own)
		delete request;
}


BString
LocalDeviceImpl::_PeerName(const bdaddr_t& bdaddr)
{
	ServerRemoteDevice* rd = RemoteDeviceByAddr(bdaddr);
	if (rd != NULL && rd->friendly_name.Length() > 0)
		return rd->friendly_name;
	return bdaddrUtils::ToString(bdaddr);
}


void
LocalDeviceImpl::_ClosePasskeyWindow()
{
	if (fPasskeyWindow.IsValid())
		fPasskeyWindow.SendMessage(B_QUIT_REQUESTED);
	fPasskeyWindow = BMessenger();
}


void
LocalDeviceImpl::UserPasskeyRequest(
	struct r5_hci_ev_user_passkey_request* event, BMessage* request)
{
	// The remote shows a passkey; the person types it here (Passkey Entry,
	// Core 6.0, Vol 4, Part E, 7.7.43). Never logged.
	TRACE_BT("LocalDeviceImpl: User Passkey Request for %s\n",
		bdaddrUtils::ToString(event->bdaddr).String());

	_ClosePasskeyWindow();
	fPasskeyAddress = event->bdaddr;
	fPasskeyUsed = true;

	PasskeyWindow* window = new(std::nothrow) PasskeyWindow(event->bdaddr,
		GetID(), _PeerName(event->bdaddr));
	if (window == NULL) {
		// Without a window nobody can answer: refuse at once.
		BluetoothCommand<typed_command(r5_hci_cp_user_passkey_neg_reply)>
			reply(OGF_LINK_CONTROL, R5_OCF_USER_PASSKEY_NEG_REPLY);
		reply->bdaddr = event->bdaddr;
		fHCIDelegate->IssueCommand(reply.Data(), reply.Size());
		return;
	}
	fPasskeyWindow = BMessenger(window);
	window->Show();
}


void
LocalDeviceImpl::UserPasskeyNotification(
	struct r5_hci_ev_user_passkey_notification* event, BMessage* request)
{
	// The remote (a keyboard) has no display: the passkey is shown here and
	// typed there (7.7.48). Never logged.
	TRACE_BT("LocalDeviceImpl: User Passkey Notification for %s\n",
		bdaddrUtils::ToString(event->bdaddr).String());

	uint32 passkey = B_LENDIAN_TO_HOST_INT32(event->passkey);
	if (passkey > R5_PASSKEY_MAX) {
		syslog(LOG_WARNING, "bluetooth_server: passkey out of range, ignored");
		return;
	}

	_ClosePasskeyWindow();
	fPasskeyAddress = event->bdaddr;
	fPasskeyUsed = true;

	PasskeyWindow* window = new(std::nothrow) PasskeyWindow(event->bdaddr,
		GetID(), _PeerName(event->bdaddr), passkey);
	if (window == NULL)
		return;
	fPasskeyWindow = BMessenger(window);
	window->Show();
}


void
LocalDeviceImpl::KeypressNotification(
	struct r5_hci_ev_keypress_notification* event, BMessage* request)
{
	// The keyboard reports each digit typed (7.7.49); the window counts
	// them. The digits themselves are not sent.
	if (!fPasskeyUsed || !bdaddrUtils::Compare(fPasskeyAddress, event->bdaddr)
		|| !fPasskeyWindow.IsValid())
		return;

	BMessage keypress(kMsgPasskeyKeypress);
	r5_admin_mark_local(&keypress);
	keypress.AddUInt8("type", event->type);
	fPasskeyWindow.SendMessage(&keypress);
}
// SPDX-SnippetEnd
