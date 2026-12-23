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
#ifndef SENDAN_COMPOSE_WINDOW_H
#define SENDAN_COMPOSE_WINDOW_H


#include <Entry.h>
#include <ObjectList.h>
#include <Path.h>
#include <String.h>
#include <Window.h>

#include <map>


class AddressTextControl;
class BEmailMessage;
class BFile;
class BFilePanel;
class BGroupView;
class BMailAttachment;
class BMenu;
class BMenuField;
class BMenuItem;
class BMessageRunner;
class BPositionIO;
class BSimpleMailAttachment;
class BStringList;
class BTextControl;

namespace BAppearanceKit {
	class BCardStrip;
	class BChromeView;
	class BFormatBar;
	class BNote;
	class BRichTextView;
	class BToolButton;
}


// Says that there is no account to send from, in an alert named `title`.
void		sendan_say_no_account(const char* title);


// A new message (docs/design/MAIL.md, decision 18): Haiku Mail's compose
// window and toolbar (New | Send, Signature, Save, Print, Trash), To and
// Subject with From, Cc and Bcc behind "Cc, Bcc", the formatting bar over
// the text, and the attachments as cards under it. Send waits a few
// seconds, with Undo, before it hands the message to the mail daemon; the
// message goes out as plain text and HTML (multipart/alternative).
class ComposeWindow : public BWindow {
public:
								// A new message.
								ComposeWindow();
								// A draft (text/x-vnd.Be-MailDraft) to go
								// on with.
								ComposeWindow(const entry_ref& draft);
								// A reply (kMsgReply, kMsgReplyAll) to the
								// mail at `original`, or a forward
								// (kMsgForward) of it.
								ComposeWindow(const entry_ref& original,
									uint32 what);
	virtual						~ComposeWindow();

			// For mailto: and the command line; NULL leaves a field.
			void				SetFields(const char* to, const char* cc,
									const char* bcc, const char* subject,
									const char* body);
			// The "refs" of `message` as attachments.
			void				AddAttachments(const BMessage* message);

	virtual	void				MessageReceived(BMessage* message);
	virtual	void				MenusBeginning();
	virtual	bool				QuitRequested();

private:
			void				_Init();
			BView*				_BuildMenu();
			BView*				_BuildToolBar();
			void				_AddToolButton(uint32 command, int32 icon,
									const char* label, const char* tip,
									float side);
			BView*				_BuildHeader();
			BView*				_FieldRow(const char* label, BView* field,
									BView* extra = NULL);
			void				_FillAccounts();
			void				_SelectAccount(int32 id);
			void				_SetMoreFields(bool visible);
			void				_ApplyPrefs();
			void				_UpdateTitle();
			void				_UpdateActions();
			void				_SetChanged(bool changed);

			void				_LoadDraft(const entry_ref& ref);
			void				_LoadOriginal(const entry_ref& ref,
									uint32 what);
			status_t			_KeepAttachment(const char* name,
									BPositionIO* data, entry_ref* ref);

			void				_FilesDropped(const BMessage* message);
			void				_AddAttachment(const entry_ref& ref);
			void				_RemoveAttachment(int32 index);
			void				_ShowAttachmentPanel();
			void				_ShowImagePanel();
			void				_InsertImages(const BMessage* message);
			BString				_InlineID(const char* path);
			void				_InsertOriginalPictures(int32 from,
									const BStringList& pictures,
									BObjectList<BMailAttachment>& parts);
			status_t			_KeepPart(BMailAttachment* part,
									entry_ref* ref);
			void				_ShowSignatureMenu();
			void				_InsertSignature(const char* text);

			status_t			_BuildMail(BEmailMessage* mail);
			BString				_InlinePath(const char* cid);
			BSimpleMailAttachment*	_PictureAttachment(int32 index,
									BString* name);
			// At `sendAt` (a time_t), or now when it is 0.
			void				_Send(time_t sendAt = 0);
			void				_ShowSendMenu();
			void				_AddSendLaterItems(BMenu* menu);
			status_t			_Queue(time_t sendAt);
			bool				_QueuedIsWaiting() const;
			status_t			_SendNow(bool quit = true);
			void				_UndoSend();
			void				_SetEditable(bool editable);
			status_t			_SaveDraft();
			status_t			_WriteDraft(BFile& draft);
			void				_Discard();
			status_t			_Print();
			bool				_IsEmpty() const;
			void				_RemoveTemporaryFiles();

			BMenuItem*			fSaveItem;
			BMenuItem*			fReadReceiptItem;
			BMenuItem*			fRemoveAttachmentItem;
			BAppearanceKit::BChromeView* fToolBar;
			std::map<uint32, BAppearanceKit::BToolButton*> fToolButtons;

			BMenuField*			fFrom;
			AddressTextControl*	fTo;
			AddressTextControl*	fCc;
			AddressTextControl*	fBcc;
			BTextControl*		fSubject;
			BView*				fFromRow;
			BView*				fCcRow;
			BView*				fBccRow;
			BAppearanceKit::BToolButton* fMoreButton;
			float				fLabelWidth;

			BAppearanceKit::BFormatBar* fFormatBar;
			BAppearanceKit::BRichTextView* fText;
			BAppearanceKit::BCardStrip* fAttachments;
			BObjectList<entry_ref, true> fAttachmentRefs;
			BGroupView*			fUndoBar;
			BAppearanceKit::BNote* fUndoNote;
			time_t				fSendAt;
			BMenu*				fSendLaterMenu;

			BFilePanel*			fFilePanel;
			BFilePanel*			fImagePanel;
			// The pictures in the text: "cid" and the file's "path".
			BMessage			fInline;
			BMessageRunner*		fSendRunner;
			BEmailMessage*		fPending;
			// The message in the outbox while Undo is offered.
			entry_ref			fQueuedRef;
			bool				fQueued;
			int32				fQueuedAccount;

			int32				fAccount;
			entry_ref			fDraftRef;
			bool				fHasDraft;
			entry_ref			fOriginalRef;
			uint32				fOriginalWhat;
			BString				fInReplyTo;
			BString				fReferences;
			BPath				fTemporaryFolder;
			bool				fChanged;
			bool				fSent;
};


#endif	// SENDAN_COMPOSE_WINDOW_H
