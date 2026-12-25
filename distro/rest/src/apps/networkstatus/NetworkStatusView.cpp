/*
 * Copyright 2006-2013, Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Dario Casalinuovo
 *		Axel Dörfler, axeld@pinc-software.de
 *		Rene Gollent, rene@gollent.com
 *		Hugo Santos, hugosantos@gmail.com
 */

/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */



#include "NetworkStatusView.h"

#include <algorithm>
#include <set>
#include <vector>

#include <arpa/inet.h>
#include <net/if.h>
#include <stdio.h>
#include <stdlib.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/sockio.h>
#include <unistd.h>

#include <AboutWindow.h>
#include <Alert.h>
#include <Application.h>
#include <Catalog.h>
#include <ControlLook.h>
#include <Bitmap.h>
#include <Deskbar.h>
#include <Dragger.h>
#include <Drivers.h>
#include <IconUtils.h>
#include <Locale.h>
#include <MenuItem.h>
#include <MessageRunner.h>
#include <NetworkInterface.h>
#include <NetworkRoster.h>
#include <PopUpMenu.h>
#include <Resources.h>
#include <Roster.h>
#include <String.h>
#include <TextView.h>

#include "NetworkStatus.h"
#include "NetworkStatusIcons.h"
#include "RadioView.h"
#include "WirelessNetworkMenuItem.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <new>
#include <OS.h>
#include <syslog.h>
#include <R5WiFi.h>
#include <R5Icons.h>
#include <R5UI.h>
#include <R5WiFiGlyphs.h>
#include <R5WiFiNetworkList.h>
// SPDX-SnippetEnd


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "NetworkStatusView"


static const char *kStatusDescriptions[] = {
	B_TRANSLATE("Unknown"),
	B_TRANSLATE("No link"),
	B_TRANSLATE("No stateful configuration"),
	B_TRANSLATE("Configuring"),
	B_TRANSLATE("Connected")
};

extern "C" _EXPORT BView *instantiate_deskbar_item(float maxWidth, float maxHeight);


const uint32 kMsgShowConfiguration = 'shcf';
const uint32 kMsgOpenNetworkPreferences = 'onwp';
const uint32 kMsgJoinNetwork = 'join';

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
struct DeskbarJoin {
	BString			device;
	BString			name;
	wireless_network	network;
};

static status_t
deskbar_join(void* arg)
{
	DeskbarJoin* join = static_cast<DeskbarJoin*>(arg);
	static int32 sOpen = 0;
	if (atomic_add(&sOpen, 1) != 0) {
		atomic_add(&sOpen, -1);
		delete join;
		return B_OK;
	}
	uint32 authentication = join->network.authentication_mode;
	int32 bars = (int32)join->network.signal_strength * 4 / 100;
	if (bars > 4)
		bars = 4;
	BString subtitle;
	r5_wifi_connect_subtitle(subtitle, authentication, bars, NULL);
	status_t status = r5_wifi_connect_dialog(join->device.String(),
		join->name.String(), subtitle.String(), authentication, bars);
	atomic_add(&sOpen, -1);
	if (status != B_OK && status != B_CANCELED && status != B_BUSY) {
		BString text = B_TRANSLATE(
			"Could not join or remember the wireless network:\n");
		text << strerror(status);
		BAlert* alert = new BAlert(join->name.String(), text.String(),
			B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL, B_STOP_ALERT);
		alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
		alert->Go(NULL);
	}
	delete join;
	return B_OK;
}
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
const uint32 kMsgDisconnectWifi = 'wfdc';

// A list older than this is looked for again when the menu opens.
static const bigtime_t kMenuScanMaxAge = 30000000;
static bigtime_t sMenuScanRequested = 0;

struct DeskbarWifiRequest {
	BString			device;
	BString			name;
};


/*!	Leaves the network on its own thread: net_server and the supplicant
	answer slowly, and the Deskbar must not wait for them. The same leave
	request as Disconnect on the Wi-Fi page in Settings (kMsgLeaveNetwork).
*/
static status_t
deskbar_leave(void* arg)
{
	DeskbarWifiRequest* leave = static_cast<DeskbarWifiRequest*>(arg);
	static int32 sLeaving = 0;
	if (atomic_add(&sLeaving, 1) != 0) {
		atomic_add(&sLeaving, -1);
		delete leave;
		return B_OK;
	}
	BNetworkDevice device(leave->device.String());
	status_t status = device.LeaveNetwork(leave->name.String());
	atomic_add(&sLeaving, -1);
	if (status != B_OK) {
		BString text = B_TRANSLATE(
			"Could not disconnect from the wireless network:\n");
		text << strerror(status);
		BAlert* alert = new BAlert(leave->name.String(), text.String(),
			B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL, B_STOP_ALERT);
		alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
		alert->Go(NULL);
	}
	delete leave;
	return B_OK;
}


