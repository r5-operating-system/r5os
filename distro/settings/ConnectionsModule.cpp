/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Connections, under Network: the network cards, their IPv4 and IPv6
 * setup, and DNS. Like Display, a change is applied at once through the
 * system calls, after AdminChangeAllowed(): the interface settings through
 * BNetworkSettings (net_server applies them), on and off through
 * BNetworkInterface, the way the Network program does it. A manual address
 * waits for Apply. Wi-Fi opens the Wi-Fi page.
 *
 * A manual address and the DNS servers are checked before they are applied;
 * what is wrong, and a change that failed, shows in one line under the DNS
 * box. resolv.conf is replaced through r5_replace_file(). While the page is
 * open it follows the network monitor, so a card that is plugged in or out
 * appears or goes at once.
 *
 * The card also shows the bytes sent and received (BNetworkInterface::
 * GetStats(), as the Network program's InterfaceView) and has Renegotiate,
 * which asks net_server for a new automatic address through
 * BNetworkInterface::AutoConfigure(), as `ifconfig <card> auto-config`
 * does. net_server takes that only from an administrator (its admin port),
 * so the button follows the lock like the page's other changes.
 */



#include <R5Admin.h>
#include <R5UI.h>

#include "NetworkPage.h"
#include "SettingsFont.h"
#include "SettingsMessages.h"
#include "SettingsModule.h"

#include <Box.h>
#include <Button.h>
#include <Catalog.h>
#include <CheckBox.h>
#include <ControlLook.h>
#include <Deskbar.h>
#include <Roster.h>
#include <File.h>
#include <FindDirectory.h>
#include <GridLayout.h>
#include <GridView.h>
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <LayoutItem.h>
#include <ListView.h>
#include <MenuBar.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <MessageRunner.h>
#include <NetworkAddress.h>
#include <NetworkDevice.h>
#include <NetworkInterface.h>
#include <NetworkNotifications.h>
#include <NetworkRoster.h>
#include <NetworkSettings.h>
#include <NetServer.h>
#include <OverlayScrollView.h>
#include <Path.h>
#include <PopUpMenu.h>
#include <ScrollView.h>
#include <String.h>
#include <StringForSize.h>
#include <StringList.h>
#include <StringView.h>
#include <TextControl.h>
#include <TextView.h>
#include <Window.h>

#include <arpa/inet.h>
#include <ctype.h>
#include <net/if.h>
#include <net/if_media.h>
#include <netinet/in.h>
#include <resolv.h>
#include <string.h>
#include <unistd.h>

#include <vector>

#include "AccountAdmin.h"
#include <AdminLock.h>
#include "IPAddressControl.h"
#include "MediaTypes.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Settings: Connections"


using BNetworkKit::BNetworkInterfaceAddressSettings;
using BNetworkKit::BNetworkInterfaceSettings;
using BNetworkKit::BNetworkSettings;


static const char* kModuleId = "connections";

static const uint32 kMsgSelect = 'cnsl';
static const uint32 kMsgUp = 'cnup';
static const uint32 kMsgMode = 'cnmd';
static const uint32 kMsgApply = 'cnap';
static const uint32 kMsgEditDns = 'cned';
static const uint32 kMsgDnsChosen = 'cndc';
static const uint32 kMsgTick = 'cntk';
static const uint32 kMsgDeskbar = 'cndb';
static const uint32 kMsgRenegotiate = 'cnrn';

// Login writes the machine settings (kMsgAdminWriteMachineFile).
static const char* kLoginSignature = "application/x-vnd.Haiku-Login";
static const char* kNetworkStatusSignature
	= "application/x-vnd.Haiku-NetworkStatus";

enum {
	kModeAuto = 0,
	kModeManual,
	kModeOff
};


struct AddressSetup {
	int32		mode;
	BString		address;
	BString		mask;
	BString		router;

	AddressSetup()
		:
		mode(kModeAuto)
	{
	}

	bool operator==(const AddressSetup& other) const
	{
		if (mode != other.mode)
			return false;
		return mode != kModeManual || (address == other.address
			&& mask == other.mask && router == other.router);
	}

	bool operator!=(const AddressSetup& other) const
	{
		return !(*this == other);
	}
};


struct InterfaceSetup {
	BString		name;
	bool		up;
	bool		disabled;	// in the settings file: off after a start too
	AddressSetup ipv4;
	AddressSetup ipv6;

	InterfaceSetup()
		:
		up(true),
		disabled(false)
	{
	}

	bool operator==(const InterfaceSetup& other) const
	{
		return up == other.up && disabled == other.disabled
			&& ipv4 == other.ipv4 && ipv6 == other.ipv6;
	}

	bool operator!=(const InterfaceSetup& other) const
	{
		return !(*this == other);
	}
};


struct DnsSetup {
	bool		manual;
	BString		servers;	// comma separated
	BString		domain;		// the search domains, comma separated

	DnsSetup()
		:
		manual(false)
	{
	}

	bool operator==(const DnsSetup& other) const
	{
		if (manual != other.manual)
			return false;
		return !manual || (servers == other.servers && domain == other.domain);
	}

	bool operator!=(const DnsSetup& other) const
	{
		return !(*this == other);
	}
};


// #pragma mark - checks


// The field a problem is in, so the page can mark it.
enum {
	kFieldNone = 0,
	kFieldAddress,
	kFieldMask,
	kFieldRouter,
	kFieldServers,
	kFieldDomain
};


static BString
quoted(const char* format, const BString& text)
{
	BString line(format);
	line.ReplaceFirst("%text%", text);
	return line;
}


static uint32
ipv4_host(const in_addr& address)
{
	return ntohl(address.s_addr);
}


// 0.0.0.0, 127.x, multicast and 240.x and up (which holds the broadcast
// 255.255.255.255) are not the address of a machine.
static bool
ipv4_usable(uint32 host)
{
	uint8 first = host >> 24;
	return host != 0 && first != 127 && first < 224;
}


static bool
ipv6_unspecified(const in6_addr& address)
{
	for (int i = 0; i < 16; i++) {
		if (address.s6_addr[i] != 0)
			return false;
	}
	return true;
}


static bool
ipv6_usable(const in6_addr& address)
{
	if (ipv6_unspecified(address) || address.s6_addr[0] == 0xff)
		return false;
	// ::1
	for (int i = 0; i < 15; i++) {
		if (address.s6_addr[i] != 0)
			return true;
	}
	return address.s6_addr[15] != 1;
}


// The number of leading ones, or -1 when a one follows a zero.
static int32
mask_prefix(const uint8* bytes, size_t length)
{
	int32 prefix = 0;
	bool zero = false;
	for (size_t i = 0; i < length; i++) {
		for (int bit = 7; bit >= 0; bit--) {
			bool one = (bytes[i] & (1 << bit)) != 0;
			if (one && zero)
				return -1;
			if (one)
				prefix++;
			else
				zero = true;
		}
	}
	return prefix;
}


// A manual address before Apply. inet_pton() takes only the full form:
// "192.168.1" or "10.1" are refused, which BNetworkAddress would read as
// another address. On a problem, `problem` says what is wrong in words and
// `field` which field it is.
static bool
check_address(int family, const AddressSetup& setup, BString& problem,
	int32& field)
{
	problem = "";
	field = kFieldNone;
	if (setup.mode != kModeManual)
		return true;

	bool ipv4 = family == AF_INET;
	if (setup.address.IsEmpty()) {
		field = kFieldAddress;
		problem = B_TRANSLATE("Type the address of this computer.");
		return false;
	}
	if (setup.mask.IsEmpty()) {
		field = kFieldMask;
		problem = ipv4 ? B_TRANSLATE("Type the subnet mask.")
			: B_TRANSLATE("Type the netmask.");
		return false;
	}

	if (ipv4) {
		in_addr address;
		in_addr mask;
		in_addr router;
		if (inet_pton(AF_INET, setup.address, &address) != 1) {
			field = kFieldAddress;
			problem = quoted(B_TRANSLATE("“%text%” is not an IPv4 address."),
				setup.address);
			return false;
		}
		if (inet_pton(AF_INET, setup.mask, &mask) != 1) {
			field = kFieldMask;
			problem = quoted(B_TRANSLATE("“%text%” is not a subnet mask."),
				setup.mask);
			return false;
		}
		int32 prefix = mask_prefix((const uint8*)&mask.s_addr, 4);
		if (prefix < 1) {
			field = kFieldMask;
			problem = quoted(B_TRANSLATE("“%text%” is not a subnet mask."),
				setup.mask);
			return false;
		}

		uint32 host = ipv4_host(address);
		uint32 bits = ipv4_host(mask);
		uint32 network = host & bits;
		uint32 broadcast = network | ~bits;
		// /31 and /32 have no network or broadcast address (RFC 3021)
		bool ends = prefix <= 30;
		if (!ipv4_usable(host)
			|| (ends && (host == network || host == broadcast))) {
			field = kFieldAddress;
			problem = quoted(B_TRANSLATE("“%text%” can't be the address of "
				"this computer."), setup.address);
			return false;
		}

		if (setup.router.IsEmpty())
			return true;
		if (inet_pton(AF_INET, setup.router, &router) != 1
			|| !ipv4_usable(ipv4_host(router))) {
			field = kFieldRouter;
			problem = quoted(B_TRANSLATE("“%text%” is not a router address."),
				setup.router);
			return false;
		}
		uint32 gateway = ipv4_host(router);
		if ((gateway & bits) != network
			|| (ends && (gateway == network || gateway == broadcast))) {
			field = kFieldRouter;
			problem = B_TRANSLATE("The router has to be on the same network as "
				"the address.");
			return false;
		}
		if (gateway == host) {
			field = kFieldRouter;
			problem = B_TRANSLATE("The router can't have the same address as "
				"this computer.");
			return false;
		}
		return true;
	}

	in6_addr address;
	in6_addr mask;
	in6_addr router;
	if (inet_pton(AF_INET6, setup.address, &address) != 1) {
		field = kFieldAddress;
		problem = quoted(B_TRANSLATE("“%text%” is not an IPv6 address."),
			setup.address);
		return false;
	}
	if (inet_pton(AF_INET6, setup.mask, &mask) != 1
		|| mask_prefix(mask.s6_addr, 16) < 1) {
		field = kFieldMask;
		problem = quoted(B_TRANSLATE("“%text%” is not a netmask."), setup.mask);
		return false;
	}
	if (!ipv6_usable(address)) {
		field = kFieldAddress;
		problem = quoted(B_TRANSLATE("“%text%” can't be the address of "
			"this computer."), setup.address);
		return false;
	}
	if (setup.router.IsEmpty())
		return true;
	// An IPv6 router is often link-local (fe80::), outside the prefix.
	if (inet_pton(AF_INET6, setup.router, &router) != 1
		|| !ipv6_usable(router)) {
		field = kFieldRouter;
		problem = quoted(B_TRANSLATE("“%text%” is not a router address."),
			setup.router);
		return false;
	}
	if (memcmp(&router, &address, sizeof(address)) == 0) {
		field = kFieldRouter;
		problem = B_TRANSLATE("The router can't have the same address as "
			"this computer.");
		return false;
	}
	return true;
}


// The entries of a list typed with commas, spaces or both, trimmed.
static void
split_entries(const BString& text, BStringList& entries)
{
	BString copy(text);
	copy.ReplaceSet(" \t\r\n;", ',');
	BStringList pieces;
	copy.Split(",", true, pieces);
	entries.MakeEmpty();
	for (int32 i = 0; i < pieces.CountStrings(); i++) {
		BString piece = pieces.StringAt(i);
		if (piece.Trim().Length() > 0)
			entries.Add(piece);
	}
}


// An IPv4 or IPv6 address. An IPv6 link-local server needs the card as a
// zone after "%" (fe80::1%3); the resolver reads it with getaddrinfo().
static bool
valid_dns_server(const BString& server)
{
	BString address(server);
	int32 percent = address.FindFirst('%');
	if (percent >= 0) {
		BString zone;
		address.CopyInto(zone, percent + 1, address.Length() - percent - 1);
		address.Truncate(percent);
		if (zone.IsEmpty() || zone.Length() >= IF_NAMESIZE)
			return false;
		for (int32 i = 0; i < zone.Length(); i++) {
			char c = zone[i];
			if (!isalnum((unsigned char)c) && c != '.' && c != '_'
				&& c != '-' && c != '/')
				return false;
		}
		in6_addr in6;
		return inet_pton(AF_INET6, address, &in6) == 1
			&& in6.s6_addr[0] == 0xfe && (in6.s6_addr[1] & 0xc0) == 0x80;
	}

	in_addr in;
	if (inet_pton(AF_INET, address, &in) == 1) {
		uint32 host = ipv4_host(in);
		// 127.0.0.1 is allowed: a resolver on this computer
		return host != 0 && (host >> 24) < 224;
	}
	in6_addr in6;
	return inet_pton(AF_INET6, address, &in6) == 1
		&& !ipv6_unspecified(in6) && in6.s6_addr[0] != 0xff;
}


// A host name: labels of letters, digits and hyphens, 63 at most, not
// starting or ending with a hyphen; 253 in all, one dot at the end allowed.
static bool
valid_domain(const BString& domain)
{
	BString name(domain);
	if (name.EndsWith("."))
		name.Truncate(name.Length() - 1);
	if (name.IsEmpty() || name.Length() > 253)
		return false;
	int32 label = 0;
	for (int32 i = 0; i <= name.Length(); i++) {
		char c = i < name.Length() ? name[i] : '.';
		if (c == '.') {
			if (label == 0 || name[i - 1] == '-')
				return false;
			label = 0;
			continue;
		}
		if (!isalnum((unsigned char)c) && c != '-')
			return false;
		if (c == '-' && label == 0)
			return false;
		if (++label > 63)
			return false;
	}
	return true;
}


static bool
contains(const BStringList& list, const BString& text, bool anyCase)
{
	for (int32 i = 0; i < list.CountStrings(); i++) {
		if (anyCase ? list.StringAt(i).ICompare(text) == 0
				: list.StringAt(i) == text)
			return true;
	}
	return false;
}


// Manual DNS before it is written. A server or domain typed twice is kept
// once. The resolver reads MAXNS servers and MAXDNSRCH search domains, which
// it keeps together in defdname (resolv.h); more is refused.
static bool
check_dns(const DnsSetup& dns, BStringList& servers, BStringList& domains,
	BString& problem, int32& field)
{
	problem = "";
	field = kFieldNone;
	servers.MakeEmpty();
	domains.MakeEmpty();
	if (!dns.manual)
		return true;

	BStringList entries;
	split_entries(dns.servers, entries);
	for (int32 i = 0; i < entries.CountStrings(); i++) {
		const BString& server = entries.StringAt(i);
		if (!valid_dns_server(server)) {
			field = kFieldServers;
			problem = quoted(B_TRANSLATE("“%text%” is not a DNS server "
				"address."), server);
			return false;
		}
		if (!contains(servers, server, true))
			servers.Add(server);
	}
	if (servers.CountStrings() == 0) {
		field = kFieldServers;
		problem = B_TRANSLATE("Type at least one DNS server.");
		return false;
	}
	if (servers.CountStrings() > MAXNS) {
		field = kFieldServers;
		problem.SetToFormat("%d", MAXNS);
		problem = quoted(B_TRANSLATE("You can use up to %text% DNS servers."),
			problem);
		return false;
	}

	split_entries(dns.domain, entries);
	int32 length = 0;
	for (int32 i = 0; i < entries.CountStrings(); i++) {
		const BString& domain = entries.StringAt(i);
		if (!valid_domain(domain)) {
			field = kFieldDomain;
			problem = quoted(B_TRANSLATE("“%text%” is not a domain name."),
				domain);
			return false;
		}
		if (contains(domains, domain, true))
			continue;
		domains.Add(domain);
		length += domain.Length() + 1;
	}
	if (domains.CountStrings() > MAXDNSRCH
		|| length > (int32)sizeof(((struct __res_state*)NULL)->defdname)) {
		field = kFieldDomain;
		problem.SetToFormat("%d", MAXDNSRCH);
		problem = quoted(B_TRANSLATE("You can use up to %text% search "
			"domains."), problem);
		return false;
	}
	return true;
}


static BString
error_line(const char* format, status_t status)
{
	BString line(format);
	line.ReplaceFirst("%error%", strerror(status));
	return line;
}


// #pragma mark - settings


// What the interface settings say for one family. No entry is automatic,
// as in the Network program.
static AddressSetup
read_address(const char* name, int family)
{
	AddressSetup setup;
	BNetworkSettings settings;
	BMessage message;
	if (settings.GetInterface(name, message) != B_OK)
		return setup;

	BNetworkInterfaceSettings interface(message);
	int32 index = interface.FindFirstAddress(family);
	if (index < 0)
		return setup;

	BNetworkInterfaceAddressSettings& address = interface.AddressAt(index);
	if (address.IsAutoConfigure())
		return setup;
	if (address.Address().IsEmpty()) {
		setup.mode = kModeOff;
		return setup;
	}
	setup.mode = kModeManual;
	setup.address = address.Address().ToString();
	setup.mask = address.Mask().ToString();
	if (!address.Gateway().IsEmpty())
		setup.router = address.Gateway().ToString();
	return setup;
}


// InterfaceAddressView::_UpdateSettings() of the Network program.
static status_t
apply_address(const char* name, int family, const AddressSetup& setup)
{
	BNetworkSettings settings;
	BMessage message;
	settings.GetInterface(name, message);
	BNetworkInterfaceSettings interface(message);
	interface.SetName(name);

	int32 index = interface.FindFirstAddress(family);
	if (index < 0)
		index = interface.FindFirstAddress(AF_UNSPEC);
	BNetworkInterfaceAddressSettings address;
	if (index >= 0)
		address = interface.AddressAt(index);

	address.SetFamily(family);
	address.SetAutoConfigure(setup.mode == kModeAuto);
	address.Address().Unset();
	address.Mask().Unset();
	address.Peer().Unset();
	address.Broadcast().Unset();
	address.Gateway().Unset();
	if (setup.mode == kModeManual) {
		address.Address().SetTo(family, setup.address, (char*)NULL,
			B_NO_ADDRESS_RESOLUTION);
		address.Mask().SetTo(family, setup.mask, (char*)NULL,
			B_NO_ADDRESS_RESOLUTION);
		if (!setup.router.IsEmpty()) {
			address.Gateway().SetTo(family, setup.router, (char*)NULL,
				B_NO_ADDRESS_RESOLUTION);
		}
	}

	if (index >= 0)
		interface.AddressAt(index) = address;
	else
		interface.AddAddress(address);

	// The rest of the entry stays: "disabled", and the networks to join.
	message.RemoveName("address");
	status_t status = interface.GetMessage(message);
	if (status != B_OK)
		return status;
	return settings.AddInterface(message);
}


static bool
read_disabled(const char* name)
{
	BNetworkSettings settings;
	BMessage message;
	return settings.GetInterface(name, message) == B_OK
		&& message.GetBool("disabled", false);
}


// net_server leaves a card with this mark down and without an address, and
// sets it up as soon as the mark is gone.
static status_t
apply_disabled(const char* name, bool disabled)
{
	BNetworkSettings settings;
	BMessage message;
	settings.GetInterface(name, message);
	message.RemoveName("disabled");
	status_t status = message.SetString("device", name);
	if (status == B_OK && disabled)
		status = message.AddBool("disabled", true);
	if (status != B_OK)
		return status;
	return settings.AddInterface(message);
}


// The Disable button of the Network program. net_server does it, because the
// kernel lets only root do it. On, it also removes "disabled" from the file.
static status_t
apply_up(const char* name, bool up)
{
	BMessage request(kMsgSetInterfaceUp);
	request.AddString("device", name);
	request.AddBool("up", up);
	BMessage reply;
	status_t status = r5_admin_send(BMessenger(kNetServerSignature), &request,
		&reply);
	return status == B_OK ? reply.GetInt32("status", B_ERROR) : status;
}


// NetworkWindow::_ShowReplicant() of the Network program.
static status_t
apply_deskbar(bool show)
{
	if (!show) {
		BDeskbar deskbar;
		return deskbar.RemoveItem("NetworkStatus");
	}
	const char* argv[] = { "--deskbar", NULL };
	status_t status = be_roster->Launch(kNetworkStatusSignature, 1, argv);
	return status == B_ALREADY_RUNNING ? B_OK : status;
}


static status_t
resolv_path(BPath& path)
{
	status_t status = find_directory(B_SYSTEM_SETTINGS_DIRECTORY, &path);
	if (status == B_OK)
		status = path.Append("network/resolv.conf");
	return status;
}


static DnsSetup
read_dns()
{
	DnsSetup dns;
	BPath path;
	if (resolv_path(path) != B_OK)
		return dns;
	BFile file(path.Path(), B_READ_ONLY);
	off_t size = 0;
	if (file.InitCheck() != B_OK || file.GetSize(&size) != B_OK
		|| size <= 0 || size > 65536)
		return dns;

	BString text;
	char* buffer = text.LockBuffer(size);
	ssize_t bytes = file.Read(buffer, size);
	text.UnlockBuffer(bytes > 0 ? bytes : 0);

	BStringList lines;
	text.Split("\n", true, lines);
	for (int32 i = 0; i < lines.CountStrings(); i++) {
		BString line = lines.StringAt(i);
		if (line.StartsWith("# Static DNS Only"))
			dns.manual = true;
		line.ReplaceAll('\t', ' ');
		line.Trim();
		BString value;
		if (line.StartsWith("nameserver ")) {
			line.CopyInto(value, 11, line.Length() - 11);
			value.Trim();
			if (!dns.servers.IsEmpty())
				dns.servers << ", ";
			dns.servers << value;
		} else if (line.StartsWith("domain ") || line.StartsWith("search ")) {
			// the resolver takes the last of the two lines
			line.CopyInto(value, 7, line.Length() - 7);
			BStringList domains;
			split_entries(value, domains);
			dns.domain = domains.Join(", ");
		}
	}
	return dns;
}


// "# Static DNS Only" keeps net_server from changing the servers (Haiku's
// convention). Without it, DHCP and router advertisements fill the file.
static status_t
apply_dns(const DnsSetup& dns)
{
	BStringList servers;
	BStringList domains;
	BString problem;
	int32 field;
	if (!check_dns(dns, servers, domains, problem, field))
		return B_BAD_VALUE;

	BString content;
	if (dns.manual) {
		content << "# Static DNS Only\n";
		for (int32 i = 0; i < servers.CountStrings(); i++)
			content << "nameserver\t" << servers.StringAt(i) << "\n";
		if (domains.CountStrings() == 1)
			content << "domain\t" << domains.StringAt(0) << "\n";
		else if (domains.CountStrings() > 1)
			content << "search\t" << domains.Join(" ") << "\n";
	} else
		content << "# Dynamic DNS entries\n# may be altered by DHCP\n";

	// The folder is root's (#4786). As uid 0 the file is replaced here;
	// otherwise Login writes it for this program while the lock is open, as
	// BNetworkSettings does with the interfaces. Both write a temporary
	// file beside it, sync it and rename it over the old one, so a reader
	// never sees half a file.
	if (geteuid() == 0) {
		BPath path;
		status_t status = resolv_path(path);
		if (status != B_OK)
			return status;
		return r5_replace_file(path.Path(), content.String(),
			(size_t)content.Length());
	}

	BMessage request(kMsgAdminWriteMachineFile);
	request.AddString("target", "network/resolv.conf");
	request.AddData("data", B_RAW_TYPE, content.String(), content.Length());
	BMessenger login(kLoginSignature);
	if (!login.IsValid())
		return B_PERMISSION_DENIED;
	BMessage reply;
	status_t status = r5_admin_send(login, &request, &reply);
	if (status != B_OK)
		return status;
	return reply.GetInt32("error", B_PERMISSION_DENIED);
}


static bool
is_wireless(const char* name)
{
	BNetworkDevice device(name);
	return device.IsWireless();
}


static BString
kind_of(const char* name)
{
	if (is_wireless(name))
		return B_TRANSLATE("Wi-Fi");
	if (strstr(name, "/usb") != NULL)
		return B_TRANSLATE("USB Ethernet");
	return B_TRANSLATE("Ethernet");
}


static bool
is_connected(const char* name)
{
	BNetworkInterface interface(name);
	return (interface.Flags() & IFF_UP) != 0 && interface.HasLink();
}


static BString
status_of(const char* name, bool full)
{
	BNetworkInterface interface(name);
	if ((interface.Flags() & IFF_UP) == 0)
		return B_TRANSLATE("Off");

	BNetworkDevice device(name);
	if (device.IsWireless()) {
		uint32 cookie = 0;
		wireless_network network;
		if (device.GetNextAssociatedNetwork(cookie, network) != B_OK)
			return B_TRANSLATE("Not connected");
		BString text(B_TRANSLATE("Connected to “%name%”"));
		text.ReplaceFirst("%name%", network.name);
		return text;
	}
	if (!interface.HasLink())
		return B_TRANSLATE("Cable unplugged");

	BString text(B_TRANSLATE("Connected"));
	int media = interface.Media();
	const char* speed = (media & IFM_ACTIVE) != 0
		? media_type_to_string(media) : NULL;
	if (speed != NULL && full)
		text << " · " << speed;
	return text;
}


static BString
hardware_of(const char* name)
{
	// The driver's name, as in /dev/net/<driver>/0.
	BString driver(name);
	driver.RemoveFirst("/dev/net/");
	int32 slash = driver.FindFirst('/');
	if (slash > 0)
		driver.Truncate(slash);

	BNetworkInterface interface(name);
	BNetworkAddress link;
	if (interface.GetHardwareAddress(link) == B_OK && !link.IsEmpty())
		driver << " · " << link.ToString();
	return driver;
}


// #pragma mark - views


// A connection in the list: a dot, the kind in bold, the status under it.
class ConnectionItem : public BListItem {
public:
								ConnectionItem(const char* name,
									const char* label);

			const char*			Name() const { return fName.String(); }
			void				SetStatus(const char* status, bool connected);
	virtual	void				DrawItem(BView* owner, BRect frame,
									bool complete);
	virtual	void				Update(BView* owner, const BFont* font);

private:
			BString				fName;
			BString				fLabel;
			BString				fStatus;
			bool				fConnected;
};


ConnectionItem::ConnectionItem(const char* name, const char* label)
	:
	fName(name),
	fLabel(label),
	fConnected(false)
{
}


void
ConnectionItem::SetStatus(const char* status, bool connected)
{
	fStatus = status;
	fConnected = connected;
}


void
ConnectionItem::Update(BView* owner, const BFont* font)
{
	BListItem::Update(owner, font);
	font_height height;
	font->GetHeight(&height);
	float line = ceilf(height.ascent + height.descent + height.leading);
	SetHeight(line * 2 + network_unit() * 12);
}


void
ConnectionItem::DrawItem(BView* owner, BRect frame, bool complete)
{
	(void)complete;
	rgb_color background = ui_color(B_LIST_BACKGROUND_COLOR);
	if (IsSelected()) {
		background = mix_color(background,
			ui_color(B_CONTROL_HIGHLIGHT_COLOR), 60);
	}
	owner->SetLowColor(background);
	owner->FillRect(frame, B_SOLID_LOW);

	float u = network_unit();
	font_height height;
	be_plain_font->GetHeight(&height);
	float line = ceilf(height.ascent + height.descent + height.leading);
	float x = frame.left + u * 8;
	float top = frame.top + u * 6;

	owner->SetHighColor(fConnected ? ui_color(B_SUCCESS_COLOR)
		: tint_color(background, B_DARKEN_2_TINT));
	r5_fill_ellipse(owner, BPoint(x + u * 4, top + line / 2), u * 4, u * 4);
	x += u * 16;

	owner->SetFont(be_bold_font);
	owner->SetHighColor(ui_color(B_LIST_ITEM_TEXT_COLOR));
	owner->DrawString(fLabel.String(), BPoint(x, top + height.ascent));

	BFont small(be_plain_font);
	small.SetSize(be_plain_font->Size() * 0.9f);
	owner->SetFont(&small);
	owner->SetHighColor(network_quiet_color(140));
	BString status(fStatus);
	owner->TruncateString(&status, B_TRUNCATE_END, frame.right - x - u * 4);
	owner->DrawString(status.String(),
		BPoint(x, top + line + height.ascent));
	owner->SetFont(be_plain_font);
}


// Edit… of DNS: the servers and the search domain.
class DnsWindow : public BWindow {
public:
								DnsWindow(const DnsSetup& dns,
									const BMessenger& target);
	virtual	void				MessageReceived(BMessage* message);

private:
			void				_ShowHint(const char* text, bool problem);

			BTextControl*		fServers;
			BTextControl*		fDomain;
			BStringView*		fHint;
			BMessenger			fTarget;
};


static const uint32 kMsgDnsSave = 'cnds';
static const uint32 kMsgDnsNetwork = 'cndn';
static const uint32 kMsgDnsTyped = 'cndt';


DnsWindow::DnsWindow(const DnsSetup& dns, const BMessenger& target)
	:
	BWindow(BRect(0, 0, 420, 140), "DNS", B_TITLED_WINDOW,
		B_NOT_RESIZABLE | B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE),
	fTarget(target)
{
	fServers = new BTextControl("servers", B_TRANSLATE("Servers:"), dns.servers, NULL);
	fDomain = new BTextControl("domain", B_TRANSLATE("Search domain:"), dns.domain, NULL);
	fServers->SetModificationMessage(new BMessage(kMsgDnsTyped));
	fDomain->SetModificationMessage(new BMessage(kMsgDnsTyped));
	// the hint, or what is wrong; long text ends in "…" and keeps the width
	fHint = new BStringView("hint", "");
	fHint->SetTruncation(B_TRUNCATE_END);
	fHint->SetExplicitMinSize(BSize(0, B_SIZE_UNSET));
	BStringView* hint = fHint;
	_ShowHint(NULL, false);
	BButton* network = new BButton("network",
		B_TRANSLATE("Use the network's servers"),
		new BMessage(kMsgDnsNetwork));
	BButton* cancel = new BButton("cancel", B_TRANSLATE("Cancel"),
		new BMessage(B_QUIT_REQUESTED));
	BButton* save = new BButton("save", B_TRANSLATE("Save"),
		new BMessage(kMsgDnsSave));

	BLayoutBuilder::Group<>(this, B_VERTICAL)
		.SetInsets(B_USE_WINDOW_SPACING)
		.AddGrid()
			.AddTextControl(fServers, 0, 0)
			.AddTextControl(fDomain, 0, 1)
			.Add(hint, 1, 2)
			.End()
		.AddGroup(B_HORIZONTAL)
			.Add(network)
			.AddGlue()
			.Add(cancel)
			.Add(save)
			.End();

	fServers->SetAlignment(B_ALIGN_RIGHT, B_ALIGN_LEFT);
	fDomain->SetAlignment(B_ALIGN_RIGHT, B_ALIGN_LEFT);
	SetDefaultButton(save);
	fServers->MakeFocus(true);
	CenterOnScreen();
}


void
DnsWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgDnsTyped:
			fServers->MarkAsInvalid(false);
			fDomain->MarkAsInvalid(false);
			_ShowHint(NULL, false);
			break;

		case kMsgDnsSave:
		case kMsgDnsNetwork:
		{
			if (message->what == kMsgDnsSave) {
				// stays open on a mistake, so nothing typed is lost
				DnsSetup dns;
				dns.manual = true;
				dns.servers = fServers->Text();
				dns.domain = fDomain->Text();
				BStringList servers;
				BStringList domains;
				BString problem;
				int32 field;
				if (!check_dns(dns, servers, domains, problem, field)) {
					BTextControl* wrong = field == kFieldDomain
						? fDomain : fServers;
					wrong->MarkAsInvalid(true);
					wrong->MakeFocus(true);
					_ShowHint(problem, true);
					break;
				}
			}
			BMessage chosen(kMsgDnsChosen);
			chosen.AddBool("manual", message->what == kMsgDnsSave);
			chosen.AddString("servers", fServers->Text());
			chosen.AddString("domain", fDomain->Text());
			fTarget.SendMessage(&chosen);
			PostMessage(B_QUIT_REQUESTED);
			break;
		}
		default:
			BWindow::MessageReceived(message);
			break;
	}
}


