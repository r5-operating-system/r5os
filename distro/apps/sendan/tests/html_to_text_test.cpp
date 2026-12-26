/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The text of an article, by the filter that Pogger shares with Sendan.
 */


#include "HtmlToText.cpp"

#include <stdio.h>
#include <time.h>


static int sFailed = 0;


static void
check(const char* html, const char* wanted)
{
	const BString text = sendan_html_to_text(html);
	if (strcmp(text.String(), wanted) == 0)
		return;
	printf("%s\n  gives  \"%s\"\n  wanted \"%s\"\n", html, text.String(),
		wanted);
	sFailed++;
}


int
main()
{
	check("<p>One</p><p>Two</p>", "One\nTwo");
	check("<ul><li>One</li><li>Two</li></ul><p>A longer line</p>",
		"One\nTwo\nA longer line");
	check("<ul>\n<li>One</li>\n<li>Two</li>\n</ul>\n<p>A longer line</p>",
		"One\nTwo\nA longer line");
	check("<ol><li>One</li></ol>After", "One\nAfter");
	check("<dl><dt>Word</dt><dd>Meaning</dd></dl>After",
		"Word\nMeaning\nAfter");
	check("<pre>code</pre>After", "code\nAfter");
	check("a <b>bold</b> word &amp; more", "a bold word & more");
	check("<ul", "");

	// Megabytes of what never ends are read in one pass.
	std::string tags;
	std::string entities;
	for (int i = 0; i < 2 * 1024 * 1024; i++) {
		tags += "<a";
		entities += "&#";
	}
	const clock_t start = clock();
	check(tags.c_str(), "");
	check(entities.c_str(), entities.c_str());
	if ((clock() - start) / CLOCKS_PER_SEC >= 20) {
		printf("too slow\n");
		sFailed++;
	}

	if (sFailed != 0)
		return 1;
	printf("html_to_text_test: ok\n");
	return 0;
}
