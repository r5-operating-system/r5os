/*
 * Copyright 2017-2021, Andrew Lindesay <apl@lindesay.co.nz>.
 * All rights reserved. Distributed under the terms of the MIT License.
 */


#include "ServerSettings.h"

#include <pthread.h>

#include <Application.h>
#include <Autolock.h>
#include <NetworkInterface.h>
#include <NetworkRoster.h>
#include <Roster.h>
#include <Url.h>
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
#include <File.h>
#include <FindDirectory.h>
#include <Path.h>

#include <string.h>
// SPDX-SnippetEnd

#include "AppUtils.h"
#include "Logger.h"


#define BASEURL_DEFAULT "https://depot.haiku-os.org"
#define USERAGENT_FALLBACK_VERSION "0.0.0"


BUrl ServerSettings::sBaseUrl = BUrl(BASEURL_DEFAULT, true);
BString ServerSettings::sUserAgent = BString();
pthread_once_t ServerSettings::sUserAgentInitOnce = PTHREAD_ONCE_INIT;
bool ServerSettings::sPreferCache = false;
bool ServerSettings::sDropCache = false;
bool ServerSettings::sForceNoNetwork = false;
bool ServerSettings::sClientTooOld = false;
BLocker ServerSettings::sLock;

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
BString ServerSettings::sReviewServerUrl = BString();
pthread_once_t ServerSettings::sReviewServerInitOnce = PTHREAD_ONCE_INIT;

// The R5 data server: the output of scripts/appsolutely-pages.py, copied to
// R5's own server every hour. GitHub Pages keeps serving it too, for the
// releases that have that address.
#define R5_DATA_BASEURL "https://apps.r5os.org/appsolutely"

// The review server for R5's own apps (reviews of HaikuPorts' apps stay on
// Haiku's server). Empty: there is none yet, and the store shows nothing of
// signing in or writing a review. For a test, one line with an address in
// ~/config/settings/Appsolutely/review_server takes its place.
#define R5_REVIEW_BASEURL ""
#define REVIEW_SERVER_FILE "Appsolutely/review_server"


struct DataServerEntry {
	const char*	key;
	const char*	baseUrl;
		// NULL: the base URL of ServerSettings (Haiku's server, or the one
		// given with SetBaseUrl()).
	bool		hasApi;
		// the server answers /__api/v2 (accounts, ratings, changelog).
	bool		listsWithoutRepository;
		// a source listed by this server is shown even when no package
		// repository of this computer carries it; its apps cannot be
		// installed until one does.
	uint8		priority;
		// the priority of such a source, as a repository's (P1).
	const char*	language;
		// the only language the server has, or NULL for all.
	const char*	listedSource;
		// the name of the source this server lists without a repository, or
		// NULL. The same as that of the repository file on the image
		// (distro/image/r5_late_image), not as in the server's data.
	bool		reviewed;
		// the reviews of its apps are on R5's review server, when there is
		// one.
};


// In the order the store asks them: R5 first (S3).
static const DataServerEntry kDataServers[] = {
	{ DATA_SERVER_R5, R5_DATA_BASEURL, false, true, 1, "en", "R5 apps", true },
	{ DATA_SERVER_HAIKU, NULL, true, false, 0, NULL, NULL, false }
};

static const int32 kDataServerCount
	= static_cast<int32>(sizeof(kDataServers) / sizeof(kDataServers[0]));


static const DataServerEntry*
data_server_entry(const BString& key)
{
	for (int32 i = 0; i < kDataServerCount; i++) {
		if (key == kDataServers[i].key)
			return kDataServers + i;
	}
	return NULL;
}

// SPDX-SnippetEnd


status_t
ServerSettings::SetBaseUrl(const BUrl& value)
{
	if (!value.IsValid()) {
		HDERROR("the url is not valid");
		return B_BAD_VALUE;
	}

	if (value.Protocol() != "http" && value.Protocol() != "https") {
		HDERROR("the url protocol must be 'http' or 'https'");
		return B_BAD_VALUE;
	}

	sBaseUrl = value;

	return B_OK;
}


