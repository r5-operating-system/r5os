/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "AomiSupport.h"

#include <AppFileInfo.h>
#include <Autolock.h>
#include <Directory.h>
#include <DateTime.h>
#include <Entry.h>
#include <File.h>
#include <FindDirectory.h>
#include <Menu.h>
#include <MenuItem.h>
#include <Message.h>
#include <Node.h>
#include <NodeInfo.h>
#include <Path.h>
#include <Roster.h>

#include "ServoContentView.h"

#include <algorithm>

#include <ctype.h>
#include <errno.h>
#include <new>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern char** environ;


static const char* kFolder = "WebPositive";


static status_t
settings_path(BPath* path, const char* leaf)
{
	status_t status = find_directory(B_USER_SETTINGS_DIRECTORY, path);
	if (status != B_OK)
		return status;
	status = path->Append(kFolder);
	if (status != B_OK)
		return status;
	create_directory(path->Path(), 0777);
	if (leaf != NULL)
		status = path->Append(leaf);
	return status;
}


static BString
trim(const BString& input)
{
	const char* s = input.String();
	while (*s != '\0' && isspace((unsigned char)*s))
		s++;
	BString out(s);
	while (out.Length() > 0
		&& isspace((unsigned char)out.String()[out.Length() - 1])) {
		out.Truncate(out.Length() - 1);
	}
	return out;
}


void
aomi_prefs_defaults(AomiPrefs* prefs)
{
	prefs->start = 0;
	prefs->home = "https://r5-operating-system.github.io/";
	prefs->search = "https://duckduckgo.com/?q=%s";
	prefs->showHome = false;
	prefs->showBookmarks = false;
	prefs->zoomText = false;
	BPath desktop;
	if (find_directory(B_DESKTOP_DIRECTORY, &desktop) == B_OK)
		prefs->downloadPath = desktop.Path();
	else {
		BPath home;
		if (find_directory(B_USER_DIRECTORY, &home) == B_OK) {
			home.Append("Desktop");
			prefs->downloadPath = home.Path();
		} else
			prefs->downloadPath = "";
	}
	prefs->askDownload = false;
	prefs->showMenuBar = false;
	prefs->pageColors = 0;
	prefs->zoom = 100;
	prefs->blockContent = true;
	prefs->userScripts = true;
}


const AomiSearchEngine kAomiSearchEngines[] = {
	{ "DuckDuckGo", "https://duckduckgo.com/?q=%s" },
	{ "Startpage", "https://www.startpage.com/do/search?q=%s" },
	{ "Ecosia", "https://www.ecosia.org/search?q=%s" },
	{ "Bing", "https://www.bing.com/search?q=%s" },
	{ "Google", "https://www.google.com/search?q=%s" },
	{ "Wikipedia", "https://en.wikipedia.org/w/index.php?search=%s" },
	{ NULL, NULL }
};


int32
aomi_search_engine_index(const char* address)
{
	if (address == NULL)
		return -1;
	for (int32 i = 0; kAomiSearchEngines[i].name != NULL; i++) {
		if (strcmp(kAomiSearchEngines[i].address, address) == 0)
			return i;
	}
	return -1;
}


AomiPrefs
aomi_prefs()
{
	AomiPrefs prefs;
	aomi_prefs_defaults(&prefs);
	BPath path;
	if (settings_path(&path, "Aomi") != B_OK)
		return prefs;
	BFile file(path.Path(), B_READ_ONLY);
	BMessage message;
	if (file.InitCheck() != B_OK || message.Unflatten(&file) != B_OK)
		return prefs;
	// Get*() with the default: Haiku's Find*() clears the value when the
	// field is missing (an older settings file), so it cannot keep one.
	prefs.start = message.GetInt32("start", prefs.start);
	prefs.home = message.GetString("home page", prefs.home.String());
	prefs.search = message.GetString("search url", prefs.search.String());
	prefs.showHome = message.GetBool("show home", prefs.showHome);
	prefs.showBookmarks = message.GetBool("show bookmarks", prefs.showBookmarks);
	prefs.zoomText = message.GetBool("zoom text only", prefs.zoomText);
	prefs.downloadPath = message.GetString("download path",
		prefs.downloadPath.String());
	prefs.askDownload = message.GetBool("ask download", prefs.askDownload);
	prefs.showMenuBar = message.GetBool("show menu bar", prefs.showMenuBar);
	prefs.pageColors = message.GetInt32("page colors", prefs.pageColors);
	if (prefs.pageColors < 0 || prefs.pageColors > 2)
		prefs.pageColors = 0;
	prefs.zoom = message.GetInt32("zoom", prefs.zoom);
	if (prefs.zoom < 30 || prefs.zoom > 300)
		prefs.zoom = 100;
	if (prefs.start < 0 || prefs.start > 2)
		prefs.start = 0;
	prefs.blockContent = message.GetBool("block content", prefs.blockContent);
	prefs.userScripts = message.GetBool("user scripts", prefs.userScripts);
	return prefs;

}


