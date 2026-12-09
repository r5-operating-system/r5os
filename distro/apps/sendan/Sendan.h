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
#ifndef SENDAN_H
#define SENDAN_H


#include <SupportDefs.h>


class BBitmap;


extern const char* kSendanSignature;


enum {
	// menus and the toolbar
	kMsgNew					= 'Snew',
	kMsgReply				= 'Srpl',
	kMsgReplyAll			= 'Srpa',
	kMsgForward				= 'Sfwd',
	kMsgPrint				= 'Sprn',
	kMsgPageSetup			= 'Spgs',
	kMsgTrash				= 'Strs',
	kMsgNext				= 'Snxt',
	kMsgPrevious			= 'Sprv',
	kMsgMarkRead			= 'Smrd',
	kMsgMarkUnread			= 'Smur',
	kMsgFlag				= 'Sflg',
	kMsgCheckMail			= 'Schk',
	kMsgAccounts			= 'Sacc',
	kMsgEditQueries			= 'Sedq',
	kMsgRoomy				= 'Slrm',
	kMsgCompact				= 'Slcp',
	kMsgConversations		= 'Scnv',
	kMsgOpenMessage			= 'Sopn',
	kMsgShowHeader			= 'Shdr',

	// views
	kMsgSourceSelected		= 'Ssrc',
	kMsgMessageSelected		= 'Smsl',
	kMsgSort				= 'Ssrt',
	kMsgHoverRead			= 'Shrd',
	kMsgHoverReply			= 'Shrp',
	kMsgHoverTrash			= 'Shtr',
	kMsgOpenAttachment		= 'Satt',

	// internal
	kMsgMarkReadLater		= 'Smrl',
	kMsgLoaded				= 'Sldd',
	kMsgSavedQueries		= 'Ssvq'
};


// The vector icon `id` of Haiku Mail's pictures (MailIcons.rdef) at
// `side` pixels, or NULL. The caller owns it.
BBitmap*	sendan_mail_icon(int32 id, float side);


// The ids in MailIcons.rdef, as Haiku Mail numbers them.
enum {
	kIconSend		= 1,
	kIconSignature	= 2,
	kIconSave		= 3,
	kIconTrash		= 4,
	kIconPrint		= 5,
	kIconNext		= 6,
	kIconPrevious	= 7,
	kIconReply		= 8,
	kIconForward	= 9,
	kIconJunk		= 10,
	kIconNew		= 11,
	kIconUnread		= 12,
	kIconRead		= 13
};


#endif	// SENDAN_H
