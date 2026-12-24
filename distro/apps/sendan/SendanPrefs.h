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
#ifndef SENDAN_PREFS_H
#define SENDAN_PREFS_H


#include <Entry.h>
#include <ObjectList.h>
#include <String.h>
#include <StorageDefs.h>


// What Mark as read does when a message is shown in the reading pane.
enum {
	kMarkReadAtOnce			= 0,
	kMarkReadAfterDelay		= 1,
	kMarkReadNever			= 2
};


// What Sendan does when a message asks for a read receipt (RFC 8098).
enum {
	kReceiptAsk				= 0,
	kReceiptAlways			= 1,
	kReceiptNever			= 2
};


// How the toolbars show their buttons, as in Haiku Mail's settings.
enum {
	kToolbarIconsAndLabels	= 0,
	kToolbarIconsOnly		= 1,
	kToolbarHidden			= 2
};


// Sendan's settings (docs/design/MAIL.md, decision 22): Haiku Mail's
// settings (Prefs.cpp) that Sendan uses, in ~/config/settings/Sendan
// preferences. The window's own place and columns stay in "Sendan".
struct SendanPrefs {
	// Reading
	BString		readingFamily;		// "" for Sendan's own choice
	float		readingSize;		// 0 for the plain font's size
	int32		markRead;			// kMarkRead*
	bool		colorQuotes;
	int32		readReceipts;		// kReceipt*
	int32		toolbar;			// kToolbar*

	// Writing
	int32		sendFrom;			// account ID; -1 for the default account
	bool		replyFromMail;		// reply from the account the mail came to
	BString		signature;			// a signature's name; "" for none
	BString		replyLine;			// %n name, %e address, %d date
	bool		spellCheck;
	uint32		encoding;			// a B_*_CONVERSION of <mail_encoding.h>
	bool		attachAttributes;
	// Sendan has made itself the program for mail files, drafts and
	// mailto: links up to this version (decision 11); a later choice is kept.
	int32		typesVersion;
};


// The settings as read at the start; change them and call
// sendan_save_prefs(), which tells every window (kMsgPrefsChanged).
SendanPrefs&	sendan_prefs();
void			sendan_default_prefs(SendanPrefs* prefs);
status_t		sendan_load_prefs();
status_t		sendan_save_prefs();


// Signatures, kept as Haiku Mail keeps them, so both programs share them:
// a text/plain file each in ~/config/settings/Mail/signatures, its name in
// the attribute "_signature" (Signature.h, INDEX_SIGNATURE).
struct SendanSignature {
	BString		name;
	BString		text;
	entry_ref	ref;
};

status_t		sendan_get_signatures(
					BObjectList<SendanSignature, true>* signatures);
status_t		sendan_find_signature(const char* name, BString* text);
// A new signature when ref is NULL, or the one at ref; *ref is set to
// the file.
status_t		sendan_save_signature(entry_ref* ref, const char* name,
					const char* text);
status_t		sendan_remove_signature(const entry_ref& ref);


#endif	// SENDAN_PREFS_H
