/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The server lookup of Settings > Online accounts (ServerLookup.h). The
 * built-in list, the MX record and the guess are Haiku's AutoConfig
 * (src/preferences/mail, with R5 snippets); Thunderbird's lookup is an
 * HTTPS request for the mail domain to autoconfig.thunderbird.net, which
 * the owner chose on 10 Dec 2026, knowing it tells Mozilla the domain.
 */


#include "ServerLookup.h"

#include <Autolock.h>
#include <DataIO.h>
#include <OS.h>
#include <Url.h>

#include <HttpRequest.h>
#include <HttpResult.h>
#include <UrlProtocolRoster.h>

#include <ctype.h>
#include <new>
#include <stdlib.h>
#include <string.h>

#include "AutoConfig.h"


using namespace BPrivate::Network;


static const char* kISPDB = "https://autoconfig.thunderbird.net/v1.1/";
static const bigtime_t kLookupTimeout = 15000000LL;
static const off_t kMaxAnswer = 65536;


int32
default_imap_port(int32 security)
{
	return security == kSecuritySSL ? 993 : 143;
}


int32
default_smtp_port(int32 security)
{
	if (security == kSecuritySSL)
		return 465;
	return 587;
}


static bool
valid_host(const BString& host)
{
	if (host.IsEmpty() || host.Length() > 253 || host[0] == '.'
		|| host[0] == '-') {
		return false;
	}
	for (int32 i = 0; i < host.Length(); i++) {
		char c = host[i];
		if (!isalnum((unsigned char)c) && c != '.' && c != '-')
			return false;
	}
	return true;
}


static void
split_address(const char* address, BString& local, BString& domain)
{
	BString text(address);
	int32 at = text.FindLast('@');
	if (at < 0) {
		local = text;
		domain.Truncate(0);
		return;
	}
	text.CopyInto(local, 0, at);
	text.CopyInto(domain, at + 1, text.Length() - at - 1);
	domain.ToLower();
}


static void
fill_placeholders(BString& text, const char* address)
{
	BString local;
	BString domain;
	split_address(address, local, domain);
	text.ReplaceAll("%EMAILADDRESS%", address);
	text.ReplaceAll("%EMAILLOCALPART%", local.String());
	text.ReplaceAll("%EMAILDOMAIN%", domain.String());
}


// #pragma mark - Thunderbird's database


//! The text of the first <tag>…</tag> in [start, end), entities undone.
static BString
element_text(const BString& xml, int32 start, int32 end, const char* tag)
{
	BString open;
	open << '<' << tag << '>';
	BString close;
	close << "</" << tag << '>';
	int32 from = xml.FindFirst(open, start);
	if (from < 0 || from >= end)
		return BString();
	from += open.Length();
	int32 to = xml.FindFirst(close, from);
	if (to < 0 || to > end)
		return BString();
	BString text;
	xml.CopyInto(text, from, to - from);
	text.Trim();
	text.ReplaceAll("&lt;", "<");
	text.ReplaceAll("&gt;", ">");
	text.ReplaceAll("&quot;", "\"");
	text.ReplaceAll("&apos;", "'");
	text.ReplaceAll("&amp;", "&");
	return text;
}


/*!	The first <element type="kind"> … </element> of the answer: Thunderbird
	lists the server it recommends first.
*/
static bool
find_server(const BString& xml, const char* element, const char* kind,
	const char* address, BString& host, int32& port, int32& security,
	BString& username)
{
	BString open;
	open << '<' << element << " type=\"" << kind << "\"";
	BString close;
	close << "</" << element << '>';
	int32 start = xml.FindFirst(open);
	if (start < 0)
		return false;
	int32 end = xml.FindFirst(close, start);
	if (end < 0)
		return false;

	host = element_text(xml, start, end, "hostname");
	fill_placeholders(host, address);
	host.ToLower();
	if (!valid_host(host))
		return false;

	BString socket = element_text(xml, start, end, "socketType");
	if (socket == "SSL")
		security = kSecuritySSL;
	else if (socket == "STARTTLS")
		security = kSecurityStartTLS;
	else {
		// R5 sends no password without encryption on its own advice.
		return false;
	}

	BString portText = element_text(xml, start, end, "port");
	port = atoi(portText.String());
	if (port <= 0 || port > 65535)
		port = strcmp(element, "incomingServer") == 0
			? default_imap_port(security) : default_smtp_port(security);

	username = element_text(xml, start, end, "username");
	fill_placeholders(username, address);
	return true;
}