void
aomi_prefs_save(const AomiPrefs& prefs)
{
	BPath path;
	if (settings_path(&path, "Aomi") != B_OK)
		return;
	BMessage message;
	message.AddInt32("start", prefs.start);
	message.AddString("home page", prefs.home);
	message.AddString("search url", prefs.search);
	message.AddBool("show home", prefs.showHome);
	message.AddBool("show bookmarks", prefs.showBookmarks);
	message.AddBool("zoom text only", prefs.zoomText);
	message.AddString("download path", prefs.downloadPath);
	message.AddBool("ask download", prefs.askDownload);
	message.AddBool("show menu bar", prefs.showMenuBar);
	message.AddInt32("page colors", prefs.pageColors);
	message.AddInt32("zoom", prefs.zoom);
	message.AddBool("block content", prefs.blockContent);
	message.AddBool("user scripts", prefs.userScripts);
	// Written next to the file and renamed over it: a reader (another
	// window, the next start) never finds it empty or half written.
	BString temporary(path.Path());
	temporary << ".new";
	status_t status;
	{
		BFile file(temporary.String(),
			B_CREATE_FILE | B_ERASE_FILE | B_WRITE_ONLY);
		status = file.InitCheck();
		if (status == B_OK)
			status = message.Flatten(&file);
		if (status == B_OK)
			status = file.Sync();
	}
	if (status != B_OK || rename(temporary.String(), path.Path()) != 0)
		unlink(temporary.String());
}


static status_t
bookmarks_dir(BPath* path, const char* sub)
{
	status_t status = settings_path(path, "Bookmarks");
	if (status != B_OK)
		return status;
	create_directory(path->Path(), 0777);
	if (sub != NULL) {
		status = path->Append(sub);
		if (status == B_OK)
			create_directory(path->Path(), 0777);
	}
	return status;
}


status_t
aomi_bookmark_add(const char* url, const char* title)
{
	if (url == NULL || url[0] == '\0')
		return B_BAD_VALUE;
	BPath dir;
	status_t status = bookmarks_dir(&dir, NULL);
	if (status != B_OK)
		return status;
	BString name(title != NULL && title[0] != '\0' ? title : url);
	name.ReplaceAll("/", "-");
	name.ReplaceAll(":", "-");
	if (name.Length() > 80)
		name.Truncate(80);
	BPath file(dir);
	file.Append(name.String());
	BFile node(file.Path(), B_CREATE_FILE | B_WRITE_ONLY);
	status = node.InitCheck();
	if (status != B_OK)
		return status;
	BString urlString(url);
	urlString << '\0';
	BString titleString(title != NULL ? title : url);
	titleString << '\0';
	node.WriteAttr("META:url", B_STRING_TYPE, 0, urlString.String(),
		urlString.Length());
	node.WriteAttr("META:title", B_STRING_TYPE, 0, titleString.String(),
		titleString.Length());
	BNodeInfo info(&node);
	info.SetType("application/x-vnd.Be-bookmark");
	return B_OK;
}


bool
aomi_bookmark_has(const char* url)
{
	if (url == NULL)
		return false;
	BPath dir;
	if (bookmarks_dir(&dir, NULL) != B_OK)
		return false;
	BDirectory directory(dir.Path());
	BEntry entry;
	while (directory.GetNextEntry(&entry) == B_OK) {
		if (entry.IsDirectory())
			continue;
		BNode node(&entry);
		char stored[2048];
		ssize_t n = node.ReadAttr("META:url", B_STRING_TYPE, 0, stored,
			sizeof(stored) - 1);
		if (n < 0)
			continue;
		stored[n] = '\0';
		if (strcmp(stored, url) == 0)
			return true;
	}
	return false;
}


static void
fill_dir(BMenu* menu, const char* path, uint32 what)
{
	BDirectory directory(path);
	BEntry entry;
	while (directory.GetNextEntry(&entry) == B_OK) {
		if (entry.IsDirectory())
			continue;
		BNode node(&entry);
		char url[2048];
		char title[512];
		ssize_t n = node.ReadAttr("META:url", B_STRING_TYPE, 0, url,
			sizeof(url) - 1);
		if (n <= 0)
			continue;
		url[n] = '\0';
		ssize_t t = node.ReadAttr("META:title", B_STRING_TYPE, 0, title,
			sizeof(title) - 1);
		if (t > 0)
			title[t] = '\0';
		else {
			entry.GetName(title);
		}
		BMessage* message = new BMessage(what);
		message->AddString("url", url);
		menu->AddItem(new BMenuItem(title, message));
	}
}