void
DnsWindow::_ShowHint(const char* text, bool problem)
{
	if (text == NULL)
		text = B_TRANSLATE("Separate the servers with a comma.");
	fHint->SetText(text);
	fHint->SetToolTip(problem ? text : NULL);
	fHint->SetHighColor(problem ? ui_color(B_FAILURE_COLOR)
		: ui_color(B_PANEL_TEXT_COLOR));
	fHint->Invalidate();
}


// #pragma mark - ConnectionsModule


class ConnectionsView;


class ConnectionsModule : public SettingsModule,
	public SettingsRemadePage {
public:
								ConnectionsModule();

	virtual	const char*			Identifier() const { return kModuleId; }
	virtual	const char*			Name() const
									{ return B_TRANSLATE("Connections"); }
	virtual	const char*			Category() const { return "network"; }
	virtual	const char*			Description() const
									{ return B_TRANSLATE("Ethernet, IP addresses "
										"and DNS"); }
	virtual	const char*			Keywords() const
									{ return B_TRANSLATE_COMMENT("network ethernet ip "
										"ipv4 ipv6 dhcp dns address router",
										"Search words, separated by spaces. Keep "
										"the English words and add words in your "
										"language."); }
	virtual	bool				RequiresAdmin() const { return true; }
	virtual	BView*				CreateView(SettingsContext* context,
									BRect frame);
	virtual	status_t			LoadSettings(SettingsContext* context);
	virtual	status_t			SaveSettings(SettingsContext* context);
	virtual	status_t			RevertSettings(SettingsContext* context);
	virtual	bool				IsModified() const;
	virtual	bool				CanApplyDefaults() const;
	virtual	status_t			ApplyDefaults(SettingsContext* context);

	virtual	bool				CanRemakePage(BView* page) const;

			void				ClearView() { fView = NULL; }
			SettingsContext*	Context() const { return fContext; }
			int32				CountInterfaces() const
									{ return fCurrent.size(); }
			const InterfaceSetup& InterfaceAt(int32 index) const
									{ return fCurrent[index]; }
			const InterfaceSetup* Find(const char* name) const;
			const DnsSetup&		Dns() const { return fDns; }
			bool				Deskbar() const { return fDeskbar; }

			// apply false: only shown, as a manual address before Apply
			void				UserEdited(const InterfaceSetup& setup,
									bool apply);
			void				UserEditedDns(const DnsSetup& dns);
			void				UserEditedDeskbar(bool show);
			// Renegotiate: a new automatic address for this card.
			void				Renegotiate(const char* name);

			// A card was plugged in or out: the list follows, and what was
			// changed on the other cards stays.
			void				RefreshInterfaces();

private:
			status_t			_Apply(const InterfaceSetup& from,
									const InterfaceSetup& to);
			void				_Report(status_t status, const char* format);
			void				_Changed();

			SettingsContext*	fContext;
			ConnectionsView*	fView;
			std::vector<InterfaceSetup> fCurrent;	// on the page
			std::vector<InterfaceSetup> fActive;	// on the cards
			std::vector<InterfaceSetup> fOpened;
			DnsSetup			fDns;
			DnsSetup			fDnsOpened;
			bool				fDeskbar;
			bool				fDeskbarOpened;
};


