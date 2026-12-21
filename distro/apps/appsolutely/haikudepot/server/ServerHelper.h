/*
 * Copyright 2017-2019, Andrew Lindesay <apl@lindesay.co.nz>.
 * All rights reserved. Distributed under the terms of the MIT License.
 */
#ifndef SERVER_HELPER_H
#define SERVER_HELPER_H


#include <HttpHeaders.h>

#include "ValidationFailure.h"
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
#include "SimpleAlert.h"
// SPDX-SnippetEnd


using BPrivate::Network::BHttpHeaders;

class BMessage;


class ServerHelper {
public:
	static	bool						IsNetworkAvailable();
	static	bool						IsPlatformNetworkAvailable();

	static	void						NotifyClientTooOld(
											const BHttpHeaders& responseHeaders
											);
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	static	SimpleAlert					ClientTooOldAlert(BMessage* message);
// SPDX-SnippetEnd

	static	void						NotifyTransportError(status_t error);
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	static	SimpleAlert					TransportErrorAlert(BMessage* message);
// SPDX-SnippetEnd

	static	void						NotifyServerJsonRpcError(
											BMessage& error);
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	static	SimpleAlert					ServerJsonRpcErrorAlert(
											BMessage* responseEnvelopeMessage);
// SPDX-SnippetEnd
	static	void						GetFailuresFromJsonRpcError(
											ValidationFailures& failures,
											BMessage& responseEnvelopeMessage);
};

#endif // SERVER_HELPER_H
