/*
 * Copyright 2006-2019, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Axel Dörfler, axeld@pinc-software.de
 * 		Vegard Wærp, vegarwa@online.no
 *		Alexander von Gluck, kallisti5@unixzen.com
 */

/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */



// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <Debug.h>
// SPDX-SnippetEnd
#include "NetServer.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include "IPv6Dad.h"
// SPDX-SnippetEnd

#include <errno.h>
#include <map>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <OS.h>
// SPDX-SnippetEnd
#include <stdio.h>
#include <stdlib.h>
#include <string>
#include <string.h>
#include <strings.h>
#include <syslog.h>
#include <unistd.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Alan Shearer
// SPDX-License-Identifier: MIT
#include <vector>
// SPDX-SnippetEnd

#include <arpa/inet.h>
#include <net/if_dl.h>
#include <net/if_types.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/sockio.h>

#include <Alert.h>
#include <Deskbar.h>
#include <Directory.h>
#include <Entry.h>
#include <NetworkDevice.h>
#include <NetworkInterface.h>
#include <NetworkRoster.h>
#include <NetworkSettings.h>
#include <Path.h>
#include <PathMonitor.h>
#include <Roster.h>
#include <Server.h>
#include <TextView.h>
#include <FindDirectory.h>

#include <AutoDeleter.h>
#include <WPASupplicant.h>

#include "AutoconfigLooper.h"
#include "Services.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <R5Admin.h>
#include <pwd.h>
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT

extern void r5_start_mdns_service();
// SPDX-SnippetEnd

extern "C" {
#	include <freebsd_network/compat/sys/cdefs.h>
#	include <freebsd_network/compat/sys/ioccom.h>
#	include <net80211/ieee80211_ioctl.h>
}


using namespace BNetworkKit;


typedef std::map<std::string, AutoconfigLooper*> LooperMap;


class NetServer : public BServer {
public:
								NetServer(status_t& status);
	virtual						~NetServer();

	virtual	void				ReadyToRun();
	virtual	void				MessageReceived(BMessage* message);

private:
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	static	void				_AdminRequest(BMessage* request,
									const r5_admin_sender& sender,
									BMessage* reply, void* cookie);
// SPDX-SnippetEnd
			bool				_IsValidFamily(uint32 family);
			bool				_IsValidInterface(BNetworkInterface& interface);
			void				_RemoveInvalidInterfaces();
			status_t			_RemoveInterface(const char* name);
			status_t			_DisableInterface(const char* name);
			bool				_TestForInterface(const char* name);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			status_t			_ConfigureInterface(BMessage& interface,
									bool request = false);
			bool				_StoredAutoConfigure(const char* name,
									int family);
// SPDX-SnippetEnd
			status_t			_ConfigureResolver(
									BMessage& resolverConfiguration);
			bool				_QuitLooperForDevice(const char* device);
			AutoconfigLooper*	_LooperForDevice(const char* device);
			status_t			_ConfigureDevice(const char* path);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Alan Shearer
// SPDX-License-Identifier: MIT
			status_t			_ConfigureSavedInterface(BMessage& interface);
			status_t			_ConfigureDevice(const char* path,
									const BNetworkSettings& settings);
			status_t			_SetInterfaceUp(const char* name, bool up);
			void				_EndLending(const char* borrower);
			bool				_ConfigureDevices(const char* path,
									BStringList& devicesAlreadyConfigured,
									BMessage* suggestedInterface = NULL);
// SPDX-SnippetEnd
			void				_ConfigureInterfacesFromSettings(
									BStringList& devicesSet,
									BMessage* _missingDevice = NULL);
			void				_ConfigureIPv6LinkLocal(const char* name);

			void				_BringUpInterfaces();
			void				_StartServices();
			status_t			_HandleDeviceMonitor(BMessage* message);

			status_t			_AutoJoinNetwork(const BMessage& message);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Alan Shearer
// SPDX-License-Identifier: MIT
			void				_GetAutoJoinNetworks(const char* device,
									std::vector<BMessage>& networks) const;
// SPDX-SnippetEnd
			status_t			_JoinNetwork(const BMessage& message,
									const BNetworkAddress* address = NULL,
									const char* name = NULL);
			status_t			_LeaveNetwork(const BMessage& message);

			status_t			_ConvertNetworkToSettings(BMessage& message);
			status_t			_ConvertNetworkFromSettings(BMessage& message);

private:
			BNetworkSettings	fSettings;
			LooperMap			fDeviceMap;
			BMessenger			fServices;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			// SPDX-License-Identifier: MIT
			// An explicit join. Auto-join stays quiet until this fails or
			// this long has passed, so a remembered network cannot drop SAE.
			char				fUserJoinDevice[IF_NAMESIZE];
			char				fUserJoinName[IEEE80211_NWID_LEN + 1];
			bigtime_t			fUserJoinTime;
			// SPDX-SnippetEnd
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// The adapter a person disconnected. Auto join leaves it alone
			// until the next join, so the next scan does not undo the
			// disconnect (Deskbar, Settings).
			char				fUserLeaveDevice[IF_NAMESIZE];
			// SPDX-SnippetEnd
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			port_id				fAdminPort;
			// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Alan Shearer
// SPDX-License-Identifier: MIT
			BString				fLentInterface;
				// missing at boot, another device got its settings
			BString				fBorrower;
				// that other device
// SPDX-SnippetEnd
};


// #pragma mark - private functions


static status_t
set_80211(const char* name, int32 type, void* data,
	int32 length = 0, int32 value = 0)
{
	FileDescriptorCloser socket(::socket(AF_INET, SOCK_DGRAM, 0));
	if (!socket.IsSet())
		return errno;

	struct ieee80211req ireq;
	strlcpy(ireq.i_name, name, IF_NAMESIZE);
	ireq.i_type = type;
	ireq.i_val = value;
	ireq.i_len = length;
	ireq.i_data = data;

	if (ioctl(socket.Get(), SIOCS80211, &ireq, sizeof(struct ieee80211req))
		< 0)
		return errno;

	return B_OK;
}


//	#pragma mark -


NetServer::NetServer(status_t& error)
	:
	BServer(kNetServerSignature, false, &error)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	debug_printf("R5 net_server: NetServer from distro\n");
	fUserJoinDevice[0] = '\0';
	fUserJoinName[0] = '\0';
	fUserJoinTime = 0;
	fAdminPort = -1;
	fUserLeaveDevice[0] = '\0';

// SPDX-SnippetEnd
}


NetServer::~NetServer()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (fAdminPort >= 0)
		r5_admin_port_stop(fAdminPort);
// SPDX-SnippetEnd
	BPrivate::BPathMonitor::StopWatching("/dev/net", this);
}


void
NetServer::ReadyToRun()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Accounts and privilege audit P9 (9 Dec 2026): requests that change
	// the network come on this port, where the kernel names the sender.
	if (r5_admin_port_start("net_server admin", &NetServer::_AdminRequest,
			this, &fAdminPort) != B_OK) {
		fAdminPort = -1;
		syslog(LOG_ERR, "net_server: no admin port, network changes refused");
	}
// SPDX-SnippetEnd
	fSettings.StartMonitoring(this);
	_BringUpInterfaces();
	_StartServices();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	r5_start_mdns_service();
// SPDX-SnippetEnd

	BPrivate::BPathMonitor::StartWatching("/dev/net",
		B_WATCH_FILES_ONLY | B_WATCH_RECURSIVELY, this);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Accounts and privilege audit P9 (9 Dec 2026). net_server is uid 0 and
	took every request on its application port from anybody: a guest could
	set the machine's DNS servers, configure an interface, remove the saved
	networks, or read their passwords. These requests are now taken only on
	the admin port ("net_server admin", r5_admin_send()), or from
	net_server's own loopers (DHCP, SLAAC, DHCPv6, auto join), which mark
	their messages with r5_admin_mark_local().
*/
static bool
is_network_change(uint32 what)
{
	switch (what) {
		case kMsgConfigureInterface:
		case kMsgConfigureResolver:
		case kMsgJoinNetwork:
		case kMsgLeaveNetwork:
		case kMsgAutoJoinNetwork:
		case kMsgAddPersistentNetwork:
		case kMsgRemovePersistentNetwork:
		case kMsgSetInterfaceUp:
			return true;
		default:
			return false;
	}
}


//! The person whose desktop is shown (not a hidden session, not the lock).
static bool
sender_is_shown(uid_t uid)
{
	BString login;
	if (uid == 0 || r5_admin_active_session(login) != B_OK)
		return false;
	struct passwd entry;
	struct passwd* result = NULL;
	char buffer[2048];
	return getpwnam_r(login.String(), &entry, buffer, sizeof(buffer), &result)
			== 0
		&& result != NULL && result->pw_uid == uid;
}