class ConnectionsView : public BGroupView {
public:
								ConnectionsView(ConnectionsModule* module);
	virtual						~ConnectionsView();

	virtual	void				AttachedToWindow();
	virtual	void				AllAttached();
	virtual	void				DetachedFromWindow();
	virtual	void				MessageReceived(BMessage* message);

			void				Reload();
			void				SyncList();
			// One line under DNS; empty clears it.
			void				ShowProblem(const char* text);
			// An address was typed and waits for Apply.
			bool				HasTypedAddress() const;

private:
			BBox*				_Box(const char* name, const char* title,
									BGridView*& grid);
			BBox*				_AddressBox(const char* name,
									const char* title, BGroupView*& group);
			BMenuField*			_ModeField(const char* label,
									const char* automatic, int family,
									BPopUpMenu*& menu);
			int32				_Mode(BPopUpMenu* menu) const;
			void				_SetMode(BPopUpMenu* menu, int32 mode);
			void				_FillList();
			void				_ShowSelected();
			void				_ShowLive();
			void				_UpdateEnabled();
			void				_ShowManualRows(const InterfaceSetup& setup);
			void				_ReadFields(int family,
									AddressSetup& setup) const;
			void				_FillManual6(const char* name);
			const InterfaceSetup* _Selected() const;