void
aomi_fill_bookmarks(BMenu* menu, uint32 what)
{
	BPath dir;
	if (bookmarks_dir(&dir, NULL) != B_OK)
		return;
	fill_dir(menu, dir.Path(), what);
}


void
aomi_open_bookmarks()
{
	BPath dir;
	if (bookmarks_dir(&dir, NULL) != B_OK)
		return;
	entry_ref ref;
	if (get_ref_for_path(dir.Path(), &ref) == B_OK)
		be_roster->Launch(&ref);
}


void
aomi_history_add(const char* url)
{
	if (url == NULL || url[0] == '\0' || strncmp(url, "aomi:", 5) == 0)
		return;
	if (strncmp(url, "data:", 5) == 0)
		return;
	BPath path;
	if (settings_path(&path, "BrowsingHistory") != B_OK)
		return;
	BMessage archive;
	{
		BFile file(path.Path(), B_READ_ONLY);
		if (file.InitCheck() == B_OK)
			archive.Unflatten(&file);
	}
	if (!archive.HasInt32("max history item age"))
		archive.AddInt32("max history item age", 7);
	BMessage existing;
	for (int32 i = 0; archive.FindMessage("history item", i, &existing) == B_OK;
			i++) {
		BString have;
		if (existing.FindString("url", &have) == B_OK && have == url)
			return;
		existing.MakeEmpty();
	}
	BMessage item;
	BMessage when;
	BDateTime now = BDateTime::CurrentDateTime(B_LOCAL_TIME);
	if (now.Archive(&when) == B_OK)
		item.AddMessage("date time", &when);
	item.AddString("url", url);
	item.AddUInt32("invokations", 1);
	archive.AddMessage("history item", &item);
	BFile file(path.Path(), B_CREATE_FILE | B_ERASE_FILE | B_WRITE_ONLY);
	if (file.InitCheck() == B_OK)
		archive.Flatten(&file);
}


status_t
aomi_history_clear()
{
	BPath path;
	status_t status = settings_path(&path, "BrowsingHistory");
	if (status != B_OK)
		return status;
	BEntry entry(path.Path());
	if (!entry.Exists())
		return B_OK;
	return entry.Remove();
}


void
aomi_fill_history(BMenu* menu, uint32 what)
{
	BPath path;
	if (settings_path(&path, "BrowsingHistory") != B_OK)
		return;
	BFile file(path.Path(), B_READ_ONLY);
	BMessage archive;
	if (file.InitCheck() != B_OK || archive.Unflatten(&file) != B_OK)
		return;
	BMessage item;
	int32 added = 0;
	for (int32 i = 0; archive.FindMessage("history item", i, &item) == B_OK
		&& added < 12; i++) {
		BString url;
		if (item.FindString("url", &url) != B_OK)
			continue;
		BMessage* message = new BMessage(what);
		message->AddString("url", url);
		menu->AddItem(new BMenuItem(url.String(), message));
		added++;
		item.MakeEmpty();
	}
}


int32
aomi_history_match(const char* text, BString* urls, int32 max)
{
	if (text == NULL || text[0] == '\0' || urls == NULL || max < 1)
		return 0;
	BPath path;
	if (settings_path(&path, "BrowsingHistory") != B_OK)
		return 0;
	BFile file(path.Path(), B_READ_ONLY);
	BMessage archive;
	if (file.InitCheck() != B_OK || archive.Unflatten(&file) != B_OK)
		return 0;
	BMessage item;
	int32 count = 0;
	BString needle(text);
	needle.ToLower();
	for (int32 i = 0; archive.FindMessage("history item", i, &item) == B_OK
		&& count < max; i++) {
		BString url;
		if (item.FindString("url", &url) == B_OK) {
			BString lower(url);
			lower.ToLower();
			if (lower.FindFirst(needle) >= 0)
				urls[count++] = url;
		}
		item.MakeEmpty();
	}
	return count;
}


static void
encode_query(const BString& text, BString* out)
{
	static const char* hex = "0123456789ABCDEF";
	for (int32 i = 0; i < text.Length(); i++) {
		unsigned char c = (unsigned char)text.String()[i];
		if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
			|| (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.'
			|| c == '~') {
			char one[2] = { (char)c, 0 };
			*out << one;
		} else if (c == ' ') {
			*out << "+";
		} else {
			char code[4] = { '%', hex[c >> 4], hex[c & 0xf], 0 };
			*out << code;
		}
	}
}