//!	Asks the adapter for a new scan without waiting for it.
static status_t
deskbar_scan(void* arg)
{
	DeskbarWifiRequest* scan = static_cast<DeskbarWifiRequest*>(arg);
	BNetworkDevice device(scan->device.String());
	status_t status = device.Scan(false, false);
	syslog(LOG_INFO, "deskbar: scan on %s: %s", scan->device.String(),
		strerror(status));
	delete scan;
	return B_OK;
}


/*!	Requests a scan when the adapter is on, as the Wi-Fi page in Settings
	does while it is open (WiFiController). Nothing else scans after a
	disconnect, so without this the menu stayed empty. Returns true when a
	scan was requested.
*/
static bool
deskbar_request_scan(const BString& deviceName, bool listEmpty)
{
	BNetworkInterface interface(deviceName.String());
	if ((interface.Flags() & IFF_UP) == 0) {
		// Scanning would bring the radio back up
		syslog(LOG_INFO, "deskbar: scan on %s: not asked, the interface is"
			" down", deviceName.String());
		return false;
	}
	bigtime_t now = system_time();
	if (!listEmpty && sMenuScanRequested != 0
		&& now - sMenuScanRequested < kMenuScanMaxAge) {
		return false;
	}
	if (listEmpty && sMenuScanRequested != 0
		&& now - sMenuScanRequested < kMenuScanMaxAge / 10) {
		// Requested a moment ago and still running
		return true;
	}

	DeskbarWifiRequest* scan = new(std::nothrow) DeskbarWifiRequest;
	if (scan == NULL)
		return false;
	scan->device = deviceName;
	thread_id thread = spawn_thread(deskbar_scan, "wifi scan",
		B_NORMAL_PRIORITY, scan);
	if (thread < 0) {
		delete scan;
		return false;
	}
	sMenuScanRequested = now;
	resume_thread(thread);
	return true;
}
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
const uint32 kMsgOpenWifi = 'wifi';
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT


/*!	Adds the networks of \a deviceName to \a menu at \a index, one row per
	name, strongest first, and returns the items it added. With none it adds
	one disabled line: "Searching…" when \a mayScan asked the adapter for a
	scan, otherwise "no wireless networks found".
*/
static std::vector<BMenuItem*>
add_wireless_networks(BMenu* menu, int32 index, const BString& deviceName,
	bool mayScan)
{
	BNetworkDevice device(deviceName.String());
	std::set<BNetworkAddress> associated;
	BNetworkAddress address;
	uint32 cookie = 0;
	while (device.GetNextAssociatedNetwork(cookie, address) == B_OK)
		associated.insert(address);

	uint32 networksCount = 0;
	wireless_network* networks = NULL;
	device.GetNetworks(networks, networksCount);

	// Sort only the networks: the menu also holds the Wi-Fi settings
	// item and the current network, and CompareSignalStrength() reads
	// every item it is given as a WirelessNetworkMenuItem.
	// A scan returns one entry per access point, so a mesh or a router
	// on 2.4 and 5 GHz showed up several times. Group by name, as the
	// Wi-Fi page in Settings does (<R5WiFiNetworkList.h>): one row per
	// network, its strongest access point, hidden names left out.
	const char* connectedName = NULL;
	for (uint32 i = 0; i < networksCount; i++) {
		if (associated.find(networks[i].address) != associated.end()) {
			connectedName = networks[i].name;
			break;
		}
	}
	std::vector<WirelessNetworkGroup> groups
		= GroupWirelessNetworks(networks, networksCount, connectedName);

	std::vector<BMenuItem*> networkItems;
	for (size_t i = 0; i < groups.size(); i++) {
		const wireless_network& network = groups[i].network;
		BMessage* message = new BMessage(kMsgJoinNetwork);
		message->AddString("device", deviceName);
		message->AddString("name", network.name);
		message->AddFlat("address", &network.address);

		BMenuItem* item = new WirelessNetworkMenuItem(network, message);
		if (groups[i].connected)
			item->SetMarked(true);
		networkItems.push_back(item);
	}
	delete[] networks;

	std::stable_sort(networkItems.begin(), networkItems.end(),
		[](const BMenuItem* a, const BMenuItem* b) {
			return WirelessNetworkMenuItem::CompareSignalStrength(a, b) < 0;
		});

	// The menu only reads the adapter's list. Ask for a new one when it
	// is empty or old; WirelessMenu fills it in when the scan is done.
	bool searching = mayScan
		&& deskbar_request_scan(deviceName, networkItems.empty());

	if (networkItems.empty()) {
		BMenuItem* item = new BMenuItem(searching
			? B_TRANSLATE("Searching for networks" B_UTF8_ELLIPSIS)
			: B_TRANSLATE("<no wireless networks found>"), NULL);
		item->SetEnabled(false);
		networkItems.push_back(item);
	}

	for (size_t i = 0; i < networkItems.size(); i++)
		menu->AddItem(networkItems[i], index + (int32)i);
	return networkItems;
}


