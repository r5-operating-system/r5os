/*
 * Copyright (C) 2010 Stephan Aßmus <superstippi@gmx.de>
 * Coptright 2014 Haiku, Inc. All rights reserved.
 *
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Stephan Aßmus, superstippi@gmx.de
 *		John Scipione, jscipione@gmail.com
 */


#include "SettingsKeys.h"

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <FindDirectory.h>
#include <Path.h>
#include <String.h>


// Home layout (9 Dec 2026): every person's home is /boot/home/users/<name>,
// so the defaults come from find_directory() instead of /boot/home.
static const char*
r5_default_download_path()
{
	static BString sPath;
	BPath path;
	if (find_directory(B_DESKTOP_DIRECTORY, &path) == B_OK)
		sPath.SetToFormat("%s/", path.Path());
	return sPath.String();
}


static const char*
r5_default_start_page_url()
{
	static BString sURL;
	BPath path;
	if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) == B_OK) {
		sURL.SetToFormat("file://%s/WebPositive/LoaderPages/Welcome",
			path.Path());
	}
	return sURL.String();
}
// SPDX-SnippetEnd


const char* kSettingsKeyDownloadPath = "download path";
const char* kSettingsKeyShowTabsIfSinglePageOpen
	= "show tabs if single page open";
const char* kSettingsKeyAutoHideInterfaceInFullscreenMode
	= "auto hide interface in full screen mode";
const char* kSettingsKeyAutoHidePointer = "auto hide pointer";
const char* kSettingsKeyShowHomeButton = "show home button";

const char* kSettingsKeyNewWindowPolicy = "new window policy";
const char* kSettingsKeyNewTabPolicy = "new tab policy";
const char* kSettingsKeyStartUpPolicy = "start up policy";
const char* kSettingsKeyStartPageURL = "start page url";
const char* kSettingsKeySearchPageURL = "search page url";

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
const char* kDefaultDownloadPath = r5_default_download_path();
const char* kDefaultStartPageURL = r5_default_start_page_url();
// SPDX-SnippetEnd
const char* kDefaultSearchPageURL = "https://noai.duckduckgo.com/?q=%s";

const char* kSettingsKeyUseProxy = "use http proxy";
const char* kSettingsKeyProxyAddress = "http proxy address";
const char* kSettingsKeyProxyPort = "http proxy port";
const char* kSettingsKeyUseProxyAuth = "use http proxy authentication";
const char* kSettingsKeyProxyUsername = "http proxy username";
const char* kSettingsKeyProxyPassword = "http proxy password";

const char* kSettingsShowBookmarkBar = "show bookmarks bar";

const struct SearchEngine kSearchEngines[] = {
	{ "Baidu",      "https://www.baidu.com/search?wd=%s",             "a " },
	{ "Bing",       "https://bing.com/search?q=%s",                   "b " },
	{ "DuckDuckGo", "https://noai.duckduckgo.com/?q=%s",              "d " },
	{ "Ecosia",     "https://www.ecosia.org/search?q=%s",             "e " },
	{ "Google",     "https://google.com/search?udm=14&q=%s",          "g " },
	{ "Qwant",      "https://www.qwant.com/?q=%s",                    "q " },
	{ "Wikipedia",  "https://en.wikipedia.org/w/index.php?search=%s", "w " },
	{ "Yandex",     "https://yandex.com/search/?text=%s",             "y " },
	{ "Yahoo",      "https://search.yahoo.com/search?p=%s",           "z " },
	{ NULL, NULL, NULL }
};