BString
aomi_smart_url(const BString& raw, const BString& search)
{
	BString text = trim(raw);
	if (text.Length() == 0)
		return BString();
	if (text.StartsWith("http://") || text.StartsWith("https://")
		|| text.StartsWith("file:") || text.StartsWith("about:")
		|| text.StartsWith("data:") || text.StartsWith("aomi:")
		|| text.StartsWith("ftp:")) {
		return text;
	}
	int32 colon = text.FindFirst(':');
	int32 space = text.FindFirst(' ');
	if (colon > 0 && (space < 0 || space > colon)) {
		BString scheme;
		scheme.Append(text, colon);
		BString signature("application/x-vnd.Be.URL.");
		signature << scheme;
		entry_ref ref;
		if (be_roster->FindApp(signature.String(), &ref) == B_OK) {
			const char* args[] = { text.String() };
			be_roster->Launch(signature.String(), 1, (char**)args);
			return BString();
		}
	}
	if (text == "localhost" || text.StartsWith("localhost/")
		|| text.StartsWith("localhost:")) {
		BString url("http://");
		url << text;
		return url;
	}
	int32 slash = text.FindFirst('/');
	BString host(text);
	if (slash >= 0)
		host.Truncate(slash);
	if (host.FindFirst('.') >= 0 && host.FindFirst(' ') < 0) {
		// A typed name opens the secure address, as in other browsers; a
		// machine on the local network (an IP address, a .local name) the
		// plain one, which is what such devices usually serve.
		BString bare(host);
		int32 port = bare.FindFirst(':');
		if (port >= 0)
			bare.Truncate(port);
		bool local = bare.EndsWith(".local");
		bool numeric = true;
		for (int32 i = 0; i < bare.Length(); i++) {
			char c = bare.String()[i];
			if (!isdigit((unsigned char)c) && c != '.')
				numeric = false;
		}
		BString url(local || numeric ? "http://" : "https://");
		url << text;
		return url;
	}
	BString query;
	encode_query(text, &query);
	BString url(search.Length() > 0 ? search : "https://duckduckgo.com/?q=%s");
	if (url.FindFirst("%s") >= 0)
		url.ReplaceFirst("%s", query);
	else {
		url << query;
	}
	return url;
}


void
aomi_bookmark_bar(std::vector<BString>* titles, std::vector<BString>* urls)
{
	titles->clear();
	urls->clear();
	BPath dir;
	if (bookmarks_dir(&dir, "Bookmark bar") != B_OK)
		return;
	std::vector<std::pair<BString, BString> > found;
	BDirectory directory(dir.Path());
	BEntry entry;
	while (directory.GetNextEntry(&entry) == B_OK) {
		if (entry.IsDirectory())
			continue;
		BNode node(&entry);
		char url[2048];
		ssize_t n = node.ReadAttr("META:url", B_STRING_TYPE, 0, url,
			sizeof(url) - 1);
		if (n <= 0)
			continue;
		url[n] = '\0';
		char name[B_FILE_NAME_LENGTH];
		entry.GetName(name);
		found.push_back(std::make_pair(BString(name), BString(url)));
	}
	std::sort(found.begin(), found.end());
	for (size_t i = 0; i < found.size(); i++) {
		titles->push_back(found[i].first);
		urls->push_back(found[i].second);
	}
}


static status_t url_handler(const BString& scheme, entry_ref* ref);


status_t
aomi_open_external(const char* url)
{
	if (url == NULL)
		return B_BAD_VALUE;
	BString text(url);
	int32 colon = text.FindFirst(':');
	if (colon <= 0)
		return B_BAD_VALUE;
	BString scheme;
	text.CopyInto(scheme, 0, colon);
	scheme.ToLower();
	// Only schemes that hand an address to a program that asks the user
	// first. urlwrapper also takes file:, sh:, query:, telnet: and ssh:,
	// which would let any web page open files or start commands.
	static const char* const kAllowed[] = { "mailto", "tel", NULL };
	bool allowed = false;
	for (int32 i = 0; kAllowed[i] != NULL; i++) {
		if (scheme == kAllowed[i])
			allowed = true;
	}
	if (!allowed)
		return B_NOT_ALLOWED;
	entry_ref ref;
	status_t status = url_handler(scheme, &ref);
	if (status != B_OK)
		return status;
	const char* args[] = { url, NULL };
	status = be_roster->Launch(&ref, 1, const_cast<char**>(args));
	return status == B_ALREADY_RUNNING ? B_OK : status;
}


void
aomi_session_save(const std::vector<BString>& urls)
{
	BPath path;
	if (settings_path(&path, "AomiSession") != B_OK)
		return;
	BMessage message;
	for (size_t i = 0; i < urls.size(); i++)
		message.AddString("url", urls[i]);
	BFile file(path.Path(), B_CREATE_FILE | B_ERASE_FILE | B_WRITE_ONLY);
	if (file.InitCheck() == B_OK)
		message.Flatten(&file);
}