/*!	The Deskbar's network menu. While it is open it watches the wireless
	adapter, as the Wi-Fi page's WiFiController does, and when a scan is
	done (B_NETWORK_WLAN_SCANNED) it replaces its network rows with the new
	list. A BMenu may add and remove items while it is shown: it lays itself
	out again under its window's lock, which MessageReceived() holds.
*/
class WirelessMenu : public BPopUpMenu {
public:
								WirelessMenu(const BMessenger& target);

			void				SetNetworks(const BString& device,
									const std::vector<BMenuItem*>& items);

	virtual	void				AttachedToWindow();
	virtual	void				DetachedFromWindow();
	virtual	void				MessageReceived(BMessage* message);

private:
			bool				_IsOurs(const char* interface) const;
			void				_Refill();

			BMessenger			fTarget;
			BString				fDevice;
			std::vector<BMenuItem*> fItems;
			bool				fWatching;
};


WirelessMenu::WirelessMenu(const BMessenger& target)
	:
	BPopUpMenu(B_EMPTY_STRING, false, false),
	fTarget(target),
	fWatching(false)
{
}


void
WirelessMenu::SetNetworks(const BString& device,
	const std::vector<BMenuItem*>& items)
{
	fDevice = device;
	fItems = items;
}


void
WirelessMenu::AttachedToWindow()
{
	BPopUpMenu::AttachedToWindow();
	if (!fDevice.IsEmpty() && !fWatching) {
		fWatching = start_watching_network(B_WATCH_NETWORK_WLAN_CHANGES,
			this) == B_OK;
	}
}


void
WirelessMenu::DetachedFromWindow()
{
	if (fWatching) {
		stop_watching_network(this);
		fWatching = false;
	}
	BPopUpMenu::DetachedFromWindow();
}


void
WirelessMenu::MessageReceived(BMessage* message)
{
	if (message->what == B_NETWORK_MONITOR) {
		if (message->GetInt32("opcode", 0) == B_NETWORK_WLAN_SCANNED
			&& _IsOurs(message->GetString("interface", ""))) {
			_Refill();
		}
		return;
	}
	BPopUpMenu::MessageReceived(message);
}


/*!	The kernel names the adapter without "/dev/" (WiFiController::
	MessageReceived() matches it the same way).
*/
bool
WirelessMenu::_IsOurs(const char* interface) const
{
	int32 length = (int32)strlen(interface);
	if (length == 0 || fDevice.IsEmpty())
		return false;
	int32 at = fDevice.FindLast(interface);
	return at >= 0 && at + length == fDevice.Length()
		&& (at == 0 || fDevice.ByteAt(at - 1) == '/');
}


void
WirelessMenu::_Refill()
{
	if (fItems.empty())
		return;
	int32 index = IndexOf(fItems[0]);
	if (index < 0)
		return;

	for (size_t i = 0; i < fItems.size(); i++) {
		if (RemoveItem(fItems[i]))
			delete fItems[i];
	}

	// No new scan from here: this is the answer to one.
	fItems = add_wireless_networks(this, index, fDevice, false);
	for (size_t i = 0; i < fItems.size(); i++)
		fItems[i]->SetTarget(fTarget);
	syslog(LOG_INFO, "deskbar: scan on %s done, %zu rows in the open menu",
		fDevice.String(), fItems.size());
}
// SPDX-SnippetEnd

const uint32 kMinIconWidth = 16;
const uint32 kMinIconHeight = 16;