			ConnectionsModule*	fModule;
			BString				fSelected;
			BMessageRunner*		fTicker;
			bool				fWatching;
			BTextView*			fProblem;

			BListView*			fList;
			BCheckBox*			fDeskbar;
			BBox*				fDeviceBox;
			BCheckBox*			fUp;
			ValueField*			fStatus;
			ValueField*			fHardware;
			ValueField*			fSent;
			ValueField*			fReceived;
			BButton*			fRenegotiate;

			BMenuField*			fMode4;
			BPopUpMenu*			fMode4Menu;
			IPAddressControl*	fAddress4;
			IPAddressControl*	fMask4;
			IPAddressControl*	fRouter4;
			BButton*			fApply4;

			BMenuField*			fMode6;
			BPopUpMenu*			fMode6Menu;
			BStringView*		fAddressesLabel;
			BGroupView*			fAddresses6;
			IPAddressControl*	fAddress6;
			IPAddressControl*	fMask6;
			IPAddressControl*	fRouter6;
			BButton*			fApply6;

			ValueField*			fServers;
			ValueField*			fDomain;
			BButton*			fEditDns;
};


ConnectionsView::ConnectionsView(ConnectionsModule* module)
	:
	BGroupView("connections", B_HORIZONTAL),
	fModule(module),
	fTicker(NULL),
	fWatching(false)
{
	float u = network_unit();
	BGridView* grid;

	// the list
	BBox* listBox = _Box("connections box", B_TRANSLATE("Connections"),
		grid);
	fList = new BListView("connections list");
	fList->SetSelectionMessage(new BMessage(kMsgSelect));
	BScrollView* scroll
		= new BAppearanceKit::BOverlayScrollView("connections scroll", fList);
	grid->GridLayout()->AddView(scroll, 0, 0);
	// What is wrong, or what failed, under the list: the room the list
	// leaves free, so the page does not grow (it fits 1030 by 610). It
	// wraps instead of being cut off.
	fProblem = network_hint("");
	grid->GridLayout()->AddView(fProblem, 0, 1);
	// the Network program's switch, in the room the list leaves free
	fDeskbar = new BCheckBox("deskbar", B_TRANSLATE("Show in Deskbar"),
		new BMessage(kMsgDeskbar));
	grid->GridLayout()->AddView(fDeskbar, 0, 2);
	grid->GridLayout()->SetRowWeight(0, 1);
	grid->GridLayout()->SetRowWeight(1, 0);
	grid->GridLayout()->SetRowWeight(2, 0);
	listBox->SetExplicitMinSize(BSize(u * 196, B_SIZE_UNSET));
	listBox->SetExplicitMaxSize(BSize(u * 196, B_SIZE_UNLIMITED));

	// the card: the title is the switch, as Enable virtual memory
	fDeviceBox = new FilledBox("device box");
	fUp = new BoxCheckBox("up", B_TRANSLATE("Ethernet"),
		new BMessage(kMsgUp));
	fDeviceBox->SetLabel(fUp);
	BGridView* deviceGrid = new BGridView(u * 12, u * 6);
	deviceGrid->SetViewColor(network_box_fill());
	fDeviceBox->AddChild(deviceGrid);
	fStatus = new ValueField("status");
	fHardware = new ValueField("hardware");
	BStringView* statusLabel = new BStringView("status label",
		B_TRANSLATE("Status:"));
	BStringView* hardwareLabel = new BStringView("hardware label",
		B_TRANSLATE("Hardware:"));
	statusLabel->SetAlignment(B_ALIGN_RIGHT);
	hardwareLabel->SetAlignment(B_ALIGN_RIGHT);
	// Sent, Received and Renegotiate are the Network program's
	// (InterfaceView). The counters share one row and the button stands
	// beside Status and Hardware, so the card grows by one line only.
	fSent = new ValueField("sent");
	fReceived = new ValueField("received");
	BStringView* sentLabel = new BStringView("sent label",
		B_TRANSLATE("Sent:"));
	BStringView* receivedLabel = new BStringView("received label",
		B_TRANSLATE("Received:"));
	sentLabel->SetAlignment(B_ALIGN_RIGHT);
	receivedLabel->SetAlignment(B_ALIGN_RIGHT);
	fRenegotiate = new BButton("renegotiate", B_TRANSLATE("Renegotiate"),
		new BMessage(kMsgRenegotiate));
	fRenegotiate->SetToolTip(B_TRANSLATE("Ask the network for a new "
		"automatic address."));
	BLayoutBuilder::Grid<>(deviceGrid)
		.SetInsets(u * 12, u * 8, u * 12, u * 12)
		.Add(statusLabel, 0, 0)
		.Add(fStatus, 1, 0, 3)
		.Add(fRenegotiate, 4, 0, 1, 2)
		.Add(hardwareLabel, 0, 1)
		.Add(fHardware, 1, 1, 3)
		.Add(sentLabel, 0, 2)
		.Add(fSent, 1, 2)
		.Add(receivedLabel, 2, 2)
		.Add(fReceived, 3, 2);
	deviceGrid->GridLayout()->SetColumnWeight(1, 1);
	deviceGrid->GridLayout()->SetColumnWeight(3, 1);

	// IPv4 and IPv6 are built as InterfaceAddressView of the Network
	// program builds them: the labels right-aligned through the layout
	// builder, Apply in its own row under the grid. The rows stand as close
	// as in the card above, so the page fits 1030 by 610 with Apply (#5921).
	float minimumWidth = be_control_look->DefaultItemSpacing() * 15;

	// IPv4
	BGroupView* group4;
	BBox* box4 = _AddressBox("ipv4 box", "IPv4", group4);
	fMode4 = _ModeField(B_TRANSLATE("Configure:"),
		B_TRANSLATE("Automatic (DHCP)"), AF_INET,
		fMode4Menu);
	fAddress4 = new IPAddressControl(AF_INET, B_TRANSLATE("Address:"),
		"address4");
	fMask4 = new IPAddressControl(AF_INET, B_TRANSLATE("Subnet mask:"),
		"mask4");
	fRouter4 = new IPAddressControl(AF_INET, B_TRANSLATE("Router:"),
		"router4");
	BMessage* apply4 = new BMessage(kMsgApply);
	apply4->AddInt32("family", AF_INET);
	fApply4 = new BButton("apply4", B_TRANSLATE("Apply"), apply4);
	BLayoutBuilder::Group<>(group4)
		.AddGrid(u * 12, u * 6)
			.AddMenuField(fMode4, 0, 0, B_ALIGN_RIGHT)
			.AddTextControl(fAddress4, 0, 1, B_ALIGN_RIGHT)
			.AddTextControl(fMask4, 0, 2, B_ALIGN_RIGHT)
			.AddTextControl(fRouter4, 0, 3, B_ALIGN_RIGHT)
			.End()
		.AddStrut(u * 6)
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(fApply4)
			.End()
		.AddGlue();

	// IPv6
	BGroupView* group6;
	BBox* box6 = _AddressBox("ipv6 box", "IPv6", group6);
	fMode6 = _ModeField(B_TRANSLATE("Configure:"),
		B_TRANSLATE("Automatic"), AF_INET6, fMode6Menu);
	fMode6->SetToolTip(B_TRANSLATE("Automatic uses router advertisements "
		"(SLAAC) and DHCPv6."));
	fAddressesLabel = new BStringView("addresses label",
		B_TRANSLATE("Addresses:"));
	fAddressesLabel->SetAlignment(B_ALIGN_RIGHT);
	fAddresses6 = new BGroupView(B_VERTICAL, u * 3);
	fAddresses6->SetViewColor(network_box_fill());
	fAddress6 = new IPAddressControl(AF_INET6, B_TRANSLATE("Address:"),
		"address6");
	fMask6 = new IPAddressControl(AF_INET6, B_TRANSLATE("Netmask:"),
		"mask6");
	fRouter6 = new IPAddressControl(AF_INET6, B_TRANSLATE("Router:"),
		"router6");
	BMessage* apply6 = new BMessage(kMsgApply);
	apply6->AddInt32("family", AF_INET6);
	fApply6 = new BButton("apply6", B_TRANSLATE("Apply"), apply6);
	BLayoutBuilder::Group<>(group6)
		.AddGrid(u * 12, u * 6)
			.AddMenuField(fMode6, 0, 0, B_ALIGN_RIGHT)
			.Add(fAddressesLabel, 0, 1)
			.Add(fAddresses6, 1, 1)
			.AddTextControl(fAddress6, 0, 2, B_ALIGN_RIGHT)
			.AddTextControl(fMask6, 0, 3, B_ALIGN_RIGHT)
			.AddTextControl(fRouter6, 0, 4, B_ALIGN_RIGHT)
			.End()
		.AddStrut(u * 6)
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(fApply6)
			.End()
		.AddGlue();

	// DNS
	BBox* boxDns = _Box("dns box", "DNS", grid);
	fServers = new ValueField("servers");
	fDomain = new ValueField("domain");
	fEditDns = new BButton("edit dns", B_TRANSLATE("Edit…"),
		new BMessage(kMsgEditDns));
	BStringView* serversLabel = new BStringView("servers label",
		B_TRANSLATE("Servers:"));
	BStringView* domainLabel = new BStringView("domain label",
		B_TRANSLATE("Search domain:"));
	serversLabel->SetAlignment(B_ALIGN_RIGHT);
	domainLabel->SetAlignment(B_ALIGN_RIGHT);
	BLayoutBuilder::Grid<>(grid)
		.Add(serversLabel, 0, 0)
		.Add(fServers, 1, 0)
		.Add(fEditDns, 2, 0)
		.Add(domainLabel, 0, 1)
		.Add(fDomain, 1, 1);

	IPAddressControl* fields[] = { fAddress4, fMask4, fRouter4, fAddress6,
		fMask6, fRouter6 };
	for (size_t i = 0; i < sizeof(fields) / sizeof(fields[0]); i++) {
		fields[i]->TextView()->SetExplicitMinSize(
			BSize(minimumWidth, B_SIZE_UNSET));
		fields[i]->TextView()->SetFontAndColor(be_fixed_font);
	}

	// IPv4 and IPv6 are as wide as each other
	BSize half(u * 220, B_SIZE_UNSET);
	box4->SetExplicitMinSize(half);
	box4->SetExplicitPreferredSize(half);
	box6->SetExplicitMinSize(half);
	box6->SetExplicitPreferredSize(half);
	BSize wide(B_SIZE_UNLIMITED, B_SIZE_UNSET);
	box4->SetExplicitMaxSize(wide);
	box6->SetExplicitMaxSize(wide);

	BLayoutBuilder::Group<>(this, B_HORIZONTAL, u * 12)
		.Add(listBox)
		// the glue in a group of its own, or there is another 12 below DNS
		.AddGroup(B_VERTICAL, 0)
			.AddGroup(B_VERTICAL, u * 12)
				.Add(fDeviceBox)
				.AddGroup(B_HORIZONTAL, u * 12)
					.Add(box4, 1)
					.Add(box6, 1)
					.End()
				.Add(boxDns)
				.End()
			.AddGlue()
			.End();
}