void
aomi_session_load(std::vector<BString>* urls)
{
	urls->clear();
	BPath path;
	if (settings_path(&path, "AomiSession") != B_OK)
		return;
	BFile file(path.Path(), B_READ_ONLY);
	BMessage message;
	if (file.InitCheck() != B_OK || message.Unflatten(&file) != B_OK)
		return;
	const char* url = NULL;
	for (int32 i = 0; message.FindString("url", i, &url) == B_OK; i++)
		urls->push_back(url);
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors

// Schemes a web page never hands to another program, even after a yes.
// Every scheme urlwrapper takes is refused as well, by its handler (see
// url_handler()): urlwrapper opens files, mounts volumes, runs queries and
// starts command-line programs for them, which a web page must not do.
static const char* const kNeverExternal[] = { "file", "sh", "query", "telnet",
	"ssh", "sftp", "ftp", "finger", "nfs", "javascript", "data", "about",
	"blob", "http", "https", NULL };


static BString
url_scheme(const char* url)
{
	BString text(url != NULL ? url : "");
	int32 colon = text.FindFirst(':');
	if (colon <= 0)
		return BString();
	BString scheme;
	text.CopyInto(scheme, 0, colon);
	scheme.ToLower();
	return scheme;
}


// The program that takes links of scheme: B_NAME_NOT_FOUND when none does,
// B_NOT_ALLOWED when that is urlwrapper.
static status_t
url_handler(const BString& scheme, entry_ref* ref)
{
	BString type("application/x-vnd.Be.URL.");
	type << scheme;
	if (be_roster->FindApp(type.String(), ref) != B_OK)
		return B_NAME_NOT_FOUND;
	BFile file(ref, B_READ_ONLY);
	BAppFileInfo info(&file);
	char signature[B_MIME_TYPE_LENGTH];
	if (info.InitCheck() != B_OK || info.GetSignature(signature) != B_OK)
		return B_NOT_ALLOWED;
	if (strcasecmp(signature, "application/x-vnd.Haiku-urlwrapper") == 0)
		return B_NOT_ALLOWED;
	return B_OK;
}


status_t
aomi_external_program(const char* url, BString* name)
{
	BString scheme = url_scheme(url);
	if (scheme.Length() == 0)
		return B_BAD_VALUE;
	for (int32 i = 0; kNeverExternal[i] != NULL; i++) {
		if (scheme == kNeverExternal[i])
			return B_NOT_ALLOWED;
	}
	entry_ref ref;
	status_t status = url_handler(scheme, &ref);
	if (status != B_OK)
		return status;
	if (name != NULL) {
		BFile file(&ref, B_READ_ONLY);
		BAppFileInfo info(&file);
		char shortName[B_MIME_TYPE_LENGTH];
		*name = ref.name;
		version_info version;
		if (info.InitCheck() == B_OK
			&& info.GetVersionInfo(&version, B_APP_VERSION_KIND) == B_OK
			&& version.short_info[0] != '\0') {
			strlcpy(shortName, version.short_info, sizeof(shortName));
			*name = shortName;
		}
	}
	return B_OK;
}


status_t
aomi_open_external_confirmed(const char* url)
{
	status_t status = aomi_external_program(url, NULL);
	if (status != B_OK)
		return status;
	// The program that was checked and named, not whatever the type points
	// at by now.
	entry_ref ref;
	status = url_handler(url_scheme(url), &ref);
	if (status != B_OK)
		return status;
	const char* args[] = { url, NULL };
	status = be_roster->Launch(&ref, 1, const_cast<char**>(args));
	return status == B_ALREADY_RUNNING ? B_OK : status;
}


// The registered link handlers: one "scheme" and one "url" per entry, in
// the order they were added.
static BLocker sHandlerLock("aomi handlers");


static status_t
handlers_load(BMessage* handlers)
{
	handlers->MakeEmpty();
	BPath path;
	status_t status = settings_path(&path, "AomiHandlers");
	if (status != B_OK)
		return status;
	BFile file(path.Path(), B_READ_ONLY);
	if (file.InitCheck() != B_OK)
		return B_OK;
	if (handlers->Unflatten(&file) != B_OK)
		handlers->MakeEmpty();
	return B_OK;
}


static status_t
handlers_save(const BMessage& handlers)
{
	BPath path;
	status_t status = settings_path(&path, "AomiHandlers");
	if (status != B_OK)
		return status;
	BString temporary(path.Path());
	temporary << ".new";
	{
		BFile file(temporary.String(),
			B_CREATE_FILE | B_ERASE_FILE | B_WRITE_ONLY);
		status = file.InitCheck();
		if (status == B_OK)
			status = handlers.Flatten(&file);
		if (status == B_OK)
			status = file.Sync();
	}
	if (status != B_OK || rename(temporary.String(), path.Path()) != 0) {
		unlink(temporary.String());
		return status != B_OK ? status : B_ERROR;
	}
	return B_OK;
}


static void
handlers_without(const BMessage& from, const char* scheme, const char* url,
	BMessage* to)
{
	to->MakeEmpty();
	const char* s = NULL;
	for (int32 i = 0; from.FindString("scheme", i, &s) == B_OK; i++) {
		const char* u = from.GetString("url", i, "");
		if (strcmp(s, scheme) == 0 && (url == NULL || strcmp(u, url) == 0))
			continue;
		to->AddString("scheme", s);
		to->AddString("url", u);
	}
}


status_t
aomi_handler_add(const char* scheme, const char* url)
{
	if (scheme == NULL || url == NULL || scheme[0] == '\0'
		|| strstr(url, "%s") == NULL)
		return B_BAD_VALUE;
	BAutolock locker(sHandlerLock);
	BMessage handlers;
	BMessage kept;
	handlers_load(&handlers);
	handlers_without(handlers, scheme, url, &kept);
	kept.AddString("scheme", scheme);
	kept.AddString("url", url);
	return handlers_save(kept);
}


status_t
aomi_handler_remove(const char* scheme, const char* url)
{
	if (scheme == NULL || url == NULL)
		return B_BAD_VALUE;
	BAutolock locker(sHandlerLock);
	BMessage handlers;
	BMessage kept;
	handlers_load(&handlers);
	handlers_without(handlers, scheme, url, &kept);
	return handlers_save(kept);
}


status_t
aomi_handler_target(const char* link, BString* target)
{
	BString scheme = url_scheme(link);
	if (scheme.Length() == 0 || target == NULL)
		return B_BAD_VALUE;
	BAutolock locker(sHandlerLock);
	BMessage handlers;
	handlers_load(&handlers);
	const char* found = NULL;
	const char* s = NULL;
	for (int32 i = 0; handlers.FindString("scheme", i, &s) == B_OK; i++) {
		if (scheme == s)
			found = handlers.GetString("url", i, NULL);
	}
	if (found == NULL)
		return B_NAME_NOT_FOUND;
	// The link goes in percent-encoded, like encodeURIComponent().
	BString encoded;
	for (const unsigned char* p = (const unsigned char*)link; *p != 0; p++) {
		if (isalnum(*p) || strchr("-_.!~*'()", *p) != NULL) {
			encoded << (char)*p;
		} else {
			char buffer[4];
			snprintf(buffer, sizeof(buffer), "%%%02X", *p);
			encoded << buffer;
		}
	}
	*target = found;
	target->ReplaceFirst("%s", encoded.String());
	return B_OK;
}


int32
aomi_handler_count()
{
	BAutolock locker(sHandlerLock);
	BMessage handlers;
	handlers_load(&handlers);
	int32 count = 0;
	type_code type;
	handlers.GetInfo("scheme", &type, &count);
	return count;
}


status_t
aomi_handlers_clear()
{
	BAutolock locker(sHandlerLock);
	return handlers_save(BMessage());
}


// The content blocker. The lists are EasyList and EasyPrivacy (dual
// licensed GPL-3.0-or-later and CC BY-SA 3.0, easylist.to). Aomi does not
// ship them: each computer downloads its own copy, see docs/LICENSING.md.
static const char* const kFilterLists[] = {
	"https://easylist.to/easylist/easylist.txt",
	"https://easylist.to/easylist/easyprivacy.txt",
	NULL
};
static const char* const kFilterFiles[] = { "easylist.txt",
	"easyprivacy.txt", NULL };
static const time_t kFilterMaxAge = 4 * 24 * 60 * 60;
static int32 sFilterWanted = 0;
static int32 sFilterThreads = 0;
// Set when the blocker is turned on while the thread still runs: it reads
// the lists once more before it ends.
static int32 sFilterAgain = 0;


// A content-blocker line for the technical page and AOMI_LOG, and stderr,
// so it is in the program's log in a test too.
static void
filter_log(const char* line)
{
	aomi_log_add(line);
	fprintf(stderr, "aomi: %s\n", line);
}


static status_t
filter_folder(BPath* path)
{
	status_t status = find_directory(B_USER_CACHE_DIRECTORY, path);
	if (status == B_OK)
		status = path->Append("Aomi/filters");
	if (status == B_OK)
		status = create_directory(path->Path(), 0700);
	return status;
}


// Reads the downloaded lists into one text. False when none is there.
static bool
filter_read(BString* rules, bool* stale)
{
	rules->Truncate(0);
	*stale = false;
	BPath folder;
	if (filter_folder(&folder) != B_OK)
		return false;
	time_t now = time(NULL);
	bool any = false;
	for (int32 i = 0; kFilterFiles[i] != NULL; i++) {
		BPath path(folder);
		path.Append(kFilterFiles[i]);
		struct stat info;
		if (stat(path.Path(), &info) != 0 || info.st_size <= 0
			|| info.st_size > 32 * 1024 * 1024) {
			*stale = true;
			continue;
		}
		if (now - info.st_mtime > kFilterMaxAge)
			*stale = true;
		BFile file(path.Path(), B_READ_ONLY);
		if (file.InitCheck() != B_OK)
			continue;
		// Read in pieces into a small buffer of its own and append, instead
		// of reading megabytes straight into the growing text: the kernel
		// only ever writes into that buffer, and a failed read is reported
		// instead of leaving the list silently empty.
		const size_t kChunk = 64 * 1024;
		char* chunk = new(std::nothrow) char[kChunk];
		if (chunk == NULL)
			continue;
		int32 before = rules->Length();
		off_t total = 0;
		ssize_t got;
		while ((got = file.Read(chunk, kChunk)) > 0) {
			rules->Append(chunk, got);
			total += got;
		}
		delete[] chunk;
		if (got < 0 || rules->Length() != before + total) {
			BString line;
			line.SetToFormat("content blocker: cannot read %s: %s",
				kFilterFiles[i], strerror(got < 0 ? got : B_NO_MEMORY));
			filter_log(line.String());
			rules->Truncate(before);
			continue;
		}
		rules->Append("\n");
		any = total > 0 || any;
	}
	return any;
}


// Downloads one list with curl to a file next to it, then renames it over
// the old one. No shell: the address is one argument.
static bool
filter_download(const char* url, const BPath& target)
{
	BString part(target.Path());
	// Per process: two Aomi programs may fetch at the same time.
	part << "." << (int32)getpid() << ".part";
	const char* args[] = { "/bin/curl", "-fsSL", "--proto", "=https",
		"--proto-redir", "=https", "--connect-timeout", "30", "--max-time",
		"300", "-o", part.String(), url, NULL };
	thread_id team = load_image(13, args, (const char**)environ);
	if (team < 0)
		return false;
	resume_thread(team);
	int result = 0;
	pid_t done;
	do {
		done = waitpid(team, &result, 0);
	} while (done < 0 && errno == EINTR);
	struct stat info;
	bool ok = done == team && WIFEXITED(result) && WEXITSTATUS(result) == 0
		&& stat(part.String(), &info) == 0 && info.st_size > 1024;
	// A list starts with "[Adblock Plus ...]".
	if (ok) {
		BFile file(part.String(), B_READ_ONLY);
		char head[16] = {};
		ok = file.Read(head, sizeof(head) - 1) > 0
			&& strncmp(head, "[Adblock", 8) == 0;
	}
	if (!ok || rename(part.String(), target.Path()) != 0) {
		unlink(part.String());
		return false;
	}
	return true;
}


static void
filter_set_if_wanted(const BString& rules)
{
	if (atomic_get(&sFilterWanted) == 0)
		return;
	int32 count = aomi_servo_set_content_filter(rules.String());
	BString line;
	line.SetToFormat("content blocker: %d rules", (int)count);
	filter_log(line.String());
}


static status_t
filter_thread(void*)
{
	for (;;) {
		do {
			atomic_set(&sFilterAgain, 0);
			BString rules;
			bool stale = false;
			if (filter_read(&rules, &stale))
				filter_set_if_wanted(rules);
			if (!stale || atomic_get(&sFilterWanted) == 0)
				continue;
			BPath folder;
			bool fetched = false;
			if (filter_folder(&folder) == B_OK) {
				for (int32 i = 0; kFilterLists[i] != NULL; i++) {
					BPath path(folder);
					path.Append(kFilterFiles[i]);
					if (filter_download(kFilterLists[i], path))
						fetched = true;
					else
						filter_log("content blocker: download failed");
				}
			}
			if (fetched && filter_read(&rules, &stale))
				filter_set_if_wanted(rules);
		} while (atomic_get(&sFilterAgain) != 0);
		atomic_add(&sFilterThreads, -1);
		// Turned on again just now: run once more unless another thread
		// does.
		if (atomic_get(&sFilterAgain) == 0)
			return B_OK;
		if (atomic_add(&sFilterThreads, 1) > 0) {
			atomic_add(&sFilterThreads, -1);
			return B_OK;
		}
	}
}


void
aomi_content_blocker_apply(bool on)
{
	atomic_set(&sFilterWanted, on ? 1 : 0);
	if (!on) {
		aomi_servo_set_content_filter(NULL);
		return;
	}
	// One thread at a time; a running one reads the lists again.
	atomic_set(&sFilterAgain, 1);
	if (atomic_add(&sFilterThreads, 1) > 0) {
		atomic_add(&sFilterThreads, -1);
		return;
	}
	thread_id thread = spawn_thread(filter_thread, "aomi content blocker",
		B_LOW_PRIORITY, NULL);
	if (thread < 0 || resume_thread(thread) != B_OK)
		atomic_add(&sFilterThreads, -1);
}


status_t
aomi_user_scripts_folder(BString* path)
{
	BPath folder;
	status_t status = find_directory(B_USER_SETTINGS_DIRECTORY, &folder);
	if (status == B_OK)
		status = folder.Append("Aomi/UserScripts");
	if (status == B_OK)
		status = create_directory(folder.Path(), 0700);
	if (status == B_OK && path != NULL)
		*path = folder.Path();
	return status;
}


static void
append_js_string(BString* out, const char* text)
{
	*out << "\"";
	for (const unsigned char* p = (const unsigned char*)text; *p != 0; p++) {
		switch (*p) {
			case '"': *out << "\\\""; break;
			case '\\': *out << "\\\\"; break;
			case '\n': *out << "\\n"; break;
			case '\r': *out << "\\r"; break;
			case '\t': *out << "\\t"; break;
			case '<': *out << "\\x3c"; break;
			default:
				if (*p < 0x20) {
					char buffer[8];
					snprintf(buffer, sizeof(buffer), "\\x%02x", *p);
					*out << buffer;
				} else
					*out << (char)*p;
				break;
		}
	}
	*out << "\"";
}


// The @match, @include and @exclude lines of a user script or style header,
// as JavaScript arrays of patterns where * is anything.
static void
script_patterns(const BString& source, BString* match, BString* exclude)
{
	*match = "[";
	*exclude = "[";
	int32 start = 0;
	while (start < source.Length()) {
		int32 end = source.FindFirst('\n', start);
		if (end < 0)
			end = source.Length();
		BString line;
		source.CopyInto(line, start, end - start);
		start = end + 1;
		line.Trim();
		// "// @match" in a script; "/* @match ... */" or " * @match" in a
		// style sheet, where // is not a comment.
		if (line.StartsWith("//") || line.StartsWith("/*"))
			line.Remove(0, 2);
		else if (line.StartsWith("*"))
			line.Remove(0, 1);
		else
			continue;
		if (line.EndsWith("*/"))
			line.Truncate(line.Length() - 2);
		line.Trim();
		BString* list = NULL;
		int32 skip = 0;
		if (line.StartsWith("@match")) {
			list = match;
			skip = 6;
		} else if (line.StartsWith("@include")) {
			list = match;
			skip = 8;
		} else if (line.StartsWith("@exclude")) {
			list = exclude;
			skip = 8;
		}
		if (list == NULL)
			continue;
		line.Remove(0, skip);
		line.Trim();
		if (line.Length() == 0)
			continue;
		if (list->Length() > 1)
			*list << ",";
		append_js_string(list, line.String());
	}
	*match << "]";
	*exclude << "]";
}


// The script that runs a user script or user style only where its header
// says (everywhere without @match or @include).
static BString
wrap_user_content(const BString& source, bool style)
{
	BString match;
	BString exclude;
	script_patterns(source, &match, &exclude);
	BString out;
	out << "(function(){var m=" << match << ",x=" << exclude
		<< ",u=location.href;function t(p){return new RegExp('^'+p.replace("
		"/[.+?^${}()|[\\]\\\\]/g,'\\\\$&').replace(/\\*/g,'.*')+'$')"
		".test(u)}if(m.length&&!m.some(t))return;if(x.some(t))return;\n";
	if (style) {
		out << "var c=";
		append_js_string(&out, source.String());
		out << ";function a(){var s=document.createElement('style');"
			"s.textContent=c;(document.head||document.documentElement)"
			".appendChild(s)}if(document.documentElement)a();else "
			"document.addEventListener('DOMContentLoaded',a);\n";
	} else
		out << source << "\n";
	out << "})();";
	return out;
}


void
aomi_user_scripts_apply(bool on)
{
	BMessage sources;
	BString folder;
	if (on && aomi_user_scripts_folder(&folder) == B_OK) {
		BDirectory directory(folder.String());
		std::vector<BString> names;
		BEntry entry;
		while (directory.GetNextEntry(&entry, true) == B_OK) {
			char name[B_FILE_NAME_LENGTH];
			if (entry.GetName(name) != B_OK || !entry.IsFile())
				continue;
			BString leaf(name);
			if (leaf.EndsWith(".js") || leaf.EndsWith(".css"))
				names.push_back(leaf);
		}
		std::sort(names.begin(), names.end());
		for (size_t i = 0; i < names.size(); i++) {
			BPath path(folder.String(), names[i].String());
			BFile file(path.Path(), B_READ_ONLY);
			off_t size = 0;
			if (file.InitCheck() != B_OK || file.GetSize(&size) != B_OK
				|| size <= 0 || size > 1024 * 1024)
				continue;
			BString source;
			char* buffer = source.LockBuffer(size + 1);
			ssize_t got = buffer != NULL ? file.Read(buffer, size) : -1;
			source.UnlockBuffer(got > 0 ? got : 0);
			if (got <= 0)
				continue;
			sources.AddString("source",
				wrap_user_content(source, names[i].EndsWith(".css")));
			aomi_log_add(BString("user script ").Append(names[i]).String());
		}
	}
	aomi_servo_set_user_scripts(sources);
}

// SPDX-SnippetEnd