//	#pragma mark - NetworkStatusView


NetworkStatusView::NetworkStatusView(BRect frame, int32 resizingMode,
		bool inDeskbar)
	: BView(frame, kDeskbarItemName, resizingMode,
		B_WILL_DRAW | B_TRANSPARENT_BACKGROUND | B_FRAME_EVENTS),
	fInDeskbar(inDeskbar),
	fWirelessBars(0)
{
	_Init();

	if (!inDeskbar) {
		// we were obviously added to a standard window - let's add a dragger
		frame.OffsetTo(B_ORIGIN);
		frame.top = frame.bottom - 7;
		frame.left = frame.right - 7;
		BDragger* dragger = new BDragger(frame, this,
			B_FOLLOW_RIGHT | B_FOLLOW_BOTTOM);
		AddChild(dragger);
	} else
		_Update();
}


NetworkStatusView::NetworkStatusView(BMessage* archive)
	: BView(archive),
	fInDeskbar(false),
	fWirelessBars(0)
{
	app_info info;
	if (be_app->GetAppInfo(&info) == B_OK
		&& !strcasecmp(info.signature, "application/x-vnd.Be-TSKB"))
		fInDeskbar = true;

	_Init();
}


NetworkStatusView::~NetworkStatusView()
{
}


void
NetworkStatusView::_Init()
{
	for (int i = 0; i < kStatusCount; i++) {
		fTrayIcons[i] = NULL;
		fNotifyIcons[i] = NULL;
	}

	_UpdateBitmaps();
}


void
NetworkStatusView::_UpdateBitmaps()
{
	for (int i = 0; i < kStatusCount; i++) {
		delete fTrayIcons[i];
		delete fNotifyIcons[i];
		fTrayIcons[i] = NULL;
		fNotifyIcons[i] = NULL;
	}

	image_info info;
	if (our_image(info) != B_OK)
		return;

	BFile file(info.name, B_READ_ONLY);
	if (file.InitCheck() < B_OK)
		return;

	BResources resources(&file);
#ifdef HAIKU_TARGET_PLATFORM_HAIKU
	if (resources.InitCheck() < B_OK)
		return;
#endif

	for (int i = 0; i < kStatusCount; i++) {
		const void* data = NULL;
		size_t size;
		data = resources.LoadResource(B_VECTOR_ICON_TYPE,
			kNetworkStatusNoDevice + i, &size);
		if (data != NULL) {
			// Scale main tray icon
			BBitmap* trayIcon = new BBitmap(Bounds(), B_RGBA32);
			if (trayIcon->InitCheck() == B_OK
				&& BIconUtils::GetVectorIcon((const uint8 *)data,
					size, trayIcon) == B_OK) {
				fTrayIcons[i] = trayIcon;
			} else
				delete trayIcon;

			// Scale notification icon
			BBitmap* notifyIcon
				= new BBitmap(BRect(B_ORIGIN, be_control_look->ComposeIconSize(32)), B_RGBA32);
			if (notifyIcon->InitCheck() == B_OK
				&& BIconUtils::GetVectorIcon((const uint8 *)data,
					size, notifyIcon) == B_OK) {
				fNotifyIcons[i] = notifyIcon;
			} else
				delete notifyIcon;
		}
	}
}


void
NetworkStatusView::_Quit()
{
	if (fInDeskbar) {
		BDeskbar deskbar;
		deskbar.RemoveItem(kDeskbarItemName);
	} else
		be_app->PostMessage(B_QUIT_REQUESTED);
}


NetworkStatusView*
NetworkStatusView::Instantiate(BMessage* archive)
{
	if (!validate_instantiation(archive, "NetworkStatusView"))
		return NULL;

	return new NetworkStatusView(archive);
}


status_t
NetworkStatusView::Archive(BMessage* archive, bool deep) const
{
	status_t status = BView::Archive(archive, deep);
	if (status == B_OK)
		status = archive->AddString("add_on", kSignature);
	if (status == B_OK)
		status = archive->AddString("class", "NetworkStatusView");

	return status;
}


void
NetworkStatusView::AttachedToWindow()
{
	BView::AttachedToWindow();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	fTrayLook = r5_deskbar_tray_look();
// SPDX-SnippetEnd

	SetViewColor(B_TRANSPARENT_COLOR);

	start_watching_network(
		B_WATCH_NETWORK_INTERFACE_CHANGES | B_WATCH_NETWORK_LINK_CHANGES, this);

	_Update();
}


