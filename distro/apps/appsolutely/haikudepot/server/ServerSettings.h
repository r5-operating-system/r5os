/*
 * Copyright 2017-2018, Andrew Lindesay <apl@lindesay.co.nz>.
 * All rights reserved. Distributed under the terms of the MIT License.
 */
#ifndef SERVER_SETTINGS_H
#define SERVER_SETTINGS_H


#include <HttpHeaders.h>
#include <Locker.h>
#include <String.h>
#include <Url.h>


using BPrivate::Network::BHttpHeaders;

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors

// The data servers (docs/design/APPSOLUTELY.md, S6): every package source
// takes its descriptions, icons and screenshots from the server that lists
// it. R5's own apps come from plain files on GitHub Pages; HaikuPorts keeps
// Haiku's depot server, which also answers the API (accounts, ratings).
#define DATA_SERVER_R5 "r5"
#define DATA_SERVER_HAIKU "haiku"

// SPDX-SnippetEnd

class ServerSettings {
public:
		static status_t					SetBaseUrl(const BUrl& baseUrl);
		static const BString			GetUserAgent();
		static void						AugmentHeaders(BHttpHeaders& headers);
		static BUrl						CreateFullUrl(
											const BString urlPathComponents);
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		static int32					CountDataServers();
		static BString					DataServerAt(int32 index);
		static BUrl						CreateFullUrl(const BString& dataServer,
											const BString urlPathComponents);
		static bool						DataServerHasApi(
											const BString& dataServer);
		static bool						DataServerListsWithoutRepository(
											const BString& dataServer);
		static uint8					DataServerPriority(
											const BString& dataServer);
		static BString					DataServerListedSource(
											const BString& dataServer);
		static const char*				DataServerLanguage(
											const BString& dataServer,
											const char* preferred);
		static BString					ReviewServerUrl();
		static bool						DataServerHasReviews(
											const BString& dataServer);
// SPDX-SnippetEnd

		static bool						PreferCache();
		static void						SetPreferCache(bool value);
		static bool						DropCache();
		static void						SetDropCache(bool value);
		static bool						ForceNoNetwork();
		static void						SetForceNoNetwork(bool value);
		static bool						IsClientTooOld();
		static void						SetClientTooOld();

private:
		static void						_InitUserAgent();
		static const BString			_GetUserAgentVersionString();

		static BLocker			sLock;
		static BUrl						sBaseUrl;
		static BString					sUserAgent;
		static pthread_once_t			sUserAgentInitOnce;
		static bool						sPreferCache;
		static bool						sDropCache;
		static bool						sForceNoNetwork;
		static bool						sClientTooOld;
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors

		static void						_InitReviewServer();

		static BString					sReviewServerUrl;
		static pthread_once_t			sReviewServerInitOnce;
// SPDX-SnippetEnd
};

#endif // SERVER_SETTINGS_H