ConnectionsView::~ConnectionsView()
{
	delete fTicker;
	if (fModule != NULL)
		fModule->ClearView();
}


BBox*
ConnectionsView::_Box(const char* name, const char* title, BGridView*& grid)
{
	float u = network_unit();
	BBox* box = new FilledBox(name);
	box->SetLabel(new BoxTitle(title));
	grid = new BGridView(u * 12, u * 6);
	grid->SetViewColor(network_box_fill());
	grid->GridLayout()->SetInsets(u * 12, u * 8, u * 12, u * 12);
	grid->GridLayout()->SetColumnWeight(1, 1);
	box->AddChild(grid);
	return box;
}


BBox*
ConnectionsView::_AddressBox(const char* name, const char* title,
	BGroupView*& group)
{
	float u = network_unit();
	BBox* box = new FilledBox(name);
	box->SetLabel(new BoxTitle(title));
	group = new BGroupView(B_VERTICAL, 0);
	group->SetViewColor(network_box_fill());
	group->GroupLayout()->SetInsets(u * 12, u * 8, u * 12, u * 12);
	box->AddChild(group);
	return box;
}


BMenuField*
ConnectionsView::_ModeField(const char* label, const char* automatic,
	int family, BPopUpMenu*& menu)
{
	menu = new BPopUpMenu("mode");
	const char* labels[] = { automatic, B_TRANSLATE("Manual"),
		B_TRANSLATE("Off") };
	for (int32 mode = kModeAuto; mode <= kModeOff; mode++) {
		BMessage* message = new BMessage(kMsgMode);
		message->AddInt32("family", family);
		message->AddInt32("mode", mode);
		menu->AddItem(new BMenuItem(labels[mode], message));
	}
	BMenuField* field = new BMenuField("mode", label, menu);
	field->SetAlignment(B_ALIGN_RIGHT);
	return field;
}