void
NetworkStatusView::DetachedFromWindow()
{
	stop_watching_network(this);
}


void
NetworkStatusView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case B_NETWORK_MONITOR:
			_Update();
			break;

		case kMsgShowConfiguration:
			_ShowConfiguration(message);
			break;

		case kMsgOpenNetworkPreferences:
			_OpenNetworksPreferences();
			break;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		case kMsgOpenWifi:
		{
			// The Wi-Fi page in Settings (libr5wifi.so)
			r5_settings_open_page("wifi");
			break;
		}

// SPDX-SnippetEnd
		case kMsgJoinNetwork:
		{
			const char* deviceName;
			const char* name;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// R5OS removed the Haiku lines that were here.
// SPDX-SnippetEnd
			if (message->FindString("device", &deviceName) == B_OK
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
				&& message->FindString("name", &name) == B_OK) {
// SPDX-SnippetEnd
				BNetworkDevice device(deviceName);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
				wireless_network network;
				if (device.GetNetwork(name, network) != B_OK) {
					strlcpy(network.name, name, sizeof(network.name));
					network.authentication_mode
						= B_NETWORK_AUTHENTICATION_WPA2;
				}
				DeskbarJoin* join = new(std::nothrow) DeskbarJoin;
				if (join == NULL)
					break;
				join->device = deviceName;
				join->name = name;
				join->network = network;
				thread_id thread = spawn_thread(deskbar_join, "wifi join",
					B_NORMAL_PRIORITY, join);
				if (thread < 0) {
					delete join;
					break;
				}
				resume_thread(thread);
// SPDX-SnippetEnd
			}
			break;
		}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		case kMsgDisconnectWifi:
		{
			const char* deviceName;
			const char* name;
			if (message->FindString("device", &deviceName) != B_OK
				|| message->FindString("name", &name) != B_OK) {
				break;
			}
			DeskbarWifiRequest* leave = new(std::nothrow) DeskbarWifiRequest;
			if (leave == NULL)
				break;
			leave->device = deviceName;
			leave->name = name;
			thread_id thread = spawn_thread(deskbar_leave, "wifi leave",
				B_NORMAL_PRIORITY, leave);
			if (thread < 0) {
				delete leave;
				break;
			}
			resume_thread(thread);
			break;
		}

// SPDX-SnippetEnd
		case B_ABOUT_REQUESTED:
			_AboutRequested();
			break;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		case R5_DESKBAR_TRAY_STYLE_CHANGED:
			// its own copy (external review, 23 Nov 2026)
			r5_tray_look_update(&fTrayLook, message);
			Invalidate();
			break;

// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		case B_SCREEN_CHANGED:
			// sharp for the scale the desktop has now
			_UpdateBitmaps();
			Invalidate();
			BView::MessageReceived(message);
			break;

// SPDX-SnippetEnd
		case B_QUIT_REQUESTED:
			_Quit();
			break;

		default:
			BView::MessageReceived(message);
			break;
	}
}


void
NetworkStatusView::FrameResized(float width, float height)
{
	_UpdateBitmaps();
	Invalidate();
}