//! A saved network without its password and key.
static void
strip_network_secrets(BMessage& reply)
{
	BMessage network;
	if (reply.FindMessage("network", &network) != B_OK)
		return;
	network.RemoveName("password");
	network.RemoveName("key");
	reply.ReplaceMessage("network", &network);
}


/*!	The rule, by the sender the kernel named:
	- join and leave a Wi-Fi network: the person whose desktop is shown
	  (also the guest, owner's choice of 24 Nov 2026), or an administrator;
	- save or remove a network: an administrator (group admin, or the lock
	  opened);
	- turn a Wi-Fi card on or off: an administrator, as for a saved network;
	- turn another card on or off: uid 0 or the lock opened;
	- addresses, DNS servers, auto join: uid 0 or the lock opened;
	- reading saved networks: everybody, the passwords only for an
	  administrator.
*/
/*static*/ void
NetServer::_AdminRequest(BMessage* request, const r5_admin_sender& sender,
	BMessage* reply, void* cookie)
{
	NetServer* self = static_cast<NetServer*>(cookie);
	if (request == NULL || self == NULL) {
		reply->AddInt32("status", B_BAD_VALUE);
		return;
	}

	bool allowed = false;
	bool secrets = false;
	switch (request->what) {
		case kMsgJoinNetwork:
		case kMsgLeaveNetwork:
			allowed = r5_admin_sender_allowed(sender)
				|| sender_is_shown(sender.uid);
			break;
		case kMsgAddPersistentNetwork:
		case kMsgRemovePersistentNetwork:
			allowed = r5_admin_sender_allowed(sender);
			break;
		case kMsgConfigureInterface:
		case kMsgConfigureResolver:
		case kMsgAutoJoinNetwork:
			allowed = r5_admin_sender_elevated(sender);
			break;
		case kMsgSetInterfaceUp:
			allowed = r5_admin_sender_elevated(sender)
				|| (r5_admin_sender_allowed(sender)
					&& BNetworkDevice(request->GetString("device", ""))
						.IsWireless());
			break;
		case kMsgGetPersistentNetwork:
			allowed = true;
			secrets = r5_admin_sender_allowed(sender);
			break;
		case kMsgCountPersistentNetworks:
		case kMsgIsServiceRunning:
			allowed = true;
			break;
		default:
			break;
	}
	if (!allowed) {
		syslog(LOG_WARNING, "net_server: refused 0x%08" B_PRIx32
			" from uid %d", request->what, (int)sender.uid);
		reply->what = B_REPLY;
		reply->AddInt32("status", B_NOT_ALLOWED);
		return;
	}

	// The looper does the work, as before; the copy carries the token that
	// only this team has.
	BMessage forward(*request);
	r5_admin_mark_local(&forward);
	BMessage answer;
	status_t status = BMessenger(self).SendMessage(&forward, &answer);
	if (status != B_OK) {
		reply->what = B_REPLY;
		reply->AddInt32("status", status);
		return;
	}
	if (request->what == kMsgGetPersistentNetwork && !secrets)
		strip_network_secrets(answer);
	*reply = answer;
}
// SPDX-SnippetEnd


void
NetServer::MessageReceived(BMessage* message)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (r5_admin_port_reply(message, fAdminPort))
		return;
	bool local = r5_admin_is_local(message);
	if (is_network_change(message->what) && !local) {
		syslog(LOG_WARNING, "net_server: 0x%08" B_PRIx32 " only on the admin "
			"port", message->what);
		BMessage reply(B_REPLY);
		reply.AddInt32("status", B_NOT_ALLOWED);
		message->SendReply(&reply);
		return;
	}
	if (message->what == kMsgGetPersistentNetwork && !local) {
		// Haiku programs ask here; they get the names, not the passwords.
		uint32 index = 0;
		status_t result = message->FindInt32("index", (int32*)&index);
		BMessage reply(B_REPLY);
		if (result == B_OK) {
			BMessage network;
			result = fSettings.GetNextNetwork(index, network);
			if (result == B_OK)
				result = reply.AddMessage("network", &network);
		}
		reply.AddInt32("status", result);
		strip_network_secrets(reply);
		message->SendReply(&reply);
		return;
	}
// SPDX-SnippetEnd
	switch (message->what) {
		case B_PATH_MONITOR:
		{
			fSettings.Update(message);
			_HandleDeviceMonitor(message);
			break;
		}

		case BNetworkSettings::kMsgInterfaceSettingsUpdated:
		{
			BStringList devicesSet;
			_ConfigureInterfacesFromSettings(devicesSet);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// it has settings of its own now
			if (devicesSet.HasString(fBorrower))
				_EndLending(fBorrower);
// SPDX-SnippetEnd
			break;
		}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		case kMsgSetInterfaceUp:
		{
			const char* device;
			bool up;
			status_t status = B_BAD_VALUE;
			if (message->FindString("device", &device) == B_OK
				&& message->FindBool("up", &up) == B_OK)
				status = _SetInterfaceUp(device, up);

			BMessage reply(B_REPLY);
			reply.AddInt32("status", status);
			message->SendReply(&reply);
			break;
		}
// SPDX-SnippetEnd

		case BNetworkSettings::kMsgServiceSettingsUpdated:
		{
			BMessage update = fSettings.Services();
			update.what = kMsgUpdateServices;

			fServices.SendMessage(&update);
			break;
		}

		case kMsgConfigureInterface:
		{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// A request (admin port, or a client's own result): a family it
			// does not name keeps its configuration.
			status_t status = _ConfigureInterface(*message, true);
// SPDX-SnippetEnd

			BMessage reply(B_REPLY);
			reply.AddInt32("status", status);
			message->SendReply(&reply);
			break;
		}

		case kMsgConfigureResolver:
		{
			status_t status = _ConfigureResolver(*message);

			BMessage reply(B_REPLY);
			reply.AddInt32("status", status);
			message->SendReply(&reply);
			break;
		}

		case kMsgJoinNetwork:
		{
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			// SPDX-License-Identifier: MIT
			const char* joinDevice = NULL;
			const char* joinName = NULL;
			message->FindString("device", &joinDevice);
			message->FindString("name", &joinName);
			// SPDX-SnippetEnd
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// A join by hand ends the hold of a disconnect by hand.
			if (joinDevice != NULL
				&& strcmp(joinDevice, fUserLeaveDevice) == 0) {
				fUserLeaveDevice[0] = '\0';
			}
			// SPDX-SnippetEnd
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			// SPDX-License-Identifier: MIT
			if (joinDevice != NULL && joinName != NULL && joinName[0] != '\0') {
				strlcpy(fUserJoinDevice, joinDevice, sizeof(fUserJoinDevice));
				strlcpy(fUserJoinName, joinName, sizeof(fUserJoinName));
				fUserJoinTime = system_time();
				syslog(LOG_INFO, "net_server: user join of \"%s\" on %s"
					" holds auto join\n", fUserJoinName, fUserJoinDevice);
			}
			// SPDX-SnippetEnd
			status_t status = _JoinNetwork(*message);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			// SPDX-License-Identifier: MIT
			if (status != B_OK)
				fUserJoinTime = 0;
			// SPDX-SnippetEnd

			BMessage reply(B_REPLY);
			reply.AddInt32("status", status);
			message->SendReply(&reply);
			break;
		}

		case kMsgLeaveNetwork:
		{
			status_t status = _LeaveNetwork(*message);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			const char* leaveDevice = NULL;
			if (status == B_OK
				&& message->FindString("device", &leaveDevice) == B_OK) {
				strlcpy(fUserLeaveDevice, leaveDevice,
					sizeof(fUserLeaveDevice));
				syslog(LOG_INFO, "net_server: left the network on %s, auto"
					" join waits for the next join\n", fUserLeaveDevice);
			}
			// SPDX-SnippetEnd

			BMessage reply(B_REPLY);
			reply.AddInt32("status", status);
			message->SendReply(&reply);
			break;
		}

		case kMsgAutoJoinNetwork:
		{
			_AutoJoinNetwork(*message);
			break;
		}

		case kMsgCountPersistentNetworks:
		{
			BMessage reply(B_REPLY);
			reply.AddInt32("count", fSettings.CountNetworks());
			message->SendReply(&reply);
			break;
		}

		case kMsgGetPersistentNetwork:
		{
			uint32 index = 0;
			status_t result = message->FindInt32("index", (int32*)&index);

			BMessage reply(B_REPLY);
			if (result == B_OK) {
				BMessage network;
				result = fSettings.GetNextNetwork(index, network);
				if (result == B_OK)
					result = reply.AddMessage("network", &network);
			}

			reply.AddInt32("status", result);
			message->SendReply(&reply);
			break;
		}

		case kMsgAddPersistentNetwork:
		{
			BMessage network = *message;
			status_t result = fSettings.AddNetwork(network);

			BMessage reply(B_REPLY);
			reply.AddInt32("status", result);
			message->SendReply(&reply);
			break;
		}

		case kMsgRemovePersistentNetwork:
		{
			const char* networkName = NULL;
			status_t result = message->FindString("name", &networkName);
			if (result == B_OK)
				result = fSettings.RemoveNetwork(networkName);

			BMessage reply(B_REPLY);
			reply.AddInt32("status", result);
			message->SendReply(&reply);
			break;
		}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		case kMsgStartWatchingServices:
		case kMsgStopWatchingServices:
// SPDX-SnippetEnd
		case kMsgIsServiceRunning:
		{
			// Forward the message to the handler that can answer it
			BHandler* handler = fServices.Target(NULL);
			if (handler != NULL)
				handler->MessageReceived(message);
			break;
		}

		default:
			BApplication::MessageReceived(message);
			return;
	}
}