int32
ConnectionsView::_Mode(BPopUpMenu* menu) const
{
	BMenuItem* item = menu->FindMarked();
	int32 mode = kModeAuto;
	if (item != NULL && item->Message() != NULL)
		item->Message()->FindInt32("mode", &mode);
	return mode;
}


void
ConnectionsView::_SetMode(BPopUpMenu* menu, int32 mode)
{
	BMenuItem* item = menu->ItemAt(mode);
	if (item != NULL)
		item->SetMarked(true);
}


void
ConnectionsView::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	fList->SetTarget(this);
	fUp->SetTarget(this);
	fDeskbar->SetTarget(this);
	fMode4Menu->SetTargetForItems(this);
	fMode6Menu->SetTargetForItems(this);
	fApply4->SetTarget(this);
	fApply6->SetTarget(this);
	fEditDns->SetTarget(this);
	fRenegotiate->SetTarget(this);
	Reload();

	BMessage tick(kMsgTick);
	fTicker = new BMessageRunner(BMessenger(this), &tick, 2000000);

	// a card plugged in or out, a cable, an address that changed
	status_t status = start_watching_network(
		B_WATCH_NETWORK_INTERFACE_CHANGES | B_WATCH_NETWORK_LINK_CHANGES,
		this);
	fWatching = status == B_OK;
	if (!fWatching && fModule->Context() != NULL) {
		BString line;
		line.SetToFormat("Connections: start_watching_network: %s",
			strerror(status));
		fModule->Context()->Log(line.String());
	}
}


// The rows are hidden through their layout items after the window is
// shown (docs/STYLE.md).
void
ConnectionsView::AllAttached()
{
	BGroupView::AllAttached();

	// Controls in a filled box paint the window grey by default. The switch
	// sits on the border line, so the box shows through it.
	rgb_color fill = network_box_fill();
	BView* controls[] = { fDeskbar, fMode4, fMode6, fAddress4, fMask4,
		fRouter4, fAddress6, fMask6, fRouter6 };
	for (size_t i = 0; i < sizeof(controls) / sizeof(controls[0]); i++) {
		controls[i]->SetViewColor(fill);
		controls[i]->SetLowColor(fill);
	}

	_ShowSelected();
}


void
ConnectionsView::DetachedFromWindow()
{
	delete fTicker;
	fTicker = NULL;
	if (fWatching) {
		stop_watching_network(this);
		fWatching = false;
	}
	BGroupView::DetachedFromWindow();
}


void
ConnectionsView::Reload()
{
	fDeskbar->SetValue(fModule->Deskbar() ? B_CONTROL_ON : B_CONTROL_OFF);
	ShowProblem(NULL);
	_FillList();
	_ShowSelected();
}


// Only the rows of cards that came or went change; the card that is shown
// stays as it is, with what was typed in it, unless it was taken out.
void
ConnectionsView::SyncList()
{
	for (int32 i = fList->CountItems() - 1; i >= 0; i--) {
		ConnectionItem* row = dynamic_cast<ConnectionItem*>(fList->ItemAt(i));
		if (row != NULL && fModule->Find(row->Name()) == NULL)
			delete fList->RemoveItem(i);
	}
	for (int32 i = 0; i < fModule->CountInterfaces(); i++) {
		const InterfaceSetup& setup = fModule->InterfaceAt(i);
		ConnectionItem* row = dynamic_cast<ConnectionItem*>(
			fList->ItemAt(i));
		if (row != NULL && setup.name == row->Name())
			continue;
		ConnectionItem* item = new ConnectionItem(setup.name,
			kind_of(setup.name));
		item->SetStatus(status_of(setup.name, true),
			is_connected(setup.name));
		fList->AddItem(item, i);
	}

	if (fList->CurrentSelection() < 0) {
		int32 select = -1;
		for (int32 i = 0; i < fModule->CountInterfaces(); i++) {
			if (select < 0 || !is_wireless(fModule->InterfaceAt(i).name)) {
				select = i;
				if (!is_wireless(fModule->InterfaceAt(i).name))
					break;
			}
		}
		if (select >= 0)
			fList->Select(select);
	}
	_ShowLive();
	_UpdateEnabled();
}


void
ConnectionsView::ShowProblem(const char* text)
{
	if (text == NULL)
		text = "";
	if (strcmp(fProblem->Text(), text) == 0)
		return;
	fProblem->SetText(text);
	BFont font(be_plain_font);
	font.SetSize(be_plain_font->Size() * 0.9f);
	rgb_color color = ui_color(B_FAILURE_COLOR);
	fProblem->SetFontAndColor(&font, B_FONT_ALL, &color);
	fProblem->InvalidateLayout();
}


const InterfaceSetup*
ConnectionsView::_Selected() const
{
	return fModule->Find(fSelected);
}


void
ConnectionsView::_FillList()
{
	while (fList->CountItems() > 0)
		delete fList->RemoveItem((int32)0);

	int32 select = -1;
	for (int32 i = 0; i < fModule->CountInterfaces(); i++) {
		const InterfaceSetup& setup = fModule->InterfaceAt(i);
		ConnectionItem* item = new ConnectionItem(setup.name,
			kind_of(setup.name));
		item->SetStatus(status_of(setup.name, true),
			is_connected(setup.name));
		fList->AddItem(item);
		if (setup.name == fSelected)
			select = i;
		else if (select < 0 && !is_wireless(setup.name))
			select = i;
	}
	if (select >= 0)
		fList->Select(select);
}


static void
show_view(BView* view, bool show)
{
	if (show && view->IsHidden(view))
		view->Show();
	else if (!show && !view->IsHidden(view))
		view->Hide();
}


// Manual shows the fields to type in and Apply; automatic and off show
// what the card has. Hide() and Show() once the window is shown
// (docs/STYLE.md); a BTextControl's layout items follow its view.
void
ConnectionsView::_ShowManualRows(const InterfaceSetup& setup)
{
	if (Window() == NULL)
		return;
	bool manual4 = setup.ipv4.mode == kModeManual;
	bool manual6 = setup.ipv6.mode == kModeManual;
	show_view(fApply4, manual4);
	show_view(fAddressesLabel, !manual6);
	show_view(fAddresses6, !manual6);
	show_view(fAddress6, manual6);
	show_view(fMask6, manual6);
	show_view(fApply6, manual6);

	// the fields move a little; draw the page again, or the old label
	// pieces stay where the fields were
	Invalidate();
}


void
ConnectionsView::_ShowSelected()
{
	ConnectionItem* item = dynamic_cast<ConnectionItem*>(
		fList->ItemAt(fList->CurrentSelection()));
	if (item != NULL)
		fSelected = item->Name();
	const InterfaceSetup* setup = _Selected();
	if (item == NULL || setup == NULL) {
		_UpdateEnabled();
		return;
	}

	fUp->SetLabel(kind_of(setup->name));
	fUp->SetValue(setup->up ? B_CONTROL_ON : B_CONTROL_OFF);
	_SetMode(fMode4Menu, setup->ipv4.mode);
	_SetMode(fMode6Menu, setup->ipv6.mode);
	if (setup->ipv4.mode == kModeManual) {
		fAddress4->SetText(setup->ipv4.address);
		fMask4->SetText(setup->ipv4.mask);
		fRouter4->SetText(setup->ipv4.router);
	}
	if (setup->ipv6.mode == kModeManual) {
		fAddress6->SetText(setup->ipv6.address);
		fMask6->SetText(setup->ipv6.mask);
		fRouter6->SetText(setup->ipv6.router);
	}

	_ShowManualRows(*setup);
	_ShowLive();
	_UpdateEnabled();
}