/*!	Takes at most kMaxAnswer bytes; a longer answer makes the write fail,
	so the request ends there instead of filling memory (code review).
*/
class LimitedMallocIO : public BMallocIO {
public:
	LimitedMallocIO()
		:
		fTooLong(false)
	{
	}

	virtual ssize_t WriteAt(off_t position, const void* buffer, size_t size)
	{
		if (position < 0 || position + (off_t)size > kMaxAnswer) {
			fTooLong = true;
			return B_NO_MEMORY;
		}
		return BMallocIO::WriteAt(position, buffer, size);
	}

	bool TooLong() const
	{
		return fTooLong;
	}

private:
	bool fTooLong;
};


status_t
ServerLookup::_Thunderbird(BMessage& servers)
{
	const char* address = fAddress.String();
	BString local;
	BString domain;
	split_address(address, local, domain);
	if (domain.IsEmpty())
		return B_BAD_VALUE;

	BString text(kISPDB);
	text << BUrl::UrlEncode(domain, true);
	BUrl url(text.String(), true);
	if (!url.IsValid())
		return B_BAD_VALUE;

	LimitedMallocIO answer;
	BUrlRequest* request = BUrlProtocolRoster::MakeRequest(url, &answer,
		NULL, NULL);
	BHttpRequest* http = dynamic_cast<BHttpRequest*>(request);
	if (http == NULL) {
		delete request;
		return B_NOT_SUPPORTED;
	}
	// No redirects: the answer comes from autoconfig.thunderbird.net over
	// HTTPS or not at all (code review, 10 Dec 2026). A redirect is a 3xx,
	// which counts as not found.
	http->SetFollowLocation(false);

	fLock.Lock();
	if (fCancelled) {
		fLock.Unlock();
		delete http;
		return B_CANCELED;
	}
	fRequest = http;
	thread_id thread = http->Run();
	fLock.Unlock();
	if (thread < 0) {
		fLock.Lock();
		fRequest = NULL;
		fLock.Unlock();
		delete http;
		return thread;
	}

	status_t threadStatus;
	if (wait_for_thread_etc(thread, B_RELATIVE_TIMEOUT, kLookupTimeout,
			&threadStatus) != B_OK) {
		http->Stop();
		wait_for_thread(thread, &threadStatus);
	}
	fLock.Lock();
	fRequest = NULL;
	fLock.Unlock();

	int32 statusCode = dynamic_cast<const BHttpResult&>(http->Result())
		.StatusCode();
	delete http;
	if (_Cancelled())
		return B_CANCELED;
	if (statusCode != 200 || answer.TooLong() || answer.BufferLength() == 0)
		return B_ENTRY_NOT_FOUND;

	BString xml(static_cast<const char*>(answer.Buffer()),
		answer.BufferLength());
	BString imapHost;
	BString smtpHost;
	BString imapUser;
	BString smtpUser;
	int32 imapPort = 0;
	int32 smtpPort = 0;
	int32 imapSecurity = kSecuritySSL;
	int32 smtpSecurity = kSecuritySSL;
	if (!find_server(xml, "incomingServer", "imap", address, imapHost,
			imapPort, imapSecurity, imapUser)
		|| !find_server(xml, "outgoingServer", "smtp", address, smtpHost,
			smtpPort, smtpSecurity, smtpUser)) {
		return B_ENTRY_NOT_FOUND;
	}

	servers.AddString("source", "thunderbird");
	servers.AddString("imap host", imapHost);
	servers.AddInt32("imap port", imapPort);
	servers.AddInt32("imap security", imapSecurity);
	servers.AddString("smtp host", smtpHost);
	servers.AddInt32("smtp port", smtpPort);
	servers.AddInt32("smtp security", smtpSecurity);
	servers.AddString("username",
		imapUser.IsEmpty() ? address : imapUser.String());
	return B_OK;
}