void
NetworkStatusView::Draw(BRect updateRect)
{
	int32 status = kStatusUnknown;
	for (std::map<BString, int32>::const_iterator it
		= fInterfaceStatuses.begin(); it != fInterfaceStatuses.end(); ++it) {
		if (it->second > status)
			status = it->second;
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// Default (R5) Deskbar: one-colour line symbols (docs/ICONS.md, "Tray
	// symbols"): the Wi-Fi arcs that are lit, or the wired network with a
	// slash when it is down
	if (fTrayLook.style == R5_TRAY_STYLE_SYMBOLS) {
		rgb_color color = fTrayLook.color;
		BRect frame = Bounds();
		if (fWirelessInterface.Length() > 0) {
			int32 wifiStatus = kStatusUnknown;
			std::map<BString, int32>::const_iterator found
				= fInterfaceStatuses.find(fWirelessInterface);
			if (found != fInterfaceStatuses.end())
				wifiStatus = found->second;
			int32 level = 0;
			if (wifiStatus == kStatusReady)
				level = std::max((int32)1, std::min((int32)4, fWirelessBars));
			else if (wifiStatus == kStatusConnecting
				|| wifiStatus == kStatusLinkNoConfig)
				level = 1;
			r5_level_glyph_draw(this, R5_LEVEL_WIFI, frame, level, color,
				ViewColor(), R5_LEVEL_STYLE_NORMAL);
		} else {
			r5_glyph_draw(this, status == kStatusReady ? R5_GLYPH_NETWORK
				: R5_GLYPH_NETWORK_OFF, frame, color);
		}
		return;
	}

	// With a Wi-Fi adapter the tray shows the Wi-Fi arcs (the same glyph as
	// the WiFi program), whatever else is connected; otherwise the wired
	// network icon.
	if (fWirelessInterface.Length() > 0) {
		int32 wifiStatus = kStatusUnknown;
		std::map<BString, int32>::const_iterator found
			= fInterfaceStatuses.find(fWirelessInterface);
		if (found != fInterfaceStatuses.end())
			wifiStatus = found->second;
		tray_glyph_state state = TRAY_GLYPH_DISCONNECTED;
		int32 bars = 0;
		if (wifiStatus == kStatusReady) {
			state = TRAY_GLYPH_CONNECTED;
			bars = fWirelessBars;
		} else if (wifiStatus == kStatusConnecting
			|| wifiStatus == kStatusLinkNoConfig) {
			state = TRAY_GLYPH_CONNECTING;
			bars = 2;
		}
		DrawWiFiTrayIcon(this, Bounds(), bars, state, LowColor());
		return;
	}
// SPDX-SnippetEnd

	if (fTrayIcons[status] == NULL)
		return;

	SetDrawingMode(B_OP_ALPHA);
	DrawBitmap(fTrayIcons[status]);
	SetDrawingMode(B_OP_COPY);
}


void
NetworkStatusView::_ShowConfiguration(BMessage* message)
{
	const char* name;
	if (message->FindString("interface", &name) != B_OK)
		return;

	BNetworkInterface networkInterface(name);
	if (!networkInterface.Exists())
		return;

	BString text(B_TRANSLATE("%ifaceName information:\n"));
	text.ReplaceFirst("%ifaceName", name);

	size_t boldLength = text.Length();

	int32 numAddrs = networkInterface.CountAddresses();
	for (int32 i = 0; i < numAddrs; i++) {
		BNetworkInterfaceAddress address;
		networkInterface.GetAddressAt(i, address);
		switch (address.Address().Family()) {
			case AF_INET:
				text << "\n" << B_TRANSLATE("IPv4 address:") << " "
					<< address.Address().ToString()
					<< "\n" << B_TRANSLATE("Broadcast:") << " "
					<< address.Broadcast().ToString()
					<< "\n" << B_TRANSLATE("Netmask:") << " "
					<< address.Mask().ToString()
					<< "\n";
				break;
			case AF_INET6:
				text << "\n" << B_TRANSLATE("IPv6 address:") << " "
					<< address.Address().ToString()
					<< "/" << address.Mask().PrefixLength()
					<< "\n";
				break;
			default:
				break;
		}
	}

	BAlert* alert = new BAlert(name, text.String(), B_TRANSLATE("OK"));
	alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
	BTextView* view = alert->TextView();
	BFont font;

	view->SetStylable(true);
	view->GetFont(&font);
	font.SetFace(B_BOLD_FACE);
	view->SetFontAndColor(0, boldLength, &font);

	alert->Go(NULL);
}


void
NetworkStatusView::MouseDown(BPoint point)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Fills in its networks when a scan is done (WirelessMenu).
	WirelessMenu* menu = new WirelessMenu(BMessenger(this));
// SPDX-SnippetEnd
	menu->SetAsyncAutoDestruct(true);
	menu->SetFont(be_plain_font);
	BString wifiInterface;
	BNetworkDevice device;
	BString currentSsid;
	BString associatedDevice;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	bool haveSsid = r5_wifi_current_ssid(currentSsid, &associatedDevice)
			== B_OK && currentSsid.Length() > 0;

	// The list and the Join target follow the adapter that is actually
	// associated. The "Connected to" line is that same adapter. With
	// nothing associated, the first wireless device is the list.
	if (haveSsid && associatedDevice.Length() > 0) {
		wifiInterface = associatedDevice;
		device.SetTo(wifiInterface.String());
	} else if (!fInterfaceStatuses.empty()) {
		for (std::map<BString, int32>::const_iterator it
				= fInterfaceStatuses.begin(); it != fInterfaceStatuses.end();
				++it) {
			const BString& name = it->first;

			if (wifiInterface.IsEmpty()) {
				device.SetTo(name);
				if (device.IsWireless())
					wifiInterface = name;
			}
		}
	}
// SPDX-SnippetEnd

	// Add wireless networks, if any, first so that we can sort the menu
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT

	menu->AddItem(new BMenuItem(B_TRANSLATE("Wi-Fi settings" B_UTF8_ELLIPSIS),
		new BMessage(kMsgOpenWifi)));

	if (haveSsid) {
		BString connected(B_TRANSLATE("Connected to %ssid%"));
		connected.ReplaceFirst("%ssid%", currentSsid);
		BMenuItem* current = new BMenuItem(connected.String(), NULL);
		current->SetEnabled(false);
		current->SetMarked(true);
		menu->AddItem(current);
		BString linkLine;
		if (r5_wifi_link_line(linkLine) == B_OK && linkLine.Length() > 0) {
			BMenuItem* rate = new BMenuItem(linkLine.String(), NULL);
			rate->SetEnabled(false);
			menu->AddItem(rate);
		}
		if (associatedDevice.Length() > 0) {
			BMessage* disconnect = new BMessage(kMsgDisconnectWifi);
			disconnect->AddString("device", associatedDevice);
			disconnect->AddString("name", currentSsid);
			menu->AddItem(new BMenuItem(B_TRANSLATE("Disconnect"),
				disconnect));
		}
	} else {
		BMenuItem* none = new BMenuItem(B_TRANSLATE("No network"), NULL);
		none->SetEnabled(false);
		menu->AddItem(none);
	}
	menu->AddSeparatorItem();
// SPDX-SnippetEnd

	if (!wifiInterface.IsEmpty()) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		menu->SetNetworks(wifiInterface, add_wireless_networks(menu,
			menu->CountItems(), wifiInterface, true));
// SPDX-SnippetEnd

		menu->AddSeparatorItem();
	}

	// add action menu items

	menu->AddItem(new BMenuItem(B_TRANSLATE(
		"Open network preferences" B_UTF8_ELLIPSIS),
		new BMessage(kMsgOpenNetworkPreferences)));

	if (fInDeskbar) {
		menu->AddItem(new BMenuItem(B_TRANSLATE("Quit"),
			new BMessage(B_QUIT_REQUESTED)));
	}

	// Add wired interfaces to top of menu
	if (!fInterfaceStatuses.empty()) {
		int32 wiredCount = 0;
		for (std::map<BString, int32>::const_iterator it
				= fInterfaceStatuses.begin(); it != fInterfaceStatuses.end();
				++it) {
			const BString& name = it->first;

			BString label = name;
			label += ": ";
			label += kStatusDescriptions[
				_DetermineInterfaceStatus(name.String())];

			BMessage* info = new BMessage(kMsgShowConfiguration);
			info->AddString("interface", name.String());
			menu->AddItem(new BMenuItem(label.String(), info), wiredCount);
			wiredCount++;
		}

		// add separator item between wired and wireless networks
		// (or between wired networks and actions if no wireless found)
		if (wiredCount > 0)
			menu->AddItem(new BSeparatorItem(), wiredCount);
	}

	menu->SetTargetForItems(this);

	ConvertToScreen(&point);
	menu->Go(point, true, true, true);
}