// Only text: this runs every two seconds and never enables a control.
void
ConnectionsView::_ShowLive()
{
	for (int32 i = 0; i < fList->CountItems(); i++) {
		ConnectionItem* row = dynamic_cast<ConnectionItem*>(fList->ItemAt(i));
		if (row == NULL)
			continue;
		row->SetStatus(status_of(row->Name(), true),
			is_connected(row->Name()));
		fList->InvalidateItem(i);
	}

	const InterfaceSetup* setup = _Selected();
	if (setup == NULL)
		return;
	fStatus->SetText(status_of(setup->name, true));
	fHardware->SetText(hardware_of(setup->name));

	BNetworkInterface interface(setup->name);

	// InterfaceView::_Update() of the Network program
	ifreq_stats stats;
	if (interface.GetStats(stats) == B_OK) {
		char buffer[64];
		fSent->SetText(string_for_size(stats.send.bytes, buffer,
			sizeof(buffer)));
		fReceived->SetText(string_for_size(stats.receive.bytes, buffer,
			sizeof(buffer)));
	} else {
		fSent->SetText("-");
		fReceived->SetText("-");
	}

	BNetworkInterfaceAddress address;
	if (setup->ipv4.mode != kModeManual) {
		BString text4, mask4, router4;
		int32 index = interface.FindFirstAddress(AF_INET);
		if (setup->ipv4.mode == kModeAuto && index >= 0
			&& interface.GetAddressAt(index, address) == B_OK) {
			text4 = address.Address().ToString();
			mask4 = address.Mask().ToString();
			BNetworkAddress gateway;
			if (interface.GetDefaultGateway(AF_INET, gateway) == B_OK)
				router4 = gateway.ToString();
		}
		fAddress4->SetText(text4);
		fMask4->SetText(mask4);
		fRouter4->SetText(router4);
	}

	// every IPv6 address of the card, one per line
	while (fAddresses6->CountChildren() > 0) {
		BView* child = fAddresses6->ChildAt(0);
		child->RemoveSelf();
		delete child;
	}
	for (int32 i = 0; setup->ipv6.mode == kModeAuto
			&& i < interface.CountAddresses(); i++) {
		if (interface.GetAddressAt(i, address) != B_OK
			|| address.Address().Family() != AF_INET6)
			continue;
		BString text = address.Address().ToString();
		text << "/" << address.Mask().PrefixLength();
		ValueField* field = new ValueField("address");
		field->SetText(text);
		fAddresses6->GroupLayout()->AddView(field);
	}
	if (setup->ipv6.mode != kModeManual) {
		BString router6;
		BNetworkAddress gateway;
		if (setup->ipv6.mode == kModeAuto
			&& interface.GetDefaultGateway(AF_INET6, gateway) == B_OK)
			router6 = gateway.ToString();
		fRouter6->SetText(router6);
	}

	DnsSetup dns = read_dns();
	fServers->SetText(dns.servers);
	fDomain->SetText(dns.domain);
}


// The Settings window grays and marks what is still enabled on a locked page,
// so this also says, with the lock closed, what an open lock would not enable:
// the fields of an automatic address, and everything of a card when none is
// selected.
void
ConnectionsView::_UpdateEnabled()
{
	SettingsContext* context = fModule->Context();
	bool unlocked = context != NULL && context->AdminChangeAllowed();
	const InterfaceSetup* setup = _Selected();

	r5_admin_enable_locked(fUp, setup != NULL, unlocked);
	r5_admin_enable_locked(fMode4, setup != NULL, unlocked);
	r5_admin_enable_locked(fMode6, setup != NULL, unlocked);

	bool manual4 = setup != NULL && setup->ipv4.mode == kModeManual;
	bool manual6 = setup != NULL && setup->ipv6.mode == kModeManual;
	r5_admin_enable_locked(fAddress4, manual4, unlocked);
	r5_admin_enable_locked(fMask4, manual4, unlocked);
	r5_admin_enable_locked(fRouter4, manual4, unlocked);
	r5_admin_enable_locked(fApply4, manual4, unlocked);
	r5_admin_enable_locked(fAddress6, manual6, unlocked);
	r5_admin_enable_locked(fMask6, manual6, unlocked);
	r5_admin_enable_locked(fRouter6, manual6, unlocked);
	r5_admin_enable_locked(fApply6, manual6, unlocked);

	// For a card that is on and gets its IPv4 address automatically: with a
	// manual or Off IPv4 there is nothing to renegotiate. net_server restarts
	// only IPv4 (DHCP); IPv6 stays as it is.
	r5_admin_enable_locked(fRenegotiate, setup != NULL && setup->up
		&& setup->ipv4.mode == kModeAuto, unlocked);
}


// The first address that is not link-local, as the IPv4 fields show the
// DHCP address.
void
ConnectionsView::_FillManual6(const char* name)
{
	BNetworkInterface interface(name);
	BNetworkInterfaceAddress address;
	for (int32 i = 0; i < interface.CountAddresses(); i++) {
		if (interface.GetAddressAt(i, address) != B_OK
			|| address.Address().Family() != AF_INET6
			|| address.Address().IsEmpty()
			|| address.Address().IsLinkLocal())
			continue;
		fAddress6->SetText(address.Address().ToString());
		fMask6->SetText(address.Mask().ToString());
		break;
	}
	BNetworkAddress gateway;
	if (interface.GetDefaultGateway(AF_INET6, gateway) == B_OK
		&& !gateway.IsEmpty())
		fRouter6->SetText(gateway.ToString());
}


void
ConnectionsView::_ReadFields(int family, AddressSetup& setup) const
{
	if (family == AF_INET) {
		setup.address = fAddress4->Text();
		setup.mask = fMask4->Text();
		setup.router = fRouter4->Text();
	} else {
		setup.address = fAddress6->Text();
		setup.mask = fMask6->Text();
		setup.router = fRouter6->Text();
	}
	setup.address.Trim();
	setup.mask.Trim();
	setup.router.Trim();
}


bool
ConnectionsView::HasTypedAddress() const
{
	const InterfaceSetup* setup = _Selected();
	if (setup == NULL)
		return false;
	// the addresses are compared for kModeManual only
	AddressSetup typed = setup->ipv4;
	_ReadFields(AF_INET, typed);
	if (!(typed == setup->ipv4))
		return true;
	typed = setup->ipv6;
	_ReadFields(AF_INET6, typed);
	return !(typed == setup->ipv6);
}


void
ConnectionsView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgSelect:
		{
			ConnectionItem* item = dynamic_cast<ConnectionItem*>(
				fList->ItemAt(fList->CurrentSelection()));
			if (item != NULL && is_wireless(item->Name())) {
				// Wi-Fi has its own page.
				if (fModule->Context() != NULL)
					fModule->Context()->OpenPage("wifi");
				return;
			}
			if (item != NULL && fSelected != item->Name())
				ShowProblem(NULL);
			_ShowSelected();
			break;
		}

		case kMsgTick:
			_ShowLive();
			break;

		case B_NETWORK_MONITOR:
		{
			int32 opcode;
			if (message->FindInt32("opcode", &opcode) != B_OK)
				break;
			if (opcode == B_NETWORK_INTERFACE_ADDED
				|| opcode == B_NETWORK_INTERFACE_REMOVED) {
				fModule->RefreshInterfaces();
				SyncList();
			} else if (opcode == B_NETWORK_INTERFACE_CHANGED
				|| opcode == B_NETWORK_DEVICE_LINK_CHANGED)
				_ShowLive();
			break;
		}

		case kMsgDeskbar:
			fModule->UserEditedDeskbar(fDeskbar->Value() == B_CONTROL_ON);
			fDeskbar->SetValue(fModule->Deskbar() ? B_CONTROL_ON
				: B_CONTROL_OFF);
			break;

		case kMsgRefreshPage:
			Reload();
			break;

		case kMsgRenegotiate:
		{
			const InterfaceSetup* current = _Selected();
			if (current == NULL)
				break;
			fModule->Renegotiate(current->name);
			_ShowLive();
			break;
		}

		case kMsgUp:
		{
			const InterfaceSetup* current = _Selected();
			if (current == NULL)
				break;
			InterfaceSetup setup = *current;
			setup.up = fUp->Value() == B_CONTROL_ON;
			if (setup.up)
				setup.disabled = false;
			fModule->UserEdited(setup, true);
			_ShowSelected();
			break;
		}

		case kMsgMode:
		{
			const InterfaceSetup* current = _Selected();
			int32 family;
			int32 mode;
			if (current == NULL || message->FindInt32("family", &family) != B_OK
				|| message->FindInt32("mode", &mode) != B_OK)
				break;
			InterfaceSetup setup = *current;
			AddressSetup& address = family == AF_INET ? setup.ipv4 : setup.ipv6;
			if (mode == kModeManual) {
				// start from what the card has now, nothing is applied yet
				if (family == AF_INET6)
					_FillManual6(setup.name);
				_ReadFields(family, address);
				address.mode = kModeManual;
				fModule->UserEdited(setup, false);
				_SetMode(family == AF_INET ? fMode4Menu : fMode6Menu, mode);
				_ShowManualRows(setup);
				_UpdateEnabled();
				break;
			}
			address = AddressSetup();
			address.mode = mode;
			fModule->UserEdited(setup, true);
			_ShowSelected();
			break;
		}

		case kMsgApply:
		{
			const InterfaceSetup* current = _Selected();
			int32 family;
			if (current == NULL || message->FindInt32("family", &family) != B_OK)
				break;
			InterfaceSetup setup = *current;
			AddressSetup& address = family == AF_INET ? setup.ipv4 : setup.ipv6;
			_ReadFields(family, address);
			address.mode = kModeManual;

			// nothing is applied while a field is wrong; the field is
			// marked and the line says why
			BString problem;
			int32 field;
			if (!check_address(family, address, problem, field)) {
				bool ipv4 = family == AF_INET;
				IPAddressControl* wrong = field == kFieldMask
					? (ipv4 ? fMask4 : fMask6)
					: field == kFieldRouter ? (ipv4 ? fRouter4 : fRouter6)
					: (ipv4 ? fAddress4 : fAddress6);
				wrong->MarkAsInvalid(true);
				wrong->MakeFocus(true);
				ShowProblem(problem);
				break;
			}
			fModule->UserEdited(setup, true);
			_ShowSelected();
			break;
		}

		case kMsgEditDns:
		{
			DnsWindow* window = new DnsWindow(read_dns(), BMessenger(this));
			window->Show();
			break;
		}

		case kMsgDnsChosen:
		{
			DnsSetup dns;
			const char* text;
			message->FindBool("manual", &dns.manual);
			if (message->FindString("servers", &text) == B_OK)
				dns.servers = text;
			if (message->FindString("domain", &text) == B_OK)
				dns.domain = text;
			dns.servers.Trim();
			dns.domain.Trim();
			fModule->UserEditedDns(dns);
			_ShowLive();
			break;
		}

		default:
			BGroupView::MessageReceived(message);
			break;
	}
}


