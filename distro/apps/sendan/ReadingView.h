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
#ifndef SENDAN_READING_VIEW_H
#define SENDAN_READING_VIEW_H


#include <Entry.h>
#include <Messenger.h>
#include <ObjectList.h>
#include <String.h>
#include <View.h>


class BButton;
class BEmailMessage;
class BGroupLayout;
class BNode;
class BGroupView;
class BMallocIO;
class BScrollView;
class BStringView;
class BTextView;

namespace BAppearanceKit {
	class BNote;
}


// The reading pane, and the inside of a message window: the subject, From,
// To and Date as Haiku Mail shows them, the text on a sheet, and the
// attachments under it. An HTML message is shown as its text for now.
class ReadingView : public BView {
public:
								ReadingView();
	virtual						~ReadingView();

			// Shows the message; a message of which only the header is here
			// is fetched first (BMailDaemon::FetchBody()).
			void				ShowMessage(const entry_ref& ref);
			// Shows nothing but a gray line in the middle.
			void				ShowEmpty(const char* text);
			bool				HasMessage() const { return fHasMessage; }
			const entry_ref&	Ref() const { return fRef; }
			status_t			Print();
			// Shows the message again with the settings as they are now.
			void				PrefsChanged();

	virtual	void				AttachedToWindow();
	virtual	void				MessageReceived(BMessage* message);

private:
			struct Attachment;

			void				_Load();
			void				_SetHeader(const char* subject,
									const char* from, const char* to,
									time_t when);
			void				_SetText(const char* text, bool html);
			void				_ColorQuotes();
			void				_SetVisible(BView* view, bool visible);
			void				_ClearAttachments();
			void				_AddAttachment(const char* name,
									BMallocIO* data, const char* type);
			void				_OpenAttachment(int32 index);
			// Read receipts (docs/design/MAIL.md, decision 29).
			void				_ShowReceipt(BNode& node,
									BEmailMessage& mail);
			void				_AnswerReceipt(bool send);

			entry_ref			fRef;
			bool				fHasMessage;
			BStringView*		fSubject;
			BStringView*		fFromName;
			BStringView*		fFromAddress;
			BStringView*		fTo;
			BStringView*		fDate;
			BView*				fHeader;
			BAppearanceKit::BNote* fNote;
			BGroupView*			fNoteBox;
			BAppearanceKit::BNote* fReceiptNote;
			BButton*			fReceiptDecline;
			BButton*			fReceiptSend;
			BGroupView*			fReceiptBox;
			BGroupView*			fSheetBox;
			BStringView*		fEmpty;
			BGroupView*			fEmptyBox;
			BTextView*			fText;
			BScrollView*		fSheet;
			BGroupLayout*		fAttachmentRow;
			BView*				fAttachments;
			BObjectList<Attachment, true> fAttachmentData;
};


#endif	// SENDAN_READING_VIEW_H