void
NetworkStatusView::_AboutRequested()
{
	BAboutWindow* window = new BAboutWindow(
		B_TRANSLATE_SYSTEM_NAME("NetworkStatus"), kSignature);

	const char* authors[] = {
		"Axel Dörfler",
		"Hugo Santos",
		NULL
	};

	window->AddCopyright(2007, "Haiku, Inc.");
	window->AddAuthors(authors);

	window->Show();
}


int32
NetworkStatusView::_DetermineInterfaceStatus(
	const BNetworkInterface& interface)
{
	uint32 flags = interface.Flags();

	if ((flags & IFF_LINK) == 0)
		return kStatusNoLink;
	if ((flags & (IFF_UP | IFF_LINK | IFF_CONFIGURING)) == IFF_LINK)
		return kStatusLinkNoConfig;
	if ((flags & IFF_CONFIGURING) == IFF_CONFIGURING)
		return kStatusConnecting;
	if ((flags & (IFF_UP | IFF_LINK)) == (IFF_UP | IFF_LINK))
		return kStatusReady;

	return kStatusUnknown;
}


void
NetworkStatusView::_Update(bool force)
{
	BNetworkRoster& roster = BNetworkRoster::Default();
	BNetworkInterface interface;
	uint32 cookie = 0;
	std::set<BString> currentInterfaces;

	while (roster.GetNextInterface(&cookie, interface) == B_OK) {
		if ((interface.Flags() & IFF_LOOPBACK) == 0) {
			currentInterfaces.insert((BString)interface.Name());
			int32 oldStatus = kStatusUnknown;
			if (fInterfaceStatuses.find(interface.Name())
				!= fInterfaceStatuses.end()) {
				oldStatus = fInterfaceStatuses[interface.Name()];
			}
			int32 status = _DetermineInterfaceStatus(interface);
			if (oldStatus != status) {
				BNotification notification(B_INFORMATION_NOTIFICATION);
				notification.SetGroup(B_TRANSLATE("Network Status"));
				notification.SetTitle(interface.Name());
				notification.SetMessageID(interface.Name());
				notification.SetIcon(fNotifyIcons[status]);
				if (status == kStatusConnecting
					|| (status == kStatusReady
						&& oldStatus == kStatusConnecting)
					|| (status == kStatusNoLink
						&& oldStatus == kStatusReady)
					|| (status == kStatusNoLink
						&& oldStatus == kStatusConnecting)) {
					// A significant state change, raise notification.
					notification.SetContent(kStatusDescriptions[status]);
					notification.Send();
				}
				Invalidate();
			}
			fInterfaceStatuses[interface.Name()] = status;
		}
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	BString wirelessInterface;
	int32 wirelessBars = 0;
	for (std::map<BString, int32>::const_iterator it
			= fInterfaceStatuses.begin(); it != fInterfaceStatuses.end(); ++it) {
		if (currentInterfaces.find(it->first) == currentInterfaces.end())
			continue;
		BNetworkDevice wireless(it->first.String());
		if (!wireless.IsWireless())
			continue;
		wirelessInterface = it->first;
		wireless_network network;
		uint32 networkCookie = 0;
		if (wireless.GetNextAssociatedNetwork(networkCookie, network) == B_OK)
			wirelessBars = WirelessSignalBars(network);
		break;
	}
	if (wirelessInterface != fWirelessInterface
		|| wirelessBars != fWirelessBars) {
		fWirelessInterface = wirelessInterface;
		fWirelessBars = wirelessBars;
		Invalidate();
	}
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	BString ssid;
	BString tip;
	if (r5_wifi_current_ssid(ssid) == B_OK && ssid.Length() > 0)
		tip = ssid;
	else {
		int32 best = kStatusUnknown;
		for (std::map<BString, int32>::const_iterator it
			= fInterfaceStatuses.begin(); it != fInterfaceStatuses.end();
			++it) {
			if (it->second > best)
				best = it->second;
		}
		if (best == kStatusConnecting)
			tip = B_TRANSLATE("Connecting" B_UTF8_ELLIPSIS);
		else
			tip = B_TRANSLATE("No network");
	}
	SetToolTip(tip.String());

// SPDX-SnippetEnd
	// Check every element in fInterfaceStatuses against our current interface
	// list. If it's not there, then the interface is not present anymore and
	// should be removed from fInterfaceStatuses.
	std::map<BString, int32>::iterator it = fInterfaceStatuses.begin();
	while (it != fInterfaceStatuses.end()) {
		std::map<BString, int32>::iterator backupIt = it;
		if (currentInterfaces.find(it->first) == currentInterfaces.end())
			fInterfaceStatuses.erase(it);
		it = ++backupIt;
	}
}


void
NetworkStatusView::_OpenNetworksPreferences()
{
	status_t status = be_roster->Launch("application/x-vnd.Haiku-Network");
	if (status != B_OK && status != B_ALREADY_RUNNING) {
		BString errorMessage(B_TRANSLATE("Launching the network preflet "
			"failed.\n\nError: "));
		errorMessage << strerror(status);
		BAlert* alert = new BAlert("launch error", errorMessage.String(),
			B_TRANSLATE("OK"));
		alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);

		// asynchronous alert in order to not block replicant host application
		alert->Go(NULL);
	}
}


//	#pragma mark -


extern "C" _EXPORT BView *
instantiate_deskbar_item(float maxWidth, float maxHeight)
{
	return new NetworkStatusView(BRect(0, 0, maxHeight - 1, maxHeight - 1),
		B_FOLLOW_LEFT | B_FOLLOW_TOP, true);
}
