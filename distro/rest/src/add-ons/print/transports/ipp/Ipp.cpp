/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */

// Sun, 18 Jun 2000
// Y.Takagi

#include "IppTransport.h"
#include "DbgMsg.h"

#include <PrintTransportAddOn.h>
#include <String.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <r5_mdns.h>
// SPDX-SnippetEnd

IppTransport *transport = NULL;

// Set transport_features so we stay loaded
uint32 transport_features = B_TRANSPORT_IS_HOTPLUG | B_TRANSPORT_IS_NETWORK;


// --- general transport hooks

extern "C" _EXPORT void
exit_transport()
{
	DBGMSG(("> exit_transport\n"));
	if (transport) {
		delete transport;
		transport = NULL;
	}
	DBGMSG(("< exit_transport\n"));
}


// List detected printers
extern "C" _EXPORT status_t
list_transport_ports(BMessage* msg)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// The old CUPS broadcasts on UDP port 631 are not listened for any more
	// (#6511): CUPS itself stopped sending them in 2012 (version 1.6), for
	// mDNS, which is below.
	r5_mdns_service svcs[R5_MDNS_MAX_SERVICES];
	const char* types[] = {
		"_ipp._tcp.local",
		"_ipps._tcp.local",
		"_universal._sub._ipp._tcp.local"
	};
	for (int t = 0; t < 3; t++) {
		int n = r5_mdns_browse(types[t], svcs, R5_MDNS_MAX_SERVICES, 800);
		for (int i = 0; i < n; i++) {
			if (svcs[i].uri[0] == '\0')
				continue;
			msg->AddString("port_id", svcs[i].uri);
			BString name(svcs[i].name);
			if (svcs[i].host[0] != '\0') {
				name << " [";
				name << svcs[i].host;
				name << "]";
			}
			msg->AddString("port_name", name);
		}
	}
	return B_OK;
// SPDX-SnippetEnd
}


extern "C" _EXPORT BDataIO *
init_transport(BMessage *msg)
{
	DBGMSG(("> init_transport\n"));

	transport = new IppTransport(msg);

	if (transport->fail()) {
		exit_transport();
	}

	if (msg)
		msg->what = 'okok';

	DBGMSG(("< init_transport\n"));
	return transport;
}