// #pragma mark - ConnectionsModule


ConnectionsModule::ConnectionsModule()
	:
	fContext(NULL),
	fView(NULL),
	fDeskbar(true),
	fDeskbarOpened(true)
{
}


BView*
ConnectionsModule::CreateView(SettingsContext* context, BRect frame)
{
	(void)frame;
	fContext = context;
	fView = new ConnectionsView(this);
	return fView;
}


const InterfaceSetup*
ConnectionsModule::Find(const char* name) const
{
	for (size_t i = 0; i < fCurrent.size(); i++) {
		if (fCurrent[i].name == name)
			return &fCurrent[i];
	}
	return NULL;
}


static void
read_interfaces(std::vector<InterfaceSetup>& setups)
{
	setups.clear();
	BNetworkRoster& roster = BNetworkRoster::Default();
	BNetworkInterface interface;
	uint32 cookie = 0;
	while (roster.GetNextInterface(&cookie, interface) == B_OK) {
		if ((interface.Flags() & IFF_LOOPBACK) != 0)
			continue;
		InterfaceSetup setup;
		setup.name = interface.Name();
		setup.up = (interface.Flags() & IFF_UP) != 0;
		setup.disabled = read_disabled(setup.name);
		setup.ipv4 = read_address(setup.name, AF_INET);
		setup.ipv6 = read_address(setup.name, AF_INET6);
		setups.push_back(setup);
	}
}


// The entry of `name` in `from`, or `fresh` for a card that is new.
static const InterfaceSetup&
kept_or(const std::vector<InterfaceSetup>& from, const InterfaceSetup& fresh)
{
	for (size_t i = 0; i < from.size(); i++) {
		if (from[i].name == fresh.name)
			return from[i];
	}
	return fresh;
}


status_t
ConnectionsModule::LoadSettings(SettingsContext* context)
{
	fContext = context;
	read_interfaces(fCurrent);
	fActive = fCurrent;
	fOpened = fCurrent;
	fDns = read_dns();
	fDnsOpened = fDns;
	fDeskbar = BDeskbar().HasItem("NetworkStatus");
	fDeskbarOpened = fDeskbar;

	if (fView != NULL)
		fView->Reload();
	return B_OK;
}


// Applied in UserEdited(), as Display does.
status_t
ConnectionsModule::SaveSettings(SettingsContext* context)
{
	(void)context;
	return B_OK;
}


status_t
ConnectionsModule::_Apply(const InterfaceSetup& from, const InterfaceSetup& to)
{
	status_t status = B_OK;
	const bool enable = from.disabled && !to.disabled && to.up;
	if (from.disabled != to.disabled && !enable)
		status = apply_disabled(to.name, to.disabled);
	if (status == B_OK && (enable || from.up != to.up))
		status = apply_up(to.name, to.up);
	if (status == B_OK && from.ipv4 != to.ipv4)
		status = apply_address(to.name, AF_INET, to.ipv4);
	if (status == B_OK && from.ipv6 != to.ipv6)
		status = apply_address(to.name, AF_INET6, to.ipv6);
	if (status != B_OK && fContext != NULL) {
		BString line;
		line.SetToFormat("Connections: %s: %s", to.name.String(),
			strerror(status));
		fContext->Log(line.String());
	}
	return status;
}


// A failure shows on the page in words; success clears the line.
void
ConnectionsModule::_Report(status_t status, const char* format)
{
	if (fView == NULL)
		return;
	if (status == B_OK)
		fView->ShowProblem(NULL);
	else
		fView->ShowProblem(error_line(format, status));
}


// Every list keeps its entries for the cards that stay, in the order of
// the roster; a card that is new starts as it is configured, and a card
// that is gone leaves all three, so Revert does not touch it.
void
ConnectionsModule::RefreshInterfaces()
{
	std::vector<InterfaceSetup> found;
	read_interfaces(found);
	std::vector<InterfaceSetup> current;
	std::vector<InterfaceSetup> active;
	std::vector<InterfaceSetup> opened;
	for (size_t i = 0; i < found.size(); i++) {
		current.push_back(kept_or(fCurrent, found[i]));
		active.push_back(kept_or(fActive, found[i]));
		opened.push_back(kept_or(fOpened, found[i]));
	}
	fCurrent = current;
	fActive = active;
	fOpened = opened;
	_Changed();
}


void
ConnectionsModule::_Changed()
{
	if (fContext != NULL)
		fContext->NotifyChanged(Identifier());
}


bool
ConnectionsModule::CanRemakePage(BView* page) const
{
	(void)page;
	return fView == NULL || !fView->HasTypedAddress();
}


void
ConnectionsModule::UserEdited(const InterfaceSetup& setup, bool apply)
{
	for (size_t i = 0; i < fCurrent.size(); i++) {
		if (fCurrent[i].name != setup.name)
			continue;
		fCurrent[i] = setup;
		if (apply && fContext != NULL && fContext->AdminChangeAllowed()) {
			status_t status = _Apply(fActive[i], setup);
			if (status == B_OK)
				fActive[i] = setup;
			_Report(status, B_TRANSLATE("Couldn't apply the change: "
				"%error%."));
		}
		break;
	}
	_Changed();
}


void
ConnectionsModule::UserEditedDeskbar(bool show)
{
	if (fContext != NULL && fContext->AdminChangeAllowed()) {
		status_t status = apply_deskbar(show);
		if (status == B_OK)
			fDeskbar = show;
		_Report(status, B_TRANSLATE("Couldn't change the Deskbar icon: "
			"%error%."));
	}
	_Changed();
}


// net_server restarts the card's IPv4 auto configuration (DHCP), as
// `ifconfig <card> auto-config`; IPv6 keeps running as it is.
void
ConnectionsModule::Renegotiate(const char* name)
{
	if (fContext == NULL || !fContext->AdminChangeAllowed())
		return;
	BNetworkInterface interface(name);
	status_t status = interface.AutoConfigure(AF_INET);
	if (status != B_OK) {
		BString line;
		line.SetToFormat("Connections: renegotiate %s: %s", name,
			strerror(status));
		fContext->Log(line.String());
	}
	_Report(status, B_TRANSLATE("Couldn't renegotiate: %error%."));
}


void
ConnectionsModule::UserEditedDns(const DnsSetup& dns)
{
	fDns = dns;
	if (fContext != NULL && fContext->AdminChangeAllowed()) {
		status_t status = apply_dns(dns);
		if (status != B_OK) {
			BString line;
			line.SetToFormat("Connections: resolv.conf: %s", strerror(status));
			fContext->Log(line.String());
		}
		_Report(status, B_TRANSLATE("Couldn't save the DNS servers: "
			"%error%."));
	}
	_Changed();
}


status_t
ConnectionsModule::RevertSettings(SettingsContext* context)
{
	fContext = context;
	if (context == NULL || !context->AdminChangeAllowed())
		return B_PERMISSION_DENIED;

	status_t result = B_OK;
	for (size_t i = 0; i < fActive.size() && i < fOpened.size(); i++) {
		if (fActive[i] == fOpened[i])
			continue;
		status_t status = _Apply(fActive[i], fOpened[i]);
		if (status != B_OK)
			result = status;
	}
	if (fDns != fDnsOpened) {
		status_t status = apply_dns(fDnsOpened);
		if (status != B_OK)
			result = status;
	}
	if (fDeskbar != fDeskbarOpened && apply_deskbar(fDeskbarOpened) == B_OK)
		fDeskbar = fDeskbarOpened;
	fCurrent = fOpened;
	fActive = fOpened;
	fDns = fDnsOpened;
	if (fView != NULL)
		fView->Reload();
	_Changed();
	return result;
}


bool
ConnectionsModule::IsModified() const
{
	for (size_t i = 0; i < fCurrent.size() && i < fOpened.size(); i++) {
		if (fCurrent[i] != fOpened[i])
			return true;
	}
	return fDns != fDnsOpened || fDeskbar != fDeskbarOpened;
}


bool
ConnectionsModule::CanApplyDefaults() const
{
	InterfaceSetup factory;
	for (size_t i = 0; i < fCurrent.size(); i++) {
		if (fCurrent[i] != factory)
			return true;
	}
	return fDns.manual;
}


// Automatic IPv4 and IPv6, every card on, DNS from the network.
status_t
ConnectionsModule::ApplyDefaults(SettingsContext* context)
{
	fContext = context;
	if (context == NULL || !context->AdminChangeAllowed())
		return B_PERMISSION_DENIED;

	status_t result = B_OK;
	for (size_t i = 0; i < fCurrent.size(); i++) {
		InterfaceSetup factory;
		factory.name = fCurrent[i].name;
		fCurrent[i] = factory;
		if (fActive[i] == factory)
			continue;
		status_t status = _Apply(fActive[i], factory);
		if (status != B_OK)
			result = status;
		fActive[i] = factory;
	}
	if (fDns.manual) {
		DnsSetup network;
		status_t status = apply_dns(network);
		if (status != B_OK)
			result = status;
		fDns = network;
	}
	if (fView != NULL)
		fView->Reload();
	_Changed();
	return result;
}


// The add-on settings_connections (distro/settings/ModuleAPI.md): every
// Settings page is an add-on of its own.
extern "C" _EXPORT int32
settings_api_version()
{
	return kSettingsApiVersion;
}


extern "C" _EXPORT SettingsModule*
instantiate_settings_module()
{
	return new ConnectionsModule();
}
