/*
Open Tracker License

Terms and Conditions

Copyright (c) 1991-2001, Be Incorporated. All rights reserved.

Permission is hereby granted, free of charge, to any person obtaining a copy of
this software and associated documentation files (the "Software"), to deal in
the Software without restriction, including without limitation the rights to
use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies
of the Software, and to permit persons to whom the Software is furnished to do
so, subject to the following conditions:

The above copyright notice and this permission notice applies to all licensees
and shall be included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF TITLE, MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
BE INCORPORATED BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN
AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF, OR IN
CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

Except as contained in this notice, the name of Be Incorporated shall not be
used in advertising or otherwise to promote the sale, use or other dealings in
this Software without prior written authorization from Be Incorporated.

BeMail(TM), Tracker(TM), Be(R), BeOS(R), and BeIA(TM) are trademarks or
registered trademarks of Be Incorporated in the United States and other
countries. Other brand product names are registered trademarks or trademarks
of their respective holders. All rights reserved.
*/

// Copied from Haiku's src/apps/mail/Content.cpp (Unicode2UTF8(),
// FilterHTMLTag() and the loop in TTextView::Reader::Run() that calls them),
// under the Open Tracker License above. The R5 changes are marked.


#include "HtmlToText.h"

#include <algorithm>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>


static void
Unicode2UTF8(int32 c, char **out)
{
	char *s = *out;

	if (c < 0x80)
		*(s++) = c;
	else if (c < 0x800) {
		*(s++) = 0xc0 | (c >> 6);
		*(s++) = 0x80 | (c & 0x3f);
	} else if (c < 0x10000) {
		*(s++) = 0xe0 | (c >> 12);
		*(s++) = 0x80 | ((c >> 6) & 0x3f);
		*(s++) = 0x80 | (c & 0x3f);
	} else if (c < 0x200000) {
		*(s++) = 0xf0 | (c >> 18);
		*(s++) = 0x80 | ((c >> 12) & 0x3f);
		*(s++) = 0x80 | ((c >> 6) & 0x3f);
		*(s++) = 0x80 | (c & 0x3f);
	}
	*out = s;
}


