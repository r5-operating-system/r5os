/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Gets feeds, saves the new articles and says so.
 */


#include <Application.h>
#include <Catalog.h>
#include <DataIO.h>
#include <Entry.h>
#include <MessageQueue.h>
#include <Messenger.h>
#include <Notification.h>
#include <OS.h>
#include <StringFormat.h>
#include <StringList.h>
#include <Url.h>

#include <HttpHeaders.h>
#include <HttpRequest.h>
#include <HttpResult.h>
#include <UrlProtocolRoster.h>

#include <time.h>

#include <algorithm>
#include <vector>

#include "FeedParser.h"
#include "Pogger.h"
#include "Store.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Updater"


using namespace BPrivate::Network;


static const size_t kLargestFeed = 16 * 1024 * 1024;
static const bigtime_t kTimeout = 30000000;
	// for one answer
static const int kMostRedirects = 8;
static const size_t kFirstArticles = 25;
	// of a feed that is new here; some give everything since 1999


// Takes no more than it is allowed.
class LimitedIO : public BMallocIO {
public:
								LimitedIO();
	virtual	ssize_t				WriteAt(off_t position, const void* buffer,
									size_t size);
			bool				TooLong() const { return fTooLong; }

private:
			bool				fTooLong;
};


LimitedIO::LimitedIO()
	:
	fTooLong(false)
{
}


ssize_t
LimitedIO::WriteAt(off_t position, const void* buffer, size_t size)
{
	if (position < 0 || size > kLargestFeed
		|| (size_t)position > kLargestFeed - size) {
		fTooLong = true;
		return B_NO_MEMORY;
	}
	return BMallocIO::WriteAt(position, buffer, size);
}


struct Answer {
	int32		code;
	std::string	address;
		// where it came from in the end
	std::string	tag;
	std::string	location;
	std::string	data;
};


static std::string
header(const BHttpHeaders& headers, const char* name)
{
	const char* const value = headers.HeaderValue(name);
	return value != NULL ? value : "";
}


static status_t
fetch_once(const std::string& address, const BString& tag, Answer& answer)
{
	const BUrl url(address.c_str(), true);
	if (!url.IsValid())
		return B_BAD_VALUE;
	LimitedIO data;
	BUrlRequest* const request = BUrlProtocolRoster::MakeRequest(url, &data);
	BHttpRequest* const http = dynamic_cast<BHttpRequest*>(request);
	if (http == NULL) {
		delete request;
		return B_NOT_SUPPORTED;
	}
	// fetch() follows, so that a feed cannot send us to a file.
	http->SetFollowLocation(false);
	http->SetUserAgent("Pogger/" POGGER_VERSION);
	BHttpHeaders headers;
	headers.AddHeader("Accept", "application/rss+xml, application/atom+xml, "
		"application/xml;q=0.9, text/xml;q=0.9, */*;q=0.5");
	if (!tag.IsEmpty())
		headers.AddHeader("If-None-Match", tag);
	http->SetHeaders(headers);
	const thread_id thread = http->Run();
	if (thread < 0) {
		delete http;
		return thread;
	}
	status_t threadStatus = B_OK;
	bool timedOut = false;
	if (wait_for_thread_etc(thread, B_RELATIVE_TIMEOUT, kTimeout,
			&threadStatus) != B_OK) {
		timedOut = true;
		http->Stop();
		wait_for_thread(thread, &threadStatus);
	}
	status_t status = timedOut ? B_TIMED_OUT : http->Status();
	const BHttpResult& result
		= dynamic_cast<const BHttpResult&>(http->Result());
	answer.code = result.StatusCode();
	answer.tag = header(result.Headers(), "ETag");
	answer.location = header(result.Headers(), "Location");
	answer.data.assign((const char*)data.Buffer(), data.BufferLength());
	delete http;
	if (data.TooLong())
		return B_FILE_TOO_LARGE;
	// An answer with a code is an answer, also when it is not a good one.
	return answer.code != 0 && !timedOut ? B_OK
		: status != B_OK ? status : B_ERROR;
}


static status_t
fetch(const std::string& from, const BString& tag, Answer& answer)
{
	answer.address = from;
	for (int i = 0; i < kMostRedirects; i++) {
		if (!is_web_address(answer.address))
			return B_BAD_VALUE;
		const status_t status = fetch_once(answer.address, tag, answer);
		if (status != B_OK)
			return status;
		if (answer.code < 300 || answer.code >= 400 || answer.code == 304
			|| answer.location.empty()) {
			return B_OK;
		}
		answer.address = resolve_address(answer.address, answer.location);
	}
	return B_ERROR;
}


