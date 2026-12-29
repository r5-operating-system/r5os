/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
// For host tests only (scripts/net-host/README.md): a name ending in
// ".example" is the made-up server, whatever its port is.
#ifndef _NETWORK_ADDRESS_H
#define _NETWORK_ADDRESS_H


#include <String.h>
#include <SupportDefs.h>


class BNetworkAddress {
public:
								BNetworkAddress();
								BNetworkAddress(const char* host,
									uint16 port);

			status_t			InitCheck() const { return fStatus; }
			BString				HostName() const { return fHost; }
			BString				ToString(bool port = true) const
									{ return fHost; }
			uint16				Port() const { return fPort; }
			// The port on 127.0.0.1 that a socket really connects to.
			uint16				RealPort() const { return fRealPort; }

private:
			BString				fHost;
			uint16				fPort;
			uint16				fRealPort;
			status_t			fStatus;
};


#endif	// _NETWORK_ADDRESS_H
