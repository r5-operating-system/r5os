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
#ifndef SENDAN_SETTINGS_WINDOW_H
#define SENDAN_SETTINGS_WINDOW_H


#include <ObjectList.h>
#include <SettingsWindow.h>

#include "SendanPrefs.h"


class BBitmap;
class BButton;
class BCheckBox;
class BListView;
class BMenuField;
class BTextControl;
class BTextView;


/*!	Sendan's settings: Reading, Writing and Signatures, in the frame of R5's
	Settings (BSettingsWindow). A change is saved at once. */
class SendanSettingsWindow : public BAppearanceKit::BSettingsWindow {
public:
								SendanSettingsWindow();
	virtual						~SendanSettingsWindow();

	virtual	void				MessageReceived(BMessage* message);
	virtual	void				DispatchMessage(BMessage* message,
									BHandler* handler);
	virtual	void				Revert();
	virtual	void				Defaults();
	virtual	void				PageSelected(const char* id);
	virtual	BBitmap*			PageIcon(const char* id, float side);

private:
			BView*				_ReadingPage();
			BView*				_WritingPage();
			BView*				_SignaturesPage();
			void				_Show(const SendanPrefs& prefs);
			void				_FillSignatures(const entry_ref* select);
			void				_FillSignatureMenu(
									const BObjectList<SendanSignature, true>&
										signatures);
			void				_ShowSignature();
			void				_SaveSignature();
			void				_Changed();

private:
			SendanPrefs			fOriginal;
			bool				fShowing;
			// The signature as it is on disk.
			BString				fSavedName;
			BString				fSavedText;

			BMenuField*			fFont;
			BMenuField*			fSize;
			BMenuField*			fMarkRead;
			BCheckBox*			fColorQuotes;
			BMenuField*			fReceipts;
			BMenuField*			fToolbar;

			BMenuField*			fSendFrom;
			BMenuField*			fReplyFrom;
			BMenuField*			fSignature;
			BTextControl*		fReplyLine;
			BCheckBox*			fSpellCheck;
			BMenuField*			fEncoding;
			BCheckBox*			fAttributes;

			BListView*			fSignatureList;
			BTextControl*		fSignatureName;
			BTextView*			fSignatureText;
			BButton*			fAddSignature;
			BButton*			fDeleteSignature;
};


#endif	// SENDAN_SETTINGS_WINDOW_H