/*!	Saves what is new in the feed. count gets how many that were, also when it
	went wrong halfway.
*/
static status_t
save_new_articles(Subscription& subscription, const FeedDocument& feed,
	const char* folder, int32* count)
{
	status_t status = B_OK;
	std::set<std::string> seen;
	time_t newest = subscription.when;
	for (size_t i = 0; i < feed.articles.size(); i++) {
		const FeedArticle& article = feed.articles[i];
		const std::string key = article_key(article.id);
		newest = std::max(newest, article.when);
		if (!seen.insert(key).second || subscription.seen.count(key) != 0)
			continue;
		// Pogger 0.0.1 only knew the time.
		if (subscription.seen.empty() && subscription.when != 0
			&& article.when != 0 && article.when <= subscription.when) {
			continue;
		}
		if (subscription.isNew && i >= kFirstArticles)
			continue;
		FeedArticle copy(article);
		if (copy.when == 0)
			copy.when = time(NULL);
		status = save_article(folder, subscription.name, copy);
		if (status != B_OK) {
			// not seen, so the next update tries again
			seen.erase(key);
			break;
		}
		(*count)++;
	}
	if (status != B_OK || feed.articles.empty()) {
		// the rest of the list was not looked at
		seen.insert(subscription.seen.begin(), subscription.seen.end());
		subscription.tag = "";
	}
	subscription.seen.swap(seen);
	if (status == B_OK)
		subscription.when = newest;
	const status_t saved = subscription.SaveSeen();
	return status != B_OK ? status : saved;
}


// #pragma mark - UpdaterApp


class UpdaterApp : public BApplication {
public:
								UpdaterApp();

	virtual	void				ReadyToRun();
	virtual	void				MessageReceived(BMessage* message);
	virtual	bool				QuitRequested();

private:
			void				_Update(const BMessage& message);
			void				_Subscribe(const BMessage& message);
			status_t			_UpdateFeed(Subscription& subscription,
									int32* count);
			void				_NotifyNew(const BStringList& names,
									int32 count);
			void				_NotifyFailed(const BStringList& names);

			Settings			fSettings;
};


UpdaterApp::UpdaterApp()
	:
	BApplication(kUpdaterSignature)
{
}


void
UpdaterApp::ReadyToRun()
{
	// What came with the start is done by now.
	PostMessage(B_QUIT_REQUESTED);
}


void
UpdaterApp::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgUpdate:
			_Update(*message);
			break;
		case kMsgSubscribe:
			_Subscribe(*message);
			break;
		default:
			BApplication::MessageReceived(message);
			break;
	}
}


bool
UpdaterApp::QuitRequested()
{
	// Something was asked in the meantime: first that.
	if (MessageQueue()->IsEmpty())
		return true;
	PostMessage(B_QUIT_REQUESTED);
	return false;
}


status_t
UpdaterApp::_UpdateFeed(Subscription& subscription, int32* count)
{
	Answer answer;
	status_t status = fetch(subscription.address.String(), subscription.tag,
		answer);
	if (status != B_OK)
		return status;
	if (answer.code == 304)
		return B_OK;
	if (answer.code != 200)
		return B_ERROR;
	FeedDocument feed;
	if (!parse_feed(answer.data, answer.address, feed))
		return B_BAD_DATA;
	subscription.tag = answer.tag.c_str();
	return save_new_articles(subscription, feed, fSettings.folder, count);
}


void
UpdaterApp::_Update(const BMessage& message)
{
	BMessenger listener;
	message.FindMessenger("messenger", &listener);
	fSettings.Load();
	set_last_update(time(NULL));

	std::vector<Subscription> subscriptions;
	load_subscriptions(subscriptions);
	BStringList updated;
	BStringList failed;
	int32 total = 0;
	for (size_t i = 0; i < subscriptions.size(); i++) {
		Subscription& subscription = subscriptions[i];
		BMessage progress(kMsgProgress);
		progress.AddString("name", subscription.name);
		progress.AddInt32("number", (int32)i + 1);
		progress.AddInt32("total", (int32)subscriptions.size());
		listener.SendMessage(&progress);

		int32 count = 0;
		const status_t status = _UpdateFeed(subscription, &count);
		// One that was removed in the meantime did not fail.
		if (status != B_OK && BEntry(&subscription.ref).Exists())
			failed.Add(subscription.name);
		if (count > 0)
			updated.Add(subscription.name);
		total += count;
	}

	BMessage done(kMsgDone);
	done.AddInt32("added", total);
	done.AddStrings("failed", failed);
	// Somebody who looks at the window sees it there.
	if (listener.SendMessage(&done) == B_OK)
		return;
	if (total > 0 && fSettings.notifyNew)
		_NotifyNew(updated, total);
	if (!failed.IsEmpty() && fSettings.notifyFailure)
		_NotifyFailed(failed);
}


