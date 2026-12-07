/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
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
#ifndef _R5_NOTE_H
#define _R5_NOTE_H


#include <String.h>
#include <View.h>


namespace BAppearanceKit {


// The kind of note (installer, 7 Dec 2026). B_NOTE_DEFAULT is the tab-coloured
// note; B_NOTE_ERROR is red, with Haiku's error icon (dialog-error) at the
// left.
enum note_kind {
	B_NOTE_DEFAULT	= 0,
	B_NOTE_ERROR	= 1
};


// A rounded note: the window-tab colour mixed into the document background,
// with the text wrapped inside. The corners outside the round box show the
// parent's colour. The height follows the width. Not archived.
class BNote : public BView {
public:
								BNote(const char* text);
	virtual						~BNote();

			void				SetText(const char* text);
			const char*			Text() const;

	virtual	void				Draw(BRect updateRect);
	virtual	void				MessageReceived(BMessage* message);

	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();
	virtual	bool				HasHeightForWidth();
	virtual	void				GetHeightForWidth(float width, float* min,
									float* max, float* preferred);

			// Sign in. The plate is the tab colour mixed by 60, and the
			// line gap is the one the old guest note used. The account
			// note keeps the mix of 70 and the old note label's line gap.
			void				SetSignInMetrics();

			void				SetKind(note_kind kind);
			note_kind			Kind() const;

private:
			float				_HeightFor(float width) const;

	virtual	void				_ReservedNote1();
	virtual	void				_ReservedNote2();
	virtual	void				_ReservedNote3();
	virtual	void				_ReservedNote4();

								BNote(const BNote&);
			BNote&				operator=(const BNote&);

			BString				fText;
			bool				fSignIn;
			// _reserved[0] is the note_kind (SetKind()).
			uint32				_reserved[4];
};


}	// namespace BAppearanceKit


#endif	// _R5_NOTE_H
