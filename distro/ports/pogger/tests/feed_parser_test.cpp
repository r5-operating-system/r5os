/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What Pogger reads in a feed.
 */


#include "FeedParser.cpp"

#include <pugixml.cpp>

#include <stdio.h>


#define CHECK(expression) check(expression, #expression, __LINE__)

static const char* const kPage = "https://example.org/news/feed.xml";

static int sFailed = 0;


static void
check(bool ok, const char* what, int line)
{
	if (ok)
		return;
	printf("line %d: %s\n", line, what);
	sFailed++;
}


static void
test_dates()
{
	const time_t kNoon = 1798203720;
		// 2026-12-25 13:02:00 UTC
	CHECK(parse_feed_date("Fri, 25 Dec 2026 13:02:00 GMT") == kNoon);
	CHECK(parse_feed_date("Fri, 25 Dec 2026 14:02:00 +0100") == kNoon);
	CHECK(parse_feed_date("25 December 2026 08:02 EST") == kNoon);
	CHECK(parse_feed_date(" 2026-12-25T14:02:00.123+01:00\n") == kNoon);
	CHECK(parse_feed_date("2026-12-25T13:02:00Z") == kNoon);
	CHECK(parse_feed_date("2026-12-25T07:32:00-05:30") == kNoon);
	CHECK(parse_feed_date("2026-12-25") == kNoon - 13 * 3600 - 120);
	CHECK(parse_feed_date("29 Feb 2000 00:00:00 +0000") == 951782400);
	CHECK(parse_feed_date("") == 0);
	CHECK(parse_feed_date("tomorrow") == 0);
	CHECK(parse_feed_date("25 Foo 2026") == 0);
	CHECK(parse_feed_date("25 anf 2026") == 0);
	CHECK(parse_feed_date("99 Dec 2026 10:00") == 0);
	CHECK(parse_feed_date("2026-13-01T00:00:00Z") == 0);
	CHECK(parse_feed_date("99999999999999999999") == 0);
}


static void
test_addresses()
{
	CHECK(resolve_address(kPage, "https://a.nl/x#y") == "https://a.nl/x#y");
	CHECK(resolve_address(kPage, "/x") == "https://example.org/x");
	CHECK(resolve_address(kPage, "x?a=1#b")
		== "https://example.org/news/x?a=1#b");
	CHECK(resolve_address(kPage, "../../x") == "https://example.org/x");
	CHECK(resolve_address(kPage, "//b.org/z") == "https://b.org/z");
	CHECK(resolve_address("https://example.org", "x")
		== "https://example.org/x");
	CHECK(is_web_address("https://example.org"));
	CHECK(is_web_address("HTTP://example.org/a"));
	CHECK(!is_web_address("file:///boot/system"));
	CHECK(!is_web_address("javascript:alert(1)"));
	CHECK(!is_web_address("https:///x"));
	CHECK(!is_web_address("https://example.org/ --x"));
	CHECK(!is_web_address("--help"));
	CHECK(!is_web_address(""));
}


static void
test_text()
{
	CHECK(plain_line("  <b>Fish</b> &amp;\n chips ") == "Fish & chips");
	CHECK(plain_line("1 < 2 &#8364;&#x20AC;") == "1 < 2 \xE2\x82\xAC\xE2\x82\xAC");
	CHECK(plain_line("&unknown; & <") == "&unknown; & <");
	CHECK(plain_line("&#0;&#xD800;&#99999999;") == "");
	CHECK(file_name_for("a/b") == "a-b");
	CHECK(file_name_for("..") == "Untitled");
	CHECK(file_name_for("") == "Untitled");
	CHECK(file_name_for("../../etc") == "-..-etc");
	CHECK(file_name_for(".hidden") == "hidden");
	std::string many;
	for (int i = 0; i < 150; i++)
		many += "\xC3\xA9";
	const std::string name = file_name_for("x" + many);
	CHECK(name.size() == 199);
	CHECK(name.compare(197, 2, "\xC3\xA9") == 0);
}


static void
test_rss()
{
	const std::string data = "\n\n<?xml version=\"1.0\"?><rss version=\"2.0\" "
		"xmlns:content=\"http://purl.org/rss/1.0/modules/content/\" "
		"xmlns:atom=\"http://www.w3.org/2005/Atom\"><channel>"
		"<atom:link href=\"https://example.org/self\" rel=\"self\"/>"
		"<title>News &amp;amp; more</title><item><media:title>no"
		"</media:title><title><![CDATA[Snow <i>tonight</i>]]></title>"
		"<link>/snow</link><guid isPermaLink=\"false\">77</guid>"
		"<pubDate>Fri, 25 Dec 2026 13:02:00 GMT</pubDate>"
		"<description>Short</description><content:encoded><![CDATA[<p>Long"
		"</p>]]></content:encoded></item><item><description>"
		"No title &lt;b&gt;here&lt;/b&gt;</description><link>"
		"javascript:alert(1)</link></item><item/></channel></rss>";
	FeedDocument feed;
	CHECK(parse_feed(data, kPage, feed));
	CHECK(feed.title == "News & more");
	CHECK(feed.articles.size() == 2);
	if (feed.articles.size() != 2)
		return;
	const FeedArticle& first = feed.articles[0];
	CHECK(first.title == "Snow tonight");
	CHECK(first.link == "https://example.org/snow");
	CHECK(first.id == "77");
	CHECK(first.when == 1798203720);
	CHECK(first.summary == "Short");
	CHECK(first.content == "<p>Long</p>");
	const FeedArticle& second = feed.articles[1];
	CHECK(second.title == "No title here");
	CHECK(second.link == "");
	CHECK(second.id == "No title here");
	CHECK(second.content == "No title <b>here</b>");
	CHECK(second.summary == "");
}