/*!	Checks if provided address family is valid.
	Families include AF_INET, AF_INET6, AF_APPLETALK, etc
*/
bool
NetServer::_IsValidFamily(uint32 family)
{
	// Mostly verifies add-on is present
	int socket = ::socket(family, SOCK_DGRAM, 0);
	if (socket < 0)
		return false;

	close(socket);
	return true;
}


/*!	Checks if an interface is valid, that is, if it has an address in any
	family, and, in case of ethernet, a hardware MAC address.
*/
bool
NetServer::_IsValidInterface(BNetworkInterface& interface)
{
	// check if it has an address

	if (interface.CountAddresses() == 0)
		return false;

	// check if it has a hardware address, too, in case of ethernet

	BNetworkAddress link;
	if (interface.GetHardwareAddress(link) != B_OK)
		return false;

	if (link.LinkLevelType() == IFT_ETHER && link.LinkLevelAddressLength() != 6)
		return false;

	return true;
}


void
NetServer::_RemoveInvalidInterfaces()
{
	BNetworkRoster& roster = BNetworkRoster::Default();
	BNetworkInterface interface;
	uint32 cookie = 0;

	while (roster.GetNextInterface(&cookie, interface) == B_OK) {
		if (!_IsValidInterface(interface)) {
			// remove invalid interface
			_RemoveInterface(interface.Name());
		}
	}
}


bool
NetServer::_TestForInterface(const char* name)
{

	BNetworkRoster& roster = BNetworkRoster::Default();
	int32 nameLength = strlen(name);
	BNetworkInterface interface;
	uint32 cookie = 0;

	while (roster.GetNextInterface(&cookie, interface) == B_OK) {
		if (!strncmp(interface.Name(), name, nameLength))
			return true;
	}

	return false;
}


status_t
NetServer::_RemoveInterface(const char* name)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
// SPDX-License-Identifier: MIT
	// Stop DHCP/SLAAC/DHCPv6 while the interface entry still exists. Their
	// destructors withdraw the addresses and routes they own; a removed USB
	// or CardBus device must not leave those clients running.
	_QuitLooperForDevice(name);
// SPDX-SnippetEnd

	BNetworkRoster& roster = BNetworkRoster::Default();
	status_t status = roster.RemoveInterface(name);
	if (status != B_OK) {
		fprintf(stderr, "%s: Could not delete interface %s: %s\n",
			Name(), name, strerror(status));
		return status;
	}

	return B_OK;
}


status_t
NetServer::_DisableInterface(const char* name)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
// SPDX-License-Identifier: MIT
	// A user-disabled interface is not merely down: automatic configuration
	// has to stop as well. Do this before IFF_UP is cleared so a DHCP
	// release can still use the interface.
	_QuitLooperForDevice(name);
// SPDX-SnippetEnd

	BNetworkInterface interface(name);
	int32 flags = interface.Flags();

	// Set interface down
	flags &= ~(IFF_UP | IFF_AUTO_CONFIGURED | IFF_CONFIGURING);

	status_t status = interface.SetFlags(flags);
	if (status != B_OK) {
		fprintf(stderr, "%s: Setting flags failed: %s\n", Name(),
			strerror(status));
		return status;
	}

	fprintf(stderr, "%s: set %s interface down...\n", Name(), name);
	return B_OK;
}