void
UpdaterApp::_Subscribe(const BMessage& message)
{
	BMessenger listener;
	message.FindMessenger("messenger", &listener);
	fSettings.Load();
	BMessage reply(kMsgSubscribed);
	int32 result = kSubscribed;

	Answer answer;
	FeedDocument feed;
	std::string address = message.GetString("address", "");
	status_t status = fetch(address, "", answer);
	if (status != B_OK || answer.code != 200)
		result = kNotReachable;
	else if (!parse_feed(answer.data, answer.address, feed)) {
		// A web page says where its feed is.
		result = kNoFeedThere;
		address = find_feed_link(answer.data, answer.address);
		if (!address.empty()) {
			status = fetch(address, "", answer);
			if (status == B_OK && answer.code == 200
				&& parse_feed(answer.data, answer.address, feed)) {
				result = kSubscribed;
			}
		}
	}
	std::vector<Subscription> subscriptions;
	if (result == kSubscribed) {
		load_subscriptions(subscriptions);
		for (size_t i = 0; i < subscriptions.size(); i++) {
			if (subscriptions[i].address == address.c_str()) {
				result = kAlreadySubscribed;
				reply.AddString("name", subscriptions[i].name);
				break;
			}
		}
	}
	if (result == kSubscribed) {
		Subscription subscription;
		subscription.address = address.c_str();
		subscription.name = feed.title.empty()
			? BUrl(address.c_str(), true).Host() : BString(feed.title.c_str());
		subscription.tag = answer.tag.c_str();
		// The name says which feed an article is from, so no two the same.
		const BString name(subscription.name);
		std::set<BString> names;
		for (size_t i = 0; i < subscriptions.size(); i++)
			names.insert(subscriptions[i].name);
		for (int32 i = 2; names.count(subscription.name) != 0; i++) {
			subscription.name = name;
			subscription.name << " " << i;
		}
		int32 count = 0;
		status = subscription.Create();
		if (status == B_OK) {
			status = save_new_articles(subscription, feed, fSettings.folder,
				&count);
		}
		if (status != B_OK)
			result = kCannotSave;
		reply.AddString("name", subscription.name);
	}
	reply.AddInt32("result", result);
	listener.SendMessage(&reply);
}


void
UpdaterApp::_NotifyNew(const BStringList& names, int32 count)
{
	BString text;
	if (names.CountStrings() == 1) {
		static BStringFormat format(B_TRANSLATE("{0, plural,"
			"one{One new article from %feed%.}"
			"other{# new articles from %feed%.}}"));
		format.Format(text, count);
	} else {
		static BStringFormat format(B_TRANSLATE("{0, plural,"
			"other{# new articles from %feed% and others.}}"));
		format.Format(text, count);
	}
	text.ReplaceFirst("%feed%", names.StringAt(0));
	BNotification notification(B_INFORMATION_NOTIFICATION);
	notification.SetGroup("Pogger");
	notification.SetTitle(B_TRANSLATE("New articles"));
	notification.SetContent(text);
	notification.SetOnClickApp(kSignature);
	notification.Send();
}


void
UpdaterApp::_NotifyFailed(const BStringList& names)
{
	BString text;
	if (names.CountStrings() == 1)
		text = B_TRANSLATE("%feed% could not be updated.");
	else {
		static BStringFormat format(B_TRANSLATE("{0, plural,"
			"one{%feed% and one other feed could not be updated.}"
			"other{%feed% and # other feeds could not be updated.}}"));
		format.Format(text, names.CountStrings() - 1);
	}
	text.ReplaceFirst("%feed%", names.StringAt(0));
	BNotification notification(B_INFORMATION_NOTIFICATION);
	notification.SetGroup("Pogger");
	notification.SetTitle(B_TRANSLATE("Not all feeds are up to date"));
	notification.SetContent(text);
	notification.SetOnClickApp(kSignature);
	notification.Send();
}


int
main()
{
	UpdaterApp app;
	app.Run();
	return 0;
}