// #pragma mark - Haiku's AutoConfig


static void
add_provider_info(const provider_info& info, const char* source,
	const char* address, BMessage& servers)
{
	// The list's "SSL" values (ProviderInfo/ReadMe): 1 SSL, 2 STARTTLS
	// (#5175). 0, unencrypted in Haiku's list, also becomes STARTTLS:
	// this page never sets up an unencrypted account.
	int32 imapSecurity = info.ssl_imap == 1 ? kSecuritySSL
		: kSecurityStartTLS;
	int32 smtpSecurity = info.ssl_smtp == 1 ? kSecuritySSL
		: kSecurityStartTLS;
	servers.AddString("source", source);
	servers.AddString("imap host", info.imap_server);
	servers.AddInt32("imap port", default_imap_port(imapSecurity));
	servers.AddInt32("imap security", imapSecurity);
	servers.AddString("smtp host", info.smtp_server);
	servers.AddInt32("smtp port", default_smtp_port(smtpSecurity));
	servers.AddInt32("smtp security", smtpSecurity);

	// AutoConfig.h: 0 the address, 1 the part before the @.
	BString local;
	BString domain;
	split_address(address, local, domain);
	servers.AddString("username",
		info.username_pattern == 1 ? local.String() : address);
}


// #pragma mark - ServerLookup


ServerLookup::ServerLookup(const char* address, BMessenger target)
	:
	fAddress(address),
	fTarget(target),
	fLock("mail server lookup"),
	fRequest(NULL),
	fCancelled(false),
	fThread(-1)
{
}


ServerLookup::~ServerLookup()
{
	Cancel();
	if (fThread >= 0) {
		status_t result;
		wait_for_thread(fThread, &result);
	}
}


status_t
ServerLookup::Start()
{
	if (fThread >= 0)
		return B_BUSY;
	fThread = spawn_thread(&_Thread, "mail server lookup", B_NORMAL_PRIORITY,
		this);
	if (fThread < 0)
		return fThread;
	return resume_thread(fThread);
}


void
ServerLookup::Cancel()
{
	BAutolock locker(fLock);
	fCancelled = true;
	if (fRequest != NULL)
		fRequest->Stop();
}


bool
ServerLookup::_Cancelled()
{
	BAutolock locker(fLock);
	return fCancelled;
}


/*static*/ status_t
ServerLookup::_Thread(void* self)
{
	static_cast<ServerLookup*>(self)->_Run();
	return B_OK;
}


void
ServerLookup::_Run()
{
	const char* address = fAddress.String();
	BMessage servers(kMsgServersFound);
	AutoConfig config;
	provider_info info = provider_info();
	status_t status = B_ENTRY_NOT_FOUND;
	if (config.GetBuiltInInfo(address, &info) == B_OK
		&& valid_host(info.imap_server) && valid_host(info.smtp_server)) {
		add_provider_info(info, "list", address, servers);
		status = B_OK;
	} else if (!_Cancelled() && _Thunderbird(servers) == B_OK) {
		status = B_OK;
	} else if (!_Cancelled()) {
		servers.MakeEmpty();
		info = provider_info();
		if (config.GetMXInfo(address, &info) == B_OK
			&& valid_host(info.imap_server)) {
			info.ssl_imap = 1;
			info.ssl_smtp = 1;
			add_provider_info(info, "mx", address, servers);
		} else {
			info = provider_info();
			if (config.GetGuessedInfo(address, &info) == B_OK)
				add_provider_info(info, "guess", address, servers);
		}
		status = servers.HasString("imap host") ? B_OK : B_ENTRY_NOT_FOUND;
	}

	if (_Cancelled())
		return;
	servers.what = kMsgServersFound;
	servers.AddString("address", address);
	servers.AddInt32("status", status);
	fTarget.SendMessage(&servers);
}
