/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The feeds and the articles, which are files.
 */
#ifndef STORE_H
#define STORE_H


#include <Entry.h>
#include <Node.h>
#include <String.h>

#include <time.h>

#include <set>
#include <string>
#include <vector>


struct FeedArticle;


extern const char* const kFeedType;
extern const char* const kArticleType;


// A file in ~/config/settings/Pogger/Subscriptions. Its attributes are those
// of Pogger 0.0.1. In the file are the articles that were there before, so
// that one that somebody threw away does not come back.
struct Subscription {
								Subscription();

			status_t			Load(const entry_ref& ref);
			// Makes the file.
			status_t			Create();
			// Of a file that is there; it does not make one again that was
			// removed in the meantime.
			status_t			SaveSeen() const;
			status_t			Change(const char* name, const char* address);

			entry_ref			ref;
			BString				name;
			BString				address;
			BString				tag;
				// what the server calls this version of the feed (ETag)
			time_t				when;
				// the newest article when Pogger 0.0.1 read the feed last
			std::set<std::string> seen;
			bool				isNew;
				// never read
};


// An article is a file in the folder of the settings.
struct Article {
			status_t			Load(const entry_ref& ref);
			bool				Matches(const char* words) const;

			entry_ref			ref;
			ino_t				node;
			BString				title;
			BString				source;
				// the name of its feed
			BString				address;
			BString				summary;
			time_t				when;
			bool				unread;
};


status_t	subscriptions_folder(BString* path);
status_t	load_subscriptions(std::vector<Subscription>& subscriptions);

void		load_articles(const char* folder, std::vector<Article>& articles);
	// the newest first
status_t	save_article(const char* folder, const char* source,
				const FeedArticle& article);
status_t	read_article(const entry_ref& ref, BString* html);
status_t	set_unread(const entry_ref& ref, bool unread);
status_t	set_source(const entry_ref& ref, const char* source);

std::string	article_key(const std::string& id);
	// what a subscription remembers of an article
status_t	move_to_trash(const entry_ref& ref);

void		register_types();
	// the file types, with the names and the columns for Tracker


#endif	// STORE_H