BUrl
ServerSettings::CreateFullUrl(const BString urlPathComponents)
{
	return BUrl(sBaseUrl, urlPathComponents);
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
/*static*/ int32
ServerSettings::CountDataServers()
{
	return kDataServerCount;
}


/*static*/ BString
ServerSettings::DataServerAt(int32 index)
{
	if (index < 0 || index >= kDataServerCount)
		return BString();
	return BString(kDataServers[index].key);
}


/*!	The full URL of a file or call on the given data server. An empty or
	unknown key is Haiku's server, as before there were several.
*/
/*static*/ BUrl
ServerSettings::CreateFullUrl(const BString& dataServer, const BString urlPathComponents)
{
	const DataServerEntry* entry = data_server_entry(dataServer);
	if (entry == NULL || entry->baseUrl == NULL)
		return CreateFullUrl(urlPathComponents);
	// Appended, not resolved: the base has a path of its own, which a
	// relative "/__pkg/..." would replace.
	BString url(entry->baseUrl);
	url << urlPathComponents;
	return BUrl(url.String(), true);
}


/*static*/ bool
ServerSettings::DataServerHasApi(const BString& dataServer)
{
	const DataServerEntry* entry = data_server_entry(dataServer);
	return entry == NULL || entry->hasApi;
}


/*static*/ bool
ServerSettings::DataServerListsWithoutRepository(const BString& dataServer)
{
	const DataServerEntry* entry = data_server_entry(dataServer);
	return entry != NULL && entry->listsWithoutRepository;
}


/*static*/ uint8
ServerSettings::DataServerPriority(const BString& dataServer)
{
	const DataServerEntry* entry = data_server_entry(dataServer);
	return entry == NULL ? 0 : entry->priority;
}


/*static*/ BString
ServerSettings::DataServerListedSource(const BString& dataServer)
{
	const DataServerEntry* entry = data_server_entry(dataServer);
	if (entry == NULL || entry->listedSource == NULL)
		return BString();
	return BString(entry->listedSource);
}


/*!	The language to ask the data server for: the preferred one, unless the
	server has only one (R5's files on Pages are in English for now).
*/
/*static*/ const char*
ServerSettings::DataServerLanguage(const BString& dataServer, const char* preferred)
{
	const DataServerEntry* entry = data_server_entry(dataServer);
	if (entry == NULL || entry->language == NULL)
		return preferred;
	return entry->language;
}


/*static*/ void
ServerSettings::_InitReviewServer()
{
	BString address(R5_REVIEW_BASEURL);

	BPath path;
	if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) == B_OK
		&& path.Append(REVIEW_SERVER_FILE) == B_OK) {
		BFile file(path.Path(), B_READ_ONLY);
		char line[256];
		ssize_t length = file.InitCheck() == B_OK ? file.Read(line, sizeof(line)) : 0;
		if (length > 0) {
			address.SetTo(line, length);
			address.Truncate(strcspn(address.String(), "\r\n"));
			address.Trim();
		}
	}
	if (address.IsEmpty())
		return;

	// Sign-in codes and sessions go there: https, or this computer itself.
	BUrl url(address.String(), true);
	if (!url.IsValid() || url.HasUserName() || url.HasRequest() || url.HasFragment()
		|| (url.Protocol() != "https"
			&& (url.Protocol() != "http" || url.Host() != "127.0.0.1"))) {
		HDERROR("the address of the review server is refused");
		return;
	}
	while (address.EndsWith("/"))
		address.Truncate(address.Length() - 1);
	sReviewServerUrl = address;
}


/*!	The address of R5's review server, or an empty string: then there is no
	signing in and no writing.
*/
/*static*/ BString
ServerSettings::ReviewServerUrl()
{
	pthread_once(&sReviewServerInitOnce, &ServerSettings::_InitReviewServer);
	return sReviewServerUrl;
}


/*static*/ bool
ServerSettings::DataServerHasReviews(const BString& dataServer)
{
	const DataServerEntry* entry = data_server_entry(dataServer);
	return entry != NULL && entry->reviewed && !ReviewServerUrl().IsEmpty();
}
// SPDX-SnippetEnd


const BString
ServerSettings::GetUserAgent()
{
	if (sUserAgent.IsEmpty())
		pthread_once(&sUserAgentInitOnce, &ServerSettings::_InitUserAgent);

	return sUserAgent;
}


void
ServerSettings::_InitUserAgent()
{
	sUserAgent.SetTo("HaikuDepot/");
	sUserAgent.Append(_GetUserAgentVersionString());
}


const BString
ServerSettings::_GetUserAgentVersionString()
{
	BString result;
	if (AppUtils::GetAppVersionString(result) != B_OK) {
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// The engine does not quit the application; it reports and goes on
		// with the fallback version.
		HDERROR("unable to get the application version for the user agent");
// SPDX-SnippetEnd
		return BString(USERAGENT_FALLBACK_VERSION);
	}
	return result;
}


void
ServerSettings::AugmentHeaders(BHttpHeaders& headers)
{
	headers.AddHeader("User-Agent", GetUserAgent());
}


bool
ServerSettings::PreferCache()
{
	return sPreferCache;
}


void
ServerSettings::SetPreferCache(bool value)
{
	sPreferCache = value;
}


bool
ServerSettings::DropCache()
{
	return sDropCache;
}


void
ServerSettings::SetDropCache(bool value)
{
	sDropCache = value;
}


bool
ServerSettings::ForceNoNetwork()
{
	return sForceNoNetwork;
}


void
ServerSettings::SetForceNoNetwork(bool value)
{
	sForceNoNetwork = value;
}


bool
ServerSettings::IsClientTooOld()
{
	BAutolock locker(&sLock);
	return sClientTooOld;
}


void
ServerSettings::SetClientTooOld()
{
	BAutolock locker(&sLock);
	sClientTooOld = true;
}
