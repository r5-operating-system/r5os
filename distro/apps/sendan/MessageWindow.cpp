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


#include "MessageWindow.h"

#include "ReadingView.h"
#include "Sendan.h"

#include <Application.h>
#include <Catalog.h>
#include <E-mail.h>
#include <LayoutBuilder.h>
#include <MailDaemon.h>
#include <MenuBar.h>
#include <MenuItem.h>
#include <Node.h>

#include <mail_util.h>

#include <math.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "MessageWindow"


MessageWindow::MessageWindow(const entry_ref& ref)
	:
	BWindow(BRect(0, 0, 699, 599), ref.name, B_DOCUMENT_WINDOW,
		B_AUTO_UPDATE_SIZE_LIMITS | B_ASYNCHRONOUS_CONTROLS),
	fRef(ref)
{
	BMenuBar* menuBar = new BMenuBar("menu");
	BMenu* menu = new BMenu(B_TRANSLATE("File"));
	menu->AddItem(new BMenuItem(B_TRANSLATE("Print" B_UTF8_ELLIPSIS),
		new BMessage(kMsgPrint), 'P'));
	menu->AddSeparatorItem();
	menu->AddItem(new BMenuItem(B_TRANSLATE("Close"),
		new BMessage(B_QUIT_REQUESTED), 'W'));
	menuBar->AddItem(menu);
	menu = new BMenu(B_TRANSLATE("Edit"));
	BMenuItem* item;
	menu->AddItem(item = new BMenuItem(B_TRANSLATE("Copy"),
		new BMessage(B_COPY), 'C'));
	item->SetTarget(NULL, this);
	menu->AddItem(item = new BMenuItem(B_TRANSLATE("Select all"),
		new BMessage(B_SELECT_ALL), 'A'));
	item->SetTarget(NULL, this);
	menuBar->AddItem(menu);
	menu = new BMenu(B_TRANSLATE("Message"));
	menu->AddItem(new BMenuItem(B_TRANSLATE("Reply"),
		new BMessage(kMsgReply), 'R'));
	menu->AddItem(new BMenuItem(B_TRANSLATE("Reply to all"),
		new BMessage(kMsgReplyAll), 'R', B_SHIFT_KEY));
	menu->AddItem(new BMenuItem(B_TRANSLATE("Forward"),
		new BMessage(kMsgForward), 'J'));
	menuBar->AddItem(menu);

	fReading = new ReadingView;
	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.Add(menuBar)
		.Add(fReading);

	float u = be_plain_font->Size() / 12.0f;
	ResizeTo(roundf(700 * u) - 1, roundf(600 * u) - 1);
	CenterOnScreen();
	fReading->ShowMessage(fRef);
	SetTitle(fReading->Ref().name);

	// A message opened in a window of its own is read.
	BNode node(&fRef);
	read_flags flag = B_READ;
	if (node.InitCheck() == B_OK && read_read_attr(node, flag) == B_OK
		&& flag != B_READ) {
		int32 account = -1;
		node.ReadAttr(B_MAIL_ATTR_ACCOUNT_ID, B_INT32_TYPE, 0, &account,
			sizeof(account));
		write_read_attr(node, B_READ);
		BMailDaemon().MarkAsRead(account, fRef, B_READ);
		fReading->MessageRead(fRef);
	}
	BString subject;
	if (node.ReadAttrString(B_MAIL_ATTR_SUBJECT, &subject) == B_OK
		&& subject.Length() > 0)
		SetTitle(subject);
}


void
MessageWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgPrint:
			fReading->Print();
			break;
		case kMsgReply:
		case kMsgReplyAll:
		case kMsgForward:
		{
			// The application opens the new message (SendanApp.cpp).
			BMessage compose(message->what);
			compose.AddRef("ref", &fRef);
			be_app->PostMessage(&compose);
			break;
		}
		case kMsgPrefsChanged:
			fReading->PrefsChanged();
			break;
		default:
			BWindow::MessageReceived(message);
			break;
	}
}