status_t
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
NetServer::_ConfigureInterface(BMessage& message, bool request)
// SPDX-SnippetEnd
{
	const char* name;
	if (message.FindString("device", &name) != B_OK)
		return B_BAD_VALUE;

	bool startAutoConfig = false;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	bool autoIPv4 = false;
	bool autoIPv6 = false;
	bool sawIPv6 = false;
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	bool sawIPv4 = false;
// SPDX-SnippetEnd

	int32 flags;
	if (message.FindInt32("flags", &flags) != B_OK)
		flags = IFF_UP;

	bool autoConfigured = false;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// A request that names only one family (BNetworkInterface::
	// AutoConfigure(), `ifconfig <card> auto-config`) changes only that
	// family: the card's auto configuration keeps running for the other one,
	// and IPv4 never starts SLAAC or DHCPv6 on a card whose IPv6 is manual or
	// off. The settings file, the boot and a client's own result (marked
	// auto_configured) go on as before.
	int onlyFamily = AF_UNSPEC;
	AutoconfigLooper* keptLooper = NULL;
	if (message.FindBool("auto_configured", &autoConfigured) == B_OK
			&& autoConfigured) {
		flags |= IFF_AUTO_CONFIGURED;
	} else {
		if (request) {
			bool namesIPv4 = false;
			bool namesIPv6 = false;
			BMessage scan;
			for (int32 index = 0; message.FindMessage("address", index,
					&scan) == B_OK; index++) {
				if (BNetworkInterfaceAddressSettings(scan).Family()
						== AF_INET6)
					namesIPv6 = true;
				else
					namesIPv4 = true;
			}
			if (namesIPv4 != namesIPv6)
				onlyFamily = namesIPv6 ? AF_INET6 : AF_INET;
		}
		if (onlyFamily != AF_UNSPEC)
			keptLooper = _LooperForDevice(name);
		if (keptLooper == NULL)
			_QuitLooperForDevice(name);
	}
// SPDX-SnippetEnd

	int32 mtu;
	if (message.FindInt32("mtu", &mtu) != B_OK)
		mtu = -1;

	int32 metric;
	if (message.FindInt32("metric", &metric) != B_OK)
		metric = -1;

	BNetworkInterface interface(name);
	if (!interface.Exists()) {
		// the interface does not exist yet, we have to add it first
		BNetworkRoster& roster = BNetworkRoster::Default();

		status_t status = roster.AddInterface(interface);
		if (status != B_OK) {
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// not to stderr, which nobody sees
			syslog(LOG_ERR, "net_server: could not add %s: %s\n",
				interface.Name(), strerror(status));
			// SPDX-SnippetEnd
			return status;
		}
	}

	BMessage addressMessage;
	for (int32 index = 0; message.FindMessage("address", index,
			&addressMessage) == B_OK; index++) {
		BNetworkInterfaceAddressSettings addressSettings(addressMessage);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		if (addressSettings.Family() == AF_INET6)
			sawIPv6 = true;
		else
			sawIPv4 = true;
		if (addressSettings.IsAutoConfigure()) {
// SPDX-SnippetEnd
			startAutoConfig = true;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			if (addressSettings.Family() == AF_INET6)
				autoIPv6 = true;
			else
				autoIPv4 = true;
		}
// SPDX-SnippetEnd

		// set address/mask/broadcast/peer

		if (!addressSettings.Address().IsEmpty()
			|| !addressSettings.Mask().IsEmpty()
			|| !addressSettings.Broadcast().IsEmpty()
			|| !addressSettings.Peer().IsEmpty()
			|| !addressSettings.IsAutoConfigure()) {
			BNetworkInterfaceAddress interfaceAddress;
			interfaceAddress.SetAddress(addressSettings.Address());
			interfaceAddress.SetMask(addressSettings.Mask());
			if (!addressSettings.Broadcast().IsEmpty())
				interfaceAddress.SetBroadcast(addressSettings.Broadcast());
			else if (!addressSettings.Peer().IsEmpty())
				interfaceAddress.SetDestination(addressSettings.Peer());

			status_t status = interface.SetAddress(interfaceAddress);
			if (status != B_OK) {
				fprintf(stderr, "%s: Setting address failed: %s\n", Name(),
					strerror(status));
				return status;
			}
		}

		// set gateway

		if (!addressSettings.Gateway().IsEmpty()) {
			// add gateway route, if we're asked for it
			interface.RemoveDefaultRoute(addressSettings.Family());
				// Try to remove a previous default route, doesn't matter
				// if it fails.

			status_t status = interface.AddDefaultRoute(
				addressSettings.Gateway());
			if (status != B_OK) {
				fprintf(stderr, "%s: Could not add route for %s: %s\n",
					Name(), name, strerror(errno));
			}
		}

		// set flags

		if (flags != 0) {
			int32 newFlags = interface.Flags();
			newFlags = (newFlags & ~IFF_CONFIGURING) | flags;
			if (!autoConfigured)
				newFlags &= ~IFF_AUTO_CONFIGURED;

			status_t status = interface.SetFlags(newFlags);
			if (status != B_OK) {
				fprintf(stderr, "%s: Setting flags failed: %s\n", Name(),
					strerror(status));
			}
		}

		// set options

		if (mtu != -1) {
			status_t status = interface.SetMTU(mtu);
			if (status != B_OK) {
				fprintf(stderr, "%s: Setting MTU failed: %s\n", Name(),
					strerror(status));
			}
		}

		if (metric != -1) {
			status_t status = interface.SetMetric(metric);
			if (status != B_OK) {
				fprintf(stderr, "%s: Setting metric failed: %s\n", Name(),
					strerror(status));
			}
		}
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (keptLooper != NULL) {
		// Only the named family restarts or stops.
		bool on = onlyFamily == AF_INET6 ? autoIPv6 : autoIPv4;
		if (keptLooper->Lock()) {
			keptLooper->SetAutoConfigure(onlyFamily, on);
			keptLooper->Unlock();
		}
		if (onlyFamily == AF_INET6 && !on)
			_ConfigureIPv6LinkLocal(name);
		return B_OK;
	}
	if (onlyFamily == AF_INET)
		autoIPv6 = _StoredAutoConfigure(name, AF_INET6);
	else if (onlyFamily == AF_INET6)
		autoIPv4 = _StoredAutoConfigure(name, AF_INET);
	else if (!sawIPv6)
		autoIPv6 = true;
	// The same for IPv4 on a network card: when only IPv6 was ever changed,
	// the settings file has no IPv4 entry, and IPv4 stayed off after the next
	// start (Haiku ticket 17888).
	if (!sawIPv4 && onlyFamily == AF_UNSPEC && !autoConfigured
		&& strncmp(name, "/dev/net/", 9) == 0) {
		autoIPv4 = true;
		interface.SetFlags((interface.Flags() & ~IFF_AUTO_CONFIGURED)
			| IFF_UP);
	}
	if (autoIPv4)
		startAutoConfig = true;
	// For automatic IPv6, SLAACClient adds the link-local address as tentative,
	// runs RFC 4862 DAD, and promotes it only if unique. Static/disabled IPv6
	// keeps immediate link-local assignment.
	if (!autoIPv6)
		_ConfigureIPv6LinkLocal(name);
	if (startAutoConfig || autoIPv6) {
// SPDX-SnippetEnd
		// start auto configuration
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		if (_LooperForDevice(name) == NULL) {
			AutoconfigLooper* looper = new AutoconfigLooper(this, name,
				autoIPv4, autoIPv6);
			looper->Run();
			fDeviceMap[name] = looper;
		}
// SPDX-SnippetEnd
	}

	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// The family's mode in the settings file, for a request that does not name
// it while the card has no auto configuration running (it was off or just
// added). No entry means automatic, as a card without settings gets
// (_ConfigureDevice()).
bool
NetServer::_StoredAutoConfigure(const char* name, int family)
{
	BMessage stored;
	if (fSettings.GetInterface(name, stored) != B_OK)
		return true;

	BNetworkInterfaceSettings settings(stored);
	int32 index = settings.FindFirstAddress(family);
	if (index < 0)
		return true;
	return settings.AddressAt(index).IsAutoConfigure();
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
static bool
r5_copy_nameserver(const char* nameserver, const char* device, char* out,
	size_t outSize)
{
	if (nameserver == NULL || nameserver[0] == '\0' || outSize == 0)
		return false;

	// A link-local RDNSS without a zone id is not usable. The resolver has
	// no interface for a bare fe80:: address, so attach %<device> when we
	// know the device and drop the address when we do not.
	if (strncasecmp(nameserver, "fe80:", 5) == 0
		&& strchr(nameserver, '%') == NULL) {
		if (device == NULL || device[0] == '\0')
			return false;
		snprintf(out, outSize, "%s%%%s", nameserver, device);
		return out[0] != '\0';
	}

	strlcpy(out, nameserver, outSize);
	return true;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Whether \a update takes back \a server, as it is written in the block of
	\a device in resolv.conf.
*/
static bool
is_withdrawn(const BMessage& update, const char* device, const char* server)
{
	const char* withdrawn;
	for (int32 i = 0; update.FindString("withdrawn nameserver", i, &withdrawn)
			== B_OK; i++) {
		char text[96];
		if (r5_copy_nameserver(withdrawn, device, text, sizeof(text))
			&& strcmp(text, server) == 0)
			return true;
	}
	return false;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Whether the network a block of resolv.conf came from leads outside. The
	servers of one that does come first: those of a network without a way out
	(a second card to another computer) often answer nothing, and every
	lookup waited for them (Haiku ticket 19277).
*/
static bool
has_default_route(const char* tag)
{
	int family = AF_INET6;
	if (strncmp(tag, "ipv4", 4) == 0) {
		family = AF_INET;
		tag += 4;
		if (*tag == ':')
			tag++;
	}
	BNetworkAddress gateway;
	return tag[0] != '\0'
		&& BNetworkInterface(tag).GetDefaultGateway(family, gateway) == B_OK;
}
// SPDX-SnippetEnd


status_t
NetServer::_ConfigureResolver(BMessage& resolverConfiguration)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// Union IPv4 DHCP and IPv6 RDNSS nameservers. A rewrite that only
	// listed RDNSS wiped the IPv4 servers and broke dual-stack DNS.
// SPDX-SnippetEnd

	BPath path;
	if (find_directory(B_SYSTEM_SETTINGS_DIRECTORY, &path) != B_OK
		|| path.Append("network/resolv.conf") != B_OK)
		return B_ERROR;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// Every source owns one block, opened by "# interface <tag>": IPv4 DHCP
	// is the tag "ipv4:<device>" ("ipv4" when it names no device), SLAAC and
	// DHCPv6 use their device. An update replaces only its own block,
	// servers and domain, and keeps every other block as it was. Untagged
	// lines from an older file belong to "ipv4".
	static const char* kIPv4Tag = "ipv4";
	struct ServerEntry {
		char server[96];
		char tag[64];
	};
	struct DomainEntry {
		char domain[128];
		char tag[64];
	};
	ServerEntry kept[8];
	ServerEntry fresh[8];
	DomainEntry keptDomains[4];
	int32 nKept = 0;
	int32 nFresh = 0;
	int32 nKeptDomains = 0;
	bool staticOnly = false;
	char deviceName[64];
	strlcpy(deviceName, kIPv4Tag, sizeof(deviceName));
	const char* device = NULL;
	if (resolverConfiguration.FindString("device", &device) == B_OK
		&& device != NULL && device[0] != '\0')
		strlcpy(deviceName, device, sizeof(deviceName));
	// Haiku's IPv4 DHCP client names its device too (DHCPClient.cpp, "device"
	// in the resolver message), so the device does not tell the sources
	// apart: SLAAC or DHCPv6 on the same interface then replaced the IPv4
	// block, and resolv.conf kept only an IPv6 server (QEMU, 27 Nov 2026:
	// "nameserver fec0::3" alone, no page loaded). An update without an IPv6
	// server is the IPv4 block.
	bool anyIPv6 = false;
	const char* server = NULL;
	for (int32 i = 0; resolverConfiguration.FindString("nameserver", i,
			&server) == B_OK; i++) {
		if (server != NULL && strchr(server, ':') != NULL)
			anyIPv6 = true;
	}
	// Each IPv4 network keeps its own block: with one tag for all of them,
	// two networks (cable and Wi-Fi) replaced each other's servers.
	// A router took DNS servers back, or their time is over (SLAACClient):
	// only those lines go, the rest of the block stays.
	bool withdrawal = resolverConfiguration.HasString("withdrawn nameserver");
	bool ipv4Update = !anyIPv6 && !withdrawal;
	char ipv4Device[64];
	ipv4Device[0] = '\0';
	if (ipv4Update) {
		if (strcmp(deviceName, kIPv4Tag) != 0)
			strlcpy(ipv4Device, deviceName, sizeof(ipv4Device));
		if (ipv4Device[0] != '\0') {
			snprintf(deviceName, sizeof(deviceName), "%s:%s", kIPv4Tag,
				ipv4Device);
		} else
			strlcpy(deviceName, kIPv4Tag, sizeof(deviceName));
	}

	FILE* existing = fopen(path.Path(), "r");
	if (existing != NULL) {
		char line[192];
		char currentTag[64];
		strlcpy(currentTag, kIPv4Tag, sizeof(currentTag));
		while (fgets(line, sizeof(line), existing) != NULL) {
			if (strncmp(line, "# Static DNS Only", 17) == 0) {
				staticOnly = true;
				break;
			}
			size_t lineLength = strlen(line);
			while (lineLength > 0 && (line[lineLength - 1] == '\n'
					|| line[lineLength - 1] == '\r'
					|| line[lineLength - 1] == ' '))
				line[--lineLength] = '\0';
			if (strncmp(line, "# interface ", 12) == 0) {
				strlcpy(currentTag, line + 12, sizeof(currentTag));
				if (currentTag[0] == '\0')
					strlcpy(currentTag, kIPv4Tag, sizeof(currentTag));
				continue;
			}
			bool ours = strcmp(currentTag, deviceName) == 0;
			// Blocks an older NetServer wrote for this IPv4 update: the
			// shared "ipv4" block, and IPv4 servers under the bare device.
			if (!ours && ipv4Update) {
				ours = strcmp(currentTag, kIPv4Tag) == 0
					|| (ipv4Device[0] != '\0'
						&& strcmp(currentTag, ipv4Device) == 0
						&& strncmp(line, "nameserver ", 11) == 0
						&& strchr(line + 11, ':') == NULL);
			}
			if (withdrawal && ours) {
				ours = strncmp(line, "nameserver ", 11) == 0
					&& is_withdrawn(resolverConfiguration, deviceName,
						line + 11);
			}
			if (strncmp(line, "domain ", 7) == 0) {
				if (!ours && line[7] != '\0' && nKeptDomains < 4) {
					strlcpy(keptDomains[nKeptDomains].domain, line + 7,
						sizeof(keptDomains[nKeptDomains].domain));
					strlcpy(keptDomains[nKeptDomains].tag, currentTag,
						sizeof(keptDomains[nKeptDomains].tag));
					nKeptDomains++;
				}
				continue;
			}
			if (strncmp(line, "nameserver ", 11) != 0)
				continue;
			const char* start = line + 11;
			if (start[0] == '\0' || ours || nKept >= 8)
				continue;
			strlcpy(kept[nKept].server, start, sizeof(kept[nKept].server));
			strlcpy(kept[nKept].tag, currentTag, sizeof(kept[nKept].tag));
			nKept++;
		}
		fclose(existing);
	}
	if (staticOnly)
		return B_OK;

	const char* nameserver;
	for (int32 i = 0; resolverConfiguration.FindString("nameserver", i,
			&nameserver) == B_OK; i++) {
		if (nFresh >= 8)
			break;
		if (!r5_copy_nameserver(nameserver, ipv4Update ? NULL : deviceName,
				fresh[nFresh].server, sizeof(fresh[nFresh].server)))
			continue;
		bool have = false;
		for (int32 j = 0; j < nFresh; j++) {
			if (strcmp(fresh[j].server, fresh[nFresh].server) == 0)
				have = true;
		}
		if (have)
			continue;
		strlcpy(fresh[nFresh].tag, deviceName, sizeof(fresh[nFresh].tag));
		nFresh++;
	}

	// Written to a temporary file and renamed, so a reader never sees half
	// a resolv.conf.
	char temporary[B_PATH_NAME_LENGTH + 8];
	snprintf(temporary, sizeof(temporary), "%s.new", path.Path());
	FILE* file = fopen(temporary, "w");
	if (file == NULL) {
		fprintf(stderr, "Could not open resolv.conf: %s\n", strerror(errno));
		return errno;
	}

	// The new servers first, then the kept blocks in file order; of both,
	// those of a network with a default route before the others. Every block
	// starts with its tag line, so the next parse puts each line back in
	// its own block.
	fprintf(file, "# Added automatically by DHCP\n");
	int32 written = 0;
	const char* openTag = NULL;
	const ServerEntry* entries[16];
	bool leadsOutside[16];
	int32 nEntries = 0;
	for (int32 i = 0; i < nFresh; i++)
		entries[nEntries++] = &fresh[i];
	for (int32 i = 0; i < nKept; i++) {
		bool have = false;
		for (int32 j = 0; j < nFresh; j++) {
			if (strcmp(fresh[j].server, kept[i].server) == 0)
				have = true;
		}
		if (!have)
			entries[nEntries++] = &kept[i];
	}
	for (int32 i = 0; i < nEntries; i++)
		leadsOutside[i] = has_default_route(entries[i]->tag);
	for (int32 pass = 0; pass < 2; pass++) {
		for (int32 i = 0; i < nEntries && written < 8; i++) {
			if (leadsOutside[i] != (pass == 0))
				continue;
			if (openTag == NULL || strcmp(openTag, entries[i]->tag) != 0) {
				fprintf(file, "# interface %s\n", entries[i]->tag);
				openTag = entries[i]->tag;
			}
			fprintf(file, "nameserver %s\n", entries[i]->server);
			written++;
		}
	}

	// One domain line: this update's own, otherwise a kept one, the IPv4
	// block's first. The domain is written under its own tag so the next
	// update keeps it with its block.
	const char* domain = NULL;
	if (resolverConfiguration.FindString("domain", &domain) == B_OK
		&& domain != NULL && domain[0] != '\0') {
		fprintf(file, "# interface %s\n", deviceName);
		fprintf(file, "domain %s\n", domain);
	} else {
		int32 pick = -1;
		for (int32 i = 0; i < nKeptDomains; i++) {
			if (pick < 0 || strncmp(keptDomains[i].tag, kIPv4Tag, 4) == 0)
				pick = i;
		}
		if (pick >= 0) {
			fprintf(file, "# interface %s\n", keptDomains[pick].tag);
			fprintf(file, "domain %s\n", keptDomains[pick].domain);
		}
	}

	fprintf(file, "# End of automatic DHCP additions\n");

	if (fclose(file) != 0 || rename(temporary, path.Path()) != 0) {
		status_t error = errno;
		unlink(temporary);
		fprintf(stderr, "Could not write resolv.conf: %s\n", strerror(error));
		return error;
	}
// SPDX-SnippetEnd

	return B_OK;
}


bool
NetServer::_QuitLooperForDevice(const char* device)
{
	LooperMap::iterator iterator = fDeviceMap.find(device);
	if (iterator == fDeviceMap.end())
		return false;

	// there is a looper for this device - quit it
	if (iterator->second->Lock())
		iterator->second->Quit();

	fDeviceMap.erase(iterator);
	return true;
}


AutoconfigLooper*
NetServer::_LooperForDevice(const char* device)
{
	LooperMap::const_iterator iterator = fDeviceMap.find(device);
	if (iterator == fDeviceMap.end())
		return NULL;

	return iterator->second;
}


status_t
NetServer::_ConfigureDevice(const char* device)
{
	// bring interface up, but don't configure it just yet
	BMessage interface;
	interface.AddString("device", device);
	BMessage address;
	address.AddString("family", "inet");
	address.AddBool("auto_config", true);
	interface.AddMessage("address", &address);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	BMessage address6;
	address6.AddString("family", "inet6");
	address6.AddBool("auto_config", true);
	interface.AddMessage("address", &address6);
// SPDX-SnippetEnd

	return _ConfigureInterface(interface);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Alan Shearer
// SPDX-License-Identifier: MIT
/*!	Configures an interface as it is saved in the settings. If it is disabled
	there, it is only added, and left down, so that it can still be seen and
	enabled.
*/
status_t
NetServer::_ConfigureSavedInterface(BMessage& interface)
{
	if (!interface.GetBool("disabled", false))
		return _ConfigureInterface(interface);

	const char* device;
	if (interface.FindString("device", &device) != B_OK)
		return B_BAD_VALUE;

	BNetworkInterface networkInterface(device);
	if (!networkInterface.Exists() && !strncmp(device, "/dev/net/", 9)) {
		status_t status
			= BNetworkRoster::Default().AddInterface(networkInterface);
		if (status != B_OK)
			return status;
	}

	return _DisableInterface(device);
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Alan Shearer
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Configures the device \a path as \a settings say, or with the defaults
	when there is nothing for it.
*/
status_t
NetServer::_ConfigureDevice(const char* path, const BNetworkSettings& settings)
{
	BMessage interface;
	if (settings.GetInterface(path, interface) == B_OK) {
		bool disabled = interface.GetBool("disabled", false);
		if (disabled || (interface.HasMessage("address")
				&& fLentInterface != path)) {
			status_t status = _ConfigureSavedInterface(interface);
			if (disabled || status == B_OK)
				return status;
		}
	} else if (fBorrower == path
		&& settings.GetInterface(fLentInterface, interface) == B_OK
		&& interface.SetString("device", path) == B_OK
		&& _ConfigureInterface(interface) == B_OK) {
		// it was only off, and still has the settings of the missing device
		return B_OK;
	}

	// There are no saved addresses, they could not be set, or they may be
	// in use by the device that got them at boot
	return _ConfigureDevice(path);
}


/*!	The switch of a network card in Settings. Turning a card off lasts until
	net_server starts again; turning it on also ends "disabled" in the file.
*/
status_t
NetServer::_SetInterfaceUp(const char* name, bool up)
{
	BNetworkInterface interface(name);
	if (!interface.Exists())
		return B_ENTRY_NOT_FOUND;
	if (!up)
		return _DisableInterface(name);

	// Read the file again: fSettings may not have heard of the last change.
	BNetworkSettings settings;
	BMessage saved;
	if (settings.GetInterface(name, saved) == B_OK
		&& saved.GetBool("disabled", false)) {
		saved.RemoveName("disabled");
		status_t status = settings.AddInterface(saved);
		if (status != B_OK)
			return status;
	} else if ((interface.Flags() & IFF_UP) != 0)
		return B_OK;

	return _ConfigureDevice(name, settings);
}


/*!	\a borrower no longer uses the settings of the device that was missing at
	boot: that one gets them when it is plugged in.
*/
void
NetServer::_EndLending(const char* borrower)
{
	if (fBorrower != borrower)
		return;
	fBorrower = "";
	fLentInterface = "";
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*! \brief Traverses the device tree starting from \a startPath, and configures
		everything that has not yet been configured via settings before.

	\param suggestedInterface Contains the configuration of an interface that
		does not have any hardware left. It is used to configure the first
		unconfigured device. This allows to move a Haiku configuration around
		without losing the network configuration.

	\return true, if a device has been configured with \a suggestedInterface.
*/
bool
NetServer::_ConfigureDevices(const char* startPath,
	BStringList& devicesAlreadyConfigured, BMessage* suggestedInterface)
{
	bool suggestionUsed = false;
	BDirectory directory(startPath);
	BEntry entry;
	while (directory.GetNextEntry(&entry) == B_OK) {
		char name[B_FILE_NAME_LENGTH];
		struct stat stat;
		BPath path;
		if (entry.GetName(name) != B_OK
			|| entry.GetPath(&path) != B_OK
			|| entry.GetStat(&stat) != B_OK
			|| devicesAlreadyConfigured.HasString(path.Path()))
			continue;

		if (S_ISBLK(stat.st_mode) || S_ISCHR(stat.st_mode)) {
			if (suggestedInterface != NULL
				&& suggestedInterface->SetString("device", path.Path()) == B_OK
				&& _ConfigureInterface(*suggestedInterface) == B_OK) {
				suggestionUsed = true;
				suggestedInterface = NULL;
			} else
				_ConfigureDevice(path.Path());
		} else if (entry.IsDirectory()) {
			// Every driver has a directory of its own. Only one device may
			// get the settings, or two would have the same address.
			if (_ConfigureDevices(path.Path(), devicesAlreadyConfigured,
					suggestedInterface)) {
				suggestionUsed = true;
				suggestedInterface = NULL;
			}
		}
	}

	return suggestionUsed;
}
// SPDX-SnippetEnd


void
NetServer::_ConfigureInterfacesFromSettings(BStringList& devicesSet,
	BMessage* _missingDevice)
{
	BMessage interface;
	uint32 cookie = 0;
	bool missing = false;
	while (fSettings.GetNextInterface(cookie, interface) == B_OK) {
		const char *device;
		if (interface.FindString("device", &device) != B_OK)
			continue;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Alan Shearer
// SPDX-License-Identifier: MIT
		if (interface.GetBool("disabled", false)) {
			// Disabled by user request. It still counts as configured, as it
			// would be brought up with the defaults otherwise.
			_ConfigureSavedInterface(interface);
			devicesSet.Add(device);
			continue;
		}
// SPDX-SnippetEnd

		if (!strncmp(device, "/dev/net/", 9)) {
			// it's a kernel device, check if it's present
			BEntry entry(device);
			if (!entry.Exists()) {
				if (!missing && _missingDevice != NULL) {
					*_missingDevice = interface;
					missing = true;
				}
				continue;
			}
		}

		if (_ConfigureInterface(interface) == B_OK)
			devicesSet.Add(device);
	}
}


void
NetServer::_BringUpInterfaces()
{
	// we need a socket to talk to the networking stack
	if (!_IsValidFamily(AF_LINK)) {
		fprintf(stderr, "%s: The networking stack doesn't seem to be "
			"available.\n", Name());
		Quit();
		return;
	}

	_RemoveInvalidInterfaces();

	// First, we look into the settings, and try to bring everything up from
	// there

	BStringList devicesAlreadyConfigured;
	BMessage missingDevice;
	_ConfigureInterfacesFromSettings(devicesAlreadyConfigured, &missingDevice);

	// Check configuration

	if (!_TestForInterface("loop")) {
		// there is no loopback interface, create one
		BMessage interface;
		interface.AddString("device", "loop");
		BMessage v4address;
		v4address.AddString("family", "inet");
		v4address.AddString("address", "127.0.0.1");
		interface.AddMessage("address", &v4address);

		// Check for IPv6 support and add ::1
		if (_IsValidFamily(AF_INET6)) {
			BMessage v6address;
			v6address.AddString("family", "inet6");
			v6address.AddString("address", "::1");
			interface.AddMessage("address", &v6address);
		}
		_ConfigureInterface(interface);
	}

	// TODO: also check if the networking driver is correctly initialized!
	//	(and check for other devices to take over its configuration)

	// There is no driver configured - see if there is one and try to use it
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Alan Shearer
// SPDX-License-Identifier: MIT
	BString missingName = missingDevice.GetString("device", "");
	if (_ConfigureDevices("/dev/net", devicesAlreadyConfigured,
			missingDevice.HasString("device") ? &missingDevice : NULL)) {
		// another device than the missing one got its settings
		fLentInterface = missingName;
		fBorrower = missingDevice.GetString("device", "");
	}
// SPDX-SnippetEnd
}


/*!	Configure the link local address based on the network card's MAC address
	if this isn't a loopback device.
*/
void
NetServer::_ConfigureIPv6LinkLocal(const char* name)
{
	// Check for IPv6 support
	if (!_IsValidFamily(AF_INET6))
		return;

	BNetworkInterface interface(name);

	// Lets make sure this is *not* the loopback interface
	if ((interface.Flags() & IFF_LOOPBACK) != 0)
		return;

	BNetworkAddress link;
	status_t result = interface.GetHardwareAddress(link);

	if (result != B_OK || link.LinkLevelAddressLength() != 6)
		return;

	const uint8* mac = link.LinkLevelAddress();

	// Check for a few failure situations
	static const uint8 zeroMac[6] = {0, 0, 0, 0, 0, 0};
	static const uint8 fullMac[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
	if (memcmp(mac, zeroMac, 6) == 0
		|| memcmp(mac, fullMac, 6) == 0) {
		// Mac address is all 0 or all FF's
		syslog(LOG_DEBUG, "%s: MacAddress for interface '%s' is invalid.",
			__func__, name);
		return;
	}

	// Generate a Link Local Scope address
	// (IPv6 address based on Mac address)
	in6_addr addressRaw;
	memset(addressRaw.s6_addr, 0, sizeof(addressRaw.s6_addr));
	addressRaw.s6_addr[0] = 0xfe;
	addressRaw.s6_addr[1] = 0x80;
	addressRaw.s6_addr[8] = mac[0] ^ 0x02;
	addressRaw.s6_addr[9] = mac[1];
	addressRaw.s6_addr[10] = mac[2];
	addressRaw.s6_addr[11] = 0xff;
	addressRaw.s6_addr[12] = 0xfe;
	addressRaw.s6_addr[13] = mac[3];
	addressRaw.s6_addr[14] = mac[4];
	addressRaw.s6_addr[15] = mac[5];

	BNetworkAddress localLinkAddress(addressRaw, 0);
	BNetworkAddress localLinkMask(
		AF_INET6,
		"ffff:ffff:ffff:ffff::", // 64
		(uint16)0,
		B_UNCONFIGURED_ADDRESS_FAMILIES);
	BNetworkAddress localLinkBroadcast(
		AF_INET6,
		"fe80::ffff:ffff:ffff:ffff",
		(uint16)0,
		B_UNCONFIGURED_ADDRESS_FAMILIES);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (r5_ipv6_has_address(name, addressRaw)) {
// SPDX-SnippetEnd
		// uhoh... already has a local link address

		/*	TODO: Check for any local link scope addresses assigned to card
			There isn't any flag at the moment though for address scope
		*/
		syslog(LOG_DEBUG, "%s: Local Link address already assigned to %s\n",
			__func__, name);
		return;
	}

	BNetworkInterfaceAddress interfaceAddress;
	interfaceAddress.SetAddress(localLinkAddress);
	interfaceAddress.SetMask(localLinkMask);
	interfaceAddress.SetBroadcast(localLinkMask);

	/*	TODO: Duplicate Address Detection.  (DAD)
		Need to blast an icmp packet over the IPv6 network from :: to ensure
		there aren't duplicate MAC addresses on the network. (definitely an
		edge case, but a possible issue)
	*/

	interface.AddAddress(interfaceAddress);
}


void
NetServer::_StartServices()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	Services* services = new (std::nothrow) Services();
	if (services != NULL) {
		AddHandler(services);
		fServices = BMessenger(services);

		// Only now, with the handler in this looper: a service that is on and
		// gives up at once (sshd) could not be reported before. Called
		// directly, so the services are started when this returns.
		if (services->InitCheck() == B_OK) {
			BMessage update = fSettings.Services();
			update.what = kMsgUpdateServices;
			services->MessageReceived(&update);
		}
	}
// SPDX-SnippetEnd
}


status_t
NetServer::_HandleDeviceMonitor(BMessage* message)
{
	int32 opcode;
	const char* path;
	if (message->FindInt32("opcode", &opcode) != B_OK
		|| (opcode != B_ENTRY_CREATED && opcode != B_ENTRY_REMOVED)
		|| message->FindString("path", &path) != B_OK)
		return B_BAD_VALUE;

	if (strncmp(path, "/dev/net/", 9)) {
		// not a valid device entry, ignore
		return B_NAME_NOT_FOUND;
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Alan Shearer
// SPDX-License-Identifier: MIT
	if (opcode == B_ENTRY_CREATED)
		_ConfigureDevice(path, fSettings);
	else {
		_RemoveInterface(path);
		_EndLending(path);
	}
// SPDX-SnippetEnd

	return B_OK;
}


status_t
NetServer::_AutoJoinNetwork(const BMessage& message)
{
	const char* name = NULL;
	if (message.FindString("device", &name) != B_OK)
		return B_BAD_VALUE;

	BNetworkDevice device(name);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// A scan while SAE is held has no link, so this message arrives again
	// for the remembered network. That join sends DEAUTH_LEAVING.
	if (fUserJoinTime != 0
		&& system_time() - fUserJoinTime < 60000000
		&& strcmp(name, fUserJoinDevice) == 0) {
		syslog(LOG_INFO, "net_server: auto join skipped; user join of \"%s\""
			" still pending\n", fUserJoinName);
		return B_OK;
	}
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The person disconnected: a scan (the Deskbar menu, Settings) must not
	// join the same network again behind their back.
	if (strcmp(name, fUserLeaveDevice) == 0) {
		syslog(LOG_INFO, "net_server: auto join skipped on %s; the network"
			" was left by hand\n", name);
		return B_OK;
	}
	// SPDX-SnippetEnd

	// Choose among configured networks

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-SnippetCopyrightText: 2026 Alan Shearer
// SPDX-License-Identifier: MIT
	std::vector<BMessage> networks;
	_GetAutoJoinNetworks(name, networks);

	for (size_t i = 0; i < networks.size(); i++) {
		const BMessage& networkMessage = networks[i];
		status_t status = B_ERROR;
		wireless_network network;
		const char* networkName;
		BNetworkAddress link;

		const char* mac = NULL;
		if (networkMessage.FindString("mac", &mac) == B_OK) {
			link.SetTo(AF_LINK, mac);
			status = device.GetNetwork(link, network);
			if (status == B_OK
				&& networkMessage.FindString("name", &networkName) == B_OK
				&& strcmp(networkName, network.name) != 0) {
				// The access point belongs to another network now
				status = B_ENTRY_NOT_FOUND;
			}
		} else if (networkMessage.FindString("name", &networkName) == B_OK)
			status = device.GetNetwork(networkName, network);

		// There is no password for a listed network that is not saved. The
		// authentication mode does not tell, as a scan reports a WEP network
		// without one. OWE encrypts without a password.
		if (status == B_OK && networkMessage.HasBool("unsaved")
			&& (network.flags & B_NETWORK_IS_ENCRYPTED) != 0
			&& network.key_mode != B_KEY_MODE_OWE) {
			syslog(LOG_INFO, "net_server: auto join of \"%s\" skipped; it needs"
				" a password and is not saved\n", network.name);
			continue;
		}

		if (status == B_OK) {
			status = _JoinNetwork(message, mac != NULL ? &link : NULL,
				network.name);
			printf("auto join network \"%s\": %s\n", network.name,
				strerror(status));
			if (status == B_OK)
				return B_OK;
		}
	}
// SPDX-SnippetEnd

	return B_NO_INIT;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Alan Shearer
// SPDX-License-Identifier: MIT
/*!	Collects the networks \a device may join automatically, in the order they
	should be tried: first those listed in the settings of the interface, then
	all saved networks. _ConfigureInterface() cannot join the listed ones: when
	it runs, nothing has been scanned yet.
*/
void
NetServer::_GetAutoJoinNetworks(const char* device,
	std::vector<BMessage>& networks) const
{
	BMessage interface;
	if (fSettings.GetInterface(device, interface) == B_OK) {
		BMessage listed;
		for (int32 index = 0; interface.FindMessage("network", index, &listed)
				== B_OK; index++) {
			// The interface only lists the name and the MAC address, the
			// authentication mode and password are in the saved network.
			BMessage network;
			if (fSettings.GetNetwork(listed.GetString("name", ""), network)
					!= B_OK) {
				network = listed;
				network.AddBool("unsaved", true);
			} else if (listed.HasString("mac")) {
				network.RemoveName("mac");
				network.AddString("mac", listed.GetString("mac", ""));
			}
			networks.push_back(network);
		}
	}

	uint32 cookie = 0;
	BMessage network;
	while (fSettings.GetNextNetwork(cookie, network) == B_OK)
		networks.push_back(network);
}
// SPDX-SnippetEnd


status_t
NetServer::_JoinNetwork(const BMessage& message, const BNetworkAddress* address,
	const char* name)
{
	const char* deviceName;
	if (message.FindString("device", &deviceName) != B_OK)
		return B_BAD_VALUE;

	BNetworkAddress deviceAddress;
	message.FindFlat("address", &deviceAddress);
	if (address == NULL)
		address = &deviceAddress;

	if (name == NULL)
		message.FindString("name", &name);
	if (name == NULL) {
		// No name specified, we need a network address
		if (address->Family() != AF_LINK)
			return B_BAD_VALUE;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// Copy this SSID first into the scan results. Does not reset the link.
	if (name != NULL && name[0] != '\0') {
		status_t prefer = set_80211(deviceName,
			IEEE80211_IOC_HAIKU_PREFER_SSID, (void*)name, strlen(name));
		syslog(LOG_INFO, "net_server: scan keeps \"%s\" first: %s\n",
			name, strerror(prefer));
	}
	// SPDX-SnippetEnd

	// Search for a network configuration that may override the defaults

	bool found = false;
	uint32 cookie = 0;
	BMessage networkMessage;
	while (fSettings.GetNextNetwork(cookie, networkMessage) == B_OK) {
		const char* networkName;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Alan Shearer
// SPDX-License-Identifier: MIT
		// Also with an address: the settings do not keep the one of a saved
		// network, so its password was not found then.
		if (networkMessage.FindString("name", &networkName) == B_OK
			&& name != NULL && !strcmp(name, networkName)) {
			found = true;
			break;
		}
// SPDX-SnippetEnd

		const char* mac;
		if (networkMessage.FindString("mac", &mac) == B_OK
			&& address->Family() == AF_LINK) {
			BNetworkAddress link(AF_LINK, mac);
			if (link == *address) {
				found = true;
				break;
			}
		}
	}

	const char* password;
	if (message.FindString("password", &password) != B_OK && found)
		password = networkMessage.FindString("password");

	// Get network
	BNetworkDevice device(deviceName);
	wireless_network network;

	bool askForConfig = false;
	if ((address->Family() != AF_LINK
			|| device.GetNetwork(*address, network) != B_OK)
		&& device.GetNetwork(name, network) != B_OK) {
		// We did not find a network - just ignore that, and continue
		// with some defaults
		strlcpy(network.name, name != NULL ? name : "", sizeof(network.name));
		network.address = *address;
		network.authentication_mode = B_NETWORK_AUTHENTICATION_NONE;
		network.cipher = 0;
		network.group_cipher = 0;
		network.key_mode = 0;
		askForConfig = true;
	}

	BString string;
	if ((message.FindString("authentication", &string) == B_OK
			&& !string.IsEmpty())
		|| (found && networkMessage.FindString("authentication", &string)
				== B_OK && !string.IsEmpty())) {
		askForConfig = false;
		if (string.ICompare("wpa2") == 0) {
			network.authentication_mode = B_NETWORK_AUTHENTICATION_WPA2;
			network.key_mode = B_KEY_MODE_IEEE802_1X;
			network.cipher = network.group_cipher = B_NETWORK_CIPHER_CCMP;
		} else if (string.ICompare("wpa") == 0) {
			network.authentication_mode = B_NETWORK_AUTHENTICATION_WPA;
			network.key_mode = B_KEY_MODE_IEEE802_1X;
			network.cipher = network.group_cipher = B_NETWORK_CIPHER_TKIP;
		} else if (string.ICompare("wep") == 0) {
			network.authentication_mode = B_NETWORK_AUTHENTICATION_WEP;
			network.key_mode = B_KEY_MODE_NONE;
			network.cipher = network.group_cipher = B_NETWORK_CIPHER_WEP_40;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		} else if (string.ICompare("wpa3") == 0) {
			network.authentication_mode = B_NETWORK_AUTHENTICATION_WPA3;
			network.key_mode = B_KEY_MODE_SAE;
			network.cipher = network.group_cipher = B_NETWORK_CIPHER_CCMP;
		} else if (string.ICompare("owe") == 0) {
			network.authentication_mode = B_NETWORK_AUTHENTICATION_NONE;
			network.key_mode = B_KEY_MODE_OWE;
			network.cipher = network.group_cipher = B_NETWORK_CIPHER_CCMP;
// SPDX-SnippetEnd
		} else if (string.ICompare("none") != 0 && string.ICompare("open") != 0) {
			fprintf(stderr, "%s: invalid authentication mode.\n", name);
			askForConfig = true;
		}
	}

	// We always try to join via the wpa_supplicant. Even if we could join
	// ourselves, we need to make sure that the wpa_supplicant knows about
	// our intention, as otherwise it would interfere with it.

	BMessenger wpaSupplicant(kWPASupplicantSignature);
	if (!wpaSupplicant.IsValid()) {
		// The wpa_supplicant isn't running yet, we may join ourselves.
		if (!askForConfig
			&& network.authentication_mode == B_NETWORK_AUTHENTICATION_NONE
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// OWE uses authentication "none" and must not be joined as an open network.
			&& (network.key_mode & (B_KEY_MODE_OWE | B_KEY_MODE_SAE)) == 0
// SPDX-SnippetEnd
			) {
			// We can join this network ourselves.
			status_t status = set_80211(deviceName, IEEE80211_IOC_SSID,
				network.name, strlen(network.name));
			if (status != B_OK) {
				fprintf(stderr, "%s: joining SSID failed: %s\n", name,
					strerror(status));
				return status;
			}
		}

		// We need the supplicant, try to launch it.
		status_t status = be_roster->Launch(kWPASupplicantSignature);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		if (status != B_OK && status != B_ALREADY_RUNNING) {
			syslog(LOG_ERR, "net_server: Launch(%s) failed: %s (0x%" B_PRIx32
				"), trying /boot/system/bin/wpa_supplicant\n",
				kWPASupplicantSignature, strerror(status), status);
			entry_ref ref;
			if (get_ref_for_path("/boot/system/bin/wpa_supplicant", &ref)
					== B_OK) {
				status = be_roster->Launch(&ref);
				if (status != B_OK && status != B_ALREADY_RUNNING) {
					syslog(LOG_ERR, "net_server: Launch(wpa_supplicant ref) "
						"failed: %s (0x%" B_PRIx32 ")\n", strerror(status),
						status);
					return status;
				}
			} else
				return status;
		}

		for (int attempt = 0; attempt < 20; attempt++) {
			wpaSupplicant.SetTo(kWPASupplicantSignature);
			if (wpaSupplicant.IsValid())
				break;
			snooze(50000);
		}
		if (!wpaSupplicant.IsValid()) {
			syslog(LOG_ERR, "net_server: wpa_supplicant messenger invalid "
				"after launch\n");
			return B_ERROR;
		}
// SPDX-SnippetEnd
	}

	// TODO: listen to notifications from the supplicant!

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	syslog(LOG_INFO, "net_server: join \"%s\" on %s auth=%" B_PRIu32
		" key_mode=0x%" B_PRIx32 " ask=%d has_pw=%d\n",
		network.name, deviceName, network.authentication_mode,
		network.key_mode, askForConfig ? 1 : 0,
		(password != NULL && password[0] != '\0') ? 1 : 0);
// SPDX-SnippetEnd

	BMessage join(kMsgWPAJoinNetwork);
	status_t status = join.AddString("device", deviceName);
	if (status == B_OK)
		status = join.AddString("name", network.name);
	if (status == B_OK)
		status = join.AddFlat("address", &network.address);
	if (status == B_OK && !askForConfig)
		status = join.AddUInt32("authentication", network.authentication_mode);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// The supplicant uses this to tell OWE from an open network. The password
// is a separate field and is not written here.
	if (status == B_OK)
		status = join.AddUInt32("key_mode", network.key_mode);
// SPDX-SnippetEnd
	if (status == B_OK && password != NULL)
		status = join.AddString("password", password);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	BMessenger notify;
	if (status == B_OK && message.FindMessenger("notify", &notify) == B_OK)
		status = join.AddMessenger("notify", notify);
// SPDX-SnippetEnd
	if (status != B_OK)
		return status;

	status = wpaSupplicant.SendMessage(&join);
	if (status != B_OK)
		return status;

	return B_OK;
}


status_t
NetServer::_LeaveNetwork(const BMessage& message)
{
	const char* deviceName;
	if (message.FindString("device", &deviceName) != B_OK)
		return B_BAD_VALUE;

	int32 reason;
	if (message.FindInt32("reason", &reason) != B_OK)
		reason = IEEE80211_REASON_AUTH_LEAVE;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	if (strcmp(deviceName, fUserJoinDevice) == 0)
		fUserJoinTime = 0;
	// SPDX-SnippetEnd

	// We always try to send the leave request to the wpa_supplicant.

	BMessenger wpaSupplicant(kWPASupplicantSignature);
	if (wpaSupplicant.IsValid()) {
		BMessage leave(kMsgWPALeaveNetwork);
		status_t status = leave.AddString("device", deviceName);
		if (status == B_OK)
			status = leave.AddInt32("reason", reason);
		if (status != B_OK)
			return status;

		status = wpaSupplicant.SendMessage(&leave);
		if (status == B_OK)
			return B_OK;
	}

	// The wpa_supplicant doesn't seem to be running, check if this was an open
	// network we connected ourselves.
	BNetworkDevice device(deviceName);
	wireless_network network;

	uint32 cookie = 0;
	if (device.GetNextAssociatedNetwork(cookie, network) != B_OK
		|| network.authentication_mode != B_NETWORK_AUTHENTICATION_NONE) {
		// We didn't join ourselves, we can't do much.
		return B_ERROR;
	}

	// We joined ourselves, so we can just disassociate again.
	ieee80211req_mlme mlmeRequest;
	memset(&mlmeRequest, 0, sizeof(mlmeRequest));
	mlmeRequest.im_op = IEEE80211_MLME_DISASSOC;
	mlmeRequest.im_reason = reason;

	return set_80211(deviceName, IEEE80211_IOC_MLME, &mlmeRequest,
		sizeof(mlmeRequest));
}


//	#pragma mark -


int
main(int argc, char** argv)
{
	srand(system_time());

	status_t status;
	NetServer server(status);
	if (status != B_OK) {
		fprintf(stderr, "net_server: Failed to create application: %s\n",
			strerror(status));
		return 1;
	}

	server.Run();
	return 0;
}

