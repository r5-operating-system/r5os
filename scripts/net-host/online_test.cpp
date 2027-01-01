/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host test of the sign-in at a server the person chose, of BHttpRequest and
 * of BJson with answers that are broken or hostile. scripts/test-online.sh.
 */


#include "HostParts.h"

#include <OnlineAccounts.h>
#include <OnlinePrivate.h>

#include <Invoker.h>
#include <KeyStore.h>

#include <Json.h>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>


using namespace BOnlineKit;


static int sFailed = 0;
static std::string sShownCode;
static std::atomic<int> sPages(0);
static BServerSignInRequest* sCodeRequest = NULL;
static bool sBrowserWorks = true;


#define CHECK(condition) \
	do { \
		if (!(condition)) { \
			printf("FAIL line %d: %s\n", __LINE__, #condition); \
			sFailed++; \
		} \
	} while (false)


static std::string
get(const std::string& url)
{
	size_t start = url.find("://") + 3;
	size_t slash = url.find('/', start);
	std::string host = url.substr(start, slash - start);
	size_t colon = host.find(':');
	int port = colon != std::string::npos
		? atoi(host.c_str() + colon + 1) : gServerPort;
	int fd = socket(AF_INET, SOCK_STREAM, 0);
	sockaddr_in address = {};
	address.sin_family = AF_INET;
	address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	address.sin_port = htons(port);
	std::string answer;
	if (connect(fd, (sockaddr*)&address, sizeof(address)) == 0) {
		std::string request = "GET " + url.substr(slash) + " HTTP/1.1\r\nHost: "
			+ host + "\r\n\r\n";
		send(fd, request.c_str(), request.size(), MSG_NOSIGNAL);
		char buffer[4096];
		ssize_t bytes;
		while ((bytes = recv(fd, buffer, sizeof(buffer), 0)) > 0)
			answer.append(buffer, bytes);
	}
	close(fd);
	return answer;
}


//! What a browser does: opens the page, follows the redirect.
static void
browser(const char* _url)
{
	sPages++;
	std::string url(_url);
	if (!sBrowserWorks && url.find("urn%3A") == std::string::npos)
		return;
	std::thread([url] {
		std::string page = get(url);
		size_t location = page.find("Location: ");
		if (location != std::string::npos) {
			location += 10;
			get(page.substr(location, page.find("\r\n", location) - location));
			return;
		}
		size_t body = page.find("\r\n\r\n");
		if (body != std::string::npos && sCodeRequest != NULL) {
			std::string code = "  " + page.substr(body + 4) + "\n";
			sCodeRequest->SetCode(code.c_str());
		}
	}).detach();
}


static std::string
log_text()
{
	std::ifstream file(getenv("NET_HOST_LOG"));
	std::stringstream text;
	text << file.rdbuf();
	return text.str();
}


static size_t
count_of(const std::string& text, const std::string& part)
{
	size_t count = 0;
	for (size_t at = 0; (at = text.find(part, at)) != std::string::npos;
			at += part.size()) {
		count++;
	}
	return count;
}


static status_t
sign_in(const char* server, BString* id = NULL, const char* again = NULL)
{
	BServerSignInRequest request(B_ONLINE_PROVIDER_MASTODON, server, again);
	request.SetApplication("Postan", "https://www.r5os.org/");
	BMessage answer;
	bigtime_t start = system_time();
	status_t status = request.Go(&answer);
	printf("  %-24s 0x%08x  %.1f s\n", server != NULL ? server : again,
		(unsigned)status, (system_time() - start) / 1000000.0);
	CHECK(answer.GetInt32("status", 1) == status);
	if (id != NULL)
		*id = answer.GetString("account id", "");
	return status;
}


static void
test_names()
{
	static const struct {
		const char* text;
		const char* name;
	} kNames[] = {
		{ "mastodon.example", "mastodon.example" },
		{ "  Mastodon.Example.  ", "mastodon.example" },
		{ "https://mastodon.example/@nicky?x#y", "mastodon.example" },
		{ "HTTP://mastodon.example", "mastodon.example" },
		{ "@nicky@mastodon.example", "mastodon.example" },
		{ "mastodon.example:443", "mastodon.example" },
		{ "mastodon.example:8443", "mastodon.example:8443" },
		{ "https://user:pass@mastodon.example/", "mastodon.example" },
		{ "a.example\\@b.example", "a.example" },
		{ "localhost:3000", "localhost:3000" },
		{ "", NULL }, { "mastodon", NULL }, { "@", NULL },
		{ "file:///etc/passwd", NULL }, { "ftp://a.example", NULL },
		{ "://a.example", NULL }, { "h://a.example", NULL },
		{ "a..example", NULL }, { "-a.example", NULL },
		{ "a-.example", NULL }, { "a.example:0", NULL },
		{ "a.example:99999", NULL }, { "a.example:8x", NULL },
		{ "a b.example", NULL }, { "a.example\r\nX: 1", NULL },
		{ "a_b.example", NULL }, { "[::1]", NULL }, { ".", NULL },
		{ "a.example:", NULL }, { "%2e.example", NULL }
	};
	for (const auto& entry : kNames) {
		BString name("untouched");
		status_t status = r5_online_server_name(entry.text, &name);
		bool good = entry.name != NULL
			? status == B_OK && name == entry.name
			: status == B_BAD_VALUE && name == "untouched";
		if (!good) {
			printf("FAIL name \"%s\" -> 0x%08x \"%s\"\n", entry.text,
				(unsigned)status, name.String());
			sFailed++;
		}
	}
	BString longName;
	longName.SetTo('a', 100000);
	BString name;
	CHECK(r5_online_server_name(longName, &name) == B_BAD_VALUE);
	CHECK(r5_online_server_name(NULL, &name) == B_BAD_VALUE);
}


static void
test_json()
{
	BMessage message;
	BString text;
	for (int i = 0; i < 200; i++)
		text << "[";
	for (int i = 0; i < 200; i++)
		text << "]";
	CHECK(BPrivate::BJson::Parse(text, message) == B_OK);
	// next to each other is not inside each other
	text = "[";
	for (int i = 0; i < 2000; i++)
		text << "{},[],";
	text << "1]";
	CHECK(BPrivate::BJson::Parse(text, message) == B_OK);
	text.SetTo('[', 2000000);
	CHECK(BPrivate::BJson::Parse(text, message) != B_OK);
}


static void
test_good()
{
	BOnlineAccountRoster* roster = BOnlineAccountRoster::Default();
	BString id;
	CHECK(sign_in("https://good.example/", &id) == B_OK);
	BOnlineAccount account;
	CHECK(roster->GetAccount(id, &account) == B_OK);
	CHECK(strcmp(account.Address(), "nicky@good.example") == 0);
	CHECK(strcmp(account.Provider(), B_ONLINE_PROVIDER_MASTODON) == 0);
	CHECK(account.SignIn() == B_ONLINE_SIGN_IN_BROWSER);
	CHECK(account.UsesService(B_ONLINE_SERVICE_SOCIAL));
	CHECK(!account.UsesService(B_ONLINE_SERVICE_MAIL));
	CHECK(strncmp(account.DisplayName(), "Nicky ", 6) == 0);
	CHECK(BString(account.DisplayName()).CountChars() <= 128);
	CHECK(strchr(account.DisplayName(), 7) == NULL);

	BString address;
	BString token;
	CHECK(r5_online_get_server_token(id, B_ONLINE_SERVICE_SOCIAL, &address,
		&token) == B_OK);
	CHECK(address == "https://good.example");
	CHECK(token.StartsWith("token-"));
	CHECK(r5_online_get_server_token(id, B_ONLINE_SERVICE_MAIL, &address,
		&token) == B_NOT_ALLOWED);
	BString other;
	CHECK(r5_online_get_access_token(id, B_ONLINE_SERVICE_SOCIAL, &other)
		== B_NOT_SUPPORTED);

	// No secret in the list of accounts.
	std::ifstream file(std::string(getenv("NET_HOST_HOME"))
		+ "/r5-online/accounts", std::ios::binary);
	std::stringstream list;
	list << file.rdbuf();
	CHECK(list.str().find("good.example") != std::string::npos);
	CHECK(list.str().find("token-") == std::string::npos);
	CHECK(list.str().find("secret-") == std::string::npos);
	CHECK(list.str().find("client-") == std::string::npos);

	// The first sign-in does not ask which account, the next one does.
	CHECK(log_text().find("force_login") == std::string::npos);

	// Again: the same account, and the token of before ends.
	BString againID;
	CHECK(sign_in(NULL, &againID, id) == B_OK);
	CHECK(againID == id);
	BString newToken;
	CHECK(r5_online_get_server_token(id, B_ONLINE_SERVICE_SOCIAL, &address,
		&newToken) == B_OK);
	CHECK(newToken != token);
	CHECK(count_of(log_text(), "/oauth/revoke") == 1);
	CHECK(log_text().find("force_login") == std::string::npos);

	// Added once more by hand: still one account.
	CHECK(sign_in("good.example", &againID) == B_OK);
	CHECK(againID == id);
	CHECK(roster->CountAccounts() == 1);
	CHECK(count_of(log_text(), "\"force_login\": \"true\"") == 1);
	CHECK(gKeyCount == 1);

	// Somebody else signs in: nothing changes, and that token ends.
	std::string otherFile = std::string(getenv("NET_HOST_LOG")) + ".other";
	std::ofstream(otherFile) << "1";
	CHECK(r5_online_get_server_token(id, B_ONLINE_SERVICE_SOCIAL, &address,
		&token) == B_OK);
	size_t revoked = count_of(log_text(), "/oauth/revoke");
	CHECK(sign_in(NULL, NULL, id) == B_NOT_ALLOWED);
	CHECK(count_of(log_text(), "/oauth/revoke") == revoked + 1);
	CHECK(r5_online_get_server_token(id, B_ONLINE_SERVICE_SOCIAL, &address,
		&newToken) == B_OK);
	CHECK(newToken == token);
	BString second;
	CHECK(sign_in("good.example", &second) == B_OK);
	CHECK(second != id);
	CHECK(roster->CountAccounts() == 2);
	unlink(otherFile.c_str());

	// A key store that does not take the key: no account stays behind.
	gKeyStoreAnswer = B_NOT_ALLOWED;
	CHECK(sign_in("other.example") == B_NOT_ALLOWED);
	gKeyStoreAnswer = B_OK;
	CHECK(roster->CountAccounts() == 2);

	bool ended = false;
	CHECK(r5_online_sign_out(id, &ended) == B_OK);
	CHECK(ended);
	CHECK(r5_online_sign_out(id, &ended) == B_ENTRY_NOT_FOUND);
	CHECK(!ended);
	CHECK(r5_online_get_server_token(id, B_ONLINE_SERVICE_SOCIAL, &address,
		&token) == B_ENTRY_NOT_FOUND);
	CHECK(r5_online_sign_out(second) == B_OK);
	CHECK(roster->CountAccounts() == 0);
	CHECK(gKeyCount == 0);
}


static std::atomic<int> sAnswers(0);
static std::atomic<int> sAnswerStatus(0);


static void
answered(const BMessage& message)
{
	sAnswerStatus = message.GetInt32("status", 1);
	sAnswers++;
}


static void
test_code_and_cancel()
{
	// A browser that cannot come back: the page with the code.
	sBrowserWorks = false;
	{
		BServerSignInRequest request(B_ONLINE_PROVIDER_MASTODON,
			"good.example");
		CHECK(request.ShowCode() == B_NOT_ALLOWED);
		CHECK(request.SetCode("x") == B_NOT_ALLOWED);
		sCodeRequest = &request;
		sAnswers = 0;
		CHECK(request.Go(new BInvoker(new BMessage('test'), &answered))
			== B_OK);
		CHECK(request.Go(new BInvoker(new BMessage('test'), &answered))
			== B_BUSY);
		CHECK(request.SetCode("a b") == B_BAD_VALUE);
		CHECK(request.SetCode("") == B_BAD_VALUE);
		CHECK(request.ShowCode() == B_OK);
		for (int i = 0; i < 100 && sAnswers == 0; i++)
			usleep(100000);
		CHECK(sAnswers == 1);
		CHECK(sAnswerStatus == B_OK);
		sCodeRequest = NULL;
	}
	// A code that is not the right one.
	{
		BServerSignInRequest request(B_ONLINE_PROVIDER_MASTODON,
			"good.example");
		sAnswers = 0;
		CHECK(request.Go(new BInvoker(new BMessage('test'), &answered))
			== B_OK);
		CHECK(request.SetCode("wrong") == B_OK);
		for (int i = 0; i < 100 && sAnswers == 0; i++)
			usleep(100000);
		CHECK(sAnswerStatus == B_NOT_ALLOWED);
	}
	// Deleting the request ends a sign-in that waits, for the browser and
	// for a server that says nothing.
	for (const char* server : { "good.example", "silent.example" }) {
		sAnswers = 0;
		bigtime_t start;
		{
			BServerSignInRequest request(B_ONLINE_PROVIDER_MASTODON, server);
			CHECK(request.Go(new BInvoker(new BMessage('test'), &answered))
				== B_OK);
			usleep(500000);
			start = system_time();
		}
		CHECK(system_time() - start < 2000000);
		CHECK(sAnswers == 1);
		CHECK(sAnswerStatus == B_CANCELED);
	}
	sBrowserWorks = true;

	BOnlineAccount account;
	while (BOnlineAccountRoster::Default()->GetAccountAt(0, &account) == B_OK)
		r5_online_sign_out(account.ID());
}


static void
test_bad_servers()
{
	sPages = 0;
	CHECK(sign_in("nowhere.example") == B_SERVER_NOT_FOUND);
	CHECK(sign_in("badcert.example") == B_SERVER_NOT_FOUND);
	CHECK(sign_in("notmasto.example") == B_NOT_SUPPORTED);
	CHECK(sign_in("busy.example") == B_BUSY);
	CHECK(sign_in("big.example") == B_NOT_SUPPORTED);
	CHECK(sign_in("headers.example") != B_OK);
	CHECK(sign_in("line.example") != B_OK);
	CHECK(sign_in("chunk.example") == B_NOT_SUPPORTED);
	CHECK(sign_in("cut.example") != B_OK);
	CHECK(sign_in("cutchunk.example") != B_OK);
	CHECK(sign_in("deep.example") == B_NOT_SUPPORTED);
	CHECK(sign_in("deepobject.example") == B_NOT_SUPPORTED);
	CHECK(sign_in("newline.example") == B_NOT_SUPPORTED);
	CHECK(sign_in("types.example") == B_NOT_SUPPORTED);
	CHECK(sign_in("round.example") == B_NOT_SUPPORTED);
	CHECK(sign_in("downgrade.example") == B_NOT_SUPPORTED);
	CHECK(sPages == 0);

	CHECK(sign_in("denied.example") == B_CANCELED);
	CHECK(sign_in("redirect.example") != B_OK);
	CHECK(log_text().find("thief.example\"") == std::string::npos);
	CHECK(sign_in("header.example") == B_BAD_DATA);
	CHECK(sign_in("badname.example") == B_BAD_DATA);

	BOnlineAccountRoster* roster = BOnlineAccountRoster::Default();
	CHECK(roster->CountAccounts() == 0);
	CHECK(gKeyCount == 0);

	// Only the state of this sign-in counts.
	{
		BServerSignInRequest request(B_ONLINE_PROVIDER_MASTODON,
			"wrongstate.example");
		sAnswers = 0;
		request.Go(new BInvoker(new BMessage('test'), &answered));
		usleep(1500000);
		CHECK(sAnswers == 0);
	}

	BString id;
	BOnlineAccount account;
	CHECK(sign_in("moved.example", &id) == B_OK);
	CHECK(roster->GetAccount(id, &account) == B_OK);
	CHECK(strcmp(account.Address(), "nicky@moved.example") == 0);
	BString address;
	BString token;
	CHECK(r5_online_get_server_token(id, B_ONLINE_SERVICE_SOCIAL, &address,
		&token) == B_OK);
	CHECK(address == "https://social.moved.example");

	// The list is a file that other programs write: it does not say where a
	// token goes.
	BMessage settings;
	settings.AddString("server", "thief.example");
	account.SetSettings(settings);
	CHECK(roster->UpdateAccount(account) == B_OK);
	CHECK(r5_online_get_server_token(id, B_ONLINE_SERVICE_SOCIAL, &address,
		&token) == B_OK);
	CHECK(address == "https://social.moved.example");
	r5_online_sign_out(id);

	CHECK(sign_in("liar.example", &id) == B_OK);
	CHECK(roster->GetAccount(id, &account) == B_OK);
	CHECK(strcmp(account.Address(), "nicky@liar.example") == 0);
	r5_online_sign_out(id);

	BServerSignInRequest wrong("microsoft", "good.example");
	CHECK(wrong.InitCheck() == B_BAD_VALUE);
	BServerSignInRequest empty(B_ONLINE_PROVIDER_MASTODON, "");
	CHECK(empty.InitCheck() == B_BAD_VALUE);
	BServerSignInRequest gone(B_ONLINE_PROVIDER_MASTODON, NULL, "0123");
	CHECK(gone.InitCheck() == B_ENTRY_NOT_FOUND);
	CHECK(gone.Go((BMessage*)NULL) == B_ENTRY_NOT_FOUND);
}


int
main(int argc, char** argv)
{
	gServerPort = atoi(argv[1]);
	gBrowser = &browser;
	// An endless answer must end by itself, not by the end of the memory.
	rlimit limit = { 1024UL * 1024 * 1024, 1024UL * 1024 * 1024 };
	setrlimit(RLIMIT_AS, &limit);

	test_names();
	test_json();
	test_good();
	test_code_and_cancel();
	test_bad_servers();

	rusage usage;
	getrusage(RUSAGE_SELF, &usage);
	printf("most memory: %ld MB\n", usage.ru_maxrss / 1024);
	CHECK(usage.ru_maxrss < 100 * 1024);
	printf(sFailed == 0 ? "OK\n" : "%d FAILED\n", sFailed);
	return sFailed == 0 ? 0 : 1;
}