static void
test_atom()
{
	const std::string data = "<feed xmlns=\"http://www.w3.org/2005/Atom\">"
		"<title type=\"text\">1 &lt; 2</title><entry><title>One</title>"
		"<link rel=\"edit\" href=\"/edit\"/><link href=\"one.html\"/>"
		"<id>tag:1</id><updated>2026-12-26T00:00:00Z</updated>"
		"<published>2026-12-25T13:02:00Z</published>"
		"<content type=\"xhtml\"><div xmlns=\"http://www.w3.org/1999/xhtml\">"
		"<p>a <b>b</b> &amp; c</p></div></content></entry></feed>";
	FeedDocument feed;
	CHECK(parse_feed(data, kPage, feed));
	CHECK(feed.title == "1 < 2");
	CHECK(feed.articles.size() == 1);
	if (feed.articles.size() != 1)
		return;
	CHECK(feed.articles[0].link == "https://example.org/news/one.html");
	CHECK(feed.articles[0].id == "tag:1");
	CHECK(feed.articles[0].when == 1798203720);
	CHECK(feed.articles[0].content
		== "<div><p>a <b>b</b> &amp; c</p></div>");
}


static void
test_others()
{
	FeedDocument feed;
	CHECK(parse_feed("<rdf:RDF xmlns:rdf=\"r\"><channel><title>Old</title>"
		"</channel><item><title>A</title><link>https://a.nl/</link>"
		"<dc:date>2026-12-25T13:02:00Z</dc:date></item></rdf:RDF>", kPage,
		feed));
	CHECK(feed.title == "Old" && feed.articles.size() == 1);
	CHECK(feed.articles[0].when == 1798203720);
	// Latin 1
	CHECK(parse_feed("<?xml version=\"1.0\" encoding=\"iso-8859-1\"?><rss>"
		"<channel><title>caf\xE9</title></channel></rss>", kPage, feed));
	CHECK(feed.title == "caf\xC3\xA9");
	// breaks off
	CHECK(parse_feed("<rss><channel><title>T</title><item><title>A</title>"
		"</item><item><title>B", kPage, feed));
	CHECK(!feed.articles.empty() && feed.articles[0].title == "A");
	CHECK(!parse_feed("", kPage, feed));
	CHECK(!parse_feed("not a feed", kPage, feed));
	CHECK(!parse_feed("<html><body>x</body></html>", kPage, feed));
	CHECK(!parse_feed("<rss/>", kPage, feed));

	std::string deep = "<feed><entry><id>1</id><content type=\"xhtml\">";
	for (int i = 0; i < 5000; i++)
		deep += "<b>";
	CHECK(parse_feed(deep, kPage, feed));
}


static void
test_page()
{
	CHECK(find_feed_link("<html><head><LINK rel=stylesheet href=a.css>"
		"<link  data-href='no' type=\"application/rss+xml\" rel='alternate' "
		"title=\"a\" href=\"/rss?a=1&amp;b=2\"></head>", kPage)
		== "https://example.org/rss?a=1&b=2");
	CHECK(find_feed_link("<link rel=alternate type=application/atom+xml "
		"href=atom.xml>", kPage) == "https://example.org/news/atom.xml");
	CHECK(find_feed_link("<link rel=alternate type=text/html href=x>", kPage)
		== "");
	CHECK(find_feed_link("<link rel=alternate type=application/rss+xml "
		"href=file:///x>", kPage) == "");
	CHECK(find_feed_link("<link href=", kPage) == "");
}


// Megabytes of what looks like a tag or an entity and never ends. A search
// to the end for each of them would take hours.
static void
test_long()
{
	static const size_t kPairs = 2 * 1024 * 1024;
	std::string tags;
	std::string entities;
	for (size_t i = 0; i < kPairs; i++) {
		tags += "<a";
		entities += "&&";
	}
	const clock_t start = clock();
	CHECK(plain_line(tags) == tags);
	CHECK(plain_line(entities) == entities);
	CHECK(plain_line("<b>one</b> " + tags).size() == tags.size() + 4);
	CHECK((clock() - start) / CLOCKS_PER_SEC < 20);
	CHECK(plain_line("&#x1F600; &#128512; &#0128512; &;")
		== "\xF0\x9F\x98\x80 \xF0\x9F\x98\x80 \xF0\x9F\x98\x80 &;");
	CHECK(plain_line("&amp") == "&amp");
}


int
main()
{
	test_dates();
	test_addresses();
	test_text();
	test_rss();
	test_atom();
	test_others();
	test_page();
	test_long();
	if (sFailed != 0)
		return 1;
	printf("feed_parser_test: ok\n");
	return 0;
}
