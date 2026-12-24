/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */
#ifndef SENDAN_HTML_TO_TEXT_H
#define SENDAN_HTML_TO_TEXT_H


#include <String.h>
#include <StringList.h>


// The text of an HTML body (UTF-8): tags left out, a line break where a
// paragraph, a line or a row ends, entities turned into their characters.
// Haiku Mail's filter, kept until the message is drawn as HTML.
// With `pictures`, every <img> of a part of the message itself (src="cid:")
// leaves a SENDAN_PICTURE_MARK in the text and its Content-ID in the list, in
// the same order; the text has no other mark then.
#define SENDAN_PICTURE_MARK "\xEF\xBF\xBC"
BString	sendan_html_to_text(const char* html, BStringList* pictures = NULL);


#endif	// SENDAN_HTML_TO_TEXT_H
