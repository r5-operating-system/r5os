/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What is in a feed: RSS 0.9 to 2.0, RSS 1.0 (RDF) and Atom.
 */
#ifndef FEED_PARSER_H
#define FEED_PARSER_H


#include <time.h>

#include <string>
#include <vector>


struct FeedArticle {
	std::string	id;
		// stays the same when the feed is read again
	std::string	title;
	std::string	link;
	std::string	summary;
		// HTML, or empty when it says the same as content
	std::string	content;
		// HTML
	time_t		when;
		// 0 when the feed does not say
};


struct FeedDocument {
	std::string	title;
	std::vector<FeedArticle> articles;
};


// Reads a feed that came from address. False when this is not a feed.
bool		parse_feed(const std::string& data, const std::string& address,
				FeedDocument& document);

// The address of the feed that this web page names, or "".
std::string	find_feed_link(const std::string& html,
				const std::string& address);

// 0 when this is no date. RFC 822 and RFC 3339, with their time zones.
time_t		parse_feed_date(const std::string& text);

// link as it is meant on the page at base (RFC 3986, 5.2).
std::string	resolve_address(const std::string& base, const std::string& link);

// Only http and https: what a feed says goes to the web browser.
bool		is_web_address(const std::string& address);

// Text of a title: no tags, no entities, one line.
std::string	plain_line(const std::string& html);

// A name for the file of an article: never empty, no slash, no dot in
// front, and short enough for a file system, on a whole character.
std::string	file_name_for(const std::string& title);


#endif	// FEED_PARSER_H