static bool
FilterHTMLTag(int32 &first, char **t, char *end)
{
	const char *newlineTags[] = {
		"br", "/p", "/div", "/table", "/tr",
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// Headings, lists and list items end a line too.
		"/h1", "/h2", "/h3", "/h4", "/h5", "/h6", "li", "/blockquote",
		"/ul", "/ol", "/dt", "/dd", "/pre",
		// SPDX-SnippetEnd
		NULL};

	char *a = *t;

	// check for some common entities (in ISO-Latin-1)
	if (first == '&') {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// Haiku Mail read only decimal values and stepped to strchr(';')
		// without checking it, which runs off the text when the ';' is
		// missing. Hexadecimal values (&#x2019;) are common in mail too.
		if (a[1] == '#') {
			char *semicolon = (char *)memchr(a, ';',
				std::min<long>(end - a, 12));
			if (semicolon != NULL) {
				bool hex = a[2] == 'x' || a[2] == 'X';
				char *number = a + (hex ? 3 : 2);
				char *stop = NULL;
				long value = strtol(number, &stop, hex ? 16 : 10);
				if (stop == semicolon && value > 0 && value < 0x110000) {
					t[0] = semicolon;
					first = value == 0xa0 ? ' ' : (int32)value;
					return false;
				}
			}
		}
		// SPDX-SnippetEnd

		const struct { const char *name; int32 code; } entities[] = {
			// "name" is the entity name,
			// "code" is the corresponding unicode
			{"AElig;",	0x00c6},
			{"Aacute;",	0x00c1},
			{"Acirc;",	0x00c2},
			{"Agrave;",	0x00c0},
			{"Aring;",	0x00c5},
			{"Atilde;",	0x00c3},
			{"Auml;",	0x00c4},
			{"Ccedil;",	0x00c7},
			{"Eacute;",	0x00c9},
			{"Ecirc;",	0x00ca},
			{"Egrave;",	0x00c8},
			{"Euml;",	0x00cb},
			{"Iacute;", 0x00cd},
			{"Icirc;",	0x00ce},
			{"Igrave;", 0x00cc},
			{"Iuml;",	0x00cf},
			{"Ntilde;",	0x00d1},
			{"Oacute;", 0x00d3},
			{"Ocirc;",	0x00d4},
			{"Ograve;", 0x00d2},
			{"Ouml;",	0x00d6},
			{"Uacute;", 0x00da},
			{"Ucirc;",	0x00db},
			{"Ugrave;", 0x00d9},
			{"Uuml;",	0x00dc},
			{"aacute;", 0x00e1},
			{"acirc;",	0x00e2},
			{"aelig;",	0x00e6},
			{"agrave;", 0x00e0},
			{"amp;",	'&'},
			{"aring;",	0x00e5},
			{"atilde;", 0x00e3},
			{"auml;",	0x00e4},
			{"ccedil;",	0x00e7},
			{"copy;",	0x00a9},
			{"eacute;",	0x00e9},
			{"ecirc;",	0x00ea},
			{"egrave;",	0x00e8},
			{"euml;",	0x00eb},
			{"gt;",		'>'},
			{"iacute;", 0x00ed},
			{"icirc;",	0x00ee},
			{"igrave;", 0x00ec},
			{"iuml;",	0x00ef},
			{"lt;",		'<'},
			{"nbsp;",	' '},
			{"ntilde;",	0x00f1},
			{"oacute;", 0x00f3},
			{"ocirc;",	0x00f4},
			{"ograve;", 0x00f2},
			{"ouml;",	0x00f6},
			{"quot;",	'"'},
			{"szlig;",	0x00df},
			{"uacute;", 0x00fa},
			{"ucirc;",	0x00fb},
			{"ugrave;", 0x00f9},
			{"uuml;",	0x00fc},
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// Punctuation that newsletters use.
			{"apos;",	'\''},
			{"euro;",	0x20ac},
			{"hellip;",	0x2026},
			{"laquo;",	0x00ab},
			{"ldquo;",	0x201c},
			{"lsquo;",	0x2018},
			{"mdash;",	0x2014},
			{"middot;",	0x00b7},
			{"ndash;",	0x2013},
			{"raquo;",	0x00bb},
			{"rdquo;",	0x201d},
			{"reg;",	0x00ae},
			{"rsquo;",	0x2019},
			{"trade;",	0x2122},
			// SPDX-SnippetEnd
			{NULL, 0}
		};

		for (int32 i = 0; entities[i].name; i++) {
			// entities are case-sensitive
			int32 length = strlen(entities[i].name);
			if (!strncmp(a + 1, entities[i].name, length)) {
				t[0] += length;	// note that the '&' is included here
				first = entities[i].code;
				return false;
			}
		}
	}

	// no tag to filter
	if (first != '<')
		return false;

	a++;

	// is the tag one of the newline tags?

	bool newline = false;
	for (int i = 0; newlineTags[i]; i++) {
		int length = strlen(newlineTags[i]);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// isalnum() of a byte >= 0x80 through a signed char is undefined
		// (code review S11, Dec 2026).
		if (!strncasecmp(a, (char *)newlineTags[i], length)
			&& !isalnum((unsigned char)a[length])) {
		// SPDX-SnippetEnd
			newline = true;
			break;
		}
	}

	// oh, it's not, so skip it!

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A comment is skipped to "-->", a ">" inside it too.
	if (!strncmp(a, "!--", 3)) {
		const char *close = strstr(a + 3, "-->");
		a = close != NULL && close + 2 < end ? (char *)close + 2 : end - 1;
		t[0] = a;
		return true;
	}
	// "head", not "header" of HTML5, which is text: only the whole word
	// (code review W4, Dec 2026).
	if (!strncasecmp(a, "head", 4) && !isalnum((unsigned char)a[4])) {
	// SPDX-SnippetEnd
		for (; a[0] && a < end; a++) {
			// Find the end of the HEAD section, or the start of the BODY,
			// which happens for some malformed spam.
			if (strncasecmp (a, "</head", 6) == 0 ||
				strncasecmp (a, "<body", 5) == 0)
				break;
		}
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Style sheets and scripts are not text: skip them to their end tag,
	// as "head" above. A newsletter without a head puts them in the body.
	const char *skipped[] = {"style", "script", NULL};
	for (int i = 0; skipped[i]; i++) {
		int length = strlen(skipped[i]);
		if (strncasecmp(a, skipped[i], length)
			|| isalnum((unsigned char)a[length]))
			continue;
		for (; a[0] && a < end; a++) {
			if (a[0] == '<' && a[1] == '/'
				&& !strncasecmp(a + 2, skipped[i], length))
				break;
		}
		break;
	}
	// SPDX-SnippetEnd

	// skip until tag end
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A ">" inside a quoted attribute value does not end the tag (code
	// review W4).
	char quote = 0;
	while (a < end && a[0] && (quote != 0 || a[0] != '>')) {
		if (quote != 0) {
			if (a[0] == quote)
				quote = 0;
		} else if (a[0] == '"' || a[0] == '\'')
			quote = a[0];
		a++;
	}
	// SPDX-SnippetEnd

	t[0] = a;

	if (newline) {
		first = '\n';
		return false;
	}

	return true;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//! The most pictures one text gets marks for.
static const int32 kMaxPictures = 256;


/*!	The Content-ID that the <img> tag at \a tag names in its first src
	attribute (RFC 2392: "cid:" and the ID, with %XX), or an empty string.
*/
static BString
picture_id(const char* tag, const char* end)
{
	const char* a = tag + 4;
	while (a < end && *a != '\0' && *a != '>') {
		if (isspace((unsigned char)*a) || *a == '/') {
			a++;
			continue;
		}
		const char* name = a;
		while (a < end && *a != '\0' && *a != '>' && *a != '='
			&& !isspace((unsigned char)*a)) {
			a++;
		}
		bool source = a - name == 3 && strncasecmp(name, "src", 3) == 0;
		while (a < end && isspace((unsigned char)*a))
			a++;
		if (a >= end || *a != '=')
			continue;
		a++;
		while (a < end && isspace((unsigned char)*a))
			a++;
		char quote = 0;
		if (a < end && (*a == '"' || *a == '\''))
			quote = *a++;
		const char* value = a;
		while (a < end && *a != '\0' && (quote != 0 ? *a != quote
				: *a != '>' && !isspace((unsigned char)*a))) {
			a++;
		}
		if (!source) {
			if (quote != 0 && a < end && *a == quote)
				a++;
			continue;
		}

		BString url(value, a - value);
		url.Trim();
		if (url.IFindFirst("cid:") != 0)
			return BString();
		url.Remove(0, 4);
		url.ReplaceAll("&amp;", "&");
		BString id;
		for (int32 i = 0; i < url.Length(); i++) {
			char byte = url.ByteAt(i);
			if (byte == '%' && isxdigit((unsigned char)url.ByteAt(i + 1))
				&& isxdigit((unsigned char)url.ByteAt(i + 2))) {
				char hex[3] = { url.ByteAt(i + 1), url.ByteAt(i + 2), 0 };
				byte = (char)strtol(hex, NULL, 16);
				i += 2;
			}
			if (byte != '\0')
				id << byte;
		}
		return id;
	}
	return BString();
}


BString
sendan_html_to_text(const char* html, BStringList* pictures)
{
	BString result;
	if (html == NULL)
		return result;
	// A body larger than this is shown up to there: four times it must
	// still fit in an int32 (code review S11, Dec 2026).
	static const size_t kMaxLength = 16 * 1024 * 1024;
	int32 length = (int32)strnlen(html, kMaxLength);
	// One character can become four bytes of UTF-8 (an entity is longer
	// than what it turns into, so this is the most it can take).
	char* text = result.LockBuffer(length * 4 + 1);
	if (text == NULL)
		return result;
	char* t = const_cast<char*>(html);
	char* end = t + length;
	char* a = text;
	bool lineStart = true;
	int32 newlines = 0;
	for (; t < end; t++) {
		// Haiku Mail read the byte into an int32 through a char, which is
		// signed on x86 and unsigned on ARM64 and RISC-V: a byte of a UTF-8
		// sequence (the body is UTF-8) went through Unicode2UTF8() as a
		// Latin-1 letter there. Copy such bytes as they are.
		uint8 byte = (uint8)*t;
		if (pictures != NULL
			&& strncmp(t, SENDAN_PICTURE_MARK, 3) == 0) {
			// The mark is only for the pictures.
			t += 2;
			continue;
		}
		if (pictures != NULL && strncasecmp(t, "<img", 4) == 0
			&& !isalnum((unsigned char)t[4])
			&& pictures->CountStrings() < kMaxPictures) {
			BString id = picture_id(t, end);
			if (!id.IsEmpty() && pictures->Add(id)) {
				memcpy(a, SENDAN_PICTURE_MARK, 3);
				a += 3;
				lineStart = false;
				newlines = 0;
			}
		}
		if (byte >= 0x80) {
			*(a++) = (char)byte;
			lineStart = false;
			newlines = 0;
			continue;
		}
		int32 c = byte;

		// compact spaces; a line break in the source is a space in HTML
		bool space = false;
		while (c && (c == ' ' || c == '\t' || c == '\r' || c == '\n')) {
			c = (uint8)*(++t);
			space = true;
		}
		if (space) {
			c = ' ';
			t--;
		} else if (FilterHTMLTag(c, &t, end))	// the tag filter
			continue;

		// No space at the start of a line, and at most one empty line.
		if (c == ' ' && lineStart)
			continue;
		if (c == '\n') {
			if (++newlines > 2)
				continue;
			while (a > text && a[-1] == ' ')
				a--;
			lineStart = true;
		} else {
			lineStart = false;
			newlines = 0;
		}
		if (pictures != NULL && c == 0xfffc)
			continue;
		Unicode2UTF8(c, &a);
	}
	*a = 0;
	result.UnlockBuffer(a - text);
	result.Trim();
	return result;
}
// SPDX-SnippetEnd
